// The dashboard on the lower panel while a game runs (TWIST_BOTTOM=dash). Part of 2wist.c (#include), drawing in menu/dash.c.
// A thread of its own draws it once a second into ordinary memory and copies only the rows that changed into a buffer that the lower panel
// shows all the time: the panel needs no flips, and the game's pictures take the same way as with the lower panel switched off.
// Only the main thread changes settings, and only while the game is paused (board_menu); a touch during the game sets a request.
#include "menu/dash.h"
#include "menu/ram.h"
#include "menu/ui_lang.h"
static int ram_fd = -1;
static struct {
    int on, th_on, stop, dirty, dark, open_settings, tap; uint32_t handle, fb; uint32_t *map, *px, *seen; size_t size; int pitch;
    pthread_t th; pthread_mutex_t m; pthread_cond_t cv; struct dash_view v; double ask_t, focus_t; long base; int fd[4], vol, bri;
} bd = {.m = PTHREAD_MUTEX_INITIALIZER, .tap = D_NONE, .fd = {-1, -1, -1, -1}};
static int state_slot = 1;

// ---------------------------------------------------------------- settings
// Rows of the settings: an entry of gopts[] (>= 0), or one of these, which are not kept.
enum { OWN_FF = -1, OWN_VOL = -2, OWN_BRI = -3, OWN_DARK = -4, OWN_CAL = -5, OWN_SUB = -10 };                                   // OWN_SUB - s = the row that opens the page s
static int row_opt[sizeof ((struct dash_view *)0)->rows / sizeof ((struct dash_view *)0)->rows[0]];      // which setting each row shows
static struct gfile set_game, set_all, set_base;                        // this game's own file, the one for all games, the options file of the launch
static void game_name(char *o, size_t n) { gopt_game_name(game_path, o, n); }
static void own_path(char *o, size_t n) { char g[300]; own_name(g, sizeof g); snprintf(o, n, "%s/%s.cfg", envs("TWIST_GAMEOPTS", "/data/2wist/options"), g); }
static void opt_set(const char *k, const char *v) {
    int i = 0; while (i < n_opts && strcmp(opts[i].k, k)) i++;
    if (i == n_opts) { if (n_opts >= 128) return; n_opts++; snprintf(opts[i].k, sizeof opts[i].k, "%s", k); }
    snprintf(opts[i].v, sizeof opts[i].v, "%s", v); opts[i].own = 1;
}
static const char *opt_get(const char *k) {
    for (int i = 0; i < n_opts; i++) if (!strcmp(opts[i].k, k)) return opts[i].v;
    for (int i = 0; i < n_told; i++) if (!strcmp(told[i].k, k)) return told[i].v;
    return NULL;
}
static const char *opt_listed(int i) { return gopt_listed(i, getenv("TWIST_HALF")); }                // from 2wist.sh
static const char *opt_value(int i) {
    const char *v = gfile_get(&set_game, gopts[i].key); if (!v) v = opt_listed(i);
    return v ? v : gopt_value(i, NULL, &set_all, &set_base);
}
static void opt_apply(int i) {                                          // hand the value in force to whoever uses it
    static const struct { const char *key; int bit; } button[] = {{"cross", 0}, {"circle", 8}, {"square", 1}, {"triangle", 9}, {"l1", 10}, {"r1", 11},
        {"l2", 12}, {"r2", 13}, {"l3", 14}, {"r3", 15}, {"select", 2}, {"start", 3}};
    static const struct { const char *src; int bit; } device[] = {{"b", 0}, {"a", 8}, {"y", 1}, {"x", 9}, {"l1", 10}, {"r1", 11},
        {"l2", 12}, {"r2", 13}, {"l3", 14}, {"r3", 15}, {"select", 2}, {"start", 3}, {"none", -1}};
    const char *k = gopts[i].key, *v = opt_value(i);
    if (strncmp(k, "twist_", 6)) { opt_set(k, v); opts_new = 1; return; }
    if (!strcmp(k, "twist_fps")) fps_on = !strcmp(v, "on");
    else if (!strcmp(k, "twist_dpad")) dpad_mode = !strcmp(v, "rstick") ? 1 : !strcmp(v, "swap") ? 2 : 0;
    else if (!strcmp(k, "twist_abxy")) abxy_hold = !strcmp(v, "l2") ? 12 : !strcmp(v, "r2") ? 13 : -1;
    else if (!strcmp(k, "twist_screenoff")) { const char *s = getenv("TWIST_SCREEN_OFF"); idle.limit = s ? atof(s) : atoi(v) * 60.; }      // the variable: seconds, for tests
    else if (!strcmp(k, "twist_ffspeed")) { int d = atoi(v); ff_speed = d >= 100 && d <= 1000 ? d : 0; }
    else if (!strcmp(k, "twist_deadzone")) { int d = atoi(v); dead_zone = d > 0 && d <= 50 ? d : 0; }
    else if (!strcmp(k, "twist_rsens")) { int d = atoi(v); rsens = d >= 30 && d <= 150 ? d : 100; }
    else if (!strncmp(k, "twist_map_", 10))
        for (int b = 0; b < 12; b++) if (!strcmp(k + 10, button[b].key))
            for (int s = 0; s < 13; s++) if (!strcmp(v, device[s].src)) key_src[button[b].bit] = device[s].bit;
}
static const char *cal_path(char *p, size_t n) { snprintf(p, n, "%s/stick.cfg", envs("TWIST_HOME", "/data/2wist")); return p; }
static void cal_load(void) {
    char p[700]; stick_cal_load(&cal, cal_path(p, sizeof p));
    for (int a = 0; a < 4; a++) stick[a] = (int16_t)stick_cal_apply(&cal, a, stick_in[a]);
}
static void cal_told(const char *what) {
    for (int a = 0; a < 4; a++) stick[a] = (int16_t)stick_cal_apply(&cal, a, stick_in[a]);
    say("스틱 보정 %s: 왼쪽 %d %d %d %d, 오른쪽 %d %d %d %d, 중심 %d %d %d %d", what, cal.range[0][0], cal.range[0][1], cal.range[0][2], cal.range[0][3],
        cal.range[1][0], cal.range[1][1], cal.range[1][2], cal.range[1][3], cal.mid[0], cal.mid[1], cal.mid[2], cal.mid[3]);
}
static void cal_press(void) {                                           // once to begin, again when the sticks have been round
    char p[700]; if (!cal_try.phase) stick_try_begin(&cal_try, stick_in, now());
    else if (cal_try.phase == 2) { stick_try_end(&cal_try, &cal, cal_path(p, sizeof p)); cal_told(cal_try.word); }
}
static void cal_drop(void) { char p[700]; if (cal_try.phase) { cal_try.phase = 0; return; } stick_cal_drop(&cal_try, &cal, cal_path(p, sizeof p)); cal_told("지움"); }
static void cal_stop(void) { cal_try.phase = 0; cal_try.word = NULL; }
static int opt_kept(int i) {                                            // 1 = a file says something about it
    return gfile_get(&set_game, gopts[i].key) || opt_listed(i) || (!(gopts[i].flags & GOPT_GAME_ONLY) && gfile_get(&set_all, gopts[i].key));
}
static void own_load(void) {                                            // after the general options file: what the player chose, for all games and then for this one
    char p[700]; for (int i = 0; i < n_opts; i++) gfile_set(&set_base, opts[i].k, opts[i].v);
    snprintf(p, sizeof p, "%s/global.cfg", envs("TWIST_HOME", "/data/2wist")); gfile_load(&set_all, p);
    own_path(p, sizeof p); gfile_load(&set_game, p);
    const char *s = gfile_get(&set_game, "slot"); if (s) { int v = atoi(s); state_slot = v >= 1 && v <= 10 ? v : 1; }
    for (int i = 0; i < GOPTS; i++) if (opt_kept(i) || !strcmp(gopts[i].key, "twist_screenoff")) opt_apply(i);      // nothing said = leave the core and the F shortcuts as they are; the idle time has a value of its own
    const char *ratio=opt_get("armsx2_aspect_ratio");
    panel_wide=ratio && !strcmp(ratio,"16:9");
    say("설정: 전체 %d개, 이 게임 %d개 (%s)", set_all.n, set_game.n, p);
}
static void own_save(void) {
    char p[700], v[8]; own_path(p, sizeof p); mkdir(envs("TWIST_GAMEOPTS", "/data/2wist/options"), 0777);
    snprintf(v, sizeof v, "%d", state_slot); gfile_set(&set_game, "slot", v);
    if (!gfile_save(&set_game, p)) say("설정을 못 씀: %s", p);
}
static void row_live(int *n, int max, int own) {                       // a row that no file keeps
    if (*n >= max) return;
    struct dash_row *q = &bd.v.rows[*n]; const char *name = "", *hint = NULL; char b[40] = "";
    if (own == OWN_FF) { name = "빨리 감기"; snprintf(b, sizeof b, "%s", ff_on ? "켜짐" : "꺼짐"); }
    else if (own == OWN_DARK) { name = "아래 화면 끄기"; hint = "손가락을 대면 다시 켜짐"; snprintf(b, sizeof b, "끄기"); }
    else if (own == OWN_CAL) { name = "스틱 보정"; hint = stick_try_hint(&cal_try); snprintf(b, sizeof b, "%s", stick_try_value(&cal_try, &cal)); }
    else { name = own == OWN_VOL ? "음량" : "화면 밝기"; if (own == OWN_BRI) hint = "두 화면 모두"; int x = own == OWN_VOL ? bd.vol : bd.bri; if (x >= 0) snprintf(b, sizeof b, "%d%%", x); }
    q->name = name; q->hint = hint; q->mine = q->opens = 0; snprintf(q->value,sizeof q->value,"%s",b); row_opt[(*n)++] = own;
}
static void rows_make(void) {                                           // with bd.m held
    int n = 0, max = sizeof row_opt / sizeof row_opt[0], made = 0, page = bd.v.sub;
    for (int i = 0; i < GOPTS && n < max; i++) {
        if (gopt_cat(i) != bd.v.tab) continue;
        const char *k = gopts[i].key; int core = strncmp(k, "twist_", 6) != 0, s = gopt_sub(i);
        if (core) { int known = 0; for (int t = 0; t < n_told; t++) known |= !strcmp(told[t].k, k); if (!known) continue; }      // rows of the core appear only if the core knows the key
        if (!page && s) {                                               // on the tab itself: one row for the whole group, where its first member stands
            if (!(made & 1 << s)) {
                struct dash_row *g = &bd.v.rows[n]; *g = (struct dash_row){.name = gopt_subs[s], .hint = gopt_sub_hints[s], .opens = 1};
                for (int j = 0; j < GOPTS; j++) g->mine |= gopt_sub(j) == s && gfile_get(&set_game, gopts[j].key) != NULL;
                made |= 1 << s; row_opt[n++] = OWN_SUB - s;
            }
            continue;
        }
        if (page != s) continue;
        if (!strcmp(k, "twist_ffspeed")) row_live(&n, max, OWN_FF);
        const char *v = !strcmp(k, "twist_fps") ? fps_on ? "on" : "off" : core && !opt_kept(i) && opt_get(k) ? opt_get(k) : opt_value(i);
        int at = gopt_index(i, v); struct dash_row *r = &bd.v.rows[n];
        r->name = gopts[i].name; r->hint = gopts[i].hint; r->mine = gfile_get(&set_game, k) != NULL; r->opens = 0; snprintf(r->value, sizeof r->value, "%s", at < 0 ? v : gopts[i].word[at]); row_opt[n++] = i;
        if (!strcmp(k, "twist_ffspeed")) { row_live(&n, max, OWN_VOL); row_live(&n, max, OWN_BRI); row_live(&n, max, OWN_DARK); }
        if (!strcmp(k, "twist_rsens")) row_live(&n, max, OWN_CAL);
    }
    bd.v.n_rows = n;
}
static int up_row;                                                      // the row a page of its own was opened from
static void page_open(int s) { up_row = bd.v.page * DASH_LINES + bd.v.line; bd.v.sub = s; bd.v.page = bd.v.line = 0; rows_make(); }
static void page_close(void) { cal_stop(); bd.v.sub = 0; rows_make(); bd.v.page = up_row / DASH_LINES; bd.v.line = up_row % DASH_LINES; }
static void board_dark(int off) {                                       // the light of the lower panel. The old value lies in /run for 2wist.sh, should the game die in the dark
    static int was = -1; int max; char p[96]; const char *n = envs("TWIST_LOWER_LIGHT", "backlight0"); FILE *f;
    if (off == bd.dark) return;
    if (off) { was = bl_get(n, &max); if (was <= 0) return; if ((f = fopen("/run/2wist-backlight", "w"))) { fprintf(f, "%s %d\n", n, was); fclose(f); } }
    snprintf(p, sizeof p, "/sys/class/backlight/%s/brightness", n); if ((f = fopen(p, "w"))) { fprintf(f, "%d\n", off ? 0 : was); fclose(f); }
    bd.dark = off; if (!off) unlink("/run/2wist-backlight");
    uint64_t one = 1; if (wake_fd >= 0 && write(wake_fd, &one, sizeof one) < 0) {}      // the presenter takes the plane away, or brings it back
}
static void row_change(int row, int dir) {
    if (row < 0 || row >= bd.v.n_rows) return;
    int i = row_opt[row];
    switch (i) {
    case OWN_FF: ff_on = !ff_on; break;
    case OWN_VOL: bd.vol = volume(dir); break;
    case OWN_BRI: bd.bri = bright(dir); break;
    case OWN_DARK: board_dark(1); break;
    case OWN_CAL: cal_press(); break;
    default: {
        const char *k = gopts[i].key, *v = !strcmp(k, "twist_fps") ? fps_on ? "on" : "off" : opt_value(i);
        if (strncmp(k, "twist_", 6) && !opt_kept(i) && opt_get(k)) v = opt_get(k);
        const char *to = !strcmp(k,"armsx2_bios")?bios_next(sysdir,v,dir):gopt_next(i,v,dir); gfile_set(&set_game, k, to); opt_apply(i); own_save(); say("설정 %s = %s", k, to); }
    }
}
static void row_reset(int row) {                                        // back to what holds for all games
    if (row < 0 || row >= bd.v.n_rows) return;
    if (row_opt[row] == OWN_CAL) { cal_drop(); return; }
    if (row_opt[row] < 0) return;
    int i = row_opt[row]; if (!gfile_get(&set_game, gopts[i].key)) return;
    gfile_del(&set_game, gopts[i].key); opt_apply(i); own_save(); say("설정 %s: 전체 설정을 따름", gopts[i].key);
}
// ---------------------------------------------------------------- the thread that draws
static int num_at(int i) { char b[24]; ssize_t n = bd.fd[i] >= 0 ? pread(bd.fd[i], b, sizeof b - 1, 0) : 0; if (n <= 0) return -1; b[n] = 0; return atoi(b); }
// Speed = how much of the game's own time goes by (100 % = as on the console, whether the game makes 60, 50 or 30 pictures), from the core's own
// count of vsyncs and the moment of the last one. FPS = new pictures: how often the game shows another one, but never more than the core has drawn.
static struct { uint64_t vsyncs, flips, blits; double seconds, rate; } sp_a, sp_b;   // struct twist_speed_totals in the core
static int sp_have; static void (*speed_p)(void *);                                     // NULL = a core without it: only the pictures are known
static void board_speed(double dt) {                                    // once a second
    static long f0; long f = frame_no - dupes; double shown = (f - f0) / dt; int first = !f0; f0 = f;
    if (!speed_p) { if (!first && !bd.v.paused) bd.v.fps = (int)(shown + 0.5); return; }
    speed_p(&sp_b); double s = sp_b.seconds - sp_a.seconds;
    if (bd.v.paused) { sp_have = 0; return; }                           // the time in the menu is not the game's; the last value stays
    if (!sp_have) { if (sp_b.vsyncs > sp_a.vsyncs) { sp_have = 1; sp_a = sp_b; } return; }      // from a vsync behind the pause on
    if (s <= 0) { bd.v.speed = bd.v.fps = 0; return; }                  // not one vsync in a whole second: it stands
    double fl = (double)(sp_b.flips - sp_a.flips) / s, bl = (double)(sp_b.blits - sp_a.blits) / s, pics = fl > 0 ? fl : bl;
    if (sp_b.rate > 1) bd.v.speed = (int)((sp_b.vsyncs - sp_a.vsyncs) / s / sp_b.rate * 100 + 0.5);
    bd.v.fps = (int)((pics < shown ? pics : shown) + 0.5); sp_a = sp_b;
}
static void board_facts(double dt) {                                    // with bd.m held
    static int turns; struct tm m; time_t t = time(NULL); int k;
    if (dt > 0.7) board_speed(dt);
    if (!bd.dark && !bd.v.settings && (!turns || dt > 0.7 || bd.v.ram_total < 0))
        ram_sample(ram_fd, &bd.v.ram_used, &bd.v.ram_total);
    k = num_at(0); bd.v.cpu_c = k < 0 ? -1 : (k + 500) / 1000; k = num_at(1); bd.v.gpu_c = k < 0 ? -1 : (k + 500) / 1000;
    k = num_at(2); bd.v.cpu_mhz = k < 0 ? -1 : k / 1000; k = num_at(3); bd.v.gpu_mhz = k < 0 ? -1 : k / 1000000;
    if (turns++ % 15 == 0) {
        DIR *d = opendir("/sys/class/power_supply"); struct dirent *e; bd.v.battery = -1;
        while (d && (e = readdir(d))) { char p[330], b[32] = ""; if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", e->d_name); FILE *q = fopen(p, "r"); if (q) { if (!fgets(b, sizeof b, q)) b[0] = 0; fclose(q); }
            if (strncmp(b, "Battery", 7)) continue;
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name); q = fopen(p, "r"); if (q) { if (fscanf(q, "%d", &bd.v.battery) != 1) bd.v.battery = -1; fclose(q); } }
        if (d) closedir(d);
    }
    if (localtime_r(&t, &m)) { bd.v.hour = m.tm_hour; bd.v.minute = m.tm_min; }
    char p[512]; struct stat st; bd.v.slot = state_slot; state_path(p, sizeof p); bd.v.ago = stat(p, &st) ? -1 : t > st.st_mtime ? t - st.st_mtime : 0; bd.v.busy = st_busy_ || state_req == 1;
}
static int board_16, board_still;                                       // TWIST_BOARD_16=1: 16 bits a pixel in the panel's buffer; TWIST_BOARD_STILL=1: only touches redraw (both for measuring)
static void row_out(int y, const uint32_t *a) {
    if (!board_16) { memcpy(bd.map + (size_t)y * bd.pitch, a, PW * 4u); return; }
    uint16_t *d = (uint16_t *)bd.map + (size_t)y * bd.pitch * 2; static const uint8_t bayer[4] = {0, 2, 3, 1};      // ordered, so that soft edges stay soft
    for (int x = 0; x < PW; x++) { uint32_t v = a[x], k = bayer[(y & 1) * 2 + (x & 1)], r = (v >> 16 & 255) + k * 2, g = (v >> 8 & 255) + k, b = (v & 255) + k * 2; d[x] = (r > 255 ? 255 : r) >> 3 << 11 | (g > 255 ? 255 : g) >> 2 << 5 | (b > 255 ? 255 : b) >> 3; }
}
static void board_paint(const struct dash_view *v) {
    canvas c; canvas_init(&c, bd.px, PW, PH); dash_draw(&c, v);
    for (int y = 0; y < PH; y++) { uint32_t *a = bd.px + (size_t)y * PW, *b = bd.seen + (size_t)y * PW; if (memcmp(a, b, PW * 4u)) { memcpy(b, a, PW * 4u); row_out(y, a); } }
}
// A temporary upper buffer only while settings are open. The presenter is
// drained before switching planes. Restore the exact previous crop and rotation
// before the next retro_run, even when the next frame is a duplicate.
static drmModeAtomicReq *guide_restore;
static uint32_t *guide_pixels;
static pthread_mutex_t draw_lock=PTHREAD_MUTEX_INITIALIZER;

static int guide_attach(void) {
    struct screen *s=&scr[0];
    struct timespec ts; clock_gettime(CLOCK_REALTIME,&ts); ts.tv_sec++;
    pthread_mutex_lock(&mx);
    while (b_ready>=0 || pending>0) if (pthread_cond_timedwait(&cv,&mx,&ts)) break;
    if (pending || b_ready>=0 || b_front<0 || !modeset_done) { pthread_mutex_unlock(&mx); return 0; }
    drmModeObjectProperties *props=drmModeObjectGetProperties(drm_fd,s->plane,DRM_MODE_OBJECT_PLANE);
    drmModeAtomicReq *req=drmModeAtomicAlloc(), *restore=drmModeAtomicAlloc();
    uint32_t ids[]={s->p_fb,s->p_sx,s->p_sy,s->p_sw,s->p_sh,s->p_cx,s->p_cy,s->p_cw,s->p_ch,s->p_rot};
    uint64_t values[]={m_fb,0,0,(uint64_t)PW<<16,(uint64_t)PH<<16,0,0,PW,PH,s->rot_0};
    int ok=props && req && restore;
    for(unsigned i=0;ok && i<sizeof ids/sizeof *ids;i++) {
        if (!ids[i] && i==9) continue;
        uint32_t j=0;
        while(j<props->count_props && props->props[j]!=ids[i]) j++;
        ok=j<props->count_props && drmModeAtomicAddProperty(restore,s->plane,ids[i],props->prop_values[j])>=0
           && drmModeAtomicAddProperty(req,s->plane,ids[i],values[i])>=0;
    }
    if (ok) ok=drmModeAtomicCommit(drm_fd,req,0,NULL)==0;
    if (ok) guide_restore=restore; else if (restore) drmModeAtomicFree(restore);
    if (req) drmModeAtomicFree(req);
    if (props) drmModeFreeObjectProperties(props);
    pthread_mutex_unlock(&mx);
    say("설정 안내: %s",ok?"위 화면 켬":"위 화면 전환 실패");
    return ok;
}
static void guide_hide(void) {
    if (guide_restore) {
        pthread_mutex_lock(&mx);
        int rc=drmModeAtomicCommit(drm_fd,guide_restore,0,NULL);
        if (rc) need_rects=1;
        pthread_mutex_unlock(&mx);
        say("설정 안내: 게임 복귀 %d",rc);
        drmModeAtomicFree(guide_restore); guide_restore=NULL;
    }
    if (guide_pixels) { free(guide_pixels); guide_pixels=NULL; m_free(); }
}
static void guide_shot(const char *path) {
    if(!guide_restore || !guide_pixels) return;
    unsigned char *rgba=malloc((size_t)PW*PH*4);
    if (!rgba) return;
    // png_write expects GL row order. The guide uses the panel's top-down order.
    for (int y=0;y<PH;y++) for (int x=0;x<PW;x++) {
        int i=y*PW+x;
        unsigned p=guide_pixels[(PH-1-y)*PW+x];
        rgba[4*i]=p>>16; rgba[4*i+1]=p>>8; rgba[4*i+2]=p; rgba[4*i+3]=255;
    }
    png_write(path,rgba,PW,PH); free(rgba);
}
static int level_changed(void); static void level_over(canvas *c);          // level.c
static void guide_refresh(int changed) {
    changed |= level_changed();
    static int16_t prev[4];
    static double next;
    pthread_mutex_lock(&bd.m);
    struct dash_view v=bd.v;
    int r=v.page*DASH_LINES+v.line;
    int i=r<v.n_rows?row_opt[r]:-1;
    pthread_mutex_unlock(&bd.m);
    if(!v.settings || r>=v.n_rows) { guide_hide(); return; }
    const char *key=i>=0?gopts[i].key:"";
    int live=i==OWN_CAL || !strcmp(key,"twist_deadzone");
    if(!changed && (!live || now()<next || !memcmp(prev,stick,sizeof prev))) return;
    next=now()+1./30; memcpy(prev,stick,sizeof prev);
    if (!guide_pixels) {
        if (m_make(PW,PH)) { m_free(); return; }
        guide_pixels=malloc((size_t)PW*PH*4);
        if (!guide_pixels) { m_free(); return; }
    }
    const struct dash_row *row=&v.rows[r];
    struct guide g={.title=v.title,.name=ui_text(row->name),.hint=ui_text(row->hint),
        .section=ui_text(gopt_cats[v.tab]),.value=row->opens?ui_text("열기"):ui_text(row->value),
        .device=i<0 && !row->opens,.option=i,.index=-1,.binding=row->opens?GOPT_VALUES:-1,.deadzone=dead_zone};
    if (v.sub) g.section=ui_text(gopt_subs[v.sub]);
    if (i==OWN_SUB-SUB_ADVANCED) { g.action=GUIDE_ADVANCED; g.binding=-1; }
    switch(i) {
    case OWN_FF: g.action=GUIDE_FF; g.index=!strcmp(row->value,"켜짐"); break;
    case OWN_VOL: case OWN_BRI:
        g.action=i==OWN_VOL?GUIDE_VOLUME:GUIDE_BRIGHT;
        g.amount=*row->value?atoi(row->value):-1;
        break;
    case OWN_DARK: g.action=GUIDE_SLEEP; break;
    case OWN_CAL: g.action=GUIDE_CAL; break;
    }
    if(i>=0) {
        for(int a=0;a<GOPT_VALUES && gopts[i].val[a];a++)
            if(!strcmp(row->value,gopts[i].word[a])) {g.index=a; break;}
        if(gopt_sub(i)==SUB_BUTTONS) g.binding=g.index;
        const char *ref=gopt_value(i,NULL,&set_all,opt_listed(i)?NULL:&set_base);
        int b=gopt_index(i,ref);
        g.reference=b<0?ref:ui_text(gopts[i].word[b]);
    }
    for (int a=0;a<4;a++) {
        g.axes[a]=(cal_try.phase?stick_in[a]:stick[a])/32767.f;
        if(st_rng[a].max>st_rng[a].min) g.sticks|=1u<<(a/2);
    }
    canvas c; canvas_init(&c,guide_pixels,PW,PH);
    pthread_mutex_lock(&draw_lock);
    dash_guide(&c,&v,&g); level_over(&c);
    pthread_mutex_unlock(&draw_lock);
    for(int y=0;y<PH;y++) memcpy(m_px+(size_t)m_pitch*y,guide_pixels+(size_t)PW*y,(size_t)PW*4);
    if (!guide_restore && !guide_attach()) guide_hide();
}

static double board_cost; static long board_draws;
static void *board_run(void *arg) {
    (void)arg; prctl(PR_SET_NAME, "2wist:board"); setpriority(PRIO_PROCESS, (int)syscall(SYS_gettid), 5);
    double last = now(), play = 0; pthread_mutex_lock(&bd.m);
    while (!bd.stop) {
        if (!bd.dirty || bd.dark) {
            struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); double w = last + 1 - now(); if (w < 0.01) w = 0.01; if (bd.dark) w = 1;
            long ns = ts.tv_nsec + (long)((w - (int)w) * 1e9); ts.tv_sec += (int)w + ns / 1000000000; ts.tv_nsec = ns % 1000000000;
            pthread_cond_timedwait(&bd.cv, &bd.m, &ts);
        }
        double t = now(), dt = t - last; int second = dt >= 0.98; if (dt > 3) { last = t - 1; dt = 1; }      // stopped in between (dark on the charger): not played
        if (second) { if (!bd.v.paused) play += dt; last = t; if (board_still) second = 0; }
        if (bd.ask_t && t - bd.ask_t > 3) { bd.v.ask = -1; bd.ask_t = 0; bd.dirty = 1; }
        if (bd.focus_t && t - bd.focus_t > 1 && !bd.v.paused && bd.v.ask < 0) { bd.v.focus = D_SET; bd.focus_t = 0; bd.dirty = 1; }
        if (bd.stop || bd.dark || (!second && !bd.dirty)) { if (second) board_facts(dt); continue; }
        // Static settings do not need a redraw for each tick of the game clock.
        if (bd.v.settings && !bd.dirty) continue;
        bd.dirty = 0; board_facts(second ? dt : 0); bd.v.play = (long)play; bd.v.total = bd.base + (long)play;
        if (bd.v.settings) rows_make();
        static struct dash_view v; v = bd.v; pthread_mutex_unlock(&bd.m);
        double a = tcpu(); pthread_mutex_lock(&draw_lock); board_paint(&v); pthread_mutex_unlock(&draw_lock); board_cost += tcpu() - a; board_draws++;
        pthread_mutex_lock(&bd.m);
    }
    pthread_mutex_unlock(&bd.m); return NULL;
}
static void board_wake(void) { bd.dirty = 1; pthread_cond_signal(&bd.cv); }

// ---------------------------------------------------------------- open and close
static void board_open(void) {                                          // before the first picture; anything missing = the lower panel stays off
    const char *b = getenv("TWIST_BOTTOM"), *home = envs("TWIST_HOME", "/data/2wist"); char f1[300], f2[300], exe[300] = "", p[700], line[1400];
    if (!b || strcmp(b, "dash")) return;
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 20); if (n > 0) { exe[n] = 0; char *s = strrchr(exe, '/'); if (s) *s = 0; }
    snprintf(f1, sizeof f1, "%s/menu/fonts", home); snprintf(f2, sizeof f2, "%.280s/fonts", exe); const char *dirs[] = {f1, f2, envs("TWIST_FONTS", f1)};
    struct drm_mode_create_dumb c = {.width = PW, .height = PH, .bpp = !strcmp(envs("TWIST_BOARD_16", "0"), "1") ? 16 : 32};
    own_load(); cal_load(); bottom_off = 1; board_16 = c.bpp == 16; board_still = !strcmp(envs("TWIST_BOARD_STILL", "0"), "1");
    if (!fonts_open(dirs, 3)) { say("대시보드: 글꼴 없음 (%s)", f1); return; }
    if (drmIoctl(drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &c)) { say("대시보드: 버퍼를 못 만듦"); return; }
    bd.handle = c.handle; bd.size = c.size; bd.pitch = c.pitch / 4; uint32_t hd[4] = {c.handle}, st[4] = {c.pitch}, of[4] = {0}; struct drm_mode_map_dumb mp = {.handle = c.handle};
    if (drmModeAddFB2(drm_fd, PW, PH, board_16 ? DRM_FORMAT_RGB565 : DRM_FORMAT_XRGB8888, hd, st, of, &bd.fb, 0) || drmIoctl(drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &mp)) { say("대시보드: 버퍼를 못 만듦"); return; }
    bd.map = mmap(NULL, bd.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, mp.offset); bd.px = malloc((size_t)PW * PH * 4); bd.seen = malloc((size_t)PW * PH * 4);
    if (bd.map == MAP_FAILED || !bd.px || !bd.seen) { say("대시보드: 메모리 없음"); return; }
    memset(bd.seen, 0xff, (size_t)PW * PH * 4);
    struct dash_view *v = &bd.v; *v = (struct dash_view){.battery = -1, .speed = -1, .fps = -1, .cpu_c = -1, .gpu_c = -1, .slot = 1, .ago = -1, .focus = D_SET, .ask = -1};
    char g[300]; game_name(g, sizeof g); const char *title = getenv("TWIST_TITLE"); if (!title || !*title) { char *q = strstr(g, " ("); if (q && q != g) *q = 0; title = g; } snprintf(v->title, sizeof v->title, "%s", title);
    int pref = SYSTEM_LANG;
    snprintf(p, sizeof p, "%s/menu.cfg", home);
    FILE *f = fopen(p, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "theme=", 6)) v->theme = dash_theme(line + 6);
        if (!strncmp(line, "language=", 9)) pref = ui_language_id(line + 9);
    }
    if (f) fclose(f);
    ui_select_language(pref, "");
    snprintf(p, sizeof p, "%s/played.txt", home); size_t k = strlen(game_path); long long sec;                // path TAB seconds TAB last start
    f = fopen(p, "r"); while (f && fgets(line, sizeof line, f)) if (!strncmp(line, game_path, k) && line[k] == '\t' && sscanf(line + k, "\t%lld", &sec) == 1 && sec > 0) bd.base = (long)sec; if (f) fclose(f);
    static const char *const kind[2] = {"cpu", "gpu"};
    for (int i = 0; i < 16; i++) { char t[40] = ""; snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/type", i); f = fopen(p, "r"); if (!f) break; if (!fgets(t, sizeof t, f)) t[0] = 0; fclose(f);
        for (int s = 0; s < 2; s++) if (bd.fd[s] < 0 && strstr(t, kind[s])) { snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/temp", i); bd.fd[s] = open(p, O_RDONLY | O_CLOEXEC); } }
    bd.fd[2] = open("/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq", O_RDONLY | O_CLOEXEC);
    DIR *d = opendir("/sys/class/devfreq"); struct dirent *e; while (d && (e = readdir(d))) if (strstr(e->d_name, ".gpu") && bd.fd[3] < 0) { snprintf(p, sizeof p, "/sys/class/devfreq/%s/cur_freq", e->d_name); bd.fd[3] = open(p, O_RDONLY | O_CLOEXEC); } if (d) closedir(d);
    ram_fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
    board_facts(0); v->total = bd.base; bd.vol = bd.bri = -1; board_paint(v);
    pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_cond_init(&bd.cv, &ca); bd.on = 1; bottom_off = 0; say("대시보드: 켬 (%s)", fonts_describe());
}
static void board_start(void) {
    if (!bd.on) return;
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 512 * 1024); bd.th_on = !pthread_create(&bd.th, &at, board_run, NULL); pthread_attr_destroy(&at);
}
static void board_stop(void) {
    if (!bd.on) return;
    pthread_mutex_lock(&bd.m); bd.stop = 1; pthread_cond_signal(&bd.cv); pthread_mutex_unlock(&bd.m); if (bd.th_on) pthread_join(bd.th, NULL);
    if (ram_fd >= 0) { close(ram_fd); ram_fd = -1; }
    board_dark(0); if (board_draws) say("대시보드: 그린 횟수 %ld, 한 번에 %.2f ms", board_draws, board_cost * 1000 / board_draws);
}

// ---------------------------------------------------------------- finger and buttons
static void slot_move(int by) {
    if (st_busy_ || state_req) return;
    bd.v.ask = D_NONE; bd.ask_t = 0;
    state_slot = (state_slot + 9 + by) % 10 + 1;
    own_save();
    board_facts(0);
}
static int board_press(int id) {                                        // a button of the dashboard; 1 = done with it (a paused game goes on). With bd.m held
    int sure = bd.v.ask == id && now() - bd.ask_t <= 3; bd.v.ask = -1; bd.ask_t = 0; if (id >= D_SAVE && id <= D_EXIT) { bd.v.focus = id; bd.focus_t = now(); }
    if ((id == D_SAVE || id == D_LOAD) && (st_busy_ || state_req)) return 0;
    if (id == D_PREV) slot_move(-1); else if (id == D_NEXT) slot_move(1);
    else if (id == D_SAVE) { state_req = 1; return 1; }
    else if (id == D_LOAD && bd.v.ago < 0) return 0;
    else if ((id == D_LOAD || id == D_EXIT) && !sure) { bd.v.ask = id; bd.ask_t = now(); }        // both throw away what was played since the last save: touch twice
    else if (id == D_LOAD) { state_req = 2; return 1; }
    else if (id == D_EXIT) { quit_req = 1; return 1; }
    return 0;
}
static void board_touch(double x, double y) {                           // from input_poll, when a finger comes down; x, y = 0..1
    if (!bd.on) return;
    pthread_mutex_lock(&bd.m);
    if (bd.dark) board_dark(0);
    else {
        int id = dash_hit(&bd.v, (float)x, (float)y);
        if (bd.v.paused) bd.tap = id; else if (id == D_SET) { bd.open_settings = 1; menu_req = 1; } else if (id != D_NONE) board_press(id);
    }
    board_wake(); pthread_mutex_unlock(&bd.m);
}
static void board_back(void) {                                          // the back button beside F: in the game the lower panel off and on, in the paused dashboard one step back
    if (!bd.on) return;
    pthread_mutex_lock(&bd.m);
    if (bd.v.paused) bd.tap = D_BACK; else { board_dark(!bd.dark); say("아래 화면 %s", bd.dark ? "끔" : "켬"); }
    board_wake(); pthread_mutex_unlock(&bd.m);
}
static void board_menu(void) {                                          // the game stands still; pad and finger both work
    int direct = bd.open_settings, done = 0, vol = volume(0), bri = bright(0); bd.open_settings = 0; menu_req = 0; audio_pause(1);
    pthread_mutex_lock(&bd.m); if (bd.dark) board_dark(0); bd.vol = vol; bd.bri = bri; bd.v.paused = 1; bd.v.settings = direct; bd.v.page = bd.v.line = bd.v.sub = 0; bd.v.focus = D_SET; bd.v.ask = -1; bd.tap = D_NONE; rows_make(); board_wake(); pthread_mutex_unlock(&bd.m);
    uint16_t prev = pad_raw(); say("대시보드: 멈춤");
    guide_refresh(1);
    while (!done && !quit_req) {
        struct pollfd pf[PAD_FDS+2]; int np = 0; for (int i = 0; i < n_pad; i++) pf[np++] = (struct pollfd){pad_fd[i], POLLIN, 0};
        if (touch_fd >= 0) pf[np++] = (struct pollfd){touch_fd, POLLIN, 0};
        if (ctl_fd >= 0) pf[np++] = (struct pollfd){ctl_fd, POLLIN, 0};
        poll(pf, np, 200); input_poll(); if (stdin_on) stdin_poll(); if (ctl_fd >= 0) ctl_poll();
        uint16_t k = pad_raw(), down = k & ~prev; prev = k;
        pthread_mutex_lock(&bd.m); int id = bd.tap; bd.tap = D_NONE; struct dash_view *v = &bd.v;
        if (v->settings && !v->sub) {                                   // L and R, or a touch on a tab: another page of settings
            int to = id >= D_TAB && id < D_TAB + GOPT_CATS ? id - D_TAB : down & 1 << 10 ? (v->tab + GOPT_CATS - 1) % GOPT_CATS : down & 1 << 11 ? (v->tab + 1) % GOPT_CATS : v->tab;
            if (to != v->tab) { v->tab = to; v->page = v->line = 0; rows_make(); }
            if (id >= D_TAB && id < D_TAB + GOPT_CATS) board_wake();
        }
        int pages = v->n_rows ? (v->n_rows + DASH_LINES - 1) / DASH_LINES : 1, row = v->page * DASH_LINES + v->line, change = 0, back = 0;
        if (menu_req) { menu_req = 0; done = 1; }
        if (v->settings) {
            if (down & 1 << 4 && v->n_rows) row = (row + v->n_rows - 1) % v->n_rows;
            if (down & 1 << 5 && v->n_rows) row = (row + 1) % v->n_rows;
            if (id == D_PAGE_PREV) row = (v->page + pages - 1) % pages * DASH_LINES;
            if (id == D_PAGE_NEXT) row = (v->page + 1) % pages * DASH_LINES;
            if (down & 1 << 6) change = -1;
            if (down & (1 << 7 | 1 << 8) || id == D_APPLY) change = 1;
            int was_left = down & 1 << 6 && id < D_ROW;
            if (down & 1 << 9 || id == D_RESET) row_reset(row);
            if (id >= D_ROW) { row = v->page * DASH_LINES + (id - D_ROW) / 3; change = (id - D_ROW) % 3 - 1; }
            v->page = row / DASH_LINES; v->line = row % DASH_LINES;
            if (change && row < v->n_rows && row_opt[row] <= OWN_SUB) { if (!was_left) page_open(OWN_SUB - row_opt[row]); change = 0; }
            if (id == D_BACK || down & 1) { if (v->sub) page_close(); else back = 1; }
        } else {
            if (down & 1 << 6) { v->focus = (v->focus + 3) % 4; v->ask = -1; }
            if (down & 1 << 7) { v->focus = (v->focus + 1) % 4; v->ask = -1; }
            if (down & (1 << 4 | 1 << 11)) slot_move(1);
            if (down & (1 << 5 | 1 << 10)) slot_move(-1);
            if (down & 1 << 8) id = v->focus;
            if (id == D_BACK) {} else if (id == D_SET) { v->settings = 1; v->sub = v->page = v->line = 0; v->focus = D_SET; rows_make(); } else if (id >= 0) done |= board_press(id);
            if (down & (1 | 1 << 3) || id == D_BACK) done = 1;
        }
        if (change) row_change(row, change);
        if (back) { v->settings = 0; if (direct) done = 1; }
        int at_row = v->page * DASH_LINES + v->line, turned = 0;
        if ((down || id != D_NONE) && (!v->settings || at_row >= v->n_rows || row_opt[at_row] != OWN_CAL)) cal_stop();
        if (cal_try.phase == 1) { stick_try_see(&cal_try, stick_in, now()); turned = cal_try.phase == 2; }
        if (down || id != D_NONE || done || turned) { rows_make(); board_wake(); }
        pthread_mutex_unlock(&bd.m);
        if (!done && !quit_req) guide_refresh(down || id != D_NONE || turned);
    }
    guide_hide();
    pthread_mutex_lock(&bd.m); bd.v.paused = bd.v.settings = 0; bd.v.ask = D_NONE; bd.ask_t = 0; sp_have = 0; if (speed_p) speed_p(&sp_a); bd.focus_t = now(); board_wake(); pthread_mutex_unlock(&bd.m);
    if (!quit_req) audio_pause(0);
    pthread_mutex_lock(&mx); scr[0].have_seq = scr[1].have_seq = 0; pthread_mutex_unlock(&mx);
    cal_stop(); pad_block = 1; say("대시보드: 계속");
}
static void board_shot(const char *path) {                              // for tests: what the lower panel shows
    unsigned char *t = bd.on ? malloc((size_t)PW * PH * 4) : NULL; if (!t) return;
    for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) { uint32_t v = bd.seen[(size_t)(PH - 1 - y) * PW + x]; unsigned char *o = t + ((size_t)y * PW + x) * 4; o[0] = v >> 16; o[1] = v >> 8; o[2] = v; o[3] = 255; }
    png_write(path, t, PW, PH); free(t);
}
