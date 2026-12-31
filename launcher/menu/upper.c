// The upper panel: the chosen game, with its cover in a case or with the disc, and everything that moves.
//
// Two pictures are kept: `left` = what was on the panel when a change began, and the scene that is coming (or is there): the disc
// screen, or one of the covers made in cover.c. A change fades from the one to the other. If something new is chosen meanwhile, what
// can be seen at that moment becomes `left`, and the fade starts again from there: there is never more than one change under way, and
// never a list of them. Words are drawn over the pictures every time and always belong to the game that is chosen now.
#define _GNU_SOURCE
#include "cover.h"
#include "guide.h"
#include "slots.h"
#include "menu_i.h"
#include "simd.h"
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define FADE 0.200                                                      // seconds
#define SLIDE 0.150
#define REST 0.120                                                      // while games rush past, a picture is only fetched once they stop for this long
#define PLAY_WAIT 0.35                                                  // Play right after choosing: so long at most for the picture of that game
#define DISC_R 196.4f                                                   // the disc from the front; its place in top-cover.webp
#define DISC_X PIC(411)
#define DISC_Y PIC(426)

enum { DISC, COVER };
static struct { int kind, slot, theme; char path[COVER_PATH]; } on = {.theme = -1};    // the scene that is there or coming
static int shown, left_kind;                                            // shown = there has been a first picture
static uint32_t *left; static int W, H;
static double fade_at = -1, slide_at = -1, change_at = -10, ask_at = -1, play_want = -1, play_at = -1;       // play_want = Play was pressed, but a change is still under way
static float out_now;                                        // how far the disc looks out, 0..1; where it was when Play began
static int need = 1, at_once_next, play_over;
static char want[COVER_PATH], asked[COVER_PATH]; static uint32_t ask_id; static int asked_theme, asked_slot;    // the open question ask_id, and what it was about: `want` may be another game by now

static float ease(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }

// ---------------------------------------------------------------- what stays the same
static picture p_disc, p_flat, p_logo; static int logo_size, logo_theme = -1, disc_size;
static const char *asset(const char *name, int size) { static char p[400]; snprintf(p, sizeof p, "%s/assets/%s-%d.rle", app, name, size); return p; }
static void logo_get(int size) {
    char n[40]; if (logo_size == size && logo_theme == theme) return;
    snprintf(n, sizeof n, "logo-%s", T->name); picture_free(&p_logo); picture_load(&p_logo, asset(n, size)); logo_size = size; logo_theme = theme;
}
static void discs_get(int size) {
    if (disc_size == size) return;
    picture_free(&p_disc); picture_free(&p_flat); picture_load(&p_disc, asset("disc", size)); picture_load(&p_flat, asset("flat", size)); disc_size = size;
}
void upper_lines(canvas *c) {
    logo_get(c->s > 0.8f ? 1024 : 640);
    if (p_logo.px) picture_draw(c, &p_logo, floorf(34.0f * c->s) / c->s, floorf(8.0f * c->s) / c->s);     // corner and size: assets.py
    hline(c, PIC(27), PIC(1421), PIC(83.2f), 1.25f, T->l_top); hline(c, PIC(27), PIC(1421), PIC(991), 1.25f, T->l_info);      // all of the frame: top-navy-package.png
}
// A smooth line through the given points
static void curve(canvas *c, const float (*p)[3], int n, uint32_t rgb) {
    float o[400][3]; int k = 0;
    for (int i = 0; i + 1 < n; i++) {
        const float *a = p[i ? i - 1 : 0], *b = p[i], *d = p[i + 1], *e = p[i + 2 < n ? i + 2 : n - 1];
        for (int j = 0; j < 10 && k < 399; j++, k++) for (int m = 0; m < 3; m++) {
            float t = j / 10.f; o[k][m] = 0.5f * (2 * b[m] + (d[m] - a[m]) * t + (2 * a[m] - 5 * b[m] + 4 * d[m] - e[m]) * t * t + (3 * b[m] - a[m] - 3 * d[m] + e[m]) * t * t * t);
        }
    }
    memcpy(o[k++], p[n - 1], sizeof *o); stroke(c, o, k, 0, rgb);
}
// The disc screen: every number was measured in the user's theme-*.webp
static void disc_screen(canvas *c, int with_disc) {
    static const float right[][3] = {{604, 194.4f, 1.5f}, {619, 189.9f, 1.5f}, {632.5f, 186.7f, 1.52f}, {646.5f, 183.7f, 1.56f}, {658.5f, 181.5f, 1.7f}, {670.5f, 180, 1.86f}, {682, 179.4f, 2}, {699.2f, 179.9f, 2.22f}, {714.2f, 183.3f, 2.4f},
        {726.6f, 188.8f, 2.55f}, {736.1f, 195.8f, 2.67f}, {742.7f, 203.9f, 2.76f}, {746.8f, 212.9f, 2.82f}, {748.8f, 222.8f, 2.83f}, {748.8f, 234.2f, 2.81f}, {746.6f, 247.1f, 2.73f},
        {741.8f, 261.4f, 2.57f}, {734.1f, 276.8f, 2.34f}, {724.5f, 290.7f, 2}, {712.5f, 305.1f, 1.6f}, {702.5f, 315.3f, 1.35f}, {692, 325, 1.3f}, {678, 337.5f, 1.3f}};
    static const float lower[][3] = {{381.1f, 484.5f, 1.1f}, {361.4f, 486.8f, 1.1f}, {343.2f, 487.6f, 1.1f}, {326.8f, 486.1f, 1.3f}, {312.4f, 483.1f, 1.54f}, {300.2f, 479, 1.77f}, {289.9f, 474, 1.99f},
        {281.5f, 467.8f, 2.2f}, {274.9f, 460.2f, 2.4f}, {270.6f, 450.8f, 2.58f}, {268.8f, 439.9f, 2.73f}, {270, 427.8f, 2.82f}, {274.3f, 415, 2.83f}, {281.5f, 401.8f, 2.72f}, {291.4f, 388.5f, 2.45f},
        {303.6f, 374.9f, 1.98f}, {318.5f, 361, 1.5f}, {332.5f, 349.6f, 1.3f}, {347, 338.7f, 1.3f}, {361, 329, 1.3f}};
    clear(c, T->bg); upper_lines(c); discs_get(c->s > 0.8f ? 1024 : 640);
    canvas shifted=*c; shifted.ox+=(chosen() ? -251.2f : 4.8f)*c->s; shifted.oy-=27.2f*c->s; c=&shifted;
    curve(c, right, sizeof right / sizeof *right, T->orbit); curve(c, lower, sizeof lower / sizeof *lower, T->orbit);
    if (p_disc.px && with_disc) picture_draw(c, &p_disc, 295.8f, 129.5f);
    disc(c, 741.5f, 203.2f, 10.2f, T->accent);
    if (T->dot_rim) disc(c, 281.9f, 464.5f, 10.9f, T->dot_rim);
    disc(c, 281.9f, 464.5f, 10, T->dot);
}
static const uint32_t *base_get(void) {
    static uint32_t *base; static int w, h, th = -1, empty; canvas c;
    if (!W) { free(base); base = NULL; th = -1; return NULL; }
    if (!base || w != W || h != H) { free(base); base = malloc((size_t)W * H * 4); w = W; h = H; th = -1; }
    if (base && (th != theme || empty != !chosen())) {
        empty = !chosen();
        canvas_init(&c, base, W, H); disc_screen(&c, 1); th = theme;
    }
    return base;
}
static const uint32_t *scene(void) { return on.kind == COVER ? cover_picture(on.slot) : base_get(); }

// ---------------------------------------------------------------- clock, Wi-Fi and battery: a strip of their own, drawn when they change
static int st_h = -1, st_m, st_bat = -1, st_wifi, strip_w, strip_h, strip_theme = -1; static uint32_t *strip;
#define STRIP_X 740
static void wifi_icon(canvas *c, int bars) {
    uint32_t dim = T->l_row, col; const float x = 775.6f, y = 51.2f, a0 = -PI_F / 2;
    for (int i = 0; i < 2; i++) {
        float p[24][3], r = i ? 24.8f : 14.2f, w = i ? 0.735f : 0.77f;
        for (int k = 0; k < 24; k++) { float a = a0 - w + 2 * w * k / 23; p[k][0] = x + r * cosf(a); p[k][1] = y + r * sinf(a); p[k][2] = 4.7f; }
        col = bars >= 2 + i ? T->text : dim; stroke(c, p, 24, 0, col);
    }
    float q[8][3] = {{x, y - 1, 4}}; for (int k = 0; k < 7; k++) { float a = a0 - 0.72f + 1.44f * k / 6; q[k + 1][0] = x + 5 * cosf(a); q[k + 1][1] = y - 0.6f + 5 * sinf(a); q[k + 1][2] = 4; }
    float f[8][2]; for (int k = 0; k < 8; k++) { f[k][0] = q[k][0]; f[k][1] = q[k][1]; }
    col = bars >= 1 ? T->text : dim; polygon(c, f, 8, col); stroke(c, q, 8, 1, col);
}
static void battery_icon(canvas *c, int percent) {
    static const float bar[4][2] = {{948.2f, 7.8f}, {958.3f, 6.9f}, {968.1f, 6.7f}, {978, 5.6f}};
    static const float cap[][3] = {{990.4f, 33.4f, 2.8f}, {992.4f, 33.6f, 2.8f}, {994, 34.8f, 2.8f}, {994.5f, 36.6f, 2.8f}, {994.5f, 41.3f, 2.8f}, {994, 43.1f, 2.8f}, {992.4f, 44.3f, 2.8f}, {990.4f, 44.5f, 2.8f}};
    round_box(c, 942.9f, 24.7f, 45.4f, 27.2f, 6.8f, 3.4f, T->text); stroke(c, cap, 8, 0, T->text);
    for (int i = 0; i < 4; i++) if (percent >= 13 + 25 * i) rect(c, bar[i][0], 30.1f, bar[i][1], 16.6f, T->text);
}
static canvas moved(const canvas *c, float k, float x, float y, float to_x, float to_y) {      // for the two icons above, measured in larger pictures: k times as big, and the point x, y goes to to_x, to_y
    canvas m = *c; m.s = c->s * k; m.ox = c->ox + (to_x - x * k) * c->s; m.oy = c->oy + (to_y - y * k) * c->s; return m;
}
static void status_draw(canvas *c) {
    int x0 = (int)(c->ox + STRIP_X * c->s), h = (int)(c->oy + 57 * c->s); size_t n = (size_t)(c->w - x0) * 4;
    if (!strip || strip_w != c->w || strip_h != h) { free(strip); strip = malloc((size_t)h * n); strip_w = c->w; strip_h = h; strip_theme = -1; }
    if (strip && strip_theme == theme) { for (int y = 0; y < h; y++) memcpy(c->px + (size_t)y * c->w + x0, (uint8_t *)strip + y * n, n); return; }
    for (int y = 0; y < h; y++) for (int x = x0; x < c->w; x++) c->px[(size_t)y * c->w + x] = T->bg;
    if (st_h >= 0) { char t[16]; snprintf(t, sizeof t, "%02d:%02d", st_h % 100, st_m % 100); canvas m; role_size(F_CLOCK, 17.6f); text(c, F_CLOCK, t, PIC(1241.5f), PIC(40), CENTER, 0, T->text); role_size(F_CLOCK, 0);
        m = moved(c, 0.78f, 775.6f, 39, PIC(1122), PIC(40)); wifi_icon(&m, st_wifi); if (st_bat >= 0) { m = moved(c, 0.86f, 969.5f, 38.3f, PIC(1369.5f), PIC(40)); battery_icon(&m, st_bat); } }
    if (strip) { for (int y = 0; y < h; y++) memcpy((uint8_t *)strip + y * n, c->px + (size_t)y * c->w + x0, n); strip_theme = theme; }
}
void upper_status(int h, int m, int bat, int wifi) {
    if (h == st_h && m == st_m && bat == st_bat && wifi == st_wifi) return;
    st_h = h; st_m = m; st_bat = bat; st_wifi = wifi; strip_theme = -1; need = 1;
}

// ---------------------------------------------------------------- the title: how big, and how many lines (SPEC.md, sizes at 640x480)
struct fit { int kind, n, cut; float px, width, tail; char a[TITLE_MAX + 1], b[TITLE_MAX + 1]; };          // cut = the second line is too long; tail = its length
static float wide(canvas *c, const char *s, size_t n) { char t[TITLE_MAX + 1]; if (n >= sizeof t) n = sizeof t - 1; memcpy(t, s, n); t[n] = 0; return text_width(c, F_TITLE, t); }
static int number_word(const char *s) {                                 // "3", "IV", "2:" ... a number belongs to the word before it
    size_t n = strcspn(s, " "), k = strspn(s, "0123456789IVX.:"); return n && n <= 5 && k == n;
}
// Two lines that both fit. Of all ways the one with even lines; after a dash or a colon if there is one, not in front of a number.
static int two_lines(canvas *c, const char *s, float width, int anywhere, struct fit *f) {
    float best = 1e9f; const char *p = s;
    while (*p) {
        const char *at = p; utf8_next(&p); if (at == s) continue;
        const char *end = at, *go = at; float bonus = 0;
        if (*at == ' ') { go = at + 1; if (!strncmp(at, " - ", 3)) { go = at + 3; bonus = 0.35f; } else if (at[-1] == ':') bonus = 0.35f; else if (at[-1] == '-' || *go == '-') continue; if (number_word(go)) bonus = -0.3f; }
        else if (!anywhere) continue;
        if (!*go) break;
        float a = wide(c, s, end - s), b = text_width(c, F_TITLE, go); if (a > width) break;
        if (b > width) continue;
        float score = (a > b ? a : b) + 0.1f * fabsf(a - b) - bonus * width; if (score >= best) continue;
        best = score; f->n = 2; snprintf(f->a, sizeof f->a, "%.*s", (int)(end - s), s); snprintf(f->b, sizeof f->b, "%s", go);
    }
    return best < 1e9f;
}
static void title_fit(canvas *c, int kind, const char *s, struct fit *f) {
    static const float one[] = {32,30,28,26,0}, two[] = {26,24,23,22,21,20,0};
    memset(f, 0, sizeof *f); f->kind = kind; f->width = PIC(625); f->n = 1; snprintf(f->a, sizeof f->a, "%s", s);
    for (int i = 0; one[i] > 0; i++) { role_size(F_TITLE, f->px = one[i]); if (text_width(c, F_TITLE, s) <= f->width) goto done; }
    // Inside a word only where there is no space at all. With spaces that do not help, the last line runs instead
    for (int any = strchr(s, ' ') == NULL, i = 0; i < 7 && two[i] > 0; i++) { role_size(F_TITLE, f->px = two[i]); if (two_lines(c, s, f->width, any, f)) goto done; }
    const char *p = s, *brk = NULL, *last = s;                          // much too long: the first line as full as it gets, the rest in the second
    while (*p) { const char *q = p; utf8_next(&q); if (wide(c, s, q - s) > f->width) break; if (*q == ' ') brk = q; p = last = q; }
    if (!brk) brk = last;
    f->n = 2; f->cut = 1; snprintf(f->a, sizeof f->a, "%.*s", (int)(brk - s), s); while (*brk == ' ') brk++;
    size_t e = strlen(f->a); if (e > 2 && !strcmp(f->a + e - 2, " -")) f->a[e - 2] = 0;       // the end of the line says as much as a dash
    if (!strncmp(brk, "- ", 2)) brk += 2;
    snprintf(f->b, sizeof f->b, "%s", brk); f->tail = text_width(c, F_TITLE, f->b);
done:
    role_size(F_TITLE, 0);
}
static struct fit fits[2]; static char fit_for[TITLE_MAX + 1]; static int fit_w;
static struct fit *fit_get(canvas *c, int kind, const char *title) {
    if (strcmp(fit_for, title) || fit_w != c->w) { snprintf(fit_for, sizeof fit_for, "%s", title); fit_w = c->w; fits[0].n = fits[1].n = 0; }
    if (!fits[kind].n) title_fit(c, kind, title, &fits[kind]);
    return &fits[kind];
}
// A title that is much too long: its last line passes by twice, then it rests
#define RUN_WAIT 1.4
#define RUN_PAUSE 1.0
#define RUN_SPEED 90.f                                                  // design pixels a second
#define RUN_GAP 70.f
static int runs(const struct fit *f, double *until) {                   // 1 = moving now; until = when that changes, 0 = never again
    double t = now_s - change_at - RUN_WAIT, one = (f->tail + RUN_GAP) / RUN_SPEED; *until = 0;
    if (!f->cut || t >= 2 * one + RUN_PAUSE) return 0;
    if (t < 0) { *until = change_at + RUN_WAIT; return 0; }
    if (t < one) return 1;
    if (t < one + RUN_PAUSE) { *until = change_at + RUN_WAIT + one + RUN_PAUSE; return 0; }
    return 1;
}
static void title_draw(canvas *c, const struct fit *f, float x, float y, int align) {
    float step = f->px * 1.6f * 1.15f, y1 = f->n == 2 ? y - step / 2 : y; double until; role_size(F_TITLE, f->px);
    text(c, F_TITLE, f->a, x, y1, align, f->cut || f->n == 1 ? f->width + 1 : 0, T->text);
    if (f->n == 2 && !f->cut) text(c, F_TITLE, f->b, x, y1 + step, align, 0, T->text);
    if (f->cut) {
        float l = align == CENTER ? x - f->width / 2 : x;
        if (!runs(f, &until)) text(c, F_TITLE, f->b, l, y1 + step, LEFT, f->width, T->text);
        else {
            double t = now_s - change_at - RUN_WAIT, one = (f->tail + RUN_GAP) / RUN_SPEED; if (t > one) t -= one + RUN_PAUSE;
            float at = l - (float)t * RUN_SPEED; clip_x(c, l - 1, l + f->width + 1, t * RUN_SPEED < 12 ? 1 : 14);
            text(c, F_TITLE, f->b, at, y1 + step, LEFT, 0, T->text); text(c, F_TITLE, f->b, at + f->tail + RUN_GAP, y1 + step, LEFT, 0, T->text); clip_x(c, 0, 0, 0);
        }
    }
    role_size(F_TITLE, 0);
}

// ---------------------------------------------------------------- words
static void size_text(char *o, size_t n, uint64_t b) { snprintf(o, n, "%.2f GB", b / 1e9); }
static void played_text(char *o, size_t n, const struct game *g) {
    int64_t m = g->played / 60; int h = (int)(m / 60), r = (int)(m % 60);
    if (!g->has_time || g->played <= 0) snprintf(o, n, "%s", say(W_NO_TIME)); else if (!m) snprintf(o, n, "%s", say(W_UNDER_MIN));
    else if (h && r) snprintf(o, n, say(W_HM), h, r); else snprintf(o, n, say(h ? W_H : W_M), h ? h : r);
}
static void last_text(char *o, size_t n, const struct game *g) {        // whole days on the calendar, not 24 hours
    time_t a = (time_t)g->last, b = time(NULL); struct tm x, y; if (!g->has_time || !g->last || !localtime_r(&a, &x) || !localtime_r(&b, &y)) { snprintf(o, n, "%s", say(W_NEVER)); return; }
    x.tm_hour = y.tm_hour = 12; x.tm_min = x.tm_sec = y.tm_min = y.tm_sec = 0; x.tm_isdst = y.tm_isdst = -1; double d = difftime(mktime(&y), mktime(&x)) / 86400; int days = (int)(d + 0.5);
    if (days <= 0) snprintf(o, n, "%s", say(W_TODAY)); else if (days == 1) snprintf(o, n, "%s", say(W_YESTERDAY)); else snprintf(o, n, say(W_DAYS), days);
}
static void clock_icon(canvas *c, float x, float y) {
    const float h[3][3] = {{x, y - 10, 3.5f}, {x, y + 1.6f, 3.5f}, {x + 8.6f, y + 1.6f, 3.5f}};
    ring(c, x, y, 16.5f, 3.5f, T->text); stroke(c, h, 2, 0, T->text); stroke(c, h + 1, 2, 0, T->text);
}
static void calendar_icon(canvas *c, float x, float y) {                // x, y = middle of the box
    const float pin[2][2][3] = {{{x - 6.8f, y - 17.5f, 3.4f}, {x - 6.8f, y - 11, 3.4f}}, {{x + 6.8f, y - 17.5f, 3.4f}, {x + 6.8f, y - 11, 3.4f}}};
    round_box(c, x - 15, y - 13.4f, 30, 26.8f, 4.4f, 3.4f, T->text); rect(c, x - 14, y - 6.5f, 28, 3, T->text);
    for (int i = 0; i < 2; i++) stroke(c, pin[i], 2, 0, T->text);
    for (int i = -1; i < 2; i++) disc(c, x + i * 6.4f, y + 4.2f, 2.1f, T->text);
}
static void spaced(canvas *c, int role, const char *s, float x, float y, float gap, uint32_t rgb) {
    for (; *s; s++) { char o[2] = {*s, 0}; text(c, role, o, x, y, LEFT, 0, rgb); x += text_width(c, role, o) + gap; }
}
static void library_words(canvas *c, struct game *g, int kind) {
    char val[2][64];
    played_text(val[0],sizeof val[0],g);
    last_text(val[1],sizeof val[1],g);
    const struct fit *f=fit_get(c,kind,g->title);
    float extra=f->n==2 ? 14 : 0;
    role_size(F_TITLE,14);
    spaced(c,F_TITLE,"PLAYSTATION 2",531,(95-extra)*1.6f,3,T->accent);
    role_size(F_TITLE,0);
    title_draw(c,f,530,216,LEFT);
    guide_caption(c,g->file,F_INFO,15,332,171+extra,LEFT,277,T->muted);
    hline(c,531,976,322,1.5f,T->l_row);
    clock_icon(c,550,376);
    calendar_icon(c,550,455);
    for(int i=0;i<2;i++){
        float y=235+49*i;
        guide_caption(c,say(i?W_LAST:W_PLAYED),F_INFO,16,369,y,LEFT,116,T->muted);
        guide_caption(c,val[i],F_TITLE,18,609,y,RIGHT,119,T->text);
    }
}
static struct slot_info slots;
static double slots_at=-1;
static void slot_strip(canvas *c) {
    hline(c,45,978,526,1.5f,T->l_row);
    guide_caption(c,ui_text("저장 슬롯"),F_TITLE,17,29,355,LEFT,175,T->text);
    char summary[196]="";
    int loading=play_at>=0?resume_slot():0;
    if(loading) snprintf(summary,sizeof summary,ui_text("%d번 슬롯 불러오는 중"),loading);
    else if (slots.latest) {
        struct game recent={.last=slots.modified,.has_time=1};
        char when[64];
        last_text(when,sizeof when,&recent);
        snprintf(summary,sizeof summary,language==KOREAN?"%s   %d번  ·  %s":"%s   %d  ·  %s",ui_text("최근 저장"),slots.latest,when);
    } else snprintf(summary,sizeof summary,"%s",slots_at>=0?"…":say(W_NEVER));
    guide_caption(c,summary,F_INFO,15,610,355,RIGHT,388,T->muted);
    for(int k=0;k<10;k++){
        float x=30+59*k;
        char n[16]; snprintf(n,sizeof n,"%d",k+1);
        int has=slots.filled&(1u<<k), latest=(loading?loading:slots.latest)==k+1;
        if(has) round_rect(c,x*1.6f,601.6f,78.4f,68.8f,12,latest?T->accent:T->sel);
        else round_box(c,x*1.6f,601.6f,78.4f,68.8f,12,1.6f,T->l_row);
        guide_caption(c,n,F_LIST,17,x+24.5f,has?394:398,CENTER,45,latest?T->bg:has?T->sel_text:T->muted);
        if(has) disc(c,(x+24.5f)*1.6f,653,3.4f,latest?T->bg:T->sel_text);
    }
}
static void words_cover(canvas *c, struct game *g) { library_words(c,g,COVER); }
static void words_disc(canvas *c, struct game *g) {
    if (g) { library_words(c,g,DISC); return; }
    text(c, F_TITLE, empty_text(0), 512, 586.8f, CENTER, 980, T->text); text(c, F_INFO, empty_text(1), 512, 635, CENTER, 980, T->muted);
}
#define GAP 37.5f                                                       // from a word to the middle of a dot
static void words_info(canvas *c, struct game *g) {                     // type, dot, size, dot, folder
    char sz[32]; size_text(sz, sizeof sz, g->size); role_size(F_INFO, 14.7f); const float y = PIC(1031);
    float a = text_width(c, F_INFO, g->type), b = text_width(c, F_INFO, sz), d = text_width(c, F_INFO, g->folder), room = 980 - a - b - 4 * GAP; if (d > room) d = room;
    float x = 512.5f - (a + b + d + 4 * GAP) / 2;
    text(c, F_INFO, g->type, x, y, LEFT, 0, T->muted); x += a + GAP; disc(c, x, y + 0.7f, 5, T->muted); x += GAP;
    text(c, F_INFO, sz, x, y, LEFT, 0, T->muted); x += b + GAP; disc(c, x, y + 0.7f, 5, T->muted); x += GAP;
    text(c, F_INFO, g->folder, x, y, LEFT, room, T->muted); role_size(F_INFO, 0);
}
static void words_edge(canvas *c) { struct game *g = chosen(); status_draw(c); if (g) { words_info(c,g); slot_strip(c); } }      // above and below the two lines: the same on every screen
static void words_all(canvas *c) {
    struct game *g = chosen(); float t = fade_at >= 0 ? ease((now_s - fade_at) / FADE) : 1;
    for (int k = 0; k < 2; k++) {
        c->alpha = on.kind == k ? (fade_at >= 0 && left_kind != k ? (int)(t * 256) : 256) : fade_at >= 0 && left_kind == k ? 256 - (int)(t * 256) : 0;
        if (c->alpha > 0) { if (k == COVER && g) words_cover(c, g); else words_disc(c, g); }
    }
    c->alpha = 256;
}

// ---------------------------------------------------------------- pictures
static float disc_s(void) { return W / 1024.f; }
static float disc_oy(void) { return (H - W * 0.75f) / 2; }
static int case_right(void) { return (int)lrintf((CASE_R + 0.5f) * W / 1448); }
static void disc_front(canvas *c, float x, float y, float angle, int x0) {
    picture_spin(c, &p_flat, x, y, angle, x0); if (!T->light) return;
    clip_x(c, (x0 - c->ox) / c->s, 1024, 0); ring(c, (x - c->ox) / c->s, (y - c->oy) / c->s, DISC_R - 1, 2, 0xBBAAD6); clip_x(c, 0, 0, 0);      // its rim is almost white: a line keeps it apart from a white panel
}
static float disc_x(float out) { float r = DISC_R * disc_s(), x = case_right() - 3 - r; return roundf(x + (DISC_X * disc_s() - x) * out); }      // its middle: 0 = hidden behind the case, 1 = looking out
static void disc_peek(uint32_t *o, float out, float angle) {                         // the disc behind the case: background, disc, and the case's shadow on both
    float s = disc_s(), r = DISC_R * s, x = disc_x(out), y = DISC_Y * s + disc_oy(); int x0 = case_right();
    int xe = (int)ceilf(x + r) + 1, ya = (int)floorf(y - r) - 1, yb = (int)ceilf(y + r) + 1; if (xe <= x0 || !p_flat.px) return;
    if (xe > W) xe = W;
    if (ya < 0) ya = 0;
    if (yb > H) yb = H;
    const uint32_t *b = cover_behind(on.slot); canvas c; canvas_init(&c, o, W, H);
    for (int j = ya; j < yb; j++) memcpy(o + (size_t)j * W + x0, b + (size_t)j * W + x0, (size_t)(xe - x0) * 4);
    disc_front(&c, x, roundf(y), angle, x0);
    for (int j = ya; j < yb; j++) cover_shade(o + (size_t)j * W + x0, cover_shadow() + (size_t)j * W + x0, xe - x0, T->light, 256);
}
static void compose(uint32_t *o) {
    const uint32_t *b = scene(); size_t n = (size_t)W * H; if (!b) { for (size_t i = 0; i < n; i++) o[i] = T->bg; return; }
    if (fade_at >= 0 && left) { mix_rows(o, left, b, n, (int)(ease((now_s - fade_at) / FADE) * 256)); return; }
    memcpy(o, b, n * 4); if (on.kind == COVER && out_now > 0) disc_peek(o, out_now, 0);
}
static void begin(int kind, int slot, const char *path) {               // change to this scene, from whatever can be seen now
    int once = at_once_next || !shown || !left; at_once_next = 0;
    if (!once) {
        float t = fade_at >= 0 ? ease((now_s - fade_at) / FADE) : 1;
        if (fade_at >= 0) { if (t < 1) mix_rows(left, left, scene(), (size_t)W * H, (int)(t * 256)); else compose(left); if (t >= 0.5f) left_kind = on.kind; }
        else { compose(left); left_kind = on.kind; }
    }
    int first = !shown;
    on.kind = kind; on.slot = slot; on.theme = theme; snprintf(on.path, sizeof on.path, "%s", path); shown = need = 1; slide_at = -1; out_now = 0;
    if (once) { fade_at = -1; if (kind == COVER) { if (first) slide_at = now_s; else out_now = 1; } } else fade_at = now_s;
}

// ---------------------------------------------------------------- choosing
void upper_open(void) { discs_get(W >= 820 ? 1024 : 640); }
void upper_words(void) { need = 1; }
void upper_change(int once) {
    static char game_was[1100]; struct game *g = chosen(); char p[COVER_PATH] = "", id[1100]; double gap = now_s - change_at;
    if (g) cover_path(g, p, sizeof p);
    snprintf(id, sizeof id, "%s", g ? g->path : ""); int other = strcmp(id, game_was) != 0; if (other) { memcpy(game_was, id, sizeof game_was); change_at = now_s; }
    static char no_was[12]; int read = g && strcmp(no_was, g->number); if (g) memcpy(no_was, g->number, sizeof no_was);       // now that the number is known its files may have another name
    if (other || !shown || read) {
        slots=(struct slot_info){0};
        slots_at=g?now_s+REST:-1;
    }
    need = 1; snprintf(want, sizeof want, "%s", p);
    if (ask_id && (strcmp(want, asked) || asked_theme != theme)) ask_id = 0;       // the answer to come is about another game or other colours: nobody waits for it any more
    if (once) at_once_next = 1;
    if (shown && on.theme == theme && !strcmp(want, on.path)) { ask_at = -1; ask_id = 0; at_once_next = 0; return; }    // it is there or coming already
    if (ask_id) { ask_at = -1; return; }                                // it is being made already
    ask_at = other && gap < 0.2 && !once ? now_s + REST : now_s;
}
static void ask(void) {
    static uint32_t ids; ask_at = -1; ask_id = 0;
    if (*want && W && cover_open(W, H)) {
        char a[COVER_PATH], b[COVER_PATH]; snprintf(a, sizeof a, "%s", neighbour(1)); snprintf(b, sizeof b, "%s", neighbour(-1)); if (!++ids) ids = 1;
        asked_slot = on.kind == COVER ? !on.slot : 0; asked_theme = theme; memcpy(asked, want, sizeof asked);
        if (cover_ask(ids, asked_slot, theme, want, a, b)) { ask_id = ids; return; }
    }
    if (!shown || on.kind != DISC || on.theme != theme) begin(DISC, 0, ""); else at_once_next = 0;
}
void upper_answer(void) {
    uint32_t id; int ok;
    while (cover_answer(&id, &ok)) {
        if (!id || id != ask_id) continue;                              // an answer that nobody waits for any more
        ask_id = 0; if (ok) { begin(COVER, asked_slot, asked); continue; }
        cover_bad(asked); upper_change(0);                              // broken: the next best picture of this game, or the disc
    }
}
static void wait_picture(double most) {                                 // for the few moments when the right picture is worth a short wait
    if (ask_at >= 0) ask();
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    while (ask_id) {
        clock_gettime(CLOCK_MONOTONIC, &b); double used = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9; if (used >= most) break;
        struct pollfd p = {cover_fd(), POLLIN, 0}; if (p.fd < 0) break;
        if (poll(&p, 1, (int)((most - used) * 1000) + 1) > 0) { upper_answer(); if (ask_at >= 0) ask(); }
    }
}
static void play_start(void);
#define WAKE(t) do { double w_ = (t); if (*wake < 0 || w_ < *wake) *wake = w_; } while (0)
int upper_tick(double *wake) {
    int d = need; double until; need = 0;
    if (play_at >= 0) { play_over=1; return 1; }
    if (!W) return d;                                                   // nothing has been drawn yet
    if (slots_at >= 0) {
        if (now_s < slots_at) WAKE(slots_at);
        else {
            slots_at=-1;
            if (chosen()) { char name[300]; game_key(chosen(),0,name,sizeof name); slots=slot_info_read(home,name); }
            d=1;
        }
    }
    if (ask_at >= 0) { if (now_s >= ask_at || play_want >= 0) { ask(); d |= need; need = 0; } else WAKE(ask_at); }
    if (play_want >= 0 && ask_id) {                                     // its picture does not come: the disc screen is right for every game
        if (now_s - play_want < PLAY_WAIT) WAKE(play_want + PLAY_WAIT); else { ask_id = 0; if (on.kind != DISC || on.theme != theme) begin(DISC, 0, ""); }
    }
    if (fade_at >= 0) { d = 1; if (now_s - fade_at >= FADE) { fade_at = -1; if (on.kind == COVER && ask_at < 0 && !ask_id) slide_at = now_s; } }
    if (play_want >= 0 && fade_at < 0 && !ask_id) { play_start(); return 1; }
    if (on.kind == COVER && fade_at < 0 && slide_at < 0 && out_now == 0 && ask_at < 0 && !ask_id) { slide_at = now_s; d = 1; }
    if (slide_at >= 0) { float t = (now_s - slide_at) / SLIDE; d = 1; if (t >= 1) { out_now = 1; slide_at = -1; } else { t = 1 - t; out_now = 1 - t * t * t; } }
    struct fit *f = &fits[on.kind]; static int ran; int run = shown && f->n && f->cut && fade_at < 0 && chosen() && runs(f, &until);
    if (run) { d = 1; WAKE(now_s); } else if (shown && f->n && f->cut && fade_at < 0 && runs(f, &until) == 0 && until > 0) WAKE(until);
    if (run != ran) d = 1;
    ran = run;
    if (fade_at >= 0 || slide_at >= 0) WAKE(now_s);
    return d;
}

// ---------------------------------------------------------------- Play
// On the disc screen the disc turns in its own, tilted plane: for every pixel of the picture the place on the disc seen from the front,
// and how much of the turning disc is seen there, 0..256 (the hub and the outermost edge stand still).
// The three ellipses are the ones in assets.py (disc.png, 1254 pixels wide): centre, half axes, angle, and their radius on the disc.
static int16_t (*tilt)[3]; static int tilt_w;
static void tilt_make(void) {
    static const float e[3][6] = {{626.63f, 621.87f, 63.81f, 104.53f, 58.89f, 0.168f}, {621.05f, 618.45f, 122.09f, 204.22f, 57.38f, 0.324f}, {636.83f, 646.45f, 373.94f, 634.69f, 56.33f, 1}};
    enum { N = 1024 }; const float most = 1.6f, tc = cosf(-148 * PI_F / 180), ts = sinf(-148 * PI_F / 180); float at[N + 1][6];
    if (tilt && tilt_w == p_disc.w) return;
    free(tilt); tilt_w = p_disc.w; tilt = malloc((size_t)p_disc.w * p_disc.h * sizeof *tilt); if (!tilt) return;
    for (int i = 0; i <= N; i++) {                                      // the ellipse of every radius r, and what takes a point on it to a circle of that radius
        float r = most * i / N, q[5]; int n = r < e[1][5] ? 0 : 1; float k = (r - e[n][5]) / (e[n + 1][5] - e[n][5]); for (int j = 0; j < 5; j++) q[j] = e[n][j] + (e[n + 1][j] - e[n][j]) * k;
        float g = q[4] * PI_F / 180, a = r / q[2], b = r / q[3]; at[i][0] = q[0]; at[i][1] = q[1]; at[i][2] = cosf(g) * a; at[i][3] = sinf(g) * a; at[i][4] = -sinf(g) * b; at[i][5] = cosf(g) * b;
    }
    const float k = 1254.f / p_disc.w, R = DISC_R * disc_s() * 64; int16_t (*o)[3] = tilt;
    for (int y = 0; y < p_disc.h; y++) {
        float r = 0.9f;
        for (int x = 0; x < p_disc.w; x++, o++) {
            float px = (x + 0.5f) * k, py = (y + 0.5f) * k, u = 0, v = 0;
            for (int i = x ? 2 : 6; i; i--) {                           // the ellipse this pixel lies on. It begins with the one of the pixel before, so two rounds are enough
                const float *q = at[(int)(r * (N / most))]; float dx = px - q[0], dy = py - q[1]; u = dx * q[2] + dy * q[3]; v = dx * q[4] + dy * q[5]; r = sqrtf(u * u + v * v); if (r < 0.05f) r = 0.05f; if (r > most) r = most;
            }
            float w = (r - 0.369f) / 0.012f, w2 = (0.974f - r) / 0.012f; if (w2 < w) w = w2;        // both borders are about two pixels soft
            (*o)[2] = w <= 0 ? 0 : w >= 1 ? 256 : (int16_t)(w * 256); if (!(*o)[2]) continue;
            (*o)[0] = (int16_t)lrintf((u * tc + v * ts) * R); (*o)[1] = (int16_t)lrintf((v * tc - u * ts) * R);
        }
    }
}
static uint32_t blend(uint32_t a, uint32_t b, uint32_t t) { return (((a & 0xff00ff) * (256 - t) + (b & 0xff00ff) * t) >> 8 & 0xff00ff) | (((a & 0xff00) * (256 - t) + (b & 0xff00) * t) >> 8 & 0xff00); }
static void disc_tilted(uint32_t *o, int px, int py, float angle) {
    int32_t cs = (int32_t)lrintf(cosf(angle) * 1024), sn = (int32_t)lrintf(sinf(angle) * 1024), mid = p_flat.w * 32 - 32;
    for (int j = 0; j < p_disc.h; j++) {
        if (py + j < 0 || py + j >= H) continue;
        const uint32_t *s = p_disc.px + (size_t)j * p_disc.w; const int16_t (*t)[3] = tilt ? (const int16_t (*)[3])tilt + (size_t)j * p_disc.w : NULL; uint32_t *d = o + (size_t)(py + j) * W;
        for (int i = px < 0 ? -px : 0; i < p_disc.w && px + i < W; i++) {
            uint32_t v = s[i], a = v >> 24, k = t ? (uint32_t)t[i][2] : 0, b = d[px + i]; if (!a) continue;
            if (k < 256) { if (a == 255) b = v & 0xffffff; else { uint32_t e = 256 - a - (a >> 7); b = (v & 0xffffff) + ((((b & 0xff00ff) * e) >> 8 & 0xff00ff) | (((b & 0xff00) * e) >> 8 & 0xff00)); } }
            if (k) {
                int u = ((t[i][0] * cs + t[i][1] * sn) >> 10) + mid, w = ((-t[i][0] * sn + t[i][1] * cs) >> 10) + mid, iu = u >> 6, iw = w >> 6;
                if (iu >= 0 && iw >= 0 && iu <= p_flat.w - 2 && iw <= p_flat.h - 2) { v = four(p_flat.px + (size_t)iw * p_flat.w + iu, p_flat.w, (u & 63) << 2, (w & 63) << 2) & 0xffffff; b = k == 256 ? v : blend(b, v, k); }
            }
            d[px + i] = b;
        }
    }
}
static void play_start(void) {                                          // from exactly what is on the panel now
    canvas c; play_want = slide_at = ask_at = -1; ask_id = 0; play_at=now_s;
    canvas_init(&c, left, W, H); if (on.kind == COVER) memcpy(left, scene(), (size_t)W * H * 4); else { disc_screen(&c, 0); tilt_make(); }
    words_edge(&c); play_over = 0;
}
void upper_play(void) {                                                 // upper_tick() begins with it, at once or when a change that is under way has come to its end
    if (play_at >= 0 || play_want >= 0) return;
    if (W && left) play_want = now_s; else { play_at = now_s; play_over = 1; }     // or there is no upper panel
}
void upper_again(void) { play_at = play_want = -1; play_over = 0; shown = 0; upper_change(1); }        // for the preview: as if the list had opened again
int upper_playing(void) { return play_want >= 0 ? 1 : play_at < 0 ? 0 : play_over ? 2 : 1; }
static void play_draw(canvas *c) {
    float t=fmaxf(0,now_s-play_at), s=disc_s();
    // Continuous angular velocity after a short ramp, independent of loading time.
    float angle=(t<.45f?t*t/.9f:t-.225f)*1.8f*2*PI_F;
    memcpy(c->px,left,(size_t)W*H*4);
    if(chosen()) library_words(c,chosen(),on.kind);
    if(on.kind==COVER) disc_peek(c->px,1,angle);
    else if(p_disc.px && p_flat.px)
        disc_tilted(c->px,lroundf(44.6f*s),lroundf(102.3f*s+disc_oy()),angle);
}

void upper_draw(canvas *c) {
    if (c->w != W || c->h != H) {                                       // the first time: the size of the panel is known now
        W = c->w; H = c->h; free(left); left = malloc((size_t)W * H * 4); shown = 0; on.theme = -1; fade_at = slide_at = -1; upper_open();
        upper_change(1); at_once_next = 0; if (*want) wait_picture(0.6); if (!shown) begin(DISC, 0, "");
        upper_change(0);
    }
    if (play_at >= 0 && left) { play_draw(c); return; }
    if (on.theme != theme) { if (!ask_id) upper_change(1); wait_picture(0.4); }    // the colours change with everything on the panel, never the words alone
    if(resume_preview()) {
        if(on.kind==COVER) memcpy(c->px,cover_behind(on.slot),(size_t)W*H*4);
        else clear(c,T->bg);
        upper_lines(c); status_draw(c); resume_top(c);
        return;
    }
    if (menu_guide(c)) { status_draw(c); return; }
    compose(c->px); words_edge(c); words_all(c);
}
void upper_bench(canvas *c, void (*lap)(const char *)) {                 // for the preview: what the single steps of a picture cost
    size_t n = (size_t)W * H; lap(NULL); for (int i = 0; i < 50; i++) mix_rows(c->px, left, scene(), n, 100 + i);
    lap("fade between two scenes"); for (int i = 0; i < 50; i++) fade_rows(c->px, left, T->bg, n, 100 + i);
    lap("fade to one colour"); for (int i = 0; i < 50; i++) memcpy(c->px, left, n * 4);
    lap("copy"); for (int i = 0; i < 50; i++) picture_spin(c, &p_flat, W / 2, H / 2, i * 0.1f, 0);
    lap("disc, turned"); tilt_make(); lap("(tilt, once)"); for (int i = 0; i < 50; i++) disc_tilted(c->px, 100, 100, i * 0.1f);
    lap("disc, tilted and turned"); for (int i = 0; i < 50; i++) { words_edge(c); words_all(c); }
    lap("all words"); if (on.kind == COVER) for (int i = 0; i < 50; i++) disc_peek(c->px, 1, 0);
    lap("disc looking out");
}
void upper_close(void) {
    cover_close(); picture_free(&p_disc); picture_free(&p_flat); picture_free(&p_logo); logo_size = disc_size = 0; logo_theme = strip_theme = -1; free(strip); strip = NULL; free(left); left = NULL; free(tilt); tilt = NULL;
    W = H = 0; base_get(); shown = 0; play_at = fade_at = slide_at = ask_at = play_want = -1; ask_id = 0; on.kind = DISC; *on.path = 0; on.theme = -1; fit_w = 0;
}
