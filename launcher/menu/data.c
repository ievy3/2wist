// The player's files and games: finding them, their titles, numbers, covers and play times.
#define _GNU_SOURCE
#include "cover.h"
#include "gopts.h"
#include "menu_i.h"
#include "search.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

struct game *games; int n_games; static int cap_games;
char home[300], app[300], root[300];
int by_file, auto_covers, told_covers;
struct list favs, recents; static struct list titles, aliases, options, played;   // lines of the player's files, kept as they are
static struct list dropped;                                             // list/no-cover.txt: numbers whose cover the player has deleted
static struct list numbers;                                             // list/numbers.txt: number TAB size TAB date TAB path
static struct list names;                                               // list/names.txt: name TAB number TAB size TAB path, see game_key()

void list_add(struct list *l, const char *s) {
    if (l->n == l->cap) { int c = l->cap ? l->cap * 2 : 32; char **p = realloc(l->s, c * sizeof *p); if (!p) return; l->s = p; l->cap = c; }
    if ((l->s[l->n] = strdup(s))) l->n++;
}
void list_free(struct list *l) { for (int i = 0; i < l->n; i++) free(l->s[i]); free(l->s); *l = (struct list){0}; }
void list_drop(struct list *l, int i) { free(l->s[i]); memmove(l->s + i, l->s + i + 1, (--l->n - i) * sizeof *l->s); }
int list_find(const struct list *l, const char *s) { for (int i = 0; i < l->n; i++) if (!strcmp(l->s[i], s)) return i; return -1; }
void list_load(struct list *l, const char *name) {
    char p[400], b[4096]; list_free(l); snprintf(p, sizeof p, "%s/%s", home, name);
    FILE *f = fopen(p, "r"); if (!f) { l->bad = errno != ENOENT && errno != ENOTDIR; return; }
    for (int first = 1; fgets(b, sizeof b, f); first = 0) {
        char *s = first && !strncmp(b, "\xef\xbb\xbf", 3) ? b + 3 : b; s[strcspn(s, "\r\n")] = 0;
        if (*s) list_add(l, s);
    }
    l->bad = ferror(f) != 0; fclose(f);
}
// Written beside the old file and then put in its place, so that switching off in the middle never leaves half a file
int save_text(const char *path, const char *s, size_t n) {
    char t[1100]; snprintf(t, sizeof t, "%s.new", path);
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644), ok = fd >= 0;
    for (size_t o = 0; ok && o < n; ) { ssize_t w = write(fd, s + o, n - o); if (w <= 0) ok = 0; else o += w; }
    if (ok && fsync(fd)) ok = 0;
    if (fd >= 0) close(fd);
    if (ok && rename(t, path)) ok = 0;
    if (!ok) { unlink(t); fprintf(stderr, "2wist-menu: cannot write %s\n", path); return 0; }
    char *sl = strrchr(t, '/'); if (sl) { *sl = 0; fd = open(*t ? t : "/", O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (fd >= 0) { if (fsync(fd)) {} close(fd); } }
    return 1;
}
int list_save(const struct list *l, const char *name) {                 // a file that is there but could not be read is not written over
    size_t n = 0, o = 0; if (l->bad) return 0;
     for (int i = 0; i < l->n; i++) n += strlen(l->s[i]) + 1;
    char *b = malloc(n + 1), p[400]; if (!b) return 0;
    for (int i = 0; i < l->n; i++) { size_t k = strlen(l->s[i]); memcpy(b + o, l->s[i], k); o += k; b[o++] = '\n'; }
    snprintf(p, sizeof p, "%s/%s", home, name); int ok = save_text(p, b, n); free(b); return ok;
}

// What has changed is written by a process that sees everything as it is at this moment. One at a time; what changes meanwhile is written by the next one.
char menu_cfg[1200]; static int save_due, save_what, save_from = -1, save_lost; static pid_t save_pid;
static int save_now(int what) {                                         // returns what could not be written
    int bad = 0; char p[400];
    if (what & SAVE_FAVS && !list_save(&favs, "favorites.txt")) bad |= SAVE_FAVS;
    if (what & SAVE_RECENT && !list_save(&recents, "recent.txt")) bad |= SAVE_RECENT;
    if (what & SAVE_OPTIONS && !list_save(&options, "options.txt")) bad |= SAVE_OPTIONS;
    if (what & SAVE_NUMBERS) { snprintf(p, sizeof p, "%s/list", home); mkdir(p, 0755); if (!list_save(&numbers, "list/numbers.txt")) bad |= SAVE_NUMBERS; }
    if (what & SAVE_DROPPED) { snprintf(p, sizeof p, "%s/list", home); mkdir(p, 0755); if (!list_save(&dropped, "list/no-cover.txt")) bad |= SAVE_DROPPED; }
    if (what & SAVE_NAMES) { snprintf(p, sizeof p, "%s/list", home); mkdir(p, 0755); if (!list_save(&names, "list/names.txt")) bad |= SAVE_NAMES; }
    if (what & SAVE_CFG && *menu_cfg) { snprintf(p, sizeof p, "%s/menu.cfg", home); if (!save_text(p, menu_cfg, strlen(menu_cfg))) bad |= SAVE_CFG; }
    return bad;
}
static void save_ended(int bad) { if (bad & SAVE_CFG) *menu_cfg = 0; }  // so that it is tried again with the next change
static void save_reap(void) {
    int st = 0; close(save_from); save_from = -1; while (waitpid(save_pid, &st, 0) < 0 && errno == EINTR) {}
    save_pid = 0; if (WIFEXITED(st)) save_ended(WEXITSTATUS(st)); else if (++save_lost < 5) save_due |= save_what;      // killed: once more
}
static void save_start(void) {
    int p[2]; save_what = save_due; save_due = 0; if (pipe2(p, O_CLOEXEC)) { save_ended(save_now(save_what)); return; }
    save_pid = fork();
    if (!save_pid) { for (int i = 3; i < 256; i++) if (i != p[1]) close(i); _exit(save_now(save_what)); }      // its end of the pipe closes when it is done
    close(p[1]); if (save_pid < 0) { save_pid = 0; close(p[0]); save_ended(save_now(save_what)); return; }
    save_from = p[0]; fcntl(save_from, F_SETFL, O_NONBLOCK);
}
void save_later(int what) { save_due |= what; }
int saves_fd(void) { return save_from; }
void saves_step(void) {
    char c; if (save_pid && read(save_from, &c, 1) == 0) save_reap();
    if (save_due && !save_pid) save_start();
}
void saves_finish(void) { while (save_pid || save_due) { if (save_pid) save_reap(); if (save_due) save_start(); } }

int utf8_put(char *o, uint32_t c) {
    if (c < 0x80) { o[0] = c; return 1; }
    if (c < 0x800) { o[0] = 0xc0 | c >> 6; o[1] = 0x80 | (c & 63); return 2; }
    if (c < 0x10000) { o[0] = 0xe0 | c >> 12; o[1] = 0x80 | (c >> 6 & 63); o[2] = 0x80 | (c & 63); return 3; }
    o[0] = 0xf0 | c >> 18; o[1] = 0x80 | (c >> 12 & 63); o[2] = 0x80 | (c >> 6 & 63); o[3] = 0x80 | (c & 63); return 4;
}
// Clean text for the screen: broken letters marked, Korean written as single strokes (files copied from a Mac) joined into syllables
char *tidy(const char *s) {
    char *o = malloc(strlen(s) * 3 + 1); size_t n = 0; if (!o) return NULL;
    while (*s) {
        uint32_t c = utf8_next(&s);
        if (c >= 0x1100 && c <= 0x1112) {
            const char *p = s; uint32_t v = *p ? utf8_next(&p) : 0;
            if (v >= 0x1161 && v <= 0x1175) {
                c = 0xac00 + ((c - 0x1100) * 21 + (v - 0x1161)) * 28; s = p; v = *p ? utf8_next(&p) : 0;
                if (v >= 0x11a8 && v <= 0x11c2) { c += v - 0x11a7; s = p; }
            }
        }
        if (c < 32) c = ' ';
        n += utf8_put(o + n, c);
    }
    o[n] = 0; return o;
}
// Title from the file name: no ending, no (parts) or [parts], single spaces. A disc number stays: two discs must not look the same
static char *title_of(const char *file) {
    char *s = tidy(file), disc_no[24] = ""; if (!s) return NULL;
    char *dot = strrchr(s, '.'); if (dot && dot != s) *dot = 0;
    char *whole = strdup(s), *w = s; int depth = 0;
    for (char *p = s; *p; p++) {
        if (*p == '(' || *p == '[') {
            int no; if (!depth && (sscanf(p + 1, "%*1[Dd]is%*1[ckCK] %d", &no) == 1) && no > 0 && no < 10) snprintf(disc_no, sizeof disc_no, " (Disc %d)", no);
            depth++; continue;
        }
        if (*p == ')' || *p == ']') { if (depth) { depth--; continue; } }
        if (depth) continue;
        if (*p == ' ' && (w == s || w[-1] == ' ')) continue;
        *w++ = *p;
    }
    while (w > s && w[-1] == ' ') w--;
    *w = 0;
    if (!*s && whole) { free(s); return whole; }
    free(whole);
    if (*disc_no) { char *t = malloc(strlen(s) + sizeof disc_no); if (t) { sprintf(t, "%s%s", s, disc_no); free(s); s = t; } }
    return s;
}

static int by_title(const void *pa, const void *pb) {                   // letters without case, numbers by value
    const struct game *ga = pa, *gb = pb; const uint8_t *a = (const uint8_t *)ga->title, *b = (const uint8_t *)gb->title;
    while (*a && *b) {
        if (isdigit(*a) && isdigit(*b)) {
            while (*a == '0' && isdigit(a[1])) a++;
            while (*b == '0' && isdigit(b[1])) b++;
            int la = 0, lb = 0, d = 0;
            while (isdigit(a[la])) la++;
            while (isdigit(b[lb])) lb++;
            if (la != lb) return la - lb;
            if ((d = memcmp(a, b, la))) return d;
            a += la; b += lb; continue;
        }
        int x = tolower(*a), y = tolower(*b); if (x != y) return x - y;
        a++; b++;
    }
    if (*a || *b) return *a ? 1 : -1;
    return strcmp(ga->path, gb->path);
}

// ---------------------------------------------------------------- titles
// assets/titles.tsv: number TAB English title [TAB Korean title], sorted by number (titles.py makes it)
static const char *table; static size_t table_n;
static void table_open(void) {
    char p[400]; struct stat st; if (table) return;
    snprintf(p, sizeof p, "%s/assets/titles.tsv", app); int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return;
    if (!fstat(fd, &st) && st.st_size > 0) { void *m = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0); if (m != MAP_FAILED) { table = m; table_n = st.st_size; } }
    close(fd);
}
static char *disc_title(const char *number, int korean) {               // NULL = not in the table, or no Korean title
    size_t lo = 0, hi = table_n, k = strlen(number); if (!k || *number == '-') return NULL;
    while (lo < hi) {
        size_t m = (lo + hi) / 2; while (m > lo && table[m - 1] != '\n') m--;
        const char *l = table + m, *e = memchr(l, '\n', table_n - m); if (!e) e = table + table_n;
        int d = (size_t)(e - l) > k ? strncmp(l, number, k) : -1; if (!d && l[k] != '\t') d = 1;
        if (d < 0) { lo = e - table + 1; continue; }
        if (d > 0) { hi = m; continue; }
        const char *a = l + k + 1, *t = memchr(a, '\t', e - a), *b = t ? t : e; if (korean) { if (!t) return NULL; a = t + 1; b = e; }
        return b > a ? strndup(a, b - a) : NULL;
    }
    return NULL;
}
static int has_hangul(const char *s) { while (*s) { uint32_t c = utf8_next(&s); if ((c >= 0xac00 && c <= 0xd7a3) || (c >= 0x3131 && c <= 0x318e)) return 1; } return 0; }
// What is shown: a line in titles.txt, else the title of the disc, else the name of the file. A file named in Korean keeps its own
// name when the disc only has a foreign title (a patched disc), unless the program speaks English.
static void title_set(struct game *g) {
    char *own = title_of(g->file), *t = NULL, *ko = disc_title(g->number, 1), *en = disc_title(g->number, 0); size_t k = strlen(g->file);
    size_t plen=strlen(g->path);
    for (int i=0; i<aliases.n && !t; i++)
        if (!strncmp(aliases.s[i],g->path,plen) && aliases.s[i][plen]=='\t' && aliases.s[i][plen+1])
            t=tidy(aliases.s[i]+plen+1);
    for (int i = 0; i < titles.n && !t; i++) if (!strncmp(titles.s[i], g->file, k) && titles.s[i][k] == '\t' && titles.s[i][k + 1]) t = tidy(titles.s[i] + k + 1);
    if (!t && !by_file && own) {
        const char *d = language == KOREAN && ko ? ko : language == KOREAN && en && has_hangul(own) ? NULL : en ? en : ko, *no = d ? strstr(own, " (Disc ") : NULL;
        if (d && (!no || strcasestr(d, "disc"))) t = strdup(d); else if (d && asprintf(&t, "%s%s", d, no) < 0) t = NULL;
    }
    if (!t) t = own ? strdup(own) : NULL;
    if (t && strlen(t) > TITLE_MAX) { size_t e = TITLE_MAX; while (e && (t[e] & 0xc0) == 0x80) e--; t[e] = 0; }
    const char *all[4] = {t, own, ko, en};
    char *f = search_index(all, 4);
    if (t && f) { free(g->title); free(g->find); g->title = t; g->find = f; } else { free(t); free(f); }
    free(own); free(ko); free(en);
}
// Store overrides separately from titles.txt, which also accepts basename-only
// user entries. Never rename a ROM or change a save/option key.
int game_display_name(const struct game *game,const char *name) {
    if (!game || aliases.bad || !name || strlen(name)>TITLE_MAX ||
        strpbrk(name,"\r\n\t") || strpbrk(game->path,"\r\n\t")) return 0;
    struct list next={0};
    size_t n=strlen(game->path);
    for(int i=0;i<aliases.n;i++) {
        const char *s=aliases.s[i];
        if(!strncmp(s,game->path,n) && s[n]=='\t') continue;
        int before=next.n;
        list_add(&next,s);
        if(next.n==before) goto fail;
    }
    if(*name) {
        char row[1400];
        if(snprintf(row,sizeof row,"%s\t%s",game->path,name)>=(int)sizeof row) goto fail;
        int before=next.n;
        list_add(&next,row);
        if(next.n==before) goto fail;
    }
    if(!list_save(&next,"display-names.txt")) goto fail;
    list_free(&aliases); aliases=next;
    return 1;
fail:
    list_free(&next); return 0;
}

// Walk from the root without following links. Operate on one regular file,
// never on the parent directory, sidecars, memory cards or state files.
int game_delete_file(const struct game *game) {
    if(!game || !game->path || *game->path!='/' || strlen(game->path)>1000) return -1;
    char path[1024]; strcpy(path,game->path);
    char *name=strrchr(path,'/')+1;
    if(!*name || strcmp(name,game->file) || name==path+1) return -1;
    name[-1]=0;
    int dir=open("/",O_CLOEXEC|O_DIRECTORY|O_RDONLY);
    if(dir<0) return -1;
    char *p=path+1,*part;
    while((part=strsep(&p,"/"))) {
        if(!*part) continue;
        if(!strcmp(part,"..") || !strcmp(part,".")) { close(dir); return -1; }
        int fd=openat(dir,part,O_CLOEXEC|O_DIRECTORY|O_RDONLY|O_NOFOLLOW);
        close(dir); if(fd<0) return -1;
        dir=fd;
    }
    struct stat st; int result=-1;
    if(!fstatat(dir,name,&st,AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) &&
        st.st_dev==game->dev && st.st_ino==game->ino && (uint64_t)st.st_size==game->size &&
        st.st_mtime==game->time) {
        result=unlinkat(dir,name,0)==0;
        if(result && fsync(dir)) {}
    }
    close(dir);
    return result;
}
void game_titles(void) { for (int i = 0; i < n_games; i++) title_set(&games[i]); if (n_games) qsort(games, n_games, sizeof *games, by_title); }

// ---------------------------------------------------------------- settings and times of a single game
static void option_read(struct game *g) {                               // options.txt: path TAB skip=off TAB half=on
    size_t k = strlen(g->path);
    for (int i = 0; i < options.n; i++) if (!strncmp(options.s[i], g->path, k) && options.s[i][k] == '\t') { g->skip_off = strstr(options.s[i] + k, "\tskip=off") != NULL; g->half = strstr(options.s[i] + k, "\thalf=on") != NULL; }
}
void option_write(const struct game *g) {
    size_t k = strlen(g->path);
    for (int i = options.n - 1; i >= 0; i--) if (!strncmp(options.s[i], g->path, k) && options.s[i][k] == '\t') list_drop(&options, i);
    char *b = malloc(k + 40);
    if (b && (g->skip_off || g->half)) { sprintf(b, "%s%s%s", g->path, g->skip_off ? "\tskip=off" : "", g->half ? "\thalf=on" : ""); list_add(&options, b); }
    free(b); save_later(SAVE_OPTIONS);
}
static void played_read(struct game *g) {                               // played.txt: path TAB seconds TAB time of the last start
    size_t k = strlen(g->path); long long a, b;
    for (int i = 0; i < played.n; i++) if (!strncmp(played.s[i], g->path, k) && played.s[i][k] == '\t' && sscanf(played.s[i] + k, "\t%lld\t%lld", &a, &b) == 2) { g->has_time = 1; g->played = a > 0 ? a : 0; g->last = b; }
}
int played_add(const char *path, long seconds, double ago) {            // called beside a running game and at its end (main.c, --count)
    size_t k = strlen(path); long long a = 0, b; char *l; if (k > 1000 || strpbrk(path, "\t\r\n")) return 0;
    if (seconds < 0) seconds = 0;
    if (seconds > 7 * 86400) seconds = 7 * 86400;
    list_load(&played, "played.txt");
    for (int i = played.n - 1; i >= 0; i--) if (!strncmp(played.s[i], path, k) && played.s[i][k] == '\t') { if (sscanf(played.s[i] + k, "\t%lld\t%lld", &a, &b) < 1 || a < 0) a = 0; list_drop(&played, i); }
    if (asprintf(&l, "%s\t%lld\t%lld", path, a + seconds, (long long)time(NULL) - (long long)ago) < 0) return 0;
    list_add(&played, l); free(l); int ok = list_save(&played, "played.txt"); list_free(&played); return ok;
}

// ---------------------------------------------------------------- the numbers of the games, read by 2wist-id beside this program, one file after the other
// list/numbers.txt: a number, "-" = it has none, or "!2" = the reader broke down over this file, so far at two starts
enum { ID_TRIES = 5, ID_DEATHS = 3 };                                   // so many starts before a file counts as one without a number; so many breakdowns in a row before this run stops asking
static int ids_new, ids_off, id_deaths; static pid_t id_pid; static int id_to = -1, id_from = -1; static char id_path[1100], id_line[64]; static double id_end;
static struct list id_failed;                                           // the files it broke down over in this run: not again before the next start
int number_ok(const char *s) {
    if (!strcmp(s, "-")) return 1;
    for (int i = 0; i < 10; i++) if (i == 4 ? s[i] != '-' : i < 4 ? s[i] < 'A' || s[i] > 'Z' : s[i] < '0' || s[i] > '9') return 0;
    return !s[10];
}
static const char *number_path(const char *l) { for (int i = 0; i < 3 && l; i++) { l = strchr(l, '\t'); if (l) l++; } return l ? l : ""; }
static int by_path(const void *a, const void *b) { return strcmp(number_path(*(char *const *)a), number_path(*(char *const *)b)); }
static int number_line(const char *path) {                              // its place in numbers, -1 = none
    int lo = 0, hi = numbers.n - 1; while (lo <= hi) { int m = (lo + hi) / 2, d = strcmp(number_path(numbers.s[m]), path); if (!d) return m; if (d < 0) lo = m + 1; else hi = m - 1; }
    return -1;
}
static void number_read(struct game *g) {                               // the number ends up in a web address and in the name of a file: anything that does not look like one is read again
    int i = number_line(g->path); long long size, t; char no[12]; if (i < 0 || sscanf(numbers.s[i], "%11[^\t]\t%lld\t%lld", no, &size, &t) != 3 || (uint64_t)size != g->size || t != g->time) return;
    if (*no == '!') g->failed = no[1] >= '1' && no[1] < '0' + ID_TRIES ? no[1] - '0' : 1; else if (number_ok(no)) memcpy(g->number, no, sizeof no);
}
static void numbers_note(void) {                                        // the lines of numbers.txt as they shall be now
    if (!ids_new) return;
    ids_new = 0; struct list o = {0}; char *l, no[12], *here = calloc(numbers.n + 1, 1); if (!here) return;
    for (int i = 0; i < n_games; i++) {
        const char *p = games[i].path; int k = number_line(p); if (k < 0) continue;
        while (k > 0 && !strcmp(number_path(numbers.s[k - 1]), p)) k--; // a damaged file may name a game more than once
        for (; k < numbers.n && !strcmp(number_path(numbers.s[k]), p); k++) here[k] = 1;
    }
    for (int i = 0; i < numbers.n && o.n < 5000; i++) if (!here[i] && *number_path(numbers.s[i])) list_add(&o, numbers.s[i]);         // games on a card that is not in now keep their line
    for (int i = 0; i < n_games; i++) {
        const struct game *g = &games[i]; if (*g->number) memcpy(no, g->number, sizeof no); else if (g->failed) snprintf(no, sizeof no, "!%d", g->failed); else continue;
        if (asprintf(&l, "%s\t%llu\t%lld\t%s", no, (unsigned long long)g->size, (long long)g->time, g->path) > 0) { list_add(&o, l); free(l); }
    }
    free(here); list_free(&numbers); numbers = o; if (numbers.n) qsort(numbers.s, numbers.n, sizeof *numbers.s, by_path);
    save_later(SAVE_NUMBERS);
}
static int id_end_now(void) {                                           // returns how it ended
    int st = 0; if (id_to >= 0) close(id_to);
    if (id_from >= 0) close(id_from);
    id_to = id_from = -1; *id_path = *id_line = 0; id_end = 0;
    if (id_pid > 0) { kill(id_pid, SIGKILL); while (waitpid(id_pid, &st, 0) < 0 && errno == EINTR) {} }
    id_pid = 0; return st;
}
static int id_start(void) {
    int in[2], out[2]; char p[400]; const char *own = getenv("TWIST_ID"); snprintf(p, sizeof p, "%s/2wist-id", app); if (own && *own) snprintf(p, sizeof p, "%s", own);
    if (access(p, X_OK)) return 0;
    if (pipe2(in, O_CLOEXEC)) return 0;
    if (pipe2(out, O_CLOEXEC)) { close(in[0]); close(in[1]); return 0; }
    if (!(id_pid = fork())) {
        prctl(PR_SET_PDEATHSIG, SIGKILL); signal(SIGINT, SIG_IGN); signal(SIGUSR1, SIG_IGN); signal(SIGPIPE, SIG_DFL); dup2(in[0], 0); dup2(out[1], 1); execl(p, "2wist-id", (char *)NULL); _exit(127);
    }
    close(in[0]); close(out[1]); id_to = in[1]; id_from = out[0]; fcntl(id_from, F_SETFL, O_NONBLOCK); if (id_pid < 0) { id_pid = 0; id_end_now(); return 0; }
    return 1;
}
static int id_ask(const char *path) {
    size_t n = strlen(path); if (id_from < 0 && !id_start()) return 0;
    snprintf(id_path, sizeof id_path, "%s\n", path); id_end = now_s + 30; if (write(id_to, id_path, n + 1) != (ssize_t)(n + 1)) { id_end_now(); return 0; }
    id_path[n] = 0; return 1;
}
int ids_fd(void) { return id_from; }
int ids_busy(void) { return *id_path != 0; }
double ids_deadline(void) { return *id_path ? id_end : 0; }
int ids_step(int near) {
    if (*id_path) return 1;
    for (int d = 0; d < n_games && !ids_off; d++) for (int k = -1; k < 2 && !ids_off; k += 2) {
        int i = near + d * k; if (i < 0 || i >= n_games || games[i].asked || *games[i].number || (!d && k > 0)) continue;
        games[i].asked = 1; if (id_ask(games[i].path) || id_ask(games[i].path)) return 1;           // the second time with a new one, if the old one has gone away
        ids_off = 1;
    }
    id_end_now(); numbers_note(); return 0;
}
int ids_read(void) {
    char b[64]; int hit = -1, of = -1; ssize_t n = read(id_from, b, sizeof b); size_t l = strlen(id_line);
    if (n < 0 && (errno == EAGAIN || errno == EINTR) && now_s < id_end) return -1;
    for (int i = 0; i < n_games && of < 0; i++) if (!strcmp(games[i].path, id_path)) of = i;
    if (n <= 0) {                                                       // it broke down over this file, or takes for ever
        if (WIFEXITED(id_end_now())) { ids_off = 1; return -1; }        // no: it ended by itself, so it does not work at all here, and that is not the game's fault
        if (++id_deaths >= ID_DEATHS) ids_off = 1;                      // perhaps there is no memory
        if (of >= 0) { ids_new = 1; list_add(&id_failed, games[of].path); if (++games[of].failed >= ID_TRIES) strcpy(games[of].number, "-"); }
        return -1;
    }
    for (ssize_t i = 0; i < n && l + 1 < sizeof id_line; i++) { id_line[l++] = b[i]; id_line[l] = 0; }
    char *e = strchr(id_line, '\n'); if (!e) return -1;
    *e = 0; id_deaths = 0;
    if (of >= 0 && number_ok(id_line)) { ids_new = 1; strcpy(games[of].number, id_line); hit = of; if (*id_line != '-') title_set(&games[of]); }        // "?" = cannot be read now: asked again at the next start
    *id_path = *id_line = 0; return hit;
}
void ids_stop(void) { id_end_now(); numbers_note(); }
static int number_wait(struct game *g) {                                // its number now, before anything else; 1 = it is known
    if (strcmp(id_path, g->path)) {
        if (ids_off || g->asked) return 0;
        for (int i = 0; i < n_games; i++) if (*id_path && !strcmp(games[i].path, id_path)) games[i].asked = 0;       // its turn comes again
        id_end_now(); g->asked = 1; if (!id_ask(g->path)) return 0;
    }
    struct pollfd p = {.events = POLLIN}; while (*id_path && (p.fd = id_from, poll(&p, 1, 3000) > 0)) ids_read();
    if (*id_path) id_end_now();
    return *g->number != 0;
}

// ---------------------------------------------------------------- the name of a game's own files
// It is the name of the game's file without folder and ending, as it always was. But two games in different folders, or on two cards that take
// turns, may have the same one: the first keeps it, the other gets a name of its own. list/names.txt notes who has which name, so that it stays
// when a card is out, a game moves or its file is made smaller. A game with the same number is the same game, wherever it is.
struct owner { char name[300], no[12]; unsigned long long size; const char *path; };
static int owner_read(const char *l, struct owner *o) {
    int at = 0; if (sscanf(l, "%299[^\t]\t%11[^\t]\t%llu%n", o->name, o->no, &o->size, &at) != 3 || !at || l[at] != '\t') return 0;
    o->path = l + at + 1; return *o->path == '/';
}
static int number_known(const char *s) { return number_ok(s) && *s != '-'; }
static int owner_is(struct owner *o, struct game *g, int sure) {        // 0 = another game; the more, the surer that it is this one
    int here = !strcmp(o->path, g->path); struct game *t = NULL; for (int i = 0; i < n_games && !here; i++) if (!strcmp(games[i].path, o->path)) t = &games[i];
    if (t && t->size == o->size && !number_known(o->no)) { if (sure && !*t->number) number_wait(t); memcpy(o->no, t->number, sizeof o->no); }
    if (number_ok(o->no) && number_ok(g->number) && strcmp(o->no, g->number)) return 0;      // one that has no number is not the one that has one, either
    int both = number_known(o->no) && number_known(g->number);
    if (o->size == g->size) return here ? 5 : 4;
    if (here || both) return 3;
    size_t d = strrchr(o->path, '/') - o->path + 1;                     // no numbers: it has gone, so it was moved or made into another format, or it lies beside it in another format
    return !t || (!strncmp(o->path, g->path, d) && !strchr(g->path + d, '/'));
}
static void owner_note(struct game *g, const char *name) {
    char *l, no[12] = "?"; struct owner o; if (*g->number) memcpy(no, g->number, sizeof no);
    for (int i = 0; i < names.n && !*g->number; i++) if (owner_read(names.s[i], &o) && !strcmp(o.path, g->path) && o.size == g->size && number_ok(o.no)) memcpy(no, o.no, sizeof no);      // not to be read this time, but known
    if (asprintf(&l, "%s\t%s\t%llu\t%s", name, no, (unsigned long long)g->size, g->path) < 0) return;
    for (int i = names.n - 1; i >= 0; i--) {
        if (!owner_read(names.s[i], &o) || strcmp(o.path, g->path) || !owner_is(&o, g, 0) || (o.size != g->size && (!number_known(o.no) || !number_known(g->number)))) continue;       // the last: perhaps a game on another card
        if (!strcmp(names.s[i], l)) { free(l); return; }
        list_drop(&names, i);
    }
    list_add(&names, l); free(l); save_later(SAVE_NAMES);
}
static int base_is(const char *path, const char *base) { char b[300]; gopt_game_name(path, b, sizeof b); return !strcmp(b, base); }
static int name_used(const char *name) {
    struct owner o; for (int i = 0; i < names.n; i++) if (owner_read(names.s[i], &o) && !strcmp(o.name, name)) return 1;
    for (int i = 0; i < n_games; i++) if (base_is(games[i].path, name)) return 1;
    return 0;
}
void game_key(struct game *g, int sure, char *o, size_t n) {
    static char away_path[1100]; static struct game away;
    char base[300], name[340]; struct owner r, own = {0}; struct game *first; int best, used, is, noted = 0; gopt_game_name(g->path, base, sizeof base);
    if (sure && !*g->number) number_wait(g);
    best = used = 0; first = NULL; int64_t last = g->last;
    for (int i = 0; i < names.n; i++) {
        if (!owner_read(names.s[i], &r)) continue;
        noted |= !strcmp(r.path, g->path); used |= !strcmp(r.name, base); if (base_is(r.path, base) && (is = owner_is(&r, g, sure)) > best) { best = is; own = r; }
    }
    for (int i = 0; best == 1 && i < names.n; i++) if (owner_read(names.s[i], &r) && !strcmp(r.name, own.name) && !owner_is(&r, g, sure)) best = 0;       // it only might be this one, and another game that is here has the name
    // Nobody has been noted, but different games have shared the name until now: it stays with the one that was started last
    for (int i = 0; i < n_games && !best && !used; i++) {
        struct game *t = &games[i]; if (t == g || !base_is(t->path, base)) continue;
        r = (struct owner){.size = t->size, .path = t->path}; memcpy(r.no, t->number, sizeof r.no);
        if (owner_is(&r, g, sure)) { if (t->last > last) last = t->last; } else if (!first || t->last > first->last) first = t;
    }
    for (int i = 0; i < played.n && !best && !used; i++) {              // its card may be out: played.txt knows when it was started, numbers.txt what it is
        char q[1100]; long long secs, when, size; int k = strcspn(played.s[i], "\t"), here = 0; if (k >= (int)sizeof q || sscanf(played.s[i] + k, "\t%lld\t%lld", &secs, &when) != 2) continue;
        memcpy(q, played.s[i], k); q[k] = 0; for (int j = 0; j < n_games; j++) here |= !strcmp(games[j].path, q);
        if (here || *q != '/' || !base_is(q, base)) continue;
        r = (struct owner){.path = q}; if ((k = number_line(q)) >= 0 && sscanf(numbers.s[k], "%11[^\t]\t%lld", r.no, &size) == 2) r.size = size;
        if (owner_is(&r, g, sure)) { if (when > last) last = when; }
        else if (!first || when > first->last) { away = (struct game){.path = strcpy(away_path, q), .size = r.size, .last = when}; if (number_ok(r.no)) memcpy(away.number, r.no, sizeof away.number); first = &away; }
    }
    if (first && (last > first->last || (last == first->last && strcmp(g->path, first->path) < 0))) first = NULL;
    if (best) snprintf(name, sizeof name, "%s", own.name);
    else if (!used && !first) snprintf(name, sizeof name, "%s", base);
    else {
        int k = strlen(base), i = number_known(g->number) ? 1 : 2; if (k > 200) for (k = 200; k > 0 && (base[k] & 0xc0) == 0x80; ) k--;       // the endings must fit, too
        do { if (i == 1) snprintf(name, sizeof name, "%.*s [%s]", k, base, g->number); else snprintf(name, sizeof name, "%.*s (%d)", k, base, i); i++; } while (name_used(name));
    }
    snprintf(o, n, "%s", name); if (!sure) return;
    if (first) owner_note(first, base);
    if (!best && !noted && g->has_time && strcmp(name, base)) {         // played before anybody was noted: the settings under the old name were its own as well
        static struct gfile f; char p[700]; snprintf(p, sizeof p, "%s/options/%s.cfg", home, base); gfile_load(&f, p);
        snprintf(p, sizeof p, "%s/options/%s.cfg", home, name); if (f.n && access(p, F_OK)) gfile_save(&f, p);
    }
    owner_note(g, name);
}

// ---------------------------------------------------------------- covers in the player's folders: covers/ first, then covers/got/
static struct list own_covers, got_covers, bad_covers, missing;    // own, got: file names; missing: number TAB when it was asked for
static int by_name(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void names_in(const char *dir, struct list *l) {
    DIR *d = opendir(dir); struct dirent *e; list_free(l); if (!d) return;
    while ((e = readdir(d))) { const char *x = strrchr(e->d_name, '.'); if (x && x - e->d_name == 10 && e->d_name[4] == '-' && (!strcasecmp(x, ".jpg") || !strcasecmp(x, ".png"))) list_add(l, e->d_name); }
    closedir(d); if (l->n) qsort(l->s, l->n, sizeof *l->s, by_name);
}
void covers_list(void) {
    char p[400]; snprintf(p, sizeof p, "%s/covers", home); names_in(p, &own_covers); snprintf(p, sizeof p, "%s/covers/got", home); names_in(p, &got_covers); list_load(&missing, "list/missing.txt");
}
static const char *name_find(const struct list *l, const char *name) {
    int lo = 0, hi = l->n - 1; while (lo <= hi) { int m = (lo + hi) / 2, d = strcasecmp(l->s[m], name); if (!d) return l->s[m]; if (d < 0) lo = m + 1; else hi = m - 1; }
    return NULL;
}
const char *cover_path(const struct game *g, char *o, size_t n) {
    static const char *const ends[3] = {".png", ".jpg", ".jpg"}; char name[24]; *o = 0; if (strlen(g->number) != 10) return o;
    for (int i = 0; i < 3; i++) {
        snprintf(name, sizeof name, "%s%s", g->number, ends[i]); const char *f = name_find(i < 2 ? &own_covers : &got_covers, name); if (!f) continue;
        snprintf(o, n, "%s/covers/%s%s", home, i < 2 ? "" : "got/", f); if (list_find(&bad_covers, o) < 0) return o;
    }
    *o = 0; return o;
}
int cover_got(const char *path) { char p[400]; int n = snprintf(p, sizeof p, "%s/covers/got/", home); return !strncmp(path, p, n); }
int cover_dropped(const char *number) { return list_find(&dropped, number) >= 0; }
int cover_delete(const struct game *g, const char *path) {
    char p[COVER_PATH]; struct stat st; if (!*path || strcmp(cover_path(g, p, sizeof p), path)) return -1;
    if (lstat(path, &st) || !S_ISREG(st.st_mode)) return -1;
    if (unlink(path)) return 0;
    char *name = strrchr(p, '/'); *name = 0; int fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (fd >= 0) { if (fsync(fd)) {} close(fd); }
    struct list *l = cover_got(path) ? &got_covers : &own_covers; int i = list_find(l, name + 1); if (i >= 0) list_drop(l, i);
    if (!*cover_path(g, p, sizeof p) && !cover_dropped(g->number)) { list_add(&dropped, g->number); save_later(SAVE_DROPPED); }
    return 1;
}
void cover_bad(const char *path) { if (list_find(&bad_covers, path) < 0) list_add(&bad_covers, path); }
void cover_add(const char *number) {
    char f[24], p[400]; snprintf(f, sizeof f, "%s.jpg", number); snprintf(p, sizeof p, "%s/covers/got/%s", home, f); int i = list_find(&bad_covers, p); if (i >= 0) list_drop(&bad_covers, i);
    if (!name_find(&got_covers, f)) { list_add(&got_covers, f); qsort(got_covers.s, got_covers.n, sizeof *got_covers.s, by_name); }
    if ((i = list_find(&dropped, number)) >= 0) { list_drop(&dropped, i); save_later(SAVE_DROPPED); }      // asked for again
}
int cover_missing(const struct game *g) {
    char p[COVER_PATH]; long long t; time_t n = time(NULL); if (strlen(g->number) != 10 || *cover_path(g, p, sizeof p)) return 0;
    for (int i = 0; i < missing.n; i++) if (!strncmp(missing.s[i], g->number, 10) && sscanf(missing.s[i] + 10, " %lld", &t) == 1 && n >= t && n - t < 7 * 86400) return 0;     // the site did not have it this week
    return 1;
}
void cover_none(const char *number) {
    char l[60]; for (int i = missing.n - 1; i >= 0; i--) if (!strncmp(missing.s[i], number, 10)) list_drop(&missing, i);
    snprintf(l, sizeof l, "%s\t%lld", number, (long long)time(NULL)); list_add(&missing, l);
}
void cover_none_save(const char *number) { char p[400]; cover_none(number); snprintf(p, sizeof p, "%s/list", home); mkdir(p, 0755); list_save(&missing, "list/missing.txt"); }

// ---------------------------------------------------------------- finding the games
static void game_add(const char *dir, const char *file, const struct stat *st) {
    static const char *const types[] = {"CHD", "ISO", "CSO", "BIN", "IMG"};
    const char *dot = strrchr(file, '.'), *type = NULL, *p;
    for (int i = 0; dot && i < 5; i++) if (!strcasecmp(dot + 1, types[i])) type = types[i];
    if (!type) return;
    int raw = !strcmp(type, "BIN") || !strcmp(type, "IMG"), track;
    if (raw && st->st_size < 10 << 20) return;                          // console ROMs, not games
    if (raw && (p = strcasestr(file, "(track ")) && sscanf(p + 7, "%d", &track) == 1 && track > 1) return;    // music of a game that is already there
    for (p = file; *p; p++) if ((uint8_t)*p < 32) return;               // the choice is passed on as one line of text
    for (int i = 0; i < n_games; i++) if (games[i].ino == st->st_ino && games[i].dev == st->st_dev && !strcmp(games[i].file, file)) return;
    if (n_games == cap_games) { int c = cap_games ? cap_games * 2 : 64; void *q = realloc(games, c * sizeof *games); if (!q) return; games = q; cap_games = c; }
    struct game g = {.type = type, .size = st->st_size, .time = st->st_mtime, .dev = st->st_dev, .ino = st->st_ino};
    if (asprintf(&g.path, "%s/%s", dir, file) < 0) return;
    if (strlen(g.path) > 1000) { free(g.path); return; }
    g.asked = list_find(&id_failed, g.path) >= 0; g.file = strrchr(g.path, '/') + 1;
    const char *d = dir; size_t rl = strlen(root);                      // shown without the mount points: /data/roms/x -> /roms/x, /run/sd2/x -> /sd2/x
    if (rl && !strncmp(d, root, rl)) d += rl;
    if (!strncmp(d, "/data/", 6)) d += 5; else if (!strncmp(d, "/run/", 5)) d += 4;
    g.folder = tidy(d); number_read(&g); title_set(&g);
    if (!g.title || !g.folder || !g.find) { free(g.path); free(g.title); free(g.folder); free(g.find); return; }
    g.fav = list_find(&favs, g.path) >= 0; option_read(&g); played_read(&g);
    games[n_games++] = g;
}
static void scan(const char *dir, int depth, int inside) {              // inside = this is a game folder; otherwise look for folders named "ps2"
    DIR *d = opendir(dir); struct dirent *e; struct list half = {0}; int first = n_games; if (!d) return;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (!inside && e->d_type != DT_DIR && e->d_type != DT_LNK && e->d_type != DT_UNKNOWN) continue;
        const char *dot = strrchr(e->d_name, '.'); if (inside && dot && !strcmp(dot, ".half")) { list_add(&half, e->d_name); continue; }
        char p[1100]; struct stat st;
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p || stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth > 0 && strcasecmp(e->d_name, "bios")) scan(p, depth - 1, inside || !strcasecmp(e->d_name, "ps2")); }
        else if (inside && S_ISREG(st.st_mode)) game_add(dir, e->d_name, &st);
    }
    closedir(d);
    // <game>.half beside a game, with or without the game's own ending. The names come from the folder just read: asking the card for
    // each of them would make it read the whole folder again every time.
    size_t dn = strlen(dir);
    for (int i = first; half.n && i < n_games; i++) {
        if (strncmp(games[i].path, dir, dn) || games[i].file != games[i].path + dn + 1) continue;      // from a folder below this one
        const char *f = games[i].file, *dot = strrchr(f, '.'); size_t full = strlen(f), bare = dot - f;
        for (int k = 0; k < half.n; k++) { size_t n = strlen(half.s[k]) - 5; if ((n == full || n == bare) && !strncmp(half.s[k], f, n)) games[i].can_half = 1; }
    }
    list_free(&half);
}
static void games_free(void) { for (int i = 0; i < n_games; i++) { free(games[i].path); free(games[i].title); free(games[i].folder); free(games[i].find); } free(games); games = NULL; n_games = cap_games = 0; }
void games_scan(void) {
    static const char *const roots[] = {"/data/roms", "/run/sd2/roms"};
    char p[1100]; struct list extra = {0};
    games_free(); list_load(&titles, "titles.txt"); list_load(&aliases,"display-names.txt");
    for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s%s", root, roots[i]); scan(p, 4, 0); }
    snprintf(p, sizeof p, "%s/data/ps2-dev/games", root); scan(p, 3, 1);
    list_load(&extra, "folders.txt");
    for (int i = 0; i < extra.n; i++) if (extra.s[i][0] == '/') { size_t k = strlen(extra.s[i]); while (k > 1 && extra.s[i][k - 1] == '/') extra.s[i][--k] = 0; snprintf(p, sizeof p, "%s%s", root, extra.s[i]); scan(p, 3, 1); }
    list_free(&extra);
    if (n_games) qsort(games, n_games, sizeof *games, by_title);
}
void data_open(void) {
    table_open(); list_load(&favs, "favorites.txt"); list_load(&recents, "recent.txt"); list_load(&options, "options.txt"); list_load(&played, "played.txt"); list_load(&numbers, "list/numbers.txt"); list_load(&dropped, "list/no-cover.txt"); list_load(&names, "list/names.txt");
    if (numbers.n) qsort(numbers.s, numbers.n, sizeof *numbers.s, by_path);
    covers_list(); games_scan();
}
void data_close(void) {
    ids_stop(); saves_finish(); games_free(); struct list *all[] = {&favs, &recents, &titles, &aliases, &options, &played, &numbers, &id_failed, &own_covers, &got_covers, &bad_covers, &missing, &dropped, &names};
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) list_free(all[i]);
    if (table) munmap((void *)(uintptr_t)table, table_n);
    table = NULL; table_n = 0; ids_off = id_deaths = 0;
}
