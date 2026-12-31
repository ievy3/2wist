// The 2wist game list: the lower panel, the keys and the settings. See menu.h.
// The main screen follows the user's design (../design/theme-*.webp): every number below was measured in those pictures
// (1024x768 per panel; the lower panel starts at row 768 of the picture). Settings and search are not in the design.
#define _GNU_SOURCE
#include "bios.h"
#include "cover.h"
#include "guide.h"
#include "gopts.h"
#include "stick_cal.h"
#include "menu_i.h"
#include "search.h"
#include "name_entry.h"
#include "notice.h"
#include "thumbs.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PI_F 3.14159265f

const struct theme themes[THEMES] = {
    {"navy", 0, W_NAVY, 0x1B0A38, 0xFDEFE6, 0xCCB6ED, 0xFA4A59, 0xF44E5E, 0xD4BDEE, 0x1B0437, 0xD8C3F4, 0, 0xCEB8EB, 0xBCA5DA, 0xA48CCB, 0xFCE9D9, 0,
     0xC9B2E4, 0xB69ECF, 0xB49CCE, 0x5C4480, 0x8C70AB, 0xD0BCE9},
    {"light", 1, W_LIGHT, 0xFEFEFE, 0x0A0A0F, 0x5A5F6A, 0xFE4C4D, 0xFF504E, 0xFEDDE2, 0x0A060D, 0xFFDEE5, 0, 0x606673, 0x7D7F80, 0x6B707C, 0xFDEED8, 0xA8A9AE,
     0x84868F, 0x9B9C9E, 0x929299, 0x999BA4, 0x94959B, 0x969899},
    {"black", 0, W_BLACK, 0x000000, 0xFCFCFB, 0xCDCDD1, 0xFD504E, 0xF25553, 0x302F34, 0xFDFCFE, 0x302F34, 0xF7504D, 0xCCCBD0, 0xB0B0B0, 0xB9B7BB, 0xE1E0E3, 0,
     0x9E9E9E, 0x979797, 0x9B9B9B, 0x626262, 0x828282, 0xBFBFBF},
};
int theme; double now_s;

enum { ROWS = 9 };
// The covers: always five beside each other and two rows, without names. The cells come from the panel itself: on 4:3 they are just the shape of a cover
enum { COLS = 5, GRID = 2 * COLS };
static struct { float x, y, w, h; } wall = {7, 98, 202, 287};            // design pixels: the left upper corner of the first cell with its half gap, and the size of a cell
#define GAP 8.f
enum { TAB_LIBRARY, TAB_RECENT, TAB_FAVORITES, TABS };
enum { AT_LIST, AT_SEARCH, AT_SETTINGS, AT_ASK, AT_GAME, AT_BIOS, AT_UPDATE, AT_RESUME, AT_MANAGE, AT_RENAME, AT_DELETE };                       // AT_ASK = before the very first cover: where the numbers go

static int at, tab, sel, top, dirty;                                    // sel = place in view[], top = first row on the panel
static int *view, n_view;                                               // the games of this tab, after the search
static char last_game[1024], tab_game[TABS][1024];                      // game to come back to, and the one left behind in each tab
static struct keyboard kb;
static int as_covers;                                                   // the games are shown as covers, not as rows
static int alternate_layout;
static int filtered;
static char g_path[1024], g_name[300];                                  // the game whose settings are open, and the name of its files
static int s_row, ask_auto;                                             // row in the settings; ask_auto = the question came from the switch, not from "Get covers"
static int auto_update = 1, update_asked, u_row, u_sure;                 // u_... = the update page: its row, and "restore" was pressed once
static int volume = 50, sounds;                                         // of the list's own sounds in percent, 0 = off; sounds = how many there were
void (*menu_on_sound)(int, int);
static void sound(int kind, int repeat) { sounds++; if (menu_on_sound && volume) menu_on_sound(kind, repeat ? volume * 3 / 4 : volume); }
static int wifi_now, helpers, auto_done;                                // helpers: 0 = not yet, 1 = numbers are being read, 2 = all known

// ---------------------------------------------------------------- the list on the screen
struct game *chosen(void) { return n_view ? &games[view[sel]] : NULL; }
const char *neighbour(int by) { static char p[440]; int i = sel + by; *p = 0; return i >= 0 && i < n_view ? cover_path(&games[view[i]], p, sizeof p) : p; }
const char *empty_text(int line) {
    if (kb.length) return line ? "" : say(W_NO_MATCH);
    return say((tab == TAB_RECENT ? W_NO_RECENT : tab == TAB_FAVORITES ? W_NO_FAV : W_NO_GAMES) + line);
}
static void clamp_top(void) {                                           // covers: top is always the first of a row
    if (as_covers) { int last = (n_view + COLS - 1) / COLS * COLS - GRID; if (top > last) top = last; if (top > 0) top -= top % COLS; }
    else if (top > n_view - ROWS) top = n_view - ROWS;
    if (top < 0) top = 0;
}
static void show_sel(void) {                                            // one more row stays in sight above and below, as long as there is one
    if (as_covers) { int r = sel - sel % COLS; if (top > r) top = r; if (top < r + COLS - GRID) top = r + COLS - GRID; clamp_top(); return; }
    if (top > sel - 1) top = sel - 1;
    if (top < sel + 2 - ROWS) top = sel + 2 - ROWS;
    clamp_top();
}
static void place_top(int t) { top = t; clamp_top(); if (as_covers) show_sel(); }
static void build_view(const char *want) {                              // want = path to stay on, or NULL = first row
    free(view); view = malloc((n_games + 1) * sizeof *view); n_view = sel = 0; dirty |= LOWER;
    if (!view) return;
    if (tab == TAB_RECENT) { for (int i = 0; i < recents.n; i++) for (int k = 0; k < n_games; k++) if (!strcmp(games[k].path, recents.s[i])) { if (n_view < n_games) view[n_view++] = k; break; } }
    else for (int k = 0; k < n_games; k++) if ((tab != TAB_FAVORITES || games[k].fav) && (!kb.length || strstr(games[k].find, kb.folded))) view[n_view++] = k;
    for (int i = 0; want && i < n_view; i++) if (!strcmp(games[view[i]].path, want)) sel = i;
    place_top(sel - (as_covers ? 0 : 3)); upper_change(0);              // the chosen game sits on the fourth row, as drawn
}
static const char *keep(void) { struct game *g = chosen(); if (g) snprintf(last_game, sizeof last_game, "%s", g->path); return last_game; }
static void sort_again(void) {                                          // titles have changed: a new order, but the chosen game stays where it is on the panel
    int row = sel - top; keep(); game_titles(); build_view(last_game); place_top(sel - row);
}
static int language_pref;
static void state_save(void) {
    char b[sizeof menu_cfg] = "";
    snprintf(b, sizeof b, "theme=%s\nlanguage=%s\ntitles=%s\ncovers=%s\nupdates=%s\nsound=%d\nview=%s\ntold=%d\ntab=%d\ngame=%s\n", T->name, ui_language_code(language_pref), by_file ? "file" : "disc", auto_covers ? "auto" : "ask", auto_update ? "auto" : "ask", volume, as_covers ? "covers" : "list", told_covers, tab, keep());
    if (strcmp(b, menu_cfg)) { memcpy(menu_cfg, b, sizeof menu_cfg); save_later(SAVE_CFG); }
}
void menu_home(const char *h) { snprintf(home, sizeof home, "%s", h); }
static void screen_off_read(void);
int menu_open(const char *h, const char *a, const char *r) {
    kb=(struct keyboard){0}; filtered=0; at=AT_LIST;
    menu_home(h); snprintf(app, sizeof app, "%s", a); snprintf(root, sizeof root, "%s", r);
    char f1[400], f2[400]; snprintf(f1, sizeof f1, "%s/fonts", home); snprintf(f2, sizeof f2, "%s/fonts", app);
    const char *dirs[2] = {f1, f2};
    if (!fonts_open(dirs, 2)) { fprintf(stderr, "2wist-menu: no font in %s or %s\n", f1, f2); return 0; }
    struct list c = {0}; list_load(&c, "menu.cfg"); language_pref = SYSTEM_LANG; by_file = auto_covers = told_covers = 0; auto_update = 1; volume = 50; as_covers = 0;
    for (int i = 0; i < c.n; i++) {
        const char *l = c.s[i];
        if (!strncmp(l, "theme=", 6)) for (int k = 0; k < THEMES; k++) if (!strcmp(l + 6, themes[k].name)) theme = k;
        if (!strncmp(l, "language=", 9)) language_pref = ui_language_id(l + 9);
        if (!strcmp(l, "titles=file")) by_file = 1;
        if (!strcmp(l, "covers=auto")) auto_covers = 1;
        if (!strcmp(l, "updates=ask")) auto_update = 0;
        if (!strncmp(l, "sound=", 6)) { volume = atoi(l + 6); if (volume < 0 || volume > 100) volume = 50; }
        if (!strcmp(l, "view=covers")) as_covers = 1;
        if (!strcmp(l, "told=1")) told_covers = 1;
        if (!strncmp(l, "tab=", 4)) { tab = atoi(l + 4); if (tab < 0 || tab >= TABS) tab = 0; }
        if (!strncmp(l, "game=", 5)) snprintf(last_game, sizeof last_game, "%s", l + 5);
    }
    ui_select_language(language_pref, root);
    list_free(&c); update_open(); screen_off_read(); data_open(); build_view(last_game); sound(SOUND_READY, 0); return 1;
}
static int s_rows(void);
// The page that asks for a BIOS stays until B, or until a good file is there: then the game starts by itself
static struct { int state; char name[256], game[1024], title[TITLE_MAX]; uint64_t seen, tried; double look, go; } bios;
static int awake = 1;
void menu_awake(int on) { awake = on; }
static int bios_ready(void) {                                           // reads the files again only when something in the folders has changed
    uint64_t now_there = bios_look(); if (bios.state == BIOS_READY && bios.tried == now_there) return 1;
    bios.state = bios_find(bios.name, sizeof bios.name); bios.tried = bios.seen = bios_look(); return bios.state == BIOS_READY;
}
static void bios_again(void) { if (bios_ready() && bios.go <= 0) bios.go = now_s + 1.5; dirty |= UPPER | LOWER; }
static void bios_open(void) {                                           // bios_ready() has just said no
    struct game *g = chosen(); snprintf(bios.game, sizeof bios.game, "%s", g->path); snprintf(bios.title, sizeof bios.title, "%s", g->title);
    resume_clear(); bios_folder(); bios.tried = bios.seen = bios_look(); bios.go = 0; bios.look = now_s + 2; at = AT_BIOS; dirty |= UPPER | LOWER;
}
void menu_rescan(void) {
    if (upper_playing()) return;
    if(at>=AT_MANAGE) { at=AT_LIST; dirty|=UPPER|LOWER; }
    if(at==AT_RESUME) { resume_clear(); at=AT_LIST; dirty|=UPPER|LOWER; }
    if (at == AT_BIOS) { ids_stop(); games_scan(); covers_list(); thumbs_forget(NULL); build_view(bios.game); if (helpers) helpers = 1; bios_folder(); bios_again(); return; }
    char was[1024]; int row = sel - top; ids_stop(); snprintf(was, sizeof was, "%s", keep()); games_scan(); covers_list(); thumbs_forget(NULL); build_view(last_game); place_top(sel - row);
    // The card with this game was pulled out while its settings were open: no key may change the settings of another game
    if (at == AT_GAME && (!n_view || strcmp(g_path, chosen()->path))) at = AT_SETTINGS;
    if (at == AT_SETTINGS && (!n_view || strcmp(was, chosen()->path))) s_row = 0;
    if (s_row >= s_rows()) s_row = 0;
    if (helpers) helpers = 1;
}
// ---------------------------------------------------------------- notices at the top of the upper panel
static struct { int kind, percent; char why; double until; } told;      // kind = a level, or why = the reason a game did not start
void menu_level(int kind, int percent) { told.kind = kind; told.percent = percent; told.why = 0; told.until = now_s + NOTICE_SECONDS; dirty |= UPPER; }
void menu_failed(char why) {
    if (why != 'E' && !upper_playing() && chosen() && !bios_ready()) { bios_open(); return; }
    told.kind = 0; told.why = why; told.until = now_s + NOTICE_WORDS_SECONDS; dirty |= UPPER;
}
static void told_draw(canvas *c) {
    char p[400]; if (now_s >= told.until) return;
    if (told.kind) { notice_level(c, theme, told.kind, told.percent); return; }
    snprintf(p, sizeof p, "%s/system/pcsx2/bios", home);
    notice_words(c, theme, ui_text(told.why == 'B' ? "BIOS 파일이 없어 시작할 수 없습니다" : told.why == 'U' ? "쓸 수 없는 BIOS 파일입니다" : "게임을 시작하지 못했습니다"), told.why == 'E' ? NULL : p);
}
static double screen_off;
double menu_screen_off(void) { return screen_off; }
static void screen_off_read(void) { char p[400]; struct gfile *f = malloc(sizeof *f); if (!f) return; snprintf(p, sizeof p, "%s/global.cfg", home); gfile_load(f, p); screen_off = gopt_screen_off(f); free(f); }
int menu_dirty(void) {
    static int had_guide;
    int guide=at>=AT_MANAGE || at==AT_RESUME || at==AT_GAME || at==AT_SETTINGS || at==AT_ASK || at==AT_BIOS || at==AT_UPDATE;
    if ((dirty & LOWER) && (guide || had_guide)) dirty |= UPPER;
    had_guide=guide;
    int d=dirty; dirty=0; return d;
}
void menu_status(int h, int m, int bat, int wifi) { upper_status(h, m, bat, wifi); if (wifi != wifi_now) dirty |= at == AT_SETTINGS ? LOWER : 0; wifi_now = wifi; }
int menu_launch_slot(void) { return resume_slot(); }
void menu_launch_error(canvas *c) {
    clear(c,T->bg);
    guide_caption(c,ui_text(menu_launch_slot()?"불러오기 실패":"게임을 시작하지 못했습니다"),F_TITLE,25,320,210,CENTER,580,T->accent);
    if(chosen()) guide_caption(c,chosen()->title,F_INFO,19,320,260,CENTER,570,T->text);
    if(told.why) told_draw(c);
}
int menu_choice(const char *file) {
    struct game *g = chosen(); char b[1400 + TITLE_MAX], name[300]; if (!g) return 0;
    game_key(g, 1, name, sizeof name); saves_finish();
    snprintf(b, sizeof b, "%s\n%s\n%s\n%d\n%s\n", g->path, g->half && g->can_half ? "half" : g->skip_off ? "noskip" : "normal", g->title, resume_slot(), name);
    return save_text(file, b, strlen(b));
}

// ---------------------------------------------------------------- what runs beside the list: game numbers, covers from the net, the cover painter
void menu_time(double t) { now_s = t; }
void menu_helpers(void) { if (!helpers) helpers = 1; }
int menu_fds(struct pollfd *p) {
    int n = 0, f[MENU_FDS] = {cover_fd(), ids_fd(), fetch_fd(), saves_fd(), update_fd(), thumbs_fd()};
    for (int i = 0; i < MENU_FDS; i++) if (f[i] >= 0) p[n++] = (struct pollfd){f[i], POLLIN, 0};
    return n;
}
static void cover_news(void) { upper_change(0); if (at == AT_SETTINGS || (at == AT_LIST && as_covers)) dirty |= LOWER; }
void menu_events(void) {
    upper_answer();
    if (ids_fd() >= 0) { int i = ids_read(); if (i >= 0) { dirty |= LOWER; if (chosen() == &games[i]) upper_change(0); } }
    if (fetch_fd() >= 0 && fetch_read()) cover_news();
    if (update_fd() >= 0 && update_read()) dirty |= LOWER;
    if (thumbs_fd() >= 0 && thumbs_read()) dirty |= at >= AT_MANAGE ? UPPER : LOWER;
}
static void helpers_step(void) {
    if (auto_update && !update_asked && helpers && wifi_now > 0 && *update.now) { update_asked = 1; update_check(1); }
    if (helpers == 1 && !ids_step(n_view ? view[sel] : 0)) { helpers = 2; sort_again(); if (at == AT_SETTINGS) dirty |= LOWER; }
    if (helpers == 2 && auto_covers && told_covers && !auto_done && wifi_now > 0) { auto_done = 1; if (fetch_start(1)) dirty |= LOWER; }
}
static int play(void);
static int bios_tick(double *w) {
    if (!awake) return ACT_NONE;                                        // looked at again when a key has brought the panels back
    if (bios.go > 0) {
        if (now_s < bios.go) { *w = bios.go; return ACT_NONE; }
        bios.go = 0; at = AT_LIST; dirty |= UPPER | LOWER; struct game *g = chosen();
        return g && !strcmp(g->path, bios.game) ? play() : ACT_NONE;     // the card with the game may be out
    }
    if (now_s >= bios.look) {                                           // a file that is still being written is left alone until it has kept still for one round
        uint64_t there = bios_look(); int still = there == bios.seen; bios.seen = there; bios.look = now_s + 2;
        if (still && there != bios.tried) bios_again();
    }
    *w = bios.go > 0 ? bios.go : bios.look; return ACT_NONE;
}
int menu_tick(double *wake) {
    double w = -1; saves_step();
    if (update.state == UPDATE_RESTART && update_fd() < 0) { state_save(); saves_finish(); return ACT_QUIT; }        // 2wist.sh goes on with the new version
    if (at == AT_BIOS && !upper_playing()) { int a = bios_tick(&w); if (a != ACT_NONE) return a; }
    if (told.until > 0) { if (now_s >= told.until) { told.until = 0; dirty |= UPPER; } else if (w < 0 || told.until < w) w = told.until; }
    if (upper_tick(&w)) dirty |= UPPER;
    if (upper_playing() == 2) { saves_finish(); return ACT_PLAY; }
    if (at==AT_RESUME && resume_moving()) { dirty|=LOWER; w=now_s; }
    if (!upper_playing() && at<AT_BIOS) helpers_step();
    if (ids_deadline() > 0 && (w < 0 || ids_deadline() < w)) w = ids_deadline();
    if (w >= 0) *wake = w;
    return ACT_NONE;
}

// ---------------------------------------------------------------- keys
static int play(void) {
    struct game *g = chosen(); if (!g) return ACT_NONE;
    if (access(g->path, R_OK)) { menu_rescan(); return ACT_NONE; }      // the card was taken out
    if (!bios_ready()) { bios_open(); return ACT_NONE; }                // before anything else is asked
    char name[300]; game_key(g, 1, name, sizeof name);
    if (at!=AT_RESUME && resume_begin(name)) {
        at=AT_RESUME; dirty|=UPPER|LOWER; return ACT_NONE;
    }
    ids_stop(); fetch_stop(); update_stop();
    int i = list_find(&recents, g->path); if (i >= 0) list_drop(&recents, i);
    list_add(&recents, g->path);
    if (recents.n > 1) { char *s = recents.s[recents.n - 1]; memmove(recents.s + 1, recents.s, (recents.n - 1) * sizeof *recents.s); recents.s[0] = s; }
    while (recents.n > RECENT_MAX) list_drop(&recents, recents.n - 1);
    save_later(SAVE_RECENT); state_save(); upper_play(); return ACT_NONE;
}
static void set_tab(int t) {
    snprintf(tab_game[tab], sizeof tab_game[tab], "%s", keep());
    tab = (t + TABS) % TABS; kb=(struct keyboard){0}; filtered = 0; build_view(*tab_game[tab] ? tab_game[tab] : last_game);
}
static void favorite(void) {
    struct game *g = chosen(); if (!g) return;
    int i = list_find(&favs, g->path); g->fav = i < 0;
    if (i < 0) list_add(&favs, g->path); else list_drop(&favs, i);
    save_later(SAVE_FAVS); dirty |= LOWER;
    if (tab == TAB_FAVORITES) { int s = sel, t = top; build_view(NULL); sel = s < n_view ? s : n_view ? n_view - 1 : 0; place_top(t); upper_change(0); }
}
static void move_to(int s) { if (s != sel) { sel = s; show_sel(); dirty |= LOWER; upper_change(0); } }
static void grid_move(enum key k, int wrap) {                           // among the covers: left and right go on in the next row, up and down stay in the column
    int s = sel, last = n_view - 1; if (!n_view) return;
    if (k == K_LEFT) s = sel ? sel - 1 : wrap ? last : 0;
    if (k == K_RIGHT) s = sel < last ? sel + 1 : wrap ? 0 : last;
    if (k == K_UP) s = sel >= COLS ? sel - COLS : wrap ? last - last % COLS + sel : sel;
    if (k == K_DOWN) s = sel / COLS < last / COLS ? sel + COLS : wrap ? sel % COLS : sel;
    move_to(s > last ? last : s);                                       // the last row may be a short one
}
static void show_as(int covers) { as_covers = covers; place_top(sel - (as_covers ? 0 : 3)); state_save(); dirty |= LOWER; }
static void move(int by, int wrap) {
    if (!n_view) return;
    int s = sel + by;
    if (s < 0) s = wrap && sel == 0 ? n_view - 1 : 0;
    if (s >= n_view) s = wrap && sel == n_view - 1 ? 0 : n_view - 1;
    move_to(s);
}
static void open_search(void) {
    if (tab != TAB_LIBRARY) set_tab(TAB_LIBRARY);
    keep(); at=AT_SEARCH; filtered=0;
    kb=(struct keyboard){0}; keyboard_layout(&kb,language);
    alternate_layout=language==ENGLISH?KOREAN:language;
    build_view(NULL);
}
static void close_search(int with) {
    keep(); at=AT_LIST; filtered=with && kb.length;
    if (!filtered) kb=(struct keyboard){0};
    build_view(last_game);
}
static void search_switch(int by) {
    keyboard_layout(&kb,(kb.lang+by+LANGUAGES)%LANGUAGES);
    if (kb.lang!=ENGLISH) alternate_layout=kb.lang;
    dirty|=LOWER;
}
static void search_edit(int erase) {
    keyboard_edit(&kb,erase);
    build_view(NULL);
}
enum { S_THEME, S_LANGUAGE, S_SOUND, S_VIEW, S_TITLES, S_COVERS, S_AUTO, S_UPDATE, S_NAME, S_GAME, S_SKIP, S_MANAGE, S_HALF };       // rows of the settings; S_NAME only shows whose settings follow
static int s_rows(void) { struct game *g = chosen(); return !g ? S_NAME : g->can_half ? S_HALF + 1 : S_HALF; }
static int settings_top(void) { return s_row>=ROWS?s_row-ROWS+1:0; }
static float name_x(int i);
// Management is tied to the selected entry, independent of the search keyboard.
static struct name_entry edit;
static struct game target;
static char target_path[1024];
static int management_row, delete_armed;
static const char *management_error;
static char cover_file[COVER_PATH];                                     // the cover that is about to be deleted
enum { M_NAME, M_RESTORE, M_COVER, M_GAME, M_ROWS };
static const char *const management_items[M_ROWS]={"표시 이름 변경","원래 이름 복원","표지 삭제","게임 파일 삭제"};
enum { NAME_TOOLS=8 };
static const char *const tool_symbols[]={"Aa","띄어쓰기","-",".",":","(",")","모두 지우기"};
static void manage_open(struct game *g) {
    if(!g) return;
    target=*g;
    snprintf(target_path,sizeof target_path,"%s",g->path);
    target.path=target_path; target.file=strrchr(target_path,'/')+1;
    management_row=delete_armed=0; management_error=NULL;
    at=AT_MANAGE; dirty|=LOWER|UPPER;
}
static int management_current(void) {
    struct game *g=chosen();
    return g && !strcmp(g->path,target_path) && g->dev==target.dev && g->ino==target.ino;
}
static void name_commit(int reset) {
    if(!management_current()) { management_error="파일을 확인할 수 없습니다"; return; }
    char *s=edit.text;
    while(*s==' ') s++;
    size_t n=strlen(s); while(n && s[n-1]==' ') s[--n]=0;
    if(!reset && !n) { management_error="이름을 입력하세요"; return; }
    if(!game_display_name(chosen(),reset?"":s)) { management_error="저장 못 함"; return; }
    if(filtered) { kb=(struct keyboard){0}; filtered=0; }
    sort_again(); state_save(); upper_change(1);
    at=AT_MANAGE; management_row=0;
}
static void name_tool(void) {
    if(edit.tool==1) name_put(&edit," ");
    else if(edit.tool==NAME_TOOLS-1) edit.text[0]=0;
    else name_put(&edit,tool_symbols[edit.tool]);
}
static void change_case(void) {
    int x=edit.keys.x,y=edit.keys.y;
    edit.lower=!edit.lower; name_layout(&edit,edit.keys.lang);
    edit.keys.x=x; edit.keys.y=y;
}
static void management_key(enum key k) {
    if(at==AT_MANAGE && ((k==K_UP && !management_row) || (k==K_DOWN && management_row==M_ROWS-1))) return;
    dirty|=LOWER|UPPER; management_error=NULL;
    if(!management_current()) { at = AT_LIST; return; }
    if(k==K_B) { at=at==AT_MANAGE?AT_SETTINGS:AT_MANAGE; delete_armed=0; return; }
    if(at==AT_MANAGE) {
        if(k==K_UP && management_row>0) management_row--;
        if(k==K_DOWN && management_row<M_ROWS-1) management_row++;
        if(k!=K_A) return;
        if(management_row==M_NAME) {
            edit=(struct name_entry){0};
            snprintf(edit.text,sizeof edit.text,"%s",chosen()->title);
            name_layout(&edit,language); at=AT_RENAME;
        } else if(management_row==M_RESTORE) name_commit(1);
        else if(management_row==M_GAME || *cover_path(chosen(),cover_file,sizeof cover_file)) { delete_armed=0; at=AT_DELETE; }
    } else if(at==AT_DELETE) {
        if(k==K_LEFT) delete_armed=0;
        if(k==K_RIGHT) delete_armed=1;
        if(k==K_A && !delete_armed) at=AT_MANAGE;
        if(k!=K_Y || !delete_armed) return;
        delete_armed=0;
        if(management_row==M_COVER) {
            int gone=cover_delete(chosen(),cover_file);
            if(gone>0) { thumbs_forget(cover_file); upper_change(1); }
            management_error=gone>0?"표지를 삭제했습니다":gone?"파일을 확인할 수 없습니다":"삭제하지 못했습니다";
            at=AT_MANAGE; return;
        }
        int result=game_delete_file(&target);
        if(result<=0) { management_error=result?"파일을 확인할 수 없습니다":"삭제하지 못했습니다"; return; }
        int i=list_find(&favs,target_path);
        if(i>=0) { list_drop(&favs,i); save_later(SAVE_FAVS); }
        i=list_find(&recents,target_path);
        if(i>=0) { list_drop(&recents,i); save_later(SAVE_RECENT); }
        at=AT_LIST; s_row=0; *last_game=0;
        menu_rescan(); state_save(); upper_change(1);
    } else {
        struct keyboard *b=&edit.keys;
        if(k==K_Y || k==K_START) name_commit(0);
        else if(k==K_X) edit.text[name_last(edit.text)]=0;
        else if(k==K_SELECT) change_case();
        else if(k==K_L || k==K_R) { name_layout(&edit,(b->lang+LANGUAGES+(k==K_R?1:-1))%LANGUAGES); edit.tools=0; }
        else if(k==K_A) {
            if(!edit.tools) name_put(&edit,b->key[b->y][b->x]);
            else if(!edit.tool) change_case();
            else name_tool();
        } else if(edit.tools) {
            edit.tool=(edit.tool+NAME_TOOLS+(k==K_RIGHT)-(k==K_LEFT))%NAME_TOOLS;
            if(k==K_DOWN || k==K_UP) {
                edit.tools=0; b->y=k==K_DOWN?0:b->rows-1; b->x=edit.tool*b->width[b->y]/NAME_TOOLS;
            }
        } else if((k==K_UP && !b->y) || (k==K_DOWN && b->y==b->rows-1)) {
            edit.tools=1; edit.tool=b->x*NAME_TOOLS/b->width[b->y];
        } else keyboard_move(b,(k==K_RIGHT)-(k==K_LEFT),(k==K_DOWN)-(k==K_UP));
    }
}

static int missing_covers(void) { int n = 0; for (int i = 0; i < n_games; i++) n += cover_missing(&games[i]); return n; }
static void get_covers(void) {
    if (fetch_state == FETCH_BUSY) fetch_stop();
    else if (helpers == 2 && missing_covers()) { if (told_covers) fetch_start(0); else { at = AT_ASK; ask_auto = 0; } }
}
// ---------------------------------------------------------------- the settings a game runs with (gopts.h); the dashboard changes the same files
static struct gfile g_own, g_all, g_base, g_norm;                                       // the chosen game's file and the one for all games
static int g_row, g_top, g_shared, g_cat, g_sub, g_up, g_n, g_list[GOPTS + 1];     // G_CAL = the calibration of the sticks, which is a file of its own (stick_cal.h); g_shared = the list for all games is shown; g_list = entries of gopts[], or -s = the row that opens page s; g_up = that row
enum { G_CAL = -100 };
static struct stick_cal cal; static struct stick_try cal_try;
static float live_axes[4]; static int raw_axes[4]; static unsigned live_sticks;  // as the player's calibration makes them; as the device says
static const char *cal_path(char *p, size_t n) { snprintf(p, n, "%s/stick.cfg", home); return p; }
static void game_file(char *o, size_t n) { snprintf(o, n, "%s/options/%s.cfg", home, g_name); }
static int g_here(int i) { return gopt_cat(i) == g_cat && (!g_shared || !(gopts[i].flags & GOPT_GAME_ONLY)); }
static void g_fill(void) {
    int made = 0; g_n = 0;
    for (int i = 0; i < GOPTS; i++) {
        if (!g_here(i)) continue;
        int s = gopt_sub(i), members = 0; for (int j = 0; j < GOPTS; j++) members += g_here(j) && gopt_sub(j) == s;
        if (g_sub) { if (s == g_sub) g_list[g_n++] = i; }
        else if (!s || members < 2) { g_list[g_n++] = i; if (!strcmp(gopts[i].key, "twist_rsens")) g_list[g_n++] = G_CAL; }      // a group of one is not worth a page
        else if (!(made & 1 << s)) { made |= 1 << s; g_list[g_n++] = -s; }
    }
    if (g_row >= g_n) g_row = g_n - 1;
    if (g_top > g_row) g_top = g_row;
    if (g_top < g_row - ROWS + 1) g_top = g_row - ROWS + 1;
    if (g_top > g_n - ROWS) g_top = g_n - ROWS;
    if (g_top < 0) g_top = 0;
    dirty |= LOWER;
}
static void g_open(void) {
    struct game *g = chosen(); if (!g) return;
    char p[700]; snprintf(g_path, sizeof g_path, "%s", g->path); game_key(g, 1, g_name, sizeof g_name); game_file(p, sizeof p); gfile_load(&g_own, p);
    snprintf(p, sizeof p, "%s/global.cfg", home); gfile_load(&g_all, p);
    snprintf(p,sizeof p,"%s/app/%s.cfg",home,g->can_half && g->half?"half":"normal");
    gfile_load(&g_base,p);
    snprintf(p,sizeof p,"%s/app/normal.cfg",home); gfile_load(&g_norm,p);
    stick_cal_load(&cal, cal_path(p, sizeof p)); cal_try = (struct stick_try){0};
    at = AT_GAME; g_row = g_top = g_shared = g_cat = g_sub = 0; g_fill();
}
static void g_write(void) {
    char p[700];
    if (g_shared) snprintf(p, sizeof p, "%s/global.cfg", home);
    else { snprintf(p, sizeof p, "%s/options", home); mkdir(p, 0777); game_file(p, sizeof p); }
    if (!gfile_save(g_shared ? &g_all : &g_own, p)) fprintf(stderr, "2wist-menu: cannot write %s\n", p);
    if (g_shared) screen_off = gopt_screen_off(&g_all);
}
static int g_mine(int i) {
    if (i < 0) { for (int j = 0; j < GOPTS; j++) if (gopt_sub(j) == -i && g_mine(j)) return 1; return 0; }
    return !g_shared && gfile_get(&g_own, gopts[i].key) != NULL;
}
static void g_enter(int s) { g_up = g_row; g_sub = s; g_row = g_top = 0; g_fill(); }
static void g_leave(void) { g_sub = 0; g_row = g_up; g_top = 0; g_fill(); }
static const char *g_listed(int i) {                                     // 2wist.sh gives the game the same word, opt_value() in board.c reads it
    const struct game *g = chosen();
    return gopt_listed(i, !g ? NULL : g->half && g->can_half ? "off" : g->skip_off ? "off" : NULL);
}
static const char *g_value(int i) {
    if (g_shared) return gopt_value(i, NULL, &g_all, &g_norm);
    const char *w = g_mine(i) ? NULL : g_listed(i);
    return w ? w : gopt_value(i, &g_own, &g_all, &g_base);
}
static void g_change(int by) {
    int i=g_list[g_row];
    if (i==G_CAL) {
        char p[700]; if (by<0) return;
        if (!cal_try.phase) { if (live_sticks) stick_try_begin(&cal_try,raw_axes,now_s); }
        else if (cal_try.phase==2) stick_try_end(&cal_try,&cal,cal_path(p,sizeof p));
        dirty|=LOWER|UPPER; return;
    }
    if (i<0) { if(by>0) g_enter(-i); return; }
    char system[400]; snprintf(system,sizeof system,"%s/system",home);
    const char *v=g_value(i), *next=!strcmp(gopts[i].key,"armsx2_bios")?bios_next(system,v,by):gopt_next(i,v,by);
    gfile_set(g_shared?&g_all:&g_own,gopts[i].key,next);
    g_write(); dirty|=LOWER;
}
static void g_move(int by) { int s = g_row + by; if (s >= 0 && s < g_n) { g_row = s; g_fill(); } }
static void g_tab(int to) { if (g_sub) return; g_cat = (to + GOPT_CATS) % GOPT_CATS; g_row = g_top = 0; g_fill(); }
static void cal_leave(void) { if (at != AT_GAME || g_list[g_row] != G_CAL) { cal_try.phase = 0; cal_try.word = NULL; } }
static void g_key(enum key k, int repeat) {
    switch (k) {
    case K_UP: g_move(-1); break;
    case K_DOWN: g_move(1); break;
    case K_LEFT: if (!repeat) g_change(-1); break;
    case K_RIGHT: if (!repeat) g_change(1); break;
    case K_A: g_change(1); break;
    case K_L: g_tab(g_cat - 1); break;
    case K_R: g_tab(g_cat + 1); break;
    case K_X: if (g_list[g_row] == G_CAL) { char p[700]; if (cal_try.phase) cal_try.phase = 0; else stick_cal_drop(&cal_try, &cal, cal_path(p, sizeof p)); dirty |= LOWER | UPPER; break; }
        if (g_list[g_row] >= 0 && g_mine(g_list[g_row])) { gfile_del(&g_own, gopts[g_list[g_row]].key); g_write(); dirty |= LOWER; } break;
    case K_Y: { int i = g_list[g_row]; g_shared = !g_shared; g_row = g_top = 0; g_fill(); for (int r = 0; r < g_n; r++) if (g_list[r] == i) g_row = r; g_fill(); break; }
    case K_B: case K_START: if (g_sub && k == K_B) g_leave(); else { at = AT_SETTINGS; dirty |= LOWER; } break;
    default: break;
    }
    cal_leave();
}
static void s_change(int by) {
    struct game *g = chosen(); dirty |= LOWER;
    switch (s_row) {
    case S_MANAGE: manage_open(g); break;
    case S_UPDATE: at = AT_UPDATE; u_row = u_sure = 0; break;
    case S_GAME: g_open(); break;
    case S_THEME: theme = (theme + by + THEMES) % THEMES; state_save(); upper_change(1); break;
    case S_LANGUAGE:
        language_pref += by;
        if (language_pref >= LANGUAGES) language_pref = SYSTEM_LANG;
        if (language_pref < SYSTEM_LANG) language_pref = LANGUAGES - 1;
        ui_select_language(language_pref, root);
        state_save(); sort_again(); upper_change(1); break;
    case S_SOUND: volume = by > 0 && volume >= 100 ? 0 : volume + 10 * by; if (volume < 0) volume = 0; state_save(); break;      // never from silence to the loudest
    case S_VIEW: show_as(!as_covers); break;
    case S_TITLES: by_file = !by_file; state_save(); sort_again(); break;
    case S_COVERS: get_covers(); break;
    case S_AUTO: if (!auto_covers && !told_covers) { at = AT_ASK; ask_auto = 1; } else { auto_covers = !auto_covers; auto_done = 0; state_save(); } break;
    case S_SKIP: if (g && !(g->half && g->can_half)) { g->skip_off = !g->skip_off; option_write(g); } break;
    case S_HALF: if (g) { g->half = !g->half; option_write(g); } break;
    }
}
// ---------------------------------------------------------------- the update page
enum { U_MAIN, U_AUTO, U_BACK };
static int u_rows(void) { return *update.old ? U_BACK + 1 : U_BACK; }
static int u_working(void) { return update.state >= UPDATE_GET && update.state <= UPDATE_RESTART; }
static void u_press(void) {
    int sure = u_sure; u_sure = 0; update_seen();
    if (u_row == U_AUTO) { auto_update = !auto_update; state_save(); }
    else if (update_busy()) return;
    else if (u_row == U_BACK) { if (sure) update_restore(); else u_sure = 1; }
    else if (update.state == UPDATE_FOUND || (update.state == UPDATE_ERROR && *update.tag && strcmp(update.why, "changed"))) update_install();
    else update_check(0);
}
static void u_key(enum key k, int repeat) {
    dirty |= LOWER;
    if (u_working()) { if (k == K_B && update.state <= UPDATE_VERIFY) update_stop(); return; }
    switch (k) {
    case K_UP: case K_DOWN: { int r = u_row + (k == K_DOWN) - (k == K_UP); if (r >= 0 && r < u_rows()) { u_row = r; u_sure = 0; } break; }
    case K_A: u_press(); break;
    case K_LEFT: case K_RIGHT: if (u_row == U_AUTO && !repeat) u_press(); break;
    case K_B: case K_START: if (u_sure) u_sure = 0; else { update_seen(); at = AT_SETTINGS; } break;
    default: break;
    }
}
static void ask_answer(int yes) {
    at = AT_SETTINGS; dirty |= LOWER; if (!yes) return;
    told_covers = 1; if (ask_auto) { auto_covers = 1; auto_done = 0; } else fetch_start(0);
    state_save();
}
static void s_move(int by) { int n = s_rows(), s = s_row + by; if (s == S_NAME) s += by; if (s >= 0 && s < n) { s_row = s; dirty |= LOWER; } }

static int press(enum key k, int repeat) {
    if (upper_playing()) return ACT_NONE;
    if (repeat && k > K_RIGHT && !((at == AT_SEARCH || at==AT_RENAME) && k == K_X)) return ACT_NONE;
    if (at==AT_RESUME) {
        switch(k) {
            case K_LEFT: resume_move(-1); break;
            case K_RIGHT: resume_move(1); break;
            case K_UP: case K_DOWN: resume_mode(k==K_DOWN); break;
            case K_A: return play();
            case K_B: resume_clear(); at=AT_LIST; break;
            default: return ACT_NONE;
        }
        dirty|=UPPER|LOWER;
        return ACT_NONE;
    }
    if (at == AT_BIOS) {
        if (k == K_B) { at = AT_LIST; bios.go = 0; dirty |= UPPER | LOWER; } else if (k == K_A && bios.go <= 0) bios_again();
        return ACT_NONE;
    }
    if(at>=AT_MANAGE) { management_key(k); return ACT_NONE; }
    if (at == AT_ASK) { if (k == K_A || k == K_B) ask_answer(k == K_A); return ACT_NONE; }
    if (at == AT_UPDATE) { u_key(k, repeat); return ACT_NONE; }
    if (at == AT_GAME) g_key(k, repeat);
    else if (at == AT_SETTINGS) switch (k) {
        case K_UP: s_move(-1); break;
        case K_DOWN: s_move(1); break;
        case K_LEFT: if (!repeat && s_row != S_COVERS && s_row != S_MANAGE && s_row != S_UPDATE) s_change(-1); break;
        case K_RIGHT: if (!repeat && s_row != S_COVERS && s_row != S_MANAGE && s_row != S_UPDATE) s_change(1); break;
        case K_A: s_change(1); break;
        case K_B: case K_X: case K_START: at = AT_LIST; dirty |= LOWER; if (fetch_state > FETCH_BUSY) fetch_state = FETCH_OFF; break;
        default: break;
    } else if (at == AT_SEARCH) switch (k) {
        case K_UP: case K_DOWN: case K_LEFT: case K_RIGHT:
            keyboard_move(&kb,(k==K_RIGHT)-(k==K_LEFT),(k==K_DOWN)-(k==K_UP));
            dirty |= LOWER; break;
        case K_L: case K_R: search_switch(k==K_L?-1:1); break;
        case K_A: search_edit(0); break;
        case K_X: if (kb.length) search_edit(1); break;
        case K_B: case K_SELECT: close_search(0); break;
        case K_Y: case K_START: close_search(1); break;
        default: break;
    } else if (as_covers && k <= K_RIGHT) grid_move(k, !repeat);
    else switch (k) {
        case K_UP: move(-1, !repeat); break;
        case K_DOWN: move(1, !repeat); break;
        case K_LEFT: move(-ROWS, 0); break;
        case K_RIGHT: move(ROWS, 0); break;
        case K_START: show_as(!as_covers); break;
        case K_L: set_tab(tab - 1); break;
        case K_R: set_tab(tab + 1); break;
        case K_A: return play();
        case K_B: if (filtered) { close_search(0); break; } state_save(); return ACT_QUIT;
        case K_X: at = AT_SETTINGS; s_row = S_THEME; dirty |= LOWER; break;
        case K_Y: favorite(); break;
        case K_SELECT: open_search(); break;
        default: break;
    }
    return ACT_NONE;
}

int menu_key(enum key k, int repeat) {
    int was = at, before = dirty, played = upper_playing(); dirty = 0;
    int act = press(k, repeat), news = dirty; dirty |= before;          // a key that changes nothing makes no sound
    if (act == ACT_QUIT || (news && (k == K_B || (at == AT_LIST && was == AT_SETTINGS) || (at == AT_SETTINGS && was == AT_GAME)))) sound(SOUND_BACK, 0);
    else if ((!played && upper_playing()) || (news && (k == K_A || k == K_X || k == K_Y || k >= K_START))) sound(SOUND_OK, 0);
    else if (news) sound(SOUND_MOVE, repeat);
    return act;
}

// ---------------------------------------------------------------- where things are (lower panel, design pixels)
#define ROW0 116.6f                                                     // line above the first row
#define PITCH 58.18f
#define ROW_LINE(i) (ROW0 + PITCH * (i))
// The covers: two rows of cells between the two lines. COVER_W : COVER_H is the shape of a PS2 cover
#define CELL_W (wall.w)
#define CELL_H (wall.h)
#define CELL_X(i) (wall.x + CELL_W * (i))
#define CELL_Y(i) (wall.y + CELL_H * (i))
#define COVER_W 166.f
#define COVER_H 240.f
// Drawing and touch use the same centered row bounds, including partial rows.
#define KEY_H 60.f
static int search_rows(void) { return 9-kb.rows; }
static float key_top(void) { return 666-KEY_H*kb.rows; }
static float key_width(void) { return 980.f/kb.cols; }
static float key_left(int row) { return 512-kb.width[row]*key_width()/2; }
enum { KB_PREV=565, KB_NEXT=741, KB_MID=(KB_PREV+KB_NEXT)/2 };
struct tab_place { float x, u0, u1; };                                  // middle of the word, and its underline
static struct tab_place tabs[TABS];
static struct { float x, label_x, end; } helps[4];                      // button help as it was drawn last: middle of the circle, start and end of the word
static void tabs_place(canvas *c) {
    static const struct tab_place drawn[TABS] = {{384.5f, 324, 444.5f}, {524, 465, 583}, {672.5f, 600.5f, 745}}; static int was = -1, w; if (was == language && w == c->w) return;
    was = language; w = c->w; if (language == ENGLISH) { memcpy(tabs, drawn, sizeof tabs); return; }        // as in the pictures
    float len[TABS], sum = 0, x = 291.5f; for (int i = 0; i < TABS; i++) sum += len[i] = text_width(c, F_TAB, say(W_LIBRARY + i));
    float gap = (771.8f - 291.5f - sum) / (TABS + 1);                   // other words: the same room between the L and R boxes, shared out evenly
    for (int i = 0; i < TABS; i++) { x += gap; tabs[i] = (struct tab_place){x + len[i] / 2, x - 15, x + len[i] + 15}; x += len[i]; }
}

static int touch(int phase, float x, float y) {
    static float y0, x0; static int drag, top0, down; if (upper_playing()) { down = 0; return ACT_NONE; }
    if (phase == TOUCH_DOWN) { x0 = x; y0 = y; top0 = at == AT_GAME ? g_top : top; drag = 0; down = 1; return ACT_NONE; }
    if (!down) return ACT_NONE;
    if (phase == TOUCH_MOVE) {
        int tiles = at == AT_LIST && as_covers && n_view;
        if ((at != AT_LIST && at != AT_GAME) || y0 < (tiles ? CELL_Y(0) : ROW0) || y0 > (tiles ? CELL_Y(2) : ROW_LINE(ROWS))) return ACT_NONE;
        if (!drag && fabsf(y - y0) > 20) drag = 1;
        if (drag && at == AT_GAME) {
            int next = top0 + (int)roundf((y0 - y) / PITCH);
            if (next > g_n - ROWS) next = g_n - ROWS;
            if (next < 0) next = 0;
            if (g_top != next) {
                g_top = next;
                if (g_row < next) g_row = next;
                if (g_row >= next + ROWS) g_row = next + ROWS - 1;
                dirty |= LOWER;
            }
            return ACT_NONE;
        }
        if (drag) {
            int t = top; top = top0 + (tiles ? COLS * (int)roundf((y0 - y) / CELL_H) : (int)roundf((y0 - y) / PITCH)); clamp_top();
            if (top != t) { int s = sel; if (sel < top) sel = top + (tiles ? sel % COLS : 0); if (sel >= top + (tiles ? GRID : ROWS)) sel = tiles ? top + COLS + sel % COLS : top + ROWS - 1; if (sel >= n_view) sel = n_view ? n_view - 1 : 0; dirty |= LOWER; if (s != sel) upper_change(0); }
        }
        return ACT_NONE;
    }
    if(at==AT_RESUME) {
        down=0;
        if(fabsf(y-y0)>40 || (fabsf(x-x0)>40 && (y0<115 || y0>450))) return ACT_NONE;
        enum key k=resume_touch(x0,y0,x-x0);
        dirty|=UPPER|LOWER;
        return k==K_KEYS?ACT_NONE:menu_key(k,0);
    }
    down = 0; if (drag || fabsf(x - x0) > 40 || fabsf(y - y0) > 40) return ACT_NONE;
    if((at>=AT_MANAGE || at==AT_UPDATE || (at==AT_BIOS && bios.go<=0)) && y<88 && x<660) return menu_key(K_B,0);
    int tiles = at == AT_LIST && as_covers && n_view;
    if (y > (tiles ? CELL_Y(2) + 4 : ROW_LINE(ROWS) + 20)) {             // button help
        static const enum key ks[4] = {K_A, K_B, K_X, K_Y};
        for (int i = 0; i < 4; i++) if (helps[i].x > 0 && x > helps[i].x - 32 && x < helps[i].end + 20) return menu_key(ks[i], 0);
        return ACT_NONE;
    }
    int r = y >= ROW0 ? (int)((y - ROW0) / PITCH) : -1; if (r >= ROWS) r = -1;
    if (tiles) r = y >= CELL_Y(0) && y < CELL_Y(2) && x >= CELL_X(0) && x < CELL_X(COLS) ? (int)((y - CELL_Y(0)) / CELL_H) * COLS + (int)((x - CELL_X(0)) / CELL_W) : -1;
    if(at>=AT_MANAGE) {
        if(y<88 && x<230) return menu_key(K_B,0);
        if(at==AT_MANAGE && r>=0 && r<M_ROWS) {
            management_row=r; return menu_key(K_A,0);
        }
        if(at==AT_DELETE && y>=452 && y<=544) {
            if(x>=80 && x<=495) return menu_key(K_B,0);
            if(x>=530 && x<=945) return menu_key(K_RIGHT,0);
        }
        if(at==AT_RENAME) {
            struct keyboard *b=&edit.keys;
            if(y<88 && x>=705) return menu_key(x<850?K_L:K_R,0);
            if(y>=592 && y<=656) for(int i=0;i<NAME_TOOLS;i++)
                if(x>=name_x(i) && x<name_x(i+1)) { edit.tools=1; edit.tool=i; return menu_key(K_A,0); }
            if(y>=213 && y<213+70*b->rows) {
                int j=(int)((y-213)/70);
                float w=956.f/b->cols, u=(x-512)/w+b->width[j]*.5f;
                if(u>=0 && u<b->width[j]) { edit.tools=0; b->x=(int)u; b->y=j; return menu_key(K_A,0); }
            }
        }
        return ACT_NONE;
    }
    if (at == AT_UPDATE) {                                              // as in the settings: a tap does what A does
        if (!u_working() && r >= 0 && r < u_rows()) { if (r != u_row) { u_row = r; u_sure = 0; } u_key(K_A, 0); }
        return ACT_NONE;
    }
    if (at == AT_ASK || at == AT_BIOS) return ACT_NONE;
    if (at == AT_GAME) {
        if (y < 88) {
            if (x < 230) return menu_key(K_B, 0);
            if (g_sub) { if (x > 200 && x < 700) g_leave(); }
            else if (x > 240 && x < 305) g_tab(g_cat - 1);
            else if (x > 800 && x < 865) g_tab(g_cat + 1);
            else if (x >= 305 && x < 305 + GOPT_CATS * 123.75f) g_tab((int)((x - 305) / 123.75f));
            cal_leave(); return ACT_NONE;
        }
        if (r >= 0 && g_top + r < g_n) {
            g_row = g_top + r; dirty |= LOWER;
            if (g_list[g_row] < 0) g_change(1);
            else if (x >= 610) g_change(x < 700 ? -1 : 1);
            cal_leave();
        }
        return ACT_NONE;
    }
    if (at == AT_SETTINGS) {
        if (y < 88 && x < 220) return menu_key(K_B, 0);
        if(r>=0) r+=settings_top();
        if (r >= 0 && r < s_rows() && r != S_NAME) {
            s_row = r; dirty |= LOWER;
            if (r == S_GAME || r == S_COVERS || r==S_MANAGE || r==S_UPDATE) s_change(1);
            else if (x >= 610) s_change(x < 700 ? -1 : 1);
        }
        return ACT_NONE;
    }
    if (at == AT_SEARCH) {
        if (y>=0 && y<88 && x>=KB_PREV-42 && x<=KB_NEXT+42) {
            if (x<KB_MID-40 || x>KB_MID+40) search_switch(x<KB_MID?-1:1);
            else {
                keyboard_layout(&kb,kb.lang==ENGLISH?alternate_layout:ENGLISH);
                dirty|=LOWER;
            }
        } else if (y>=key_top() && y<666) {
            int row=(int)((y-key_top())/KEY_H);
            if (row<kb.rows && x>=key_left(row)) {
                int col=(int)((x-key_left(row))/key_width());
                if (col<kb.width[row]) { kb.x=col; kb.y=row; search_edit(0); }
            }
        } else if (r>=0 && r<search_rows() && r<n_view) { sel=r; close_search(1); }
        return ACT_NONE;
    }
    if (r >= 0) {                                                       // first tap chooses, a tap on the chosen game plays it
        if (top + r >= n_view) return ACT_NONE;
        if (top + r == sel) return play();
        sel = top + r; dirty |= LOWER; upper_change(0); return ACT_NONE;
    }
    if (y < 88) {
        if (x > 240 && x < 305) return menu_key(K_L, 0);
        if (x > 758 && x < 823) return menu_key(K_R, 0);
        for (int i = 0; i < TABS; i++) if (x > tabs[i].u0 - 8 && x < tabs[i].u1 + 8) { if (i != tab || filtered) set_tab(i); return ACT_NONE; }
        if (x > 875 && x < 942) return menu_key(K_SELECT, 0);
        if (x >= 942) return menu_key(K_X, 0);
    }
    return ACT_NONE;
}

int menu_touch(int phase, float x, float y) {
    int was = at, before = dirty, played = upper_playing(), heard = sounds; dirty = 0;
    int act = touch(phase, x, y), news = dirty; dirty |= before;
    if (phase != TOUCH_UP || sounds != heard) return act;               // touch() has pressed a key
    if ((!played && upper_playing()) || (news && at > was)) sound(SOUND_OK, 0); else if (news) sound(at < was ? SOUND_BACK : SOUND_MOVE, 0);
    return act;
}

// ---------------------------------------------------------------- lower panel
static void magnifier(canvas *c, float x, float y, uint32_t rgb) {
    const float h[2][3] = {{x + 9.2f, y + 9, 3.7f}, {x + 16.8f, y + 16.3f, 3.7f}};
    ring(c, x, y, 11.6f, 3.2f, rgb); stroke(c, h, 2, 0, rgb);
}
static void gear(canvas *c, float x, float y, uint32_t rgb) {
    enum { N = 160 }; float p[N][3];
    for (int i = 0; i < N; i++) {
        float a = 2 * PI_F * i / N, r = 14.05f + 2.35f * tanhf(2.6f * (cosf(8 * a) + 0.12f));
        p[i][0] = x + r * cosf(a); p[i][1] = y + r * sinf(a); p[i][2] = 3.2f;
    }
    stroke(c, p, N, 1, rgb); ring(c, x, y, 4.4f, 2.7f, rgb);
}
static void helpbar(canvas *c, const int *label, int fav) {             // label = W_..., -1 = none
    static const char *const keys[4] = {"A", "B", "X", "Y"}; static const float drawn[4] = {199.6f, 362.6f, 527.6f, 732.4f};
    hline(c, 22, 1002.5f, 682.1f, 1.4f, T->l_help);
    float w[4], sum = 0; int n = 0; for (int i = 0; i < 4; i++) { w[i] = label[i] < 0 ? 0 : 54 + text_width(c, F_INFO, say(label[i])); if (w[i] > 0) { sum += w[i]; n++; } }
    float gap = n > 3 && sum + 3 * 58 > 930 ? (930 - sum) / 3 : 58, x = 515 - (sum + gap * (n - 1)) / 2;       // the group in the middle, with the gaps of the pictures
    int as_drawn = language == ENGLISH && label[0] == W_PLAY && label[1] == W_BACK && label[3] == W_FAVORITE;
    for (int i = 0; i < 4; i++) {
        helps[i].x = 0; if (label[i] < 0) continue;
        float cx = as_drawn ? drawn[i] : x + 19.4f, lx = cx + (as_drawn && i > 1 ? 35 : 34.6f); x += w[i] + gap;
        int full = i == 3 && fav; helps[i].x = cx; helps[i].label_x = lx; helps[i].end = lx + w[i] - 54;
        if (full) disc(c, cx, 718.8f, 19.4f, T->accent); else ring(c, cx, 718.8f, 18.1f, 2.6f, T->text);
        text(c, F_KEY, keys[i], cx, 718.4f, CENTER, 0, full ? T->bg : T->text);
        text(c, F_INFO, say(label[i]), lx, 716.8f, LEFT, 0, T->text);
    }
}
static void rows_frame(canvas *c, int rows, int hot) {                  // lines, and the chosen row; its own two lines are not drawn
    for (int i = 0; i <= rows; i++) if (hot < 0 || (i != hot && i != hot + 1)) hline(c, i ? 22 : 43.5f, 1002.5f, ROW_LINE(i), 1.25f, i ? T->l_row : T->l_first);
    if (hot < 0) return;
    float y = ROW_LINE(hot) + 1.6f, h = 58, r = T->strip ? 10 : 13.5f;
    if (T->strip) { clip_x(c, 0, 18.3f, 0); round_rect(c, 12.3f, y, 1000, h, r, T->strip); clip_x(c, 18.3f, 1024, 0); }
    round_rect(c, 12.3f, y, 1000, h, r, T->sel); clip_x(c, 0, 0, 0);
}
static const char *card_label(const struct game *g) {
    const char *p=g->path;
    if(*root && !strncmp(p,root,strlen(root))) p+=strlen(root);
    return !strncmp(p,"/run/sd2/",9)?"SD2":!strncmp(p,"/data/",6)?"SD1":"";
}
static uint32_t blend(uint32_t a, uint32_t b, int t) {                  // t = 0 (a) .. 256 (b)
    uint32_t o = 0; for (int i = 0; i < 24; i += 8) { int p = a >> i & 255, q = b >> i & 255; o |= (uint32_t)(p + (q - p) * t / 256) << i; } return o;
}
static void cover_size(canvas *c) { thumbs_begin((int)lrintf(COVER_W * c->s), (int)lrintf(COVER_H * c->s)); }
static void small_cover(canvas *c, const struct game *g, float x, float y) {        // the cover, or a plate with a disc for a game without one
    char p[COVER_PATH]; const picture *t = *cover_path(g, p, sizeof p) ? thumb(p, 0) : NULL;
    if (t) picture_draw(c, t, x, y);
    else round_rect(c, x, y, COVER_W, COVER_H, 8, blend(T->bg, T->muted, 56));
    if (!t || T->light) round_box(c, x + 0.8f, y + 0.8f, COVER_W - 1.6f, COVER_H - 1.6f, 7, 1.6f, blend(T->bg, T->muted, 150));       // a white cover on a white panel needs an edge
    if (*p) return;                                                     // it is being made
    float cx = x + COVER_W / 2, cy = y + COVER_H / 2; uint32_t ink = blend(T->bg, T->muted, 170), hole = blend(T->bg, T->muted, 56);
    disc(c, cx, cy, 54, ink); ring(c, cx, cy, 44, 1.6f, hole); disc(c, cx, cy, 17, hole); disc(c, cx, cy, 10, ink); disc(c, cx, cy, 6, hole);
}
static void manage_top(canvas *c) {
    struct game *g=chosen(); if(!g) return;
    clear(c,T->bg); upper_lines(c);
    int item=at==AT_RENAME?M_NAME:management_row;
    int entry=at==AT_SETTINGS;
    char b[96]; snprintf(b,sizeof b,"%s    %s    %.2f GB",card_label(g),g->type,g->size/1e9);
    guide_caption(c,say(W_MANAGE),F_LIST,16,32,70,LEFT,283,T->accent);
    guide_caption(c,b,F_LIST,16,608,70,RIGHT,282,T->muted);
    guide_caption(c,g->title,F_TITLE,27,32,116,LEFT,575,T->text);
    guide_caption(c,g->folder,F_INFO,16,32,154,LEFT,575,T->muted);
    guide_caption(c,g->file,F_LIST,17,32,182,LEFT,575,T->text);
    if(at==AT_RENAME) {
        round_rect(c,50,400,924,136,19,T->sel);
        guide_caption(c,*edit.text?edit.text:ui_text("이름을 입력하세요"),F_TITLE,23,320,292,CENTER,550,T->sel_text);
    } else {
        // A disc, or the cover, with either a title card or a bin beside it.
        if(item==M_COVER && !entry) { cover_size(c); small_cover(c,g,361-COVER_W/2,346); thumbs_go(); }
        else {
            disc(c,361,466,86,T->muted);
            ring(c,361,466,72,3,T->bg); disc(c,361,466,24,T->bg);
        }
        if(item>=M_COVER && !entry) {
            round_rect(c,591,414,126,134,14,T->accent);
            round_rect(c,580,392,148,14,5,T->accent);
            round_rect(c,626,377,56,18,6,T->accent);
            for(int i=0;i<3;i++) round_rect(c,620+i*28,436,10,86,4,T->bg);
        } else {
            round_rect(c,521,404,261,124,14,T->sel);
            round_box(c,521,404,261,124,14,3,T->accent);
            guide_caption(c,"Aa",F_TITLE,32,407,284,CENTER,150,T->sel_text);
            round_rect(c,565,493,173,6,3,T->accent);
        }
    }
    const char *title=entry?say(W_MANAGE):ui_text(management_items[item]);
    guide_caption(c,title,F_TITLE,21,320,389,CENTER,567,T->text);
    char p[COVER_PATH];
    const char *hint=entry || item<M_COVER?"실제 파일 이름은 유지됩니다":item==M_GAME?"세이브, 표지, 설정은 유지됩니다":
                     !*cover_path(g,p,sizeof p)?"표지가 없습니다":cover_got(p)?"표지 받기로 다시 받을 수 있습니다":"삭제하면 복구할 수 없습니다";
    guide_caption(c,ui_text(management_error?management_error:hint),F_INFO,16,320,457,CENTER,575,management_error?T->accent:T->muted);
}
static float name_x(int i) {
    const float edges[]={32,125,305,395,485,575,665,755,992}; return edges[i];
}
static void back_title(canvas *c,const char *s);
static void manage_bottom(canvas *c) {
    static const int manage_help[]={W_OPEN,W_BACK,-1,-1},edit_help[]={W_TYPE,W_CANCEL,W_DELETE,W_SAVE_NAME};
    static const int no_help[]={-1,W_BACK,-1,-1}, remove_help[]={-1,W_CANCEL,-1,W_DELETE},cancel_help[]={W_CANCEL,W_BACK,-1,-1};
    back_title(c,at==AT_MANAGE?say(W_MANAGE):ui_text(management_items[at==AT_DELETE?management_row:M_NAME]));
    hline(c,22,1002,87,1.25f,T->l_tabs);
    if(at==AT_MANAGE) {
        char p[COVER_PATH]; int none=!chosen() || !*cover_path(chosen(),p,sizeof p);
        rows_frame(c,M_ROWS,management_row);
        for(int i=0;i<M_ROWS;i++) {
            int hot=i==management_row;
            uint32_t ink=hot?T->sel_text:i==M_COVER && none?T->muted:i>=M_COVER?T->accent:T->text;
            guide_caption(c,ui_text(management_items[i]),F_LIST,19,61,(ROW_LINE(i)+29)/1.6f,LEFT,506,ink);
        }
        helpbar(c,management_row==M_COVER && none?no_help:manage_help,0);
    } else if(at==AT_DELETE) {
        int cover=management_row==M_COVER;
        guide_caption(c,ui_text(cover && cover_got(cover_file)?"표지 받기로 다시 받을 수 있습니다":"삭제하면 복구할 수 없습니다"),F_TITLE,21,320,130,CENTER,585,T->accent);
        const char *p=cover?strstr(cover_file,"/covers/")+1:target.file;
        char chunk[256];
        // Keep the extension and distinguishing suffix visible on long names.
        for(int line=0;line<3 && *p;line++) {
            const char *start=p;
            int count=0;
            while(*p && count++<34) utf8_next(&p);
            if(line==2 && *p) {
                const char *last=p;
                while(*last) { utf8_next(&last); utf8_next(&start); }
                p=last;
            }
            snprintf(chunk,sizeof chunk,"%.*s",(int)(p-start),start);
            guide_caption(c,chunk,F_LIST,16,320,166+22*line,CENTER,574,T->text);
        }
        guide_caption(c,ui_text(cover?"게임, 세이브, 설정은 유지됩니다":"세이브, 표지, 설정은 유지됩니다"),F_INFO,17,320,247,CENTER,570,T->text);
        for(int i=0;i<2;i++) {
            int x=i?530:80,on=i==delete_armed;
            if(on) round_rect(c,x,452,415,92,14,T->sel);
            round_box(c,x,452,415,92,14,on?4:2,on?T->accent:T->l_row);
            guide_caption(c,say(i?W_DELETE:W_CANCEL),F_LIST,18,(x+207)/1.6f,311,CENTER,235,on?T->sel_text:T->text);
        }
        guide_caption(c,ui_text("오른쪽을 선택하고 Y로 삭제"),F_INFO,16,320,388,CENTER,565,T->muted);
        helpbar(c,delete_armed?remove_help:cancel_help,0);
    } else {
        const struct keyboard *b=&edit.keys;
        for(int i=0;i<2;i++) {
            int x=i?951:752;
            round_box(c,x-24,26,48,41,9,2,T->muted);
            text(c,F_KEY,i?"R":"L",x,46,CENTER,43,T->text);
        }
        text(c,F_TAB,b->label,850,46,CENTER,130,T->accent);
        const char *visible=edit.text;
        while(*visible && text_width(c,F_COUNT,visible)>905) utf8_next(&visible);
        guide_caption(c,*visible?visible:ui_text("이름을 입력하세요"),F_COUNT,21,32,94,LEFT,566,T->text);
        hline(c,50,972,186,3,T->accent);
        for(int j=0;j<b->rows;j++) for(int i=0;i<b->width[j];i++) {
            float w=956.f/b->cols, x=512+(i-(b->width[j]-1)*.5f)*w, y=248+70*j;
            int on=!edit.tools && b->x==i && b->y==j;
            if(on) round_rect(c,x-w/2+4,y-30,w-8,60,9,T->sel);
            round_box(c,x-w/2+4,y-30,w-8,60,9,2,on?T->accent:T->l_row);
            text(c,F_COUNT,b->key[j][i],x,y,CENTER,w-10,on?T->sel_text:T->text);
        }
        for(int i=0;i<NAME_TOOLS;i++) {
            float x=name_x(i),w=name_x(i+1)-x;
            int on=edit.tools && edit.tool==i;
            if(on) round_rect(c,x+3,592,w-6,64,9,T->sel);
            round_box(c,x+3,592,w-6,64,9,2,on?T->accent:T->l_row);
            guide_caption(c,ui_text(tool_symbols[i]),F_LIST,16,(x+w*.5f)/1.6f,390,CENTER,(w-15)/1.6f,on?T->sel_text:T->text);
        }
        helpbar(c,edit_help,0);
    }
}

static void size_text(char *o, size_t n, uint64_t b) { snprintf(o, n, "%.2f GB", b / 1e9); }
static void game_row(canvas *c, int row, const struct game *g, int hot) {
    float y = ROW_LINE(row), m = y + 28.8f, ic = y + 30.4f; char sz[32]; size_text(sz, sizeof sz, g->size);
    disc(c, 61.6f, ic, 18.7f, hot ? T->accent : T->icon); disc(c, 61.6f, ic, 5.7f, hot ? T->sel_hole : T->bg);
    text(c, F_LIST, g->title, 114, m, LEFT, 515, hot ? T->sel_text : T->text);
    guide_caption(c,g->type,F_LIST,16,399,m/1.6f,LEFT,43,hot?T->sel_text:T->muted);
    guide_caption(c,card_label(g),F_INFO,14,464,m/1.6f,CENTER,40,hot?T->sel_text:T->muted);
    text(c, F_LIST, sz, 990, m, RIGHT, 0, hot ? T->sel_text : T->text);
}
static void count_text(char *o, size_t n) { snprintf(o, n, say(n_view == 1 ? W_GAME : W_GAMES), n_view); }
static void scroll_mark(canvas *c, int first, int count) {
    if (count <= ROWS) return;
    float span = PITCH * ROWS, size = fmaxf(26, span * ROWS / count);
    round_rect(c, 1015, ROW0 + (span - size) * first / (count - ROWS), 5, size, 2.5f, T->muted);
}
static void empty_rows(canvas *c, float y) {
    if (kb.length) {
        text(c, F_LIST, say(W_TRY_AGAIN), 512, y - 25, CENTER, 938, T->text);
        text(c, F_INFO, say(at == AT_SEARCH ? W_EDIT_QUERY : W_RESET_QUERY), 512, y + 25, CENTER, 938, T->muted);
        return;
    }
    text(c, F_COUNT, empty_text(0), 512, y - 26, CENTER, 938, T->text);
    text(c, F_INFO, empty_text(1), 512, y + 25, CENTER, 938, T->muted);
}
static void back_title(canvas *c, const char *s) {
    const float p[3][3] = {{55, 34, 4}, {42, 47, 4}, {55, 60, 4}};
    stroke(c, p, 3, 0, T->muted);
    if(at>=AT_MANAGE || at==AT_BIOS || at==AT_UPDATE) guide_caption(c,s,F_COUNT,20,48,29,LEFT,at==AT_RENAME?380:548,T->text);
    else text(c, F_COUNT, s, 77, 47, LEFT, at == AT_SETTINGS ? 870 : 159, T->text);
}
static void value_arrows(canvas *c, float y) {
    for (int i = 0; i < 2; i++) {
        float x = i ? 962 : 658, d = i ? 6 : -6;
        const float p[3][3] = {{x - d, y - 10, 4}, {x + d, y, 4}, {x - d, y + 10, 4}};
        stroke(c, p, 3, 0, T->accent);
    }
}
// The name of a game without a cover, in up to four lines on its plate
static void plate_name(canvas *c, const char *s, float x, float y, float w, uint32_t ink) {
    char line[4][80]; int n = 0;
    while (*s && n < 4) {
        const char *p = s, *space = NULL; size_t end = 0;
        while (*p) {
            const char *q = p; utf8_next(&q); if ((size_t)(q - s) >= sizeof line[0]) break;
            char t[80]; snprintf(t, sizeof t, "%.*s", (int)(q - s), s); if (text_width(c, F_LIST, t) > w) break;
            if (*p == ' ') space = p;
            p = q; end = p - s;
        }
        if (*p && space && space > s) end = space - s;                   // between two words, if there is a gap
        if (!end) break;
        snprintf(line[n], sizeof line[0], "%.*s%s", (int)end, s, n == 3 && s[end] ? ".." : ""); n++; s += end; while (*s == ' ') s++;
    }
    for (int i = 0; i < n; i++) text(c, F_LIST, line[i], x, y + 29 * (i - (n - 1) / 2.f), CENTER, 0, ink);
}
static void cover_cell(canvas *c, int i, const struct game *g, int hot) {
    char p[COVER_PATH]; float x = CELL_X(i % COLS) + GAP / 2, y = CELL_Y(i / COLS) + GAP / 2, w = CELL_W - GAP, h = CELL_H - GAP;
    const picture *t = *cover_path(g, p, sizeof p) ? thumb(p, 0) : NULL; uint32_t plate = blend(T->bg, T->muted, 56);
    if (t) picture_draw(c, t, x, y); else round_rect(c, x, y, w, h, 9, plate);
    if (!*p) {
        uint32_t ink = blend(T->bg, T->muted, 150); float cx = x + w / 2, cy = y + h * 0.36f, r = w * 0.25f > h * 0.19f ? h * 0.19f : w * 0.25f;
        disc(c, cx, cy, r, ink); disc(c, cx, cy, r * 0.32f, plate); disc(c, cx, cy, r * 0.18f, ink); disc(c, cx, cy, r * 0.11f, plate);
        role_size(F_LIST, 15); plate_name(c, g->title, cx, y + h * 0.76f, w - 22, T->text); role_size(F_LIST, 0);
    }
    if (hot) round_box(c, x + 1, y + 1, w - 2, h - 2, 9, 7, T->accent);
    else if (T->light) round_box(c, x + 0.8f, y + 0.8f, w - 1.6f, h - 1.6f, 8, 1.6f, blend(T->bg, T->muted, 130));
}
static void draw_covers(canvas *c) {
    float wide = c->w / c->s;                                           // a wide panel is more than 1024: the covers use all of it, and show their middle
    wall.w = (wide - 14) / COLS; wall.h = fminf((wall.w - GAP) / COVER_W * COVER_H + GAP, 291); wall.x = 512 - wide / 2 + 7; wall.y = 384.6f - wall.h;
    char p[COVER_PATH]; thumbs_begin((int)lrintf((CELL_W - GAP) * c->s), (int)lrintf((CELL_H - GAP) * c->s));
    for (int i = 0; i < GRID && top + i < n_view; i++) cover_cell(c, i, &games[view[top + i]], top + i == sel);
    for (int i = GRID; i < 2 * GRID && top + i < n_view; i++) thumb(cover_path(&games[view[top + i]], p, sizeof p), 1);       // the next panel, then the last one
    for (int i = 1; i <= GRID && top >= i; i++) thumb(cover_path(&games[view[top - i]], p, sizeof p), 1);
    thumbs_go();
    int rows = (n_view + COLS - 1) / COLS;
    if (rows > GRID / COLS) {
        float span = 2 * CELL_H - 40, size = fmaxf(26, span * (GRID / COLS) / rows), x = CELL_X(COLS) + 1, y = CELL_Y(0) + 20 + (span - size) * (top / COLS) / (rows - GRID / COLS);
        round_rect(c, x, y, 4, size, 2, T->muted);
    }
}
static void draw_list(canvas *c) {
    struct game *g = chosen();
    int help[4] = {g ? W_PLAY : -1, filtered ? W_CLEAR_SEARCH : W_BACK, W_SETTINGS, !g ? -1 : g->fav ? W_REMOVE_FAV : W_FAVORITE};
    char t[32]; count_text(t, sizeof t); text(c, F_COUNT, t, 40, 47, LEFT, 205, T->text); tabs_place(c);
    for (int i = 0; i < 2; i++) { float x = i ? 771.8f : 253.7f; round_box(c, x, 31.3f, 37.8f, 31.8f, 6.8f, 2.4f, T->text); text(c, F_KEY, i ? "R" : "L", x + 18.9f + (i ? 0.6f : 0.4f), 46.8f, CENTER, 0, T->text); }
    for (int i = 0; i < TABS; i++) text(c, F_TAB, say(W_LIBRARY + i), tabs[i].x, 45.2f, CENTER, 0, T->text);
    round_rect(c, tabs[tab].u0, 68.4f, tabs[tab].u1 - tabs[tab].u0, 5.8f, 2.9f, T->underline);
    vline(c, 854.4f, 22, 71, 1.4f, T->divider);
    magnifier(c, 908.4f, 44.2f, filtered ? T->accent : T->text); gear(c, 976.3f, 46.4f, T->text);
    if (update.state == UPDATE_FOUND || update.undone) disc(c, 994, 30, 6.5f, T->accent);      // something waits in the settings
    hline(c, 22, 1002.5f, 87.2f, 1.25f, T->l_tabs);
    if (!g) empty_rows(c, 382);
    else if (as_covers) { draw_covers(c); helpbar(c, help, g->fav); return; }
    else rows_frame(c, n_view - top < ROWS ? n_view - top : ROWS, sel - top);
    for (int i = 0; i < ROWS && top + i < n_view; i++) game_row(c, i, &games[view[top + i]], top + i == sel);
    scroll_mark(c, top, n_view);
    helpbar(c, help, g && g->fav);
}
static void draw_search(canvas *c) {
    static const int help[4] = {W_TYPE, W_BACK, W_DELETE, W_DONE};
    char t[32]; count_text(t,sizeof t);
    magnifier(c,60,45,T->text);
    if (!kb.length) guide_caption(c,say(W_SEARCH_HINT),F_INFO,16,67,29,LEFT,247,T->muted);
    else {
        const char *visible=kb.display;
        while (*visible && text_width(c,F_COUNT,visible)>388) utf8_next(&visible);
        float w=text(c,F_COUNT,visible,108,47,LEFT,388,T->text);
        round_rect(c,104,68.4f,fmaxf(120,w+12),5.8f,2.9f,T->underline);
    }
    for (int i=0;i<2;i++) {
        float x=i?KB_NEXT:KB_PREV;
        round_box(c,x-20,29,40,34,7,2.4f,T->muted);
        text(c,F_KEY,i?"R":"L",x,45,CENTER,0,T->text);
    }
    text(c,F_TAB,kb.label,KB_MID,45,CENTER,110,T->accent);
    guide_caption(c,t,F_COUNT,19,619,29,RIGHT,123,T->text);
    hline(c,22,1002.5f,87.2f,1.25f,T->l_tabs);
    int n=n_view<search_rows()?n_view:search_rows();
    if (n) rows_frame(c,n,-1);
    else empty_rows(c,(ROW0+key_top())*.5f);
    for (int i=0;i<n;i++) game_row(c,i,&games[view[i]],0);
    float w=key_width();
    for (int y=0;y<kb.rows;y++) for (int x=0;x<kb.width[y];x++) {
        int hot=x==kb.x && y==kb.y;
        float cx=key_left(y)+w*(x+.5f), cy=key_top()+KEY_H*(y+.5f);
        if (hot) round_rect(c,cx-w/2+6,cy-27,w-12,54,10,T->strip?T->strip:T->sel);
        text(c,F_COUNT,kb.key[y][x],cx,cy,CENTER,0,hot?(T->strip?T->bg:T->sel_text):T->text);
    }
    helpbar(c, help, 0);
}
static void covers_text(char *o, size_t n) {                            // what "Get covers" is doing, or how it went
    if (fetch_state == FETCH_BUSY) { snprintf(o, n, say(W_GETTING), fetch_n < fetch_all ? fetch_n + 1 : fetch_all, fetch_all); return; }
    if (fetch_state == FETCH_DONE) {
        int not = fetch_n - fetch_got; if (!fetch_got) snprintf(o, n, "%s", say(W_GOT_NONE)); else if (not) snprintf(o, n, say(W_GOT_SOME), fetch_got, not); else snprintf(o, n, say(W_GOT), fetch_got);
        return;
    }
    int m; if (fetch_state > FETCH_DONE) { snprintf(o, n, "%s", say(W_NO_NET + fetch_state - FETCH_NO_NET)); return; }
    if (helpers < 2) { snprintf(o, n, "%s", say(W_READING)); return; }
    m = missing_covers(); if (m) snprintf(o, n, say(W_MISSING), m); else snprintf(o, n, "%s", say(W_ALL_THERE));
}
static const int setting_names[] = {W_THEME, W_LANGUAGE, W_SOUND, W_VIEW, W_TITLES, W_COVERS, W_AUTO, W_UPDATE, -1, W_GAME_SET, W_SKIP, W_MANAGE, W_HALF};
static void draw_settings(canvas *c) {
    int help[4] = {W_CHANGE, W_BACK, -1, -1}; struct game *g = chosen(); int n = s_rows(), half = g && g->half && g->can_half; char got[80], loud[8]; covers_text(got, sizeof got); snprintf(loud, sizeof loud, "%d%%", volume);
    if (s_row == S_COVERS) help[0] = fetch_state == FETCH_BUSY ? W_STOP : helpers == 2 && missing_covers() ? W_GET : -1;
    if (s_row == S_GAME || s_row == S_MANAGE || s_row == S_UPDATE) help[0] = W_OPEN;
    if (s_row == S_SKIP && half) help[0] = -1;
    back_title(c, say(W_SETTINGS));
    hline(c, 22, 1002.5f, 87.2f, 1.25f, T->l_tabs);
    int first=settings_top();
    rows_frame(c, n<ROWS?n:ROWS, s_row-first);
    scroll_mark(c, first, n);
    for (int i=first;i<n && i<first+ROWS;i++) {
        float m = ROW_LINE(i-first) + 28.8f; int hot = i == s_row, off = i == S_SKIP && half;        // half pictures already leave out every second one
        if (i == S_NAME) { disc(c, 61.6f, m + 1.6f, 18.7f, T->icon); disc(c, 61.6f, m + 1.6f, 5.7f, T->bg); text(c, F_LIST, g->title, 114, m, LEFT, 875, T->muted); continue; }
        const char *v = i == S_THEME ? say(T->label) : i == S_LANGUAGE ? say(language_pref == SYSTEM_LANG ? W_SYSTEM_LANG : W_LANGUAGE_NAME) : i == S_SOUND ? volume ? loud : say(W_OFF) : i == S_VIEW ? say(as_covers ? W_AS_COVERS : W_AS_LIST) : i == S_TITLES ? say(by_file ? W_BY_FILE : W_BY_DISC) : i == S_COVERS ? got : i == S_AUTO ? say(auto_covers ? W_ON : W_OFF) : i == S_UPDATE ? update.state == UPDATE_FOUND ? update.tag : *update.now ? update.now : "-" : (i == S_GAME || i==S_MANAGE) ? say(W_OPEN)
                      : i == S_SKIP ? say(g->skip_off || half ? W_OFF : W_WHEN_SLOW) : say(g->half ? W_ON : W_OFF);
        if (i == S_UPDATE && (update.state == UPDATE_FOUND || update.undone)) disc(c, 61.6f, m + 1.6f, 6.5f, hot ? T->sel_text : T->accent);
        if (i == S_THEME) gear(c, 61.6f, m + 1.2f, hot ? T->sel_text : T->icon);
        text(c, F_LIST, say(setting_names[i]), 114, m, LEFT, 500, hot ? T->sel_text : T->text);
        text(c, F_LIST, v, 810, m, CENTER, i == S_COVERS ? 360 : 270, hot ? T->sel_text : off || (i == S_COVERS && !missing_covers() && fetch_state != FETCH_BUSY) ? T->muted : T->text);
        if (hot && !off && i != S_COVERS && i != S_GAME && i!=S_MANAGE && i != S_UPDATE) value_arrows(c, m);
    }
    helpbar(c, help, 0);
}
int menu_stick_view(void) {
    if (at==AT_GAME && g_n && g_list[g_row]==G_CAL) return 1;
    if (at!=AT_GAME || !g_n || g_list[g_row]<0) return 0;
    const char *key=gopts[g_list[g_row]].key;
    return !strcmp(key,"twist_deadzone");
}
void menu_sticks(const float raw[4], unsigned present) {
    float axes[4];
    for (int a=0;a<4;a++) { raw_axes[a]=(int)(raw[a]*32767); axes[a]=cal_try.phase?raw[a]:stick_cal_apply(&cal,a,raw_axes[a])/32767.f; }
    if (cal_try.phase) {
        int was=cal_try.phase; stick_try_see(&cal_try,raw_axes,now_s);
        if (cal_try.phase!=was) dirty|=UPPER|LOWER;
    }
    if (present==live_sticks && !memcmp(axes,live_axes,sizeof live_axes)) return;
    memcpy(live_axes,axes,sizeof live_axes);
    live_sticks=present;
    if(menu_stick_view()) dirty|=UPPER;
}

static void theme_preview(canvas *c) {
    for (int i=0; i<THEMES; ++i) {
        const struct theme *t=&themes[i];
        float x=50+316*i;
        round_rect(c,x,265,290,254,18,t->bg);
        round_box(c,x,265,290,254,18,i==theme?5:2,i==theme?T->accent:T->l_row);
        guide_caption(c,say(t->label),F_TITLE,20,(x+145)/1.6f,195,CENTER,168,t->text);
        round_rect(c,x+64,345,162,6,3,t->underline);
        round_rect(c,x+16,376,258,58,10,t->sel);
        guide_caption(c,say(W_LIBRARY),F_LIST,18,(x+145)/1.6f,253,CENTER,147,t->sel_text);
        guide_caption(c,say(W_FAVORITES),F_LIST,17,(x+145)/1.6f,292,CENTER,147,t->muted);
    }
}
static void language_preview(canvas *c) {
    struct keyboard layout={0};
    keyboard_layout(&layout,language);
    for(int row=0;row<layout.rows;row++) for(int j=0;j<layout.width[row];j++) {
        float x=320+49*(j-(layout.width[row]-1)*.5f);
        float y=290+43*(row-(layout.rows-1)*.5f);
        int hot=row==1 && j==0;
        round_rect(c,(x-22)*1.6f,(y-18)*1.6f,70,58,9,hot?T->sel:T->bg);
        round_box(c,(x-22)*1.6f,(y-18)*1.6f,70,58,9,2,hot?T->accent:T->l_row);
        guide_caption(c,layout.key[row][j],F_LIST,18,x,y,CENTER,40,hot?T->sel_text:T->text);
    }
}
static void view_preview(canvas *c) {                                  // both ways to show the games, side by side
    for (int i = 0; i < 2; i++) {
        float x = 92 + 440 * i, y = 262; int on = i == as_covers;
        round_box(c, x, y, 400, 330, 18, on ? 5 : 2, on ? T->accent : T->l_row);
        for (int k = 0; k < (i ? GRID : 6); k++) {
            float u = i ? x + 32 + 68 * (k % COLS) : x + 24, v = i ? y + 46 + 98 * (k / COLS) : y + 20 + 42 * k; int hot = k == 1;
            if (!i) {
                if (hot) round_rect(c, u - 6, v, 364, 40, 8, T->sel);
                disc(c, u + 16, v + 20, 9, hot ? T->accent : T->icon); round_rect(c, u + 40, v + 15, 150 - 22 * (k % 3), 10, 5, hot ? T->sel_text : T->muted); round_rect(c, u + 292, v + 15, 52, 10, 5, hot ? T->sel_text : T->muted);
                continue;
            }
            round_rect(c, u, v, 63, 91, 5, T->icon); if (hot) round_box(c, u, v, 63, 91, 5, 6, T->accent);
        }
        guide_caption(c, say(i ? W_AS_COVERS : W_AS_LIST), F_LIST, 18, (x + 200) / 1.6f, 353, CENTER, 230, on ? T->text : T->muted);
    }
}
static void settings_preview(canvas *c) {
    struct game *game=chosen();
    int half=game && game->half && game->can_half;
    char got[80], loud[8];
    struct guide g={
        .bg=T->bg,.text=T->text,.muted=T->muted,.accent=T->accent,.sel=T->sel,.ink=T->sel_text,.line=T->l_row,
        .section=say(W_SETTINGS),.title=game && s_row>=S_GAME?game->title:"",
        .name=say(setting_names[s_row]),.option=-1,.binding=-1,.shared=s_row<S_GAME
    };
    if(at==AT_ASK) {
        g.action=GUIDE_COVERS; g.index=1; g.name=say(W_ASK1); g.value=say(W_ASK3);
    } else switch(s_row) {
    case S_SOUND:
        snprintf(loud,sizeof loud,"%d%%",volume);
        g.action=GUIDE_VOLUME; g.amount=volume; g.value=volume?loud:say(W_OFF);
        g.hint=ui_text("목록의 버튼 소리, 게임 소리는 그대로");
        break;
    case S_TITLES:
        g.action=GUIDE_TITLES; g.index=by_file; g.value=say(by_file?W_BY_FILE:W_BY_DISC);
        g.title=game?game->title:say(W_LIBRARY);
        break;
    case S_COVERS:
        covers_text(got,sizeof got);
        g.action=GUIDE_COVERS; g.value=got; g.index=1;
        break;
    case S_AUTO:
        g.action=GUIDE_AUTO; g.index=auto_covers; g.value=say(auto_covers?W_ON:W_OFF);
        break;
    case S_GAME:
        g.action=GUIDE_GAME; g.value=say(W_OPEN);
        break;
    case S_SKIP: case S_HALF:
        g.action=s_row==S_SKIP?GUIDE_SKIP:GUIDE_HALF;
        g.amount=half?2:game && !game->skip_off?1:0;
        g.value=say(s_row==S_SKIP?(g.amount==1?W_WHEN_SLOW:W_OFF):(half?W_ON:W_OFF));
        if(half && s_row==S_SKIP) g.hint=say(W_HALF);
        break;
    default: return;
    }
    guide_draw(c,&g);
}
int menu_guide(canvas *c) {
    if (at == AT_BIOS) { bios_top(c, bios.state, bios.name, bios.title); return 1; }
    if (at == AT_UPDATE || (at == AT_SETTINGS && s_row == S_UPDATE)) { int on = at == AT_UPDATE && !u_working(); update_top(c, on ? u_row : U_MAIN, on && u_row == U_BACK); return 1; }
    if(at>=AT_MANAGE || (at==AT_SETTINGS && s_row==S_MANAGE)) { manage_top(c); return 1; }
    if (at==AT_SETTINGS && (s_row==S_THEME || s_row==S_LANGUAGE || s_row==S_VIEW)) {
        clear(c,T->bg); upper_lines(c);
        int lang=s_row==S_LANGUAGE, how=s_row==S_VIEW;
        guide_caption(c,say(W_SETTINGS),F_LIST,16,32,70,LEFT,360,T->accent);
        guide_caption(c,how?say(W_VIEW):ui_text(lang?"언어":"테마"),F_TITLE,31,32,117,LEFT,how?380:220,T->text);
        guide_caption(c,say(how?(as_covers?W_AS_COVERS:W_AS_LIST):lang?(language_pref==SYSTEM_LANG?W_SYSTEM_LANG:W_LANGUAGE_NAME):T->label),
                      F_LIST,20,607,117,RIGHT,how?180:330,T->text);
        if(how) { view_preview(c); guide_caption(c,ui_text("목록에서 START로도 바꿉니다"),F_INFO,15,32,457,LEFT,570,T->muted); return 1; }
        if(lang) language_preview(c); else theme_preview(c);
        guide_caption(c,ui_text("현재 선택"),F_INFO,15,32,457,LEFT,198,T->muted);
        guide_caption(c,say(lang?W_LANGUAGE_NAME:T->label),F_LIST,16,607,457,RIGHT,338,T->text);
        return 1;
    }
    if(at==AT_SETTINGS || at==AT_ASK) {
        clear(c,T->bg); upper_lines(c);
        settings_preview(c);
        return 1;
    }
    if (at!=AT_GAME || !g_n || !chosen()) return 0;
    clear(c,T->bg); upper_lines(c);
    int i=g_list[g_row];
    struct guide g={
        .bg=T->bg,.text=T->text,.muted=T->muted,.accent=T->accent,.sel=T->sel,.ink=T->sel_text,.line=T->l_row,
        .section=ui_text(g_sub?gopt_subs[g_sub]:gopt_cats[g_cat]),.title=g_shared?say(W_ALL_GAMES):chosen()->title,
        .option=i,.index=-1,.shared=g_shared,.binding=-1,.sticks=live_sticks
    };
    memcpy(g.axes,live_axes,sizeof g.axes);
    if (i==G_CAL) {
        g.action=GUIDE_CAL; g.device=1; g.option=-1;
        g.name=ui_text("스틱 보정"); g.hint=ui_text(stick_try_hint(&cal_try)); g.value=ui_text(stick_try_value(&cal_try,&cal));
    } else if (i<0) {
        g.name=ui_text(gopt_subs[-i]); g.hint=ui_text(gopt_sub_hints[-i]);
        if (-i==SUB_BUTTONS) g.binding=GOPT_VALUES;
        else g.action=GUIDE_ADVANCED;
        g.value=say(W_OPEN);
    } else {
        const char *v=g_value(i);
        g.index=gopt_index(i,v);
        g.name=ui_text(gopts[i].name); g.hint=ui_text(gopts[i].hint);
        g.value=g.index<0?v:ui_text(gopts[i].word[g.index]);
        if (gopt_sub(i)==SUB_BUTTONS) g.binding=g.index;
        const char *base=g_shared || (gopts[i].flags&GOPT_GAME_ONLY)?gopts[i].def:gopt_value(i,NULL,&g_all,g_listed(i)?NULL:&g_base);
        int b=gopt_index(i,base);
        g.reference=b<0?base:ui_text(gopts[i].word[b]);
        if (menu_stick_view())
            for (int j=0;j<GOPTS;++j) if (!strcmp(gopts[j].key,"twist_deadzone")) g.deadzone=atoi(g_value(j));
    }
    guide_draw(c,&g);
    return 1;
}

static void draw_game(canvas *c) {
    int help[4] = {W_CHANGE, W_BACK, g_list[g_row] >= 0 && g_mine(g_list[g_row]) ? W_FOLLOW : -1, g_shared ? W_EDIT_GAME : W_EDIT_ALL};
    if (g_list[g_row] == G_CAL) { help[2] = cal_try.phase ? W_CANCEL : W_DELETE; if (cal_try.phase == 1) help[0] = -1; }
    else if (g_list[g_row] < 0) help[0] = W_OPEN;
    back_title(c, say(g_shared ? W_ALL_GAMES : W_THIS_GAME));
    if (g_sub) {                                                        // a page of its own: back and its name instead of the tabs
        const float p[3][2] = {{254, 47}, {268, 34}, {268, 60}}; polygon(c, p, 3, T->accent);
        text(c, F_TAB, ui_text(gopt_subs[g_sub]), 292, 45.2f, LEFT, 400, T->text);
    } else for (int i = 0; i < 2; i++) { float x = i ? 814 : 253.7f; round_box(c, x, 31.3f, 37.8f, 31.8f, 6.8f, 2.4f, T->text); text(c, F_KEY, i ? "R" : "L", x + 19.4f, 46.8f, CENTER, 0, T->text); }
    for (int i = 0; i < GOPT_CATS && !g_sub; i++) {
        float x = 305 + 123.75f * (i + 0.5f); const char *s = ui_text(gopt_cats[i]);
        text(c, F_TAB, s, x, 45.2f, CENTER, 115, T->text);
        if (i == g_cat) round_rect(c, x - 48, 68.4f, 96, 5.8f, 2.9f, T->underline);
    }
    if (g_n > ROWS) {
        char pos[32]; snprintf(pos, sizeof pos, "%d / %d", g_row + 1, g_n);
        text(c, F_INFO, pos, 990, 47, RIGHT, 122, T->muted);
    }
    hline(c, 22, 1002.5f, 87.2f, 1.25f, T->l_tabs);
    rows_frame(c, g_n - g_top < ROWS ? g_n - g_top : ROWS, g_row - g_top);
    scroll_mark(c, g_top, g_n);
    for (int r = 0; r < ROWS && g_top + r < g_n; r++) {
        int i = g_list[g_top + r], hot = g_top + r == g_row; float m = ROW_LINE(r) + 28.8f;
        if (i == G_CAL) {
            text(c, F_LIST, ui_text("스틱 보정"), 114, m, LEFT, 500, hot ? T->sel_text : T->text);
            text(c, F_LIST, ui_text(stick_try_value(&cal_try, &cal)), 810, m, CENTER, 270, hot ? T->sel_text : T->text); continue;
        }
        if (i < 0) {
            if (g_mine(i)) disc(c, 61.6f, m + 1.6f, 6.5f, hot ? T->sel_text : T->accent);
            text(c, F_LIST, ui_text(gopt_subs[-i]), 114, m, LEFT, 500, hot ? T->sel_text : T->text); text(c, F_LIST, say(W_OPEN), 810, m, CENTER, 270, hot ? T->sel_text : T->text); continue;
        }
        int at_v = gopt_index(i, g_value(i));
        if (g_mine(i)) disc(c, 61.6f, m + 1.6f, 6.5f, hot ? T->sel_text : T->accent);
        text(c, F_LIST, ui_text(gopts[i].name), 114, m, LEFT, 500, hot ? T->sel_text : T->text);
        text(c, F_LIST, at_v < 0 ? g_value(i) : ui_text(gopts[i].word[at_v]), 810, m, CENTER, 270, hot ? T->sel_text : T->text);
        if (hot) value_arrows(c, m);
    }
    helpbar(c, help, 0);
}
static void draw_ask(canvas *c) {
    static const int help[4] = {W_GET, W_CANCEL, -1, -1};
    text(c, F_COUNT, say(W_COVERS), 40, 47, LEFT, 0, T->text); hline(c, 22, 1002.5f, 87.2f, 1.25f, T->l_tabs);
    text(c, F_COUNT, say(W_ASK1), 512, 235, CENTER, 960, T->text); text(c, F_LIST, say(W_ASK2), 512, 325, CENTER, 960, T->text);
    text(c, F_LIST, say(W_ASK3), 512, 380, CENTER, 960, T->accent); text(c, F_INFO, say(W_ASK4), 512, 460, CENTER, 960, T->muted); helpbar(c, help, 0);
}
static void draw_bios(canvas *c) {
    static const int help[4] = {W_CHECK, W_BACK, -1, -1}, found[4] = {-1, W_CANCEL, -1, -1}; int go = bios.go > 0;
    if (!go) { back_title(c, ui_text("BIOS 넣기")); hline(c, 22, 1002, 87, 1.25f, T->l_tabs); }
    bios_bottom(c, bios.state, bios.name, bios.title); helpbar(c, go ? found : help, 0);
}
static void draw_update(canvas *c) {
    int help[4] = {W_CHANGE, W_BACK, -1, -1}, act = update.state == UPDATE_FOUND || (update.state == UPDATE_ERROR && *update.tag && strcmp(update.why, "changed"));
    back_title(c, say(W_UPDATE)); hline(c, 22, 1002.5f, 87.2f, 1.25f, T->l_tabs);
    if (u_working()) { help[0] = -1; help[1] = update.state <= UPDATE_VERIFY ? W_STOP : -1; update_progress(c); helpbar(c, help, 0); return; }
    rows_frame(c, u_rows(), u_row);
    for (int i = 0; i < u_rows(); i++) {
        int hot = i == u_row; float m = ROW_LINE(i) + 28.8f; uint32_t ink = hot ? T->sel_text : T->text; char v[40];
        if (i == U_MAIN) snprintf(v, sizeof v, "%s", act ? update.tag : update.state == UPDATE_CHECK ? "..." : ""); else if (i == U_AUTO) snprintf(v, sizeof v, "%s", say(auto_update ? W_ON : W_OFF)); else snprintf(v, sizeof v, "v%s", update.old);
        text(c, F_LIST, ui_text(i == U_MAIN ? act ? "새 버전 설치" : "지금 확인" : i == U_AUTO ? "자동으로 확인" : "이전 버전으로 되돌리기"), 61.6f, m, LEFT, 560, ink);
        text(c, F_LIST, v, 810, m, CENTER, 270, ink); if (hot && i == U_AUTO) value_arrows(c, m);
    }
    const char *t = u_sure ? "A를 한 번 더 누르면 되돌립니다" : update.undone ? "새 버전이 시작되지 않아 이전 버전으로 되돌렸습니다" : update.state == UPDATE_ERROR ? update_error() : update.state == UPDATE_CURRENT ? "최신 버전입니다" : update.state == UPDATE_CHECK ? "새 버전을 확인하는 중" : act ? "설치가 끝나면 2wist가 다시 시작됩니다" : NULL;
    if (t) { round_box(c, 51, 420, 922, 96, 16, 2, T->l_row); disc(c, 92, 468, 8, T->accent); guide_caption(c, ui_text(t), F_LIST, 18, 76, 292.5f, LEFT, 515, T->text); }
    help[0] = u_row == U_AUTO ? W_CHANGE : update.state == UPDATE_CHECK ? -1 : u_row == U_BACK ? W_RESTORE : act ? W_INSTALL : W_CHECK; helpbar(c, help, 0);
}
void menu_draw(canvas *c, int panel) {
    if (panel == UPPER) { upper_draw(c); told_draw(c); return; }
    clear(c, T->bg);
    if(at>=AT_MANAGE) manage_bottom(c);
    else if (at == AT_BIOS) draw_bios(c);
    else if (at == AT_UPDATE) draw_update(c);
    else if (at==AT_RESUME) resume_bottom(c,upper_playing());
    else if (at == AT_SEARCH) draw_search(c); else if (at == AT_SETTINGS) draw_settings(c); else if (at == AT_ASK) draw_ask(c); else if (at == AT_GAME) draw_game(c); else draw_list(c);
}
void menu_close(void) { resume_clear(); state_save(); fetch_stop(); update_stop(); thumbs_close(); upper_close(); data_close(); free(view); view = NULL; n_view = 0; fonts_close(); }
