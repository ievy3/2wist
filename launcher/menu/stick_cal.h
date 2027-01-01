// Where the two sticks really rest and how far they really get, as the player has shown it; for all games. Used by the game program and the list.
// Values are -32767..32767 as the device says. Axes: left x y, right x y.
// <home>/stick.cfg: "x min, x max, y min, y max" of the left stick (all that versions before 2026-12-28 wrote and read), the same of the right one,
// then the middle of the four axes. A range of zeros = as the device says.
#ifndef STICK_CAL_H
#define STICK_CAL_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { STICK_FAR = 19660, STICK_MOVED = 6553, STICK_OFF = 9830, STICK_STILL = 983 };       // 60 % to every side; 20 % = somebody moves it; 30 % off is no middle; 3 % is noise
struct stick_cal { int range[2][4], mid[4]; };
struct stick_try { int phase, lo[4], hi[4], mid[4]; double since; const char *word; };      // phase 1 = hands off, the middle; 2 = once round; word = what the last attempt came to

// The RG DS Plus has one stick, but its pad reports a second one: those inputs are not connected and drift along with the real stick.
// The pad calls itself the same on both handhelds, so the name of the board decides, as in the programs of the system. Unknown = two sticks.
static inline int stick_only_one(void) {
    static int known = -1; if (known >= 0) return known;
    const char *p = getenv("TWIST_MODEL"); char m[80] = ""; FILE *f = fopen(p && *p ? p : "/proc/device-tree/model", "r");
    if (f) { m[fread(m, 1, sizeof m - 1, f)] = 0; fclose(f); }
    return known = strstr(m, "RG DS Plus") != NULL;
}

static inline int stick_range_good(const int r[4]) { return -r[0] >= STICK_FAR && r[1] >= STICK_FAR && -r[2] >= STICK_FAR && r[3] >= STICK_FAR; }
static inline int stick_cal_any(const struct stick_cal *c) { static const struct stick_cal none; return memcmp(c, &none, sizeof none) != 0; }
static inline int stick_cal_apply(const struct stick_cal *c, int a, int v) {
    const int *r = c->range[a / 2]; int lo = r[a % 2 * 2], hi = r[a % 2 * 2 + 1], mid = c->mid[a];
    int end = v < mid ? mid - (lo ? lo : -32767) : (hi ? hi : 32767) - mid; if (end <= 0) return v;
    v = (int)((long)(v - mid) * 32767 / end);
    return v > 32767 ? 32767 : v < -32767 ? -32767 : v;
}
static inline void stick_cal_load(struct stick_cal *c, const char *path) {
    int v[12] = {0}, n = 0; memset(c, 0, sizeof *c); FILE *f = fopen(path, "r"); if (!f) return;
    while (n < 12 && fscanf(f, "%d", &v[n]) == 1) n++;
    fclose(f);
    for (int s = 0; s < 2 && n >= 4 * (s + 1); s++) if (stick_range_good(v + 4 * s)) for (int i = 0; i < 4; i++) { int x = v[4 * s + i]; c->range[s][i] = x > 32767 ? 32767 : x < -32767 ? -32767 : x; }
    if (n == 12) for (int a = 0; a < 4; a++) if (abs(v[8 + a]) <= STICK_OFF) c->mid[a] = v[8 + a];
    if (stick_only_one()) c->mid[2] = c->mid[3] = 0;                      // what a version before 0.1.8 took for the middle of the stick that is not there
}
static inline int stick_cal_save(const struct stick_cal *c, const char *path) {
    char t[800]; snprintf(t, sizeof t, "%s.new", path); FILE *f = fopen(t, "w"); if (!f) return 0;
    const int *l = c->range[0], *r = c->range[1], *m = c->mid;
    fprintf(f, "%d %d %d %d\n%d %d %d %d\n%d %d %d %d\n", l[0], l[1], l[2], l[3], r[0], r[1], r[2], r[3], m[0], m[1], m[2], m[3]);
    int bad = ferror(f); bad |= fclose(f); if (bad || rename(t, path)) { unlink(t); return 0; }
    return 1;
}
static inline void stick_try_see(struct stick_try *s, const int v[4], double t) {
    for (int a = 0; a < 4; a++) { if (v[a] < s->lo[a]) s->lo[a] = v[a]; if (v[a] > s->hi[a]) s->hi[a] = v[a]; }
    if (s->phase != 1) return;
    int still = 1; for (int a = 0; a < 4; a++) still &= s->hi[a] - s->lo[a] <= STICK_STILL && abs(v[a]) <= STICK_OFF;
    if (!still) { memcpy(s->lo, v, sizeof s->lo); memcpy(s->hi, v, sizeof s->hi); s->since = t; return; }
    if (t - s->since < 0.7) return;
    for (int a = 0; a < 4; a++) s->mid[a] = (s->lo[a] + s->hi[a]) / 2;
    s->phase = 2;
}
static inline void stick_try_begin(struct stick_try *s, const int v[4], double t) {
    s->phase = 1; s->since = t; s->word = NULL; memcpy(s->lo, v, sizeof s->lo); memcpy(s->hi, v, sizeof s->hi);
}
static inline void stick_try_end(struct stick_try *s, struct stick_cal *c, const char *path) {     // a stick that was not moved gets a new middle and keeps its range
    struct stick_cal n = *c; s->phase = 0;
    for (int k = 0; k < 2; k++) {
        int r[4] = {s->lo[2 * k], s->hi[2 * k], s->lo[2 * k + 1], s->hi[2 * k + 1]}, moved = 0;
        for (int i = 0; i < 4; i++) moved |= abs(r[i] - s->mid[2 * k + i / 2]) > STICK_MOVED;
        if (moved && !stick_range_good(r)) { s->word = "다시 (끝까지)"; return; }
        if (moved) memcpy(n.range[k], r, sizeof r);
    }
    memcpy(n.mid, s->mid, sizeof n.mid); *c = n;
    s->word = stick_cal_save(c, path) ? "저장함" : "저장 못 함";
}
static inline void stick_cal_drop(struct stick_try *s, struct stick_cal *c, const char *path) { memset(c, 0, sizeof *c); s->phase = 0; s->word = NULL; unlink(path); }
static inline const char *stick_try_value(const struct stick_try *s, const struct stick_cal *c) {
    return s->phase == 1 ? "잠시만" : s->phase ? "A 저장" : s->word ? s->word : stick_cal_any(c) ? "보정함" : "안 함";
}
static inline const char *stick_try_hint(const struct stick_try *s) {
    return s->phase == 1 ? "스틱에서 손을 떼세요" : s->phase ? "두 스틱을 끝까지 돌린 뒤 A" : "A 시작, X 지우기";
}
#endif
