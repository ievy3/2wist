// Host test: cc test_stick_cal.c -o test_stick_cal
#undef NDEBUG
#include "stick_cal.h"
#include <assert.h>
#include <fcntl.h>
#include <sys/wait.h>
static char path[] = "/tmp/2wist-cal-XXXXXX";
static double t = 100;
static void rest(struct stick_try *s, const int v[4]) { for (int i = 0; i < 40; i++) stick_try_see(s, v, t += 1 / 30.); }
static void go(struct stick_try *s, const int at[4], int a, int to) { int v[4]; memcpy(v, at, sizeof v); for (int i = 1; i <= 10; i++) { v[a] = at[a] + (to - at[a]) * i / 10; stick_try_see(s, v, t += 1 / 30.); } }
static void round_(struct stick_try *s, const int at[4], int stick, int lo, int hi) { for (int a = 2 * stick; a < 2 * stick + 2; a++) { go(s, at, a, lo); go(s, at, a, hi); } }
static void put(const char *l) { FILE *f = fopen(path, "w"); assert(f); fputs(l, f); assert(!fclose(f)); }
static int one_stick(const char *model) {                                // asked once per program, so each in a program of its own
    put(model); pid_t p = fork(); assert(p >= 0); if (!p) { setenv("TWIST_MODEL", path, 1); struct stick_cal c; int one = stick_only_one(); put("0 0 0 0\n0 0 0 0\n700 0 5000 -3000\n"); stick_cal_load(&c, path);
        _exit(c.mid[0] == 700 && c.mid[2] == (one ? 0 : 5000) && c.mid[3] == (one ? 0 : -3000) ? one : 9); }       // a middle from before for the stick that is not there counts for nothing
    int s; assert(waitpid(p, &s, 0) == p && WIFEXITED(s)); return WEXITSTATUS(s);
}
int main(void) {
    int fd = mkstemp(path); assert(fd >= 0); close(fd); struct stick_cal c = {0}, d; struct stick_try s = {0};
    assert(one_stick("Anbernic RG DS Plus") == 1 && one_stick("Anbernic RG DS") == 0 && one_stick("") == 0 && one_stick("Something Plus") == 0);
    setenv("TWIST_MODEL", "/nonexistent/model", 1); assert(!stick_only_one());
    for (int v = -32767; v <= 32767; v += 7) for (int a = 0; a < 4; a++) assert(stick_cal_apply(&c, a, v) == v);          // nothing known: nothing changed
    const int off[4] = {-3000, 500, 2000, 0};                             // both drift, neither gets all the way
    assert(!strcmp(stick_try_value(&s, &c), "안 함")); stick_try_begin(&s, off, t);
    int moving[4] = {-20000, 0, 0, 0}; stick_try_see(&s, moving, t += 1); stick_try_see(&s, moving, t += 5); assert(s.phase == 1);     // still held: no middle
    rest(&s, off); assert(s.phase == 2 && s.mid[0] == -3000 && s.mid[2] == 2000);
    round_(&s, off, 0, -28000, 25000); round_(&s, off, 1, -32767, 30000); stick_try_end(&s, &c, path); assert(!strcmp(s.word, "저장함") && !s.phase);
    for (int a = 0; a < 4; a++) assert(stick_cal_apply(&c, a, off[a]) == 0);                                                   // at rest: nothing
    assert(stick_cal_apply(&c, 0, -28000) == -32767 && stick_cal_apply(&c, 0, 25000) == 32767 && stick_cal_apply(&c, 3, 30000) == 32767 && stick_cal_apply(&c, 0, 32767) == 32767);
    for (int a = 0; a < 4; a++) for (int v = -32767, p = -32767; v <= 32767; v++) { int q = stick_cal_apply(&c, a, v); assert(q >= p && q <= 32767); p = q; }
    stick_cal_load(&d, path); assert(!memcmp(&c, &d, sizeof c));
    { int o[4]; FILE *f = fopen(path, "r"); assert(fscanf(f, "%d %d %d %d", &o[0], &o[1], &o[2], &o[3]) == 4 && !memcmp(o, c.range[0], sizeof o)); fclose(f); }    // the version before still reads its line
    struct stick_cal was = c; const int mid2[4] = {1000, 0, 0, 0}; stick_try_begin(&s, mid2, t); rest(&s, mid2); go(&s, mid2, 0, 15000); stick_try_end(&s, &c, path); assert(!strcmp(s.word, "다시 (끝까지)") && !memcmp(&c, &was, sizeof c));     // half way: all as before
    stick_try_begin(&s, mid2, t); rest(&s, mid2); round_(&s, mid2, 1, -31000, 31000); stick_try_end(&s, &c, path); assert(c.mid[0] == 1000 && !memcmp(c.range[0], was.range[0], sizeof c.range[0]) && c.range[1][0] == -31000);     // one stick only: the other keeps its range
    struct stick_cal e = {0}; stick_try_begin(&s, off, t); rest(&s, off); stick_try_end(&s, &e, path); assert(e.mid[0] == -3000 && !e.range[0][0] && stick_cal_apply(&e, 0, 32767) == 32767 && stick_cal_apply(&e, 0, -32767) == -32767 && !stick_cal_apply(&e, 0, -3000));     // only the middle
    put("-30000 30000 -29000 29000\n"); stick_cal_load(&d, path); assert(d.range[0][2] == -29000 && !d.range[1][0] && !d.mid[0]);      // a file of the version before
    put("0 0 0 0\n0 0 0 0\n-3000 0 0 0\n"); stick_cal_load(&d, path); assert(!d.range[0][0] && d.mid[0] == -3000);
    put("junk"); stick_cal_load(&d, path); assert(!stick_cal_any(&d)); put("-5 5 -5 5\n1 2 3 4\n30000 9 9 -99999\n"); stick_cal_load(&d, path); assert(!d.range[0][0] && !d.range[1][1] && !d.mid[0] && !d.mid[3] && d.mid[1] == 9);
    put("-99999999 99999999 -40000 40000\n"); stick_cal_load(&d, path); assert(d.range[0][0] == -32767 && d.range[0][1] == 32767);
    stick_cal_drop(&s, &d, path); assert(!stick_cal_any(&d) && access(path, F_OK));
    struct stick_cal n = {0}; stick_try_begin(&s, off, t); rest(&s, off); stick_try_end(&s, &n, "/nonexistent/stick.cfg"); assert(!strcmp(s.word, "저장 못 함"));
    unlink(path); puts("Stick calibration tests passed"); return 0;
}
