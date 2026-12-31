// Host test, isolated files only: the names of the games' own files. Build alongside search.c data.c draw.c ui_lang.c.
#define _GNU_SOURCE
#include "gopts.h"
#include "menu_i.h"
#include <assert.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

double now_s;
static char temp[] = "/tmp/twist-names-XXXXXX";
static char *at(const char *p) { static char b[4][1200]; static int i; i = (i + 1) % 4; snprintf(b[i], sizeof b[i], "%s/%s", temp, p); return b[i]; }
static void put(const char *p, const char *s) { FILE *f = fopen(at(p), "w"); assert(f && fputs(s, f) >= 0 && !fclose(f)); }
// A game: its file, so many bytes long, and beside it what the reader of numbers answers
static void game(const char *p, int size, const char *number) {
    char b[2000]; assert(size < 2000); memset(b, 'x', size); b[size] = 0; put(p, b); snprintf(b, sizeof b, "%s.no", p); put(b, number);
}
static void gone(const char *p) { char b[1200]; assert(!unlink(at(p))); snprintf(b, sizeof b, "%s.no", p); unlink(at(b)); }
static struct game *find(const char *p) { for (int i = 0; i < n_games; i++) if (!strcmp(games[i].path, at(p))) return &games[i]; assert(!"no such game"); return NULL; }
static const char *name(const char *p, int sure) { static char o[2][300]; static int i; i ^= 1; game_key(find(p), sure, o[i], sizeof o[i]); return o[i]; }
static void again(void) { data_close(); data_open(); }                  // the list was closed and opened
static void fresh(void) { data_close(); assert(!system("rm -rf data run && mkdir -p data/2wist/options data/2wist/list data/roms/ps2/A data/roms/ps2/B data/roms/ps2/C run/sd2/roms/ps2")); }
#define IS(p, sure, want) do { const char *n_ = name(p, sure); if (strcmp(n_, want)) { fprintf(stderr, "line %d: %s, not %s\n", __LINE__, n_, want); abort(); } } while (0)

int main(void) {
    assert(mkdtemp(temp) && !chdir(temp)); strcpy(root, temp); snprintf(home, sizeof home, "%s/data/2wist", temp); snprintf(app, sizeof app, "%s", temp);
    put("reader", "#!/bin/sh\nwhile IFS= read -r p; do echo x >>\"$(dirname \"$0\")/asked\"; cat \"$p.no\"; done\n"); assert(!chmod(at("reader"), 0755)); setenv("TWIST_ID", at("reader"), 1);
#define A "data/roms/ps2/A/game.iso"
#define B "data/roms/ps2/B/game.iso"
    // One game alone: its file's name. To look at it reads nothing; before it is used its number is asked for, once
    fresh(); game("data/roms/ps2/Some Game v1.2.chd", 10, "SLUS-90001\n"); data_open();
    IS("data/roms/ps2/Some Game v1.2.chd", 0, "Some Game v1.2"); assert(access("asked", F_OK));
    for (int i = 0; i < 2; i++) IS("data/roms/ps2/Some Game v1.2.chd", 1, "Some Game v1.2");
    struct stat st; assert(!stat("asked", &st) && st.st_size == 2);

    // Two games with one name, both new: the first by its place keeps it, whichever is asked first
    fresh(); game(A, 10, "SLUS-90001\n"); game(B, 20, "SLUS-90002\n"); data_open();
    IS(B, 1, "game [SLUS-90002]"); IS(A, 1, "game"); IS(B, 0, "game [SLUS-90002]");
    again(); IS(A, 1, "game"); IS(B, 1, "game [SLUS-90002]");
    // The first is gone (its card is out): the second does not take its name
    gone(A); again(); IS(B, 1, "game [SLUS-90002]");
    // A third with the same name, while the first is away
    game("data/roms/ps2/C/game.iso", 30, "SLUS-90003\n"); again(); IS("data/roms/ps2/C/game.iso", 1, "game [SLUS-90003]");
    // The first comes back in another place and as another format: its number tells
    game("run/sd2/roms/ps2/game.chd", 5, "SLUS-90001\n"); again(); IS("run/sd2/roms/ps2/game.chd", 1, "game");
    IS(B, 1, "game [SLUS-90002]"); IS("data/roms/ps2/C/game.iso", 1, "game [SLUS-90003]");

    // They have shared the name until now: the one that was started last keeps it, the other takes the settings along
    for (int first = 0; first < 2; first++) {
        fresh(); game(A, 10, "SLUS-90001\n"); game(B, 20, "SLUS-90002\n"); char l[1300]; snprintf(l, sizeof l, "%s\t100\t1000\n", at(A)); snprintf(l + strlen(l), 600, "%s\t10\t2000\n", at(B)); put("data/2wist/played.txt", l);
        put("data/2wist/options/game.cfg", "armsx2_ee_cycle_rate = \"50%\"\n"); data_open();
        IS(A, 0, "game (2)");                                           // only looked at: its number is not known yet
        if (first) IS(B, 1, "game");                                    // in this order, too
        IS(A, 1, "game [SLUS-90001]"); IS(B, 1, "game"); static struct gfile f; gfile_load(&f, at("data/2wist/options/game [SLUS-90001].cfg"));
        assert(f.n == 1 && !strcmp(gfile_get(&f, "armsx2_ee_cycle_rate"), "50%")); put("data/2wist/options/game.cfg", "armsx2_ee_cycle_rate = \"75%\"\n");
        IS(A, 1, "game [SLUS-90001]"); gfile_load(&f, at("data/2wist/options/game [SLUS-90001].cfg")); assert(!strcmp(gfile_get(&f, "armsx2_ee_cycle_rate"), "50%"));      // from now on apart
    }
    // A new one, never started, does not take over anything
    fresh(); game(A, 10, "SLUS-90001\n"); put("data/2wist/options/game.cfg", "armsx2_cheats = \"enabled\"\n"); data_open(); IS(A, 1, "game");
    game(B, 20, "SLUS-90002\n"); again(); IS(B, 1, "game [SLUS-90002]"); assert(access("data/2wist/options/game [SLUS-90002].cfg", F_OK));

    // Two cards that take turns in one slot, the same place and the same name
#define S "run/sd2/roms/ps2/game.iso"
    fresh(); game(S, 10, "SLUS-90001\n"); data_open(); IS(S, 1, "game");
    game(S, 20, "SLUS-90002\n"); again(); IS(S, 1, "game [SLUS-90002]"); game(S, 10, "SLUS-90001\n"); again(); IS(S, 1, "game"); game(S, 20, "SLUS-90002\n"); again(); IS(S, 1, "game [SLUS-90002]");

    // One of them was started when its number could not be read: each keeps its files
    IS(S, 1, "game [SLUS-90002]"); game(S, 10, "?\n"); again(); assert(!unlink("data/2wist/list/numbers.txt")); again(); IS(S, 1, "game"); game(S, 20, "SLUS-90002\n"); again(); IS(S, 1, "game [SLUS-90002]"); game(S, 10, "SLUS-90001\n"); again(); IS(S, 1, "game");
    // The settings of the first are not for one that was never played, whatever played.txt says about the place
    char l[1400]; fresh(); game(S, 10, "SLUS-90001\n"); data_open(); IS(S, 1, "game"); snprintf(l, sizeof l, "%s\t100\t1000\n", at(S)); put("data/2wist/played.txt", l); put("data/2wist/options/game.cfg", "armsx2_ee_cycle_rate = \"50%\"\n");
    game(S, 20, "SLUS-90002\n"); again(); IS(S, 1, "game [SLUS-90002]"); assert(access("data/2wist/options/game [SLUS-90002].cfg", F_OK));
    // One without a number does not take the files of one that has one and is away
    game(S, 20, "SLUS-90002\n"); again(); gone(S); game(A, 30, "-\n"); again(); IS(A, 1, "game (2)"); game(S, 10, "SLUS-90001\n"); again(); IS(S, 1, "game"); IS(A, 1, "game (2)");

    // They have shared the name until now, and the one that was started last is on a card that is out: the files wait for it
    for (int both = 0; both < 2; both++) {
        fresh(); game(S, 40, "SLUS-90002\n"); game(A, 10, "SLUS-90001\n"); snprintf(l, sizeof l, "%s\t100\t2000\n", at(S)); if (both) snprintf(l + strlen(l), 600, "%s\t10\t1000\n", at(A)); put("data/2wist/played.txt", l);
        struct stat s; assert(!stat(S, &s)); snprintf(l, sizeof l, "SLUS-90002\t%lld\t%lld\t%s\n", (long long)s.st_size, (long long)s.st_mtime, at(S)); put("data/2wist/list/numbers.txt", l); put("data/2wist/options/game.cfg", "armsx2_cheats = \"enabled\"\n");
        gone(S); data_open(); IS(A, 1, "game [SLUS-90001]"); assert((access("data/2wist/options/game [SLUS-90001].cfg", F_OK) == 0) == both);
        game(S, 40, "SLUS-90002\n"); again(); IS(S, 1, "game"); IS(A, 1, "game [SLUS-90001]");
    }
    // The other way round it is the one that is here; and a game that only moved is no other one
    fresh(); game(A, 10, "SLUS-90001\n"); snprintf(l, sizeof l, "%s\t100\t1000\n", at(S)); snprintf(l + strlen(l), 600, "%s\t10\t2000\n", at(A)); put("data/2wist/played.txt", l); snprintf(l, sizeof l, "SLUS-90002\t40\t5\t%s\n", at(S)); put("data/2wist/list/numbers.txt", l);
    data_open(); IS(A, 1, "game"); game(S, 40, "SLUS-90002\n"); again(); IS(S, 1, "game [SLUS-90002]");
    fresh(); game(A, 10, "SLUS-90001\n"); snprintf(l, sizeof l, "%s\t100\t1000\n", at(S)); put("data/2wist/played.txt", l); snprintf(l, sizeof l, "SLUS-90001\t40\t5\t%s\n", at(S)); put("data/2wist/list/numbers.txt", l); data_open(); IS(A, 1, "game");

    // The same game stays one: copied to the other card, made smaller beside the old file or in its place, moved
    fresh(); game(A, 10, "SLUS-90001\n"); data_open(); IS(A, 1, "game"); game(S, 10, "SLUS-90001\n"); again(); IS(S, 1, "game");
    game("data/roms/ps2/A/game.chd", 7, "SLUS-90001\n"); again(); IS("data/roms/ps2/A/game.chd", 1, "game"); gone(A); gone(S); again(); IS("data/roms/ps2/A/game.chd", 1, "game");
    game("data/roms/ps2/A/game.chd", 6, "SLUS-90001\n"); again(); IS("data/roms/ps2/A/game.chd", 1, "game");
    // without a number: in the same folder, and when the old file has gone
    fresh(); game(A, 10, "-\n"); data_open(); IS(A, 1, "game"); game("data/roms/ps2/A/game.chd", 7, "-\n"); again(); IS("data/roms/ps2/A/game.chd", 1, "game");
    gone(A); gone("data/roms/ps2/A/game.chd"); game(B, 6, "-\n"); again(); IS(B, 1, "game");
    // without a number, side by side in two folders: two games
#define C "data/roms/ps2/C/game.iso"
    game(C, 30, "-\n"); again(); IS(C, 1, "game (2)"); again(); IS(C, 1, "game (2)"); IS(B, 1, "game");

    // The new name must not be one that somebody has, and its endings must fit into the 255 bytes of a file's name
    fresh(); game(A, 10, "-\n"); game(B, 20, "-\n"); game("data/roms/ps2/C/game (2).iso", 30, "-\n"); data_open(); IS(A, 1, "game"); IS(B, 1, "game (3)"); IS("data/roms/ps2/C/game (2).iso", 1, "game (2)");
    char far[2][400], ko[260] = ""; for (int i = 0; i < 80; i++) strcat(ko, "가"); for (int i = 0; i < 2; i++) { snprintf(far[i], sizeof far[i], "data/roms/ps2/%c/%s.iso", 'A' + i, ko); }
    fresh(); for (int i = 0; i < 2; i++) { game(far[i], 10 + i, "-\n"); } data_open(); IS(far[0], 1, ko); const char *n = name(far[1], 1); assert(strlen(n) == 198 + 4 && !strncmp(n, ko, 198) && !strcmp(n + 198, " (2)"));

    // No reader at all: nothing hangs, and different folders are still different games
    fresh(); game(A, 10, "SLUS-90001\n"); game(B, 20, "SLUS-90002\n"); setenv("TWIST_ID", "/nowhere", 1); data_open(); IS(A, 1, "game"); IS(B, 1, "game (2)");
    // The reader is there again: the names stay
    setenv("TWIST_ID", at("reader"), 1); again(); IS(A, 1, "game"); IS(B, 1, "game (2)"); data_close();
    assert(!chdir("/")); char rm[60]; snprintf(rm, sizeof rm, "rm -rf %s", temp); assert(!system(rm)); puts("names of the games' own files passed"); return 0;
}
