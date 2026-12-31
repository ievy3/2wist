// What the parts of the game list share with each other: menu.c (keys, lower panel), upper.c, data.c, fetch.c, cover.c.
#ifndef TWIST_MENU_I_H
#define TWIST_MENU_I_H
#include "menu.h"
#include <sys/types.h>
#include <time.h>

struct theme {
    const char *name; int light, label;                                 // label = W_...
    uint32_t bg, text, muted, accent, underline;
    uint32_t sel, sel_text, sel_hole, strip;                            // chosen row; strip = mark at its left end, 0 = none
    uint32_t icon, divider, orbit, dot, dot_rim;                        // dot_rim 0 = none
    uint32_t l_top, l_info, l_tabs, l_first, l_row, l_help;             // lines
};
enum { THEMES = 3 };
extern const struct theme themes[THEMES];
extern int theme;
#define T (&themes[theme])

// ---------------------------------------------------------------- words (words.c)
#include "ui_lang.h"
enum word { W_LIBRARY, W_RECENT, W_FAVORITES, W_GAMES, W_GAME, W_PLAY, W_BACK, W_SETTINGS, W_FAVORITE, W_CHANGE, W_TYPE, W_DELETE, W_DONE, W_GET, W_STOP, W_CANCEL,
    W_THEME, W_LANGUAGE, W_LANGUAGE_NAME, W_SOUND, W_VIEW, W_AS_LIST, W_AS_COVERS, W_TITLES, W_BY_DISC, W_BY_FILE, W_COVERS, W_AUTO, W_SKIP, W_HALF, W_ON, W_OFF, W_WHEN_SLOW, W_NAVY, W_LIGHT, W_BLACK,
    W_PLAYED, W_LAST, W_NEVER, W_TODAY, W_YESTERDAY, W_DAYS, W_HM, W_H, W_M, W_NO_TIME, W_UNDER_MIN,
    W_NO_MATCH, W_NO_RECENT, W_NO_RECENT2, W_NO_FAV, W_NO_FAV2, W_NO_GAMES, W_NO_GAMES2,
    W_MISSING, W_ALL_THERE, W_READING, W_GETTING, W_GOT, W_GOT_SOME, W_GOT_NONE, W_NO_NET, W_NO_CURL, W_NO_ROOM, W_ASK1, W_ASK2, W_ASK3, W_ASK4,
    W_GAME_SET, W_OPEN, W_THIS_GAME, W_ALL_GAMES, W_EDIT_ALL, W_EDIT_GAME, W_FOLLOW,
    W_SEARCH_HINT, W_CLEAR_SEARCH, W_TRY_AGAIN, W_REMOVE_FAV, W_EDIT_QUERY, W_RESET_QUERY, W_APPLIES, W_SYSTEM_LANG, W_MANAGE, W_SAVE_NAME, W_CHECK, W_UPDATE, W_INSTALL, W_RESTORE, WORDS };
const char *say(enum word w);
const char *ui_language_name(int id);

// ---------------------------------------------------------------- the player's files and games (data.c)
enum { TITLE_MAX = 300 };                                              // bytes; what is longer can only come from a broken titles.txt
struct list { char **s; int n, cap, bad; };                             // bad = the file is there but could not be read
struct game {
    char *path, *title, *find; const char *file, *type; char *folder; uint64_t size; dev_t dev; ino_t ino; int64_t time;
    int fav, skip_off, half, can_half, has_time; int64_t played, last;  // seconds, and the time of the last start; has_time = there is a note about it
    char number[12]; int asked, failed;                                 // SLUS-20071, "-" = none, "" = not known yet; asked = this run has tried; failed = at how many starts the reader broke down over this file
};
extern struct game *games; extern int n_games;
extern struct list favs, recents;
extern char home[300], app[300], root[300];
extern int by_file, auto_covers, told_covers;                           // settings: titles by file name, fetch by itself, the notice was shown
enum { RECENT_MAX = 30 };
void list_add(struct list *l, const char *s);
void list_free(struct list *l);
void list_drop(struct list *l, int i);
int list_find(const struct list *l, const char *s);
void list_load(struct list *l, const char *name);                       // name inside home
int list_save(const struct list *l, const char *name);
int save_text(const char *path, const char *s, size_t n);
// A memory card can take its time, and neither the keys nor a moving picture may wait for it: a process of its own writes the files.
enum { SAVE_FAVS = 1, SAVE_RECENT = 2, SAVE_OPTIONS = 4, SAVE_NUMBERS = 8, SAVE_CFG = 16, SAVE_DROPPED = 32, SAVE_NAMES = 64 };
void save_later(int what);                                              // SAVE_...: these have changed; written with the next saves_step()
void saves_step(void);                                                  // once in every round of the main loop
int saves_fd(void);                                                     // becomes readable when the process is done; -1 = none
void saves_finish(void);                                                // wait until everything is written
extern char menu_cfg[1200];                                             // what menu.cfg shall say; empty again when it could not be written
int utf8_put(char *o, uint32_t c);
char *tidy(const char *s);
void data_open(void);
void data_close(void);
void games_scan(void);
int game_display_name(const struct game *game,const char *name);
int game_delete_file(const struct game *game);
void game_titles(void);                                                 // after a change of language or of the title setting
void option_write(const struct game *g);
void game_key(struct game *g, int sure, char *o, size_t n);             // the name of its own files, options/<name>.cfg and save/<name>.state. sure = they are about to be used: note who has the name
int ids_step(int near);                                                 // read the next unknown number, the ones around place near first; 1 = busy
int ids_fd(void);
int ids_read(void);                                                     // an answer has come: the game that got its number, -1 = none
double ids_deadline(void);
void ids_stop(void);
int ids_busy(void);

// Covers in the folders of the player
const char *cover_path(const struct game *g, char *o, size_t n);        // "" = none
void covers_list(void);                                                 // look into the folders
void cover_add(const char *number);                                     // a new one in got/
void cover_bad(const char *path);                                       // never try this file again in this run
void cover_none(const char *number);                                    // the site does not have it (only noted: the process that fetches has written it down)
void cover_none_save(const char *number);                               // for that process
int number_ok(const char *s);                                           // SLUS-20071 or "-", nothing else
int cover_missing(const struct game *g);                                // 1 = worth fetching
int cover_got(const char *path);                                        // 1 = from the net, 0 = the player has put it there
int cover_delete(const struct game *g, const char *path);               // the cover this game shows, if it still is the one at path. 1 = gone, 0 = could not, -1 = it is another one now
int cover_dropped(const char *number);                                  // 1 = the player has deleted it: only fetched again when asked for

// ---------------------------------------------------------------- covers from the net (fetch.c)
enum { FETCH_OFF, FETCH_BUSY, FETCH_DONE, FETCH_NO_NET, FETCH_NO_CURL, FETCH_NO_ROOM };
extern int fetch_state, fetch_all, fetch_n, fetch_got;                  // how many to fetch, tried, and received
int fetch_start(int automatic);                                         // everything missing, but by itself nothing that was deleted; 0 = nothing to do
void fetch_stop(void);
int fetch_fd(void);
int fetch_read(void);                                                   // 1 = something changed

// ---------------------------------------------------------------- updates of 2wist (update.c, update_page.c, update.py)
enum update_state { UPDATE_OFF, UPDATE_CHECK, UPDATE_FOUND, UPDATE_CURRENT, UPDATE_GET, UPDATE_VERIFY, UPDATE_INSTALL, UPDATE_RESTART, UPDATE_ERROR };
extern struct update {
    enum update_state state; int percent, quiet, back, undone;          // quiet = the check came by itself; back = the older version is being restored; undone = a new version did not start
    char now[24], old[24], tag[24], size[24], sha[72], why[24];         // versions without v, the tag with it; empty = none
} update;
void update_open(void);
int update_busy(void);
int update_check(int automatic);                                        // asks GitHub, never installs
int update_install(void);
int update_restore(void);
void update_stop(void);                                                 // what has been downloaded stays and is gone on with next time
int update_fd(void);
int update_read(void);                                                  // 1 = something changed
void update_seen(void);
const char *update_error(void);
void update_top(canvas *c, int row, int restore);
void update_progress(canvas *c);

// ---------------------------------------------------------------- the upper panel (upper.c)
struct game *chosen(void);
int resume_begin(const char *name);
void resume_clear(void);
int resume_slot(void);
int resume_preview(void);
int resume_moving(void);
void resume_move(int by);
void resume_mode(int standard);
enum key resume_touch(float x,float y,float dx);
void resume_top(canvas *c);
void resume_bottom(canvas *c,int playing);
void bios_top(canvas *c, int state, const char *name, const char *game);      // the page that asks for a BIOS (bios_page.c); state = BIOS_... of bios.h
void bios_bottom(canvas *c, int state, const char *name, const char *game);
const char *neighbour(int by);                                          // the cover of the game above or below, "" = none
const char *empty_text(int line);
extern double now_s;                                                    // the time of this round of the main loop
void upper_open(void);
void upper_close(void);
void upper_change(int at_once);                                         // another game, theme or cover; at_once = without a fade
int menu_guide(canvas *c);
void upper_words(void);                                                 // only words changed
void upper_status(int hour, int minute, int battery, int wifi);
int upper_tick(double *wake);                                           // 1 = needs drawing
void upper_play(void);                                                  // the disc leaves the case
int upper_playing(void);                                                // 1 = running, 2 = over
void upper_draw(canvas *c);
void upper_lines(canvas *c);                                            // logo and the two lines
void upper_answer(void);
void upper_again(void);
void upper_bench(canvas *c, void (*lap)(const char *));
#endif
