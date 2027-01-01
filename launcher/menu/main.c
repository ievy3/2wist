// 2wist-menu: the game list on the two panels of a handheld (plain DRM/KMS, evdev).
//   2wist-menu <file for the choice>        exit code 10 = play what the file says, 0 = back to the system menu, 2 = no panel
//   2wist-menu --count <game>               beside a running game: adds to its play time every ten minutes and when it is told to stop (SIGTERM)
// During handoff the menu animates both panels, then execs a small play-time counter.
// Panels, planes, input devices and the way the panels are given back are the same as in ../2wist.c.
// It draws only when something changed and sleeps in poll() the rest of the time. After some minutes without a key both panels are
// switched off (the system's own dimming waits while a program like this one runs); any key, a tap or opening the lid brings them back.
// Environment: TWIST_HOME (/data/2wist)  TWIST_MENU_APP (folder with assets/ and fonts/, default: beside the program)
//              TWIST_IDLE (seconds until the panels go off, 180; 0 = never)  TWIST_COUNT (seconds between two notes of --count, 600)
//              TWIST_NOAUDIO (1 = no sounds)
//              BANANA_TOP (connector of the upper panel, DSI-2)  BANANA_TOUCH (part of the device path of the lower panel's touch)
#define _GNU_SOURCE
#include "menu.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include "notice.h"
#include "screen_idle.h"
#include "stick_cal.h"
#include "sound.h"
#include <linux/input.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>

static void say(const char *f, ...) { va_list a; va_start(a, f); fputs("2wist-menu: ", stderr); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
static const char *envs(const char *k, const char *d) { const char *v = getenv(k); return v && *v ? v : d; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }
// The system stops the whole list while the handheld sleeps, or lies dark on its charger, and then lets it go on (SIGCONT).
// The signal is blocked except in the one poll() of the list, so it cuts no other wait short.
static volatile sig_atomic_t resumed; static void on_cont(int s) { (void)s; resumed = 1; }
static int went_on(void) { sigset_t s; sigemptyset(&s); sigaddset(&s, SIGCONT); struct timespec z = {0}; if (sigtimedwait(&s, NULL, &z) == SIGCONT) resumed = 1; return resumed; }

// ---------------------------------------------------------------- panels
struct panel {                                                          // [0] = upper, [1] = lower
    uint32_t conn, crtc, plane, blob; int w, h; drmModeModeInfo mode; char name[32];
    uint32_t p_fb, p_crtc, p_sx, p_sy, p_sw, p_sh, p_cx, p_cy, p_cw, p_ch, p_rot, c_mode, c_active, n_crtc; uint64_t rot_0;
    struct { uint32_t handle, fb, pitch; size_t size; uint8_t *map; } buf[2]; int back;
    uint32_t *shadow;                                                   // drawn here: the panel's own memory is slow to read
    int what, on;                                                       // UPPER or LOWER; on = switched on by us
};
static int drm = -1, n_panels, pending, dark, tries; static struct panel pan[2]; static double t_flip, first_try, retry_at;
static int held = -1, n_queue;                                           // the arrow that repeats, and how many keys wait

static uint32_t prop_id(uint32_t obj, uint32_t type, const char *name, uint64_t *rot0, uint64_t *value) {
    uint32_t id = 0; drmModeObjectProperties *pp = drmModeObjectGetProperties(drm, obj, type);
    for (uint32_t i = 0; pp && i < pp->count_props && !id; i++) {
        drmModePropertyRes *p = drmModeGetProperty(drm, pp->props[i]); if (!p) continue;
        if (!strcmp(p->name, name)) {
            id = p->prop_id; if (value) *value = pp->prop_values[i];
            if (rot0) for (int e = 0; e < p->count_enums; e++) if (!strcmp(p->enums[e].name, "rotate-0")) *rot0 = 1ull << p->enums[e].value;
        }
        drmModeFreeProperty(p);
    }
    if (pp) drmModeFreeObjectProperties(pp);
    return id;
}
static int buffers(struct panel *s) {
    for (int i = 0; i < 2; i++) {
        struct drm_mode_create_dumb c = {.width = s->w, .height = s->h, .bpp = 32};
        if (ioctl(drm, DRM_IOCTL_MODE_CREATE_DUMB, &c)) return 0;
        uint32_t hd[4] = {c.handle}, st[4] = {c.pitch}, of[4] = {0}; s->buf[i].handle = c.handle; s->buf[i].pitch = c.pitch; s->buf[i].size = c.size;
        if (drmModeAddFB2(drm, s->w, s->h, DRM_FORMAT_XRGB8888, hd, st, of, &s->buf[i].fb, 0)) return 0;
        struct drm_mode_map_dumb m = {.handle = c.handle}; if (ioctl(drm, DRM_IOCTL_MODE_MAP_DUMB, &m)) return 0;
        void *p = mmap(NULL, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm, m.offset); if (p == MAP_FAILED) return 0;
        s->buf[i].map = p;
    }
    return (s->shadow = calloc((size_t)s->w * s->h, 4)) != NULL;
}
static int panels_open(void) {
    drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC); if (drm < 0) { say("/dev/dri/card0: %s", strerror(errno)); return 0; }
    int ok = 0;                                                         // the system menu or a game may still be closing the panels: wait, never take them away
    for (int t = 0; t < 300 && !ok && !stop; t++) { if (!drmSetMaster(drm)) ok = 1; else usleep(10000); }
    if (!ok) { say("another program holds the panels"); return 0; }
    if (drmSetClientCap(drm, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(drm, DRM_CLIENT_CAP_ATOMIC, 1)) { say("no atomic KMS"); return 0; }
    drmModeRes *res = drmModeGetResources(drm); if (!res) { say("no KMS resources"); return 0; }
    drmModePlaneRes *pr = drmModeGetPlaneResources(drm); uint32_t used = 0;
    for (int i = 0; i < res->count_connectors && n_panels < 2; i++) {
        drmModeConnector *c = drmModeGetConnector(drm, res->connectors[i]); if (!c) continue;
        struct panel *s = &pan[n_panels]; int idx = -1; memset(s, 0, sizeof *s);
        if (c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) {
            snprintf(s->name, sizeof s->name, "%s-%u", drmModeGetConnectorTypeName(c->connector_type), c->connector_type_id);
            s->conn = c->connector_id; s->mode = c->modes[0];
            for (int m = 0; m < c->count_modes; m++) if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { s->mode = c->modes[m]; break; }
            for (int e = 0; e < c->count_encoders && idx < 0; e++) {
                drmModeEncoder *en = drmModeGetEncoder(drm, c->encoders[e]); if (!en) continue;
                for (int k = 0; k < res->count_crtcs; k++) if ((en->possible_crtcs & (1u << k)) && !(used & (1u << k))) { idx = k; s->crtc = res->crtcs[k]; break; }
                drmModeFreeEncoder(en);
            }
        }
        for (uint32_t k = 0; idx >= 0 && pr && k < pr->count_planes && !s->plane; k++) {
            drmModePlane *p = drmModeGetPlane(drm, pr->planes[k]); if (!p) continue; uint64_t type = 99;
            if (p->possible_crtcs & (1u << idx)) prop_id(p->plane_id, DRM_MODE_OBJECT_PLANE, "type", NULL, &type);
            if (type == DRM_PLANE_TYPE_PRIMARY) s->plane = p->plane_id;
            drmModeFreePlane(p);
        }
        drmModeFreeConnector(c);
        if (!s->plane) continue;
        s->w = s->mode.hdisplay; s->h = s->mode.vdisplay;
#define PP(f, nm) s->f = prop_id(s->plane, DRM_MODE_OBJECT_PLANE, nm, NULL, NULL)
        PP(p_fb, "FB_ID"); PP(p_crtc, "CRTC_ID"); PP(p_sx, "SRC_X"); PP(p_sy, "SRC_Y"); PP(p_sw, "SRC_W"); PP(p_sh, "SRC_H");
        PP(p_cx, "CRTC_X"); PP(p_cy, "CRTC_Y"); PP(p_cw, "CRTC_W"); PP(p_ch, "CRTC_H");
        s->p_rot = prop_id(s->plane, DRM_MODE_OBJECT_PLANE, "rotation", &s->rot_0, NULL);
        s->c_mode = prop_id(s->crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", NULL, NULL); s->c_active = prop_id(s->crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE", NULL, NULL);
        s->n_crtc = prop_id(s->conn, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", NULL, NULL);
        if (drmModeCreatePropertyBlob(drm, &s->mode, sizeof s->mode, &s->blob) || !buffers(s)) { say("%s: no buffers: %s", s->name, strerror(errno)); continue; }
        used |= 1u << idx; say("panel %s %dx%d", s->name, s->w, s->h); n_panels++;
    }
    if (pr) drmModeFreePlaneResources(pr);
    drmModeFreeResources(res);
    if (n_panels == 2 && strcmp(pan[0].name, envs("BANANA_TOP", "DSI-2"))) { struct panel t = pan[0]; pan[0] = pan[1]; pan[1] = t; }   // upper = the one with that name, or else the second
    pan[0].what = n_panels == 2 ? UPPER : LOWER; pan[1].what = LOWER;    // with a single panel the list is what counts
    return n_panels;
}
static void on_flip(int fd, unsigned seq, unsigned sec, unsigned usec, unsigned crtc, void *u) { (void)fd; (void)seq; (void)sec; (void)usec; (void)crtc; (void)u; if (pending > 0) pending--; }
static void flips(void) { drmEventContext ev = {.version = 3, .page_flip_handler2 = on_flip}; drmHandleEvent(drm, &ev); }
static int launch_error;
static int ever, refused;                                               // ever = a picture has been on the panels; refused = and there will be none
// Draw the panels in dirty and put them up. Returns the ones that could not be shown yet
static int present(int dirty) {
    drmModeAtomicReq *r = drmModeAtomicAlloc(); if (!r) return dirty;
    int sent = 0, first = 0, n = 0, all = 0; for (int k = 0; k < n_panels; k++) all |= pan[k].what;
    for (int k = 0; k < n_panels; k++) if (!pan[k].on) first = 1;
    for (int k = 0; k < n_panels; k++) {
        struct panel *s = &pan[k]; if (!first && !(dirty & s->what)) continue;
        canvas c; canvas_init(&c, s->shadow, s->w, s->h); if(launch_error) menu_launch_error(&c); else menu_draw(&c, s->what);
        for (int y = 0; y < s->h; y++) memcpy(s->buf[s->back].map + (size_t)y * s->buf[s->back].pitch, s->shadow + (size_t)y * s->w, (size_t)s->w * 4);
        if (first) {
            drmModeAtomicAddProperty(r, s->conn, s->n_crtc, s->crtc); drmModeAtomicAddProperty(r, s->crtc, s->c_mode, s->blob); drmModeAtomicAddProperty(r, s->crtc, s->c_active, 1);
            drmModeAtomicAddProperty(r, s->plane, s->p_crtc, s->crtc);
            drmModeAtomicAddProperty(r, s->plane, s->p_sx, 0); drmModeAtomicAddProperty(r, s->plane, s->p_sy, 0);
            drmModeAtomicAddProperty(r, s->plane, s->p_sw, (uint64_t)s->w << 16); drmModeAtomicAddProperty(r, s->plane, s->p_sh, (uint64_t)s->h << 16);
            drmModeAtomicAddProperty(r, s->plane, s->p_cx, 0); drmModeAtomicAddProperty(r, s->plane, s->p_cy, 0);
            drmModeAtomicAddProperty(r, s->plane, s->p_cw, s->w); drmModeAtomicAddProperty(r, s->plane, s->p_ch, s->h);
            if (s->p_rot && s->rot_0) drmModeAtomicAddProperty(r, s->plane, s->p_rot, s->rot_0);     // our picture starts at the top, so never flipped (a game's does)
        }
        drmModeAtomicAddProperty(r, s->plane, s->p_fb, s->buf[s->back].fb); sent |= s->what; n++;
    }
    int e = n ? drmModeAtomicCommit(drm, r, first ? DRM_MODE_ATOMIC_ALLOW_MODESET : DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT, NULL) : 0;
    drmModeAtomicFree(r);
    if (e) {
        static int told; if (e != -EBUSY && told++ < 5) say("showing a picture failed: %s", strerror(-e));
        double t = now(); if (!tries++) first_try = t;
        retry_at = t + (tries < 20 ? 0.05 : 0.5);
        if (!ever && t - first_try > 3) { say("the panels refuse the picture: %s", strerror(-e)); refused = 1; }
        return dirty & all;
    }
    tries = 0; retry_at = 0; ever = 1;
    for (int k = 0; k < n_panels; k++) if (first || (sent & pan[k].what)) { pan[k].back ^= 1; pan[k].on = 1; }
    if (!first && n) { pending = n; t_flip = now(); }
    return dirty & all & ~sent;
}
static void flips_wait(void) { for (double t = now(); pending > 0 && now() - t < 0.3; ) { struct pollfd p = {drm, POLLIN, 0}; if (poll(&p, 1, 50) > 0) flips(); } pending = 0; }
static struct screen_idle light = {.dir = "/sys/class/backlight", .note = "/run/2wist-dark"};      // here only for dimming: the panels themselves go off
static int light_tried;                                                 // nothing to dim: not again before the next press
static void panels_off(void) {                                          // as ../2wist.c does with the lower panel during a game
    flips_wait(); drmModeAtomicReq *r = drmModeAtomicAlloc(); if (!r) return;
    for (int k = 0; k < n_panels; k++) { drmModeAtomicAddProperty(r, pan[k].plane, pan[k].p_fb, 0); drmModeAtomicAddProperty(r, pan[k].plane, pan[k].p_crtc, 0); drmModeAtomicAddProperty(r, pan[k].crtc, pan[k].c_active, 0); }
    int e = drmModeAtomicCommit(drm, r, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL); drmModeAtomicFree(r);
    if (e) { say("the panels cannot be switched off: %s", strerror(-e)); return; }
    dark = 1; held = -1; n_queue = 0; for (int k = 0; k < n_panels; k++) pan[k].on = 0;          // the next picture switches them on again
    say("panels off");
}
static void panels_close(void) {                                        // as the game program does: planes off, turned back, then let go
    screen_dim_off(&light);
    if (drm < 0) return;
    flips_wait(); drmModeAtomicReq *r = drmModeAtomicAlloc(); int n = 0;
    if (dark && r) {                                                    // whoever comes next expects panels that are on
        for (int k = 0; k < n_panels; k++) { drmModeAtomicAddProperty(r, pan[k].conn, pan[k].n_crtc, pan[k].crtc); drmModeAtomicAddProperty(r, pan[k].crtc, pan[k].c_mode, pan[k].blob); drmModeAtomicAddProperty(r, pan[k].crtc, pan[k].c_active, 1); }
        if (drmModeAtomicCommit(drm, r, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL)) say("the panels cannot be switched on again");
    }
    for (int k = 0; r && k < n_panels; k++) if (pan[k].on) {
        drmModeAtomicAddProperty(r, pan[k].plane, pan[k].p_fb, 0); drmModeAtomicAddProperty(r, pan[k].plane, pan[k].p_crtc, 0); n++;
        if (pan[k].p_rot && pan[k].rot_0) drmModeAtomicAddProperty(r, pan[k].plane, pan[k].p_rot, pan[k].rot_0);
    }
    if (n) drmModeAtomicCommit(drm, r, 0, NULL);
    if (r) drmModeAtomicFree(r);
    drmDropMaster(drm); close(drm); drm = -1;
}

// ---------------------------------------------------------------- keys and touch (evdev; read only, never grabbed)
#define TB(a, b) ((a)[(b) / (8 * sizeof(long))] >> ((b) % (8 * sizeof(long))) & 1)
#define WORDS(n) ((n) / (8 * sizeof(long)) + 1)
static int pad_fd[4], n_pad, touch_fd = -1, watch_fd = -1, lid_fd = -1, wake_up, t_ignore; static double last_input;      // wake_up = something was touched while the panels were off
static int f_held, hat[2], t_slot, t_down, t_was, t_x, t_y, t_moved, tr[4] = {0, 1023, 0, 767};
static double repeat_at, held_since;
static enum key queue[64];
static void push(enum key k) { if (n_queue < 64) queue[n_queue++] = k; }
static void arrow(enum key k, int down) {
    if (down) { push(k); held = k; held_since = now(); repeat_at = held_since + 0.38; }
    else if (held == (int)k) held = -1;
}
static void inputs_close(void) { for (int i = 0; i < n_pad; i++) close(pad_fd[i]); n_pad = 0; if (touch_fd >= 0) close(touch_fd); touch_fd = -1; if (lid_fd >= 0) close(lid_fd); lid_fd = -1; held = -1; f_held = t_down = t_was = 0; hat[0] = hat[1] = 0; }
static void inputs_open(void) {
    const char *want = envs("BANANA_TOUCH", "fe5e0000.i2c"); inputs_close();
    DIR *d = opendir("/dev/input"); struct dirent *e;
    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char p[300]; snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (fd < 0) continue;
        unsigned long keys[WORDS(KEY_MAX)] = {0}, ab[WORDS(ABS_MAX)] = {0}, sw[WORDS(SW_MAX)] = {0};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys); ioctl(fd, EVIOCGBIT(EV_ABS, sizeof ab), ab);
        ioctl(fd, EVIOCGBIT(EV_SW, sizeof sw), sw); if (lid_fd < 0 && TB(sw, SW_LID)) { lid_fd = fd; continue; }
        if (TB(ab, ABS_MT_POSITION_X) && TB(ab, ABS_MT_POSITION_Y)) {
            char sp[300], *rp; snprintf(sp, sizeof sp, "/sys/class/input/%s/device", e->d_name);
            if (touch_fd < 0 && (rp = realpath(sp, NULL))) {
                if (strstr(rp, want)) {
                    struct input_absinfo ax = {0}, ay = {0}; ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax); ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay);
                    if (ax.maximum > ax.minimum) { tr[0] = ax.minimum; tr[1] = ax.maximum; }
                    if (ay.maximum > ay.minimum) { tr[2] = ay.minimum; tr[3] = ay.maximum; }
                    ioctl(fd, EVIOCGABS(ABS_X), &ax); ioctl(fd, EVIOCGABS(ABS_Y), &ay); t_x = ax.value; t_y = ay.value; t_slot = 0; touch_fd = fd;
                }
                free(rp); if (touch_fd == fd) continue;
            }
        } else if (TB(keys, BTN_SOUTH) && n_pad < 4) {
            // The sticks send numbers all the time; not listening to them lets the program sleep. Arrows on some pads are an axis (hat).
            unsigned char m[ABS_MAX / 8 + 1] = {0}; m[ABS_HAT0X / 8] |= 1 << ABS_HAT0X % 8; m[ABS_HAT0Y / 8] |= 1 << ABS_HAT0Y % 8;
            struct input_mask im = {.type = EV_ABS, .codes_size = sizeof m, .codes_ptr = (uint64_t)(uintptr_t)m}; ioctl(fd, EVIOCSMASK, &im);
            pad_fd[n_pad++] = fd; continue;
        }
        close(fd);
    }
    if (d) closedir(d);
    say("%d pad(s), touch %s", n_pad, touch_fd >= 0 ? "yes" : "no");
}
static int asleep(void) { last_input = now(); light_tried = 0; int dimmed = screen_dim_off(&light); if (dark) wake_up = 1; return dark || dimmed; }      // the key that brings the light back does nothing else
static void button(int code, int v) {
    if (v && asleep()) return;
    if (code == BTN_MODE) { f_held = v; if (v) held = -1; return; }
    if (f_held) { if (v && code == BTN_START) stop = 1; return; }       // F + a button belongs to the system (F + START = leave, as in a game)
    switch (code) {
    case BTN_DPAD_UP: arrow(K_UP, v); break;
    case BTN_DPAD_DOWN: arrow(K_DOWN, v); break;
    case BTN_DPAD_LEFT: arrow(K_LEFT, v); break;
    case BTN_DPAD_RIGHT: arrow(K_RIGHT, v); break;
    case BTN_EAST: if (v) push(K_A); break;
    case BTN_SOUTH: if (v) push(K_B); break;
    case BTN_NORTH: if (v) push(K_X); break;
    case BTN_WEST: if (v) push(K_Y); break;
    case BTN_TL: if (v) push(K_L); break;
    case BTN_TR: if (v) push(K_R); break;
    case BTN_START: if (v) push(K_START); break;
    case BTN_SELECT: if (v) push(K_SELECT); break;
    }
}
static int pad_outside(int fd) { struct input_id id={0}; return ioctl(fd,EVIOCGID,&id)==0 && (id.bustype==BUS_USB || id.bustype==BUS_BLUETOOTH); }      // not built into the handheld
// Query axes only during a stick preview. Keep the idle evdev filter in place.
static void preview_axes(void) {
    const int code[]={ABS_X,ABS_Y,ABS_RX,ABS_RY};
    float axes[4]={0}; unsigned mask=0;
    for(int pass=0;pass<2 && !mask;++pass) for(int k=0;k<n_pad;++k) for(int i=0;i<2;++i) {       // the handheld's own sticks; those of an outside pad only if it has none
        if(mask&(1u<<i) || pad_outside(pad_fd[k])!=pass || (i && !pass && stick_only_one())) continue;
        struct input_absinfo a[2];
        int j;
        for(j=0;j<2;++j) {
            if(ioctl(pad_fd[k],EVIOCGABS(code[i*2+j]),&a[j])<0 || a[j].maximum<=a[j].minimum) break;
            float v=2.f*(a[j].value-a[j].minimum)/(a[j].maximum-a[j].minimum)-1;
            axes[i*2+j]=v>1?1:v< -1?-1:v;
        }
        if(j==2) mask|=1u<<i;
    }
    menu_sticks(axes,mask);
}
static int pads_read(void) {                                            // 0 = a device went away
    struct input_event ev[32]; ssize_t n;
    for (int k = 0; k < n_pad; k++) {
        while ((n = read(pad_fd[k], ev, sizeof ev)) > 0) for (unsigned i = 0; i < n / sizeof ev[0]; i++) {
            if (ev[i].type == EV_KEY && ev[i].value != 2) button(ev[i].code, ev[i].value);
            else if (ev[i].type == EV_ABS && (ev[i].code == ABS_HAT0X || ev[i].code == ABS_HAT0Y)) {
                int a = ev[i].code == ABS_HAT0Y, v = ev[i].value < 0 ? -1 : ev[i].value > 0, neg = a ? K_UP : K_LEFT, pos = a ? K_DOWN : K_RIGHT;
                if (v == hat[a]) continue;
                if (hat[a]) arrow(hat[a] < 0 ? neg : pos, 0);
                hat[a] = v; if (v && !asleep() && !f_held) arrow(v < 0 ? neg : pos, 1);
            } else if (ev[i].type == EV_SYN && ev[i].code == SYN_DROPPED) held = -1;
        }
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) return 0;
    }
    return 1;
}
static void touch_send(int phase, int *act) {
    float x = (float)(t_x - tr[0]) / (tr[1] - tr[0]), y = (float)(t_y - tr[2]) / (tr[3] - tr[2]); canvas c; canvas_init(&c, NULL, 1024, 768);
    for (int k = 0; k < n_panels; k++) if (pan[k].what & LOWER) canvas_init(&c, NULL, pan[k].w, pan[k].h);      // where the drawing is on a panel that is not 4:3
    int a = menu_touch(phase, (x * c.w - c.ox) / c.s, (y * c.h - c.oy) / c.s); if (a) *act = a;
}
static int touch_read(int *act) {
    struct input_event ev[32]; ssize_t n;
    while ((n = read(touch_fd, ev, sizeof ev)) > 0) for (unsigned i = 0; i < n / sizeof ev[0]; i++) {
        if (ev[i].type == EV_SYN && ev[i].code == SYN_REPORT) {
            if (t_down && asleep()) t_ignore = 1;
            if (t_ignore) { if (!t_down) t_ignore = 0; t_was = t_moved = 0; continue; }
            if (t_down && !t_was) touch_send(TOUCH_DOWN, act); else if (t_down && t_moved) touch_send(TOUCH_MOVE, act); else if (!t_down && t_was) touch_send(TOUCH_UP, act);
            t_was = t_down; t_moved = 0; continue;
        }
        if (ev[i].type != EV_ABS) continue;
        if (ev[i].code == ABS_MT_SLOT) t_slot = ev[i].value;
        else if (t_slot != 0) continue;                                 // first finger only
        else if (ev[i].code == ABS_MT_TRACKING_ID) t_down = ev[i].value >= 0;
        else if (ev[i].code == ABS_MT_POSITION_X) { t_x = ev[i].value; t_moved = 1; }
        else if (ev[i].code == ABS_MT_POSITION_Y) { t_y = ev[i].value; t_moved = 1; }
    }
    return !(n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR));
}

static int level_fd = -1;
static const char *level_dir(void) { return envs("TWIST_LEVELS", NOTICE_DIR); }
static void level_read(void) {
    char b[4096] __attribute__((aligned(8))); ssize_t n; int hit = 0, percent;
    while ((n = read(level_fd, b, sizeof b)) > 0) for (char *p = b; p < b + n; ) { struct inotify_event *e = (void *)p; hit |= e->len && !strcmp(e->name, "osd"); p += sizeof *e + e->len; }
    int kind = hit ? notice_read(level_dir(), &percent) : NOTICE_NONE; if (kind) { asleep(); menu_level(kind, percent); }
}
static void lid_read(void) {
    struct input_event ev[8]; ssize_t n;
    while ((n = read(lid_fd, ev, sizeof ev)) > 0) for (unsigned i = 0; i < n / sizeof ev[0]; i++) if (ev[i].type == EV_SW && ev[i].code == SW_LID && !ev[i].value) asleep();
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { close(lid_fd); lid_fd = -1; }
}

// ---------------------------------------------------------------- clock, battery, Wi-Fi (only read)
static int file_text(const char *dir, const char *name, const char *file, char *o, size_t n) {
    char p[400]; snprintf(p, sizeof p, "%s/%s/%s", dir, name, file); FILE *f = fopen(p, "r"); if (!f) return 0;
    int ok = fgets(o, n, f) != NULL; fclose(f); if (ok) o[strcspn(o, "\n")] = 0; return ok;
}
static void status_read(void) {
    static const char SUPPLY[] = "/sys/class/power_supply", NET[] = "/sys/class/net"; char b[256]; int bat = -1, wifi = 0; struct dirent *e;
    DIR *d = opendir(SUPPLY);
    while (d && (e = readdir(d))) if (e->d_name[0] != '.' && bat < 0 && file_text(SUPPLY, e->d_name, "type", b, sizeof b) && !strcmp(b, "Battery") && file_text(SUPPLY, e->d_name, "capacity", b, sizeof b)) bat = atoi(b);
    if (d) closedir(d);
    if (bat > 100) bat = 100;
    d = opendir(NET);
    while (d && (e = readdir(d))) {
        char p[400]; snprintf(p, sizeof p, "%s/%s/wireless", NET, e->d_name);
        if (e->d_name[0] == '.' || wifi || (access(p, F_OK) && strncmp(e->d_name, "wl", 2))) continue;
        if (file_text(NET, e->d_name, "operstate", b, sizeof b) && !strcmp(b, "up")) {
            wifi = 3; FILE *f = fopen("/proc/net/wireless", "r"); size_t k = strlen(e->d_name); float q, lv;       // signal in dBm, where the driver tells it
            while (f && fgets(b, sizeof b, f)) { char *s = b; while (*s == ' ') s++; if (!strncmp(s, e->d_name, k) && s[k] == ':' && sscanf(s + k + 1, "%*s %f %f", &q, &lv) == 2 && lv < 0) wifi = lv >= -62 ? 3 : lv >= -74 ? 2 : 1; }
            if (f) fclose(f);
        }
    }
    if (d) closedir(d);
    time_t t = time(NULL); struct tm m; if (localtime_r(&t, &m)) menu_status(m.tm_hour, m.tm_min, bat, wifi);
}
static void minute(int fd) {                                            // wakes at the next full minute, or at once when the clock is set; with the panels off only then (also after a sleep)
    struct itimerspec it = {.it_value = {.tv_sec = dark ? time(NULL) + 86400 * 365 : (time(NULL) / 60 + 1) * 60}}; timerfd_settime(fd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &it, NULL);
}
static double slept(void) { struct timespec b; clock_gettime(CLOCK_BOOTTIME, &b); return b.tv_sec + b.tv_nsec * 1e-9 - now(); }

// Time played so far. The whole group is stopped while the handheld sleeps or lies dark on its charger, and on the charger
// this clock runs on: looked at every few seconds, a longer gap is such a stop and not play.
#define PLAY_LOOK 5.0
static double played_step(double *last) { double t = now(), d = t - *last; *last = t; return d > 2 * PLAY_LOOK ? PLAY_LOOK / 2 : d; }

// Beside a running game. Not only at its end: a handheld mostly goes off because its battery is empty, and then no one is there to write anything down
static int count(const char *game, pid_t script) {
    sigset_t s; sigemptyset(&s); sigaddset(&s, SIGTERM); sigaddset(&s, SIGINT); sigaddset(&s, SIGHUP); sigprocmask(SIG_BLOCK, &s, NULL); signal(SIGUSR1, SIG_IGN);
    prctl(PR_SET_PDEATHSIG, SIGTERM); double last = now(), all = 0, every = atof(envs("TWIST_COUNT", "600")); if (!(every >= 1)) every = 600;
    for (long done = 0; ; ) {
        struct timespec t = {(time_t)(every < PLAY_LOOK ? every : PLAY_LOOK), 0}; int sig = getppid() != script ? SIGTERM : sigtimedwait(&s, NULL, &t); int again = sig < 0 && errno == EINTR;
        all += played_step(&last); if (again) continue;
        long more = (long)(all + 0.5) - done;
        if (all >= 3 && more > 0 && (sig > 0 || more >= every) && played_add(game, more, all)) done += more;       // under 3 s: it did not start
        if (sig > 0) return 0;
    }
}

// The game starts with its own DRM file, but does not take master until it
// has a real video buffer. Keep the menu's FB alive until that commit succeeds.
static int watch_game(pid_t pid,const char *game) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s,SIGTERM); sigaddset(&s,SIGINT); sigaddset(&s,SIGHUP);
    sigaddset(&s,SIGUSR1); sigaddset(&s,SIGCHLD);
    sigprocmask(SIG_BLOCK,&s,NULL);
    prctl(PR_SET_PDEATHSIG,SIGTERM);
    double last=now(), all=0, every=atof(envs("TWIST_COUNT","600"));
    if(!(every>=1)) every=600;
    long done=0;
    for(;;){
        int status=0;
        pid_t r=waitpid(pid,&status,WNOHANG);
        if(r<0 && errno==EINTR) continue;
        all+=played_step(&last);
        long more=(long)(all+.5)-done;
        if(all>=3 && more>0 && (r!=0 || more>=every) && played_add(game,more,all)) done+=more;
        if(r!=0) break;
        if(stop || getppid()==1) { kill(pid,SIGTERM); stop=1; }
        struct timespec t={stop?1:(time_t)(every<PLAY_LOOK?every:PLAY_LOOK),0};
        int sig=sigtimedwait(&s,NULL,&t);
        if(sig>0 && sig!=SIGCHLD) { kill(pid,sig); stop=1; }
    }
    return stop?0:11;
}
static int launch(const char *runner,const char *choice) {
    char game[1100];
    FILE *f=fopen(choice,"r");
    int valid=f && fgets(game,sizeof game,f);
    if(f) fclose(f);
    int pair[2];
    if(!valid || socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)) return 2;
    game[strcspn(game,"\n")]=0;
    pid_t parent=getpid(), pid=fork();
    if(!pid) {
        prctl(PR_SET_PDEATHSIG,SIGTERM);
        if(getppid()!=parent || fcntl(pair[1],F_SETFD,0)<0) _exit(2);
        char fd[24]; snprintf(fd,sizeof fd,"%d",pair[1]);
        setenv("TWIST_HANDOFF",fd,1);
        execl("/bin/sh","sh",runner,"--play",choice,(char*)NULL);
        _exit(2);
    }
    close(pair[1]);
    if(pid<0) {close(pair[0]);return 2;}
    int slot=menu_launch_slot(),shown=0,dropped=0,frames=0; char why=0;
    double begin=now(),next=begin;
    struct pollfd p={pair[0],POLLIN,0};
    while(!stop) {
        double t=now();
        if(!dropped && t>=next) {
            flips_wait();
            menu_time(now());
            if(!present(UPPER | (frames%3?0:LOWER))) frames++;
            next=t+1./30;
        }
        int ms=dropped?3000:(int)((next-now())*1000)+1;
        int ret=poll(&p,1,ms>0?ms:0);
        if(ret<0 && errno==EINTR) continue;
        if(ret<0 || (!ret && dropped)) break;
        if(!ret) continue;
        char ch;
        if(read(pair[0],&ch,1)!=1) break;
        if(ch=='B' || ch=='U' || ch=='E') { why=ch; break; }
        if(ch=='R' && !dropped) {
            flips_wait();
            if(drmDropMaster(drm)) break;
            dropped=1;
            if(write(pair[0],"Y",1)!=1) break;
        } else { shown=dropped && ch=='F'; break; }
    }
    close(pair[0]);
    say("slot %d, %d loading frames in %.3f s, first commit %s",slot,frames,now()-begin,shown?"OK":"failed");
    if(!shown && !dropped && !stop) {
        flips_wait(); launch_error=1;
        // On both panels, and long enough to be read
        menu_time(now()); if(why && why!='E') menu_failed(why);
        present(UPPER|LOWER); flips_wait(); usleep(4000000);
    }
    if(stop || !shown) kill(pid,SIGTERM);
    if(dropped) {close(drm);drm=-1;}
    else panels_close();
    menu_close(); sound_wait();
    // Exec releases the library, cover cache and all mappings during gameplay.
    if(shown && !stop) {
        char id[32]; snprintf(id,sizeof id,"%ld",(long)pid);
        execl("/proc/self/exe","2wist-menu","--watch",id,game,(char*)NULL);
    }
    return watch_game(pid,game);
}

int main(int argc, char **argv) {
    char app[400]; const char *home = envs("TWIST_HOME", "/data/2wist"); double t0 = now();
    if(argc==4 && !strcmp(argv[1],"--watch")) {
        pid_t child=atoi(argv[2]); if(child<=1) return 2;
        menu_home(home); return watch_game(child,argv[3]);
    }
    if (argc == 3 && !strcmp(argv[1], "--count")) { menu_home(home); return count(argv[2], getppid()); }
    if (argc == 2 && !strcmp(argv[1], "--update-test")) {               // update.py, before this version takes the place of the old one: does it run here, are its files whole
        ssize_t k = readlink("/proc/self/exe", app, sizeof app - 1); app[k > 0 ? k : 0] = 0; char *s = strrchr(app, '/'); if (s) *s = 0;
        char f[440]; snprintf(f, sizeof f, "%s/fonts", app); const char *dirs[1] = {f}; if (!fonts_open(dirs, 1)) return 1;
        fonts_close(); picture p = {0}; snprintf(f, sizeof f, "%s/assets/logo-navy-640.rle", app); int ok = picture_load(&p, f); picture_free(&p); return !ok;
    }
    if (argc != 2 || argv[1][0] == '-') { fprintf(stderr, "usage: 2wist-menu <file for the choice>\n"); return 1; }
    ssize_t n = readlink("/proc/self/exe", app, sizeof app - 1); app[n > 0 ? n : 0] = 0; char *sl = strrchr(app, '/'); if (sl) *sl = 0;
    sigset_t cont, listen; sigemptyset(&cont); sigaddset(&cont, SIGCONT); sigprocmask(SIG_BLOCK, &cont, &listen); sigdelset(&listen, SIGCONT);      // before any thread
    struct sigaction co = {.sa_handler = on_cont}; sigaction(SIGCONT, &co, NULL);
    sound_open(); menu_on_sound = sound_play;
    struct sigaction sa = {.sa_handler = on_sig}; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL); sigaction(SIGUSR1, &sa, NULL); signal(SIGPIPE, SIG_IGN);
    menu_time(t0); if (!menu_open(home, envs("TWIST_MENU_APP", app), "")) return 2;
    say("%s", fonts_describe());
    light.dir = envs("TWIST_BACKLIGHTS", light.dir); light.note = envs("TWIST_DARK_NOTE", light.note); screen_idle_recover(&light);
    if (!panels_open()) { panels_close(); return 2; }
    watch_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); if (watch_fd >= 0) inotify_add_watch(watch_fd, "/dev/input", IN_CREATE | IN_DELETE | IN_ATTRIB);
    level_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); if (level_fd >= 0) inotify_add_watch(level_fd, level_dir(), IN_MOVED_TO | IN_ONLYDIR);      // the system tells what a volume key has done
    int clock_fd = timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC), mounts = open("/proc/self/mounts", O_RDONLY | O_CLOEXEC);
    inputs_open(); status_read(); minute(clock_fd);
    int act = ACT_NONE, dirty = UPPER | LOWER, frames = 0; double status_at = now(), rescan_at = 0, inputs_at = 0, idle = 0, nap = slept();
    int proved = 0; menu_time(now()); dirty = present(dirty | menu_dirty()); say("first picture after %.0f ms", (now() - t0) * 1000); last_input = now(); menu_helpers();
    // Isolated integration runs can exercise the exact launch path without input injection.
    const char *test_keys=!strncmp(home,"/tmp/",5)?getenv("TWIST_MENU_TEST_KEYS"):NULL;
    double test_at=now()+.65;
    while (!stop && !refused) {
        double t = now(), wake = -1, w = -1; menu_time(t); { const char *s = getenv("TWIST_IDLE"); idle = s && *s ? atof(s) : menu_screen_off(); }
        static double axis_at;
        int watch_axes=!dark && menu_stick_view();
        if(watch_axes && t>=axis_at) { preview_axes(); axis_at=t+1./30; }
        if(test_keys && *test_keys && t>=test_at) {
            if(*test_keys=='p') {
                // Pixels as displayed, for comparison against the PC preview.
                for(int k=0;k<n_panels;k++) {
                    char name[480];
                    snprintf(name,sizeof name,"%s/panel-%d.bgr",home,pan[k].what);
                    int fd=open(name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
                    if(fd>=0) {
                        size_t size=(size_t)pan[k].w*pan[k].h*4;
                        if(write(fd,pan[k].shadow,size)!=(ssize_t)size) say("panel capture failed");
                        close(fd);
                    }
                }
            }
            char key=*test_keys++;
            if(key=='q') break;
            const char *keys="udlrabxyLRts";
            const char *p=strchr(keys,key);
            if(p) menu_key((enum key)(p-keys),0);
            test_at=t+.40;
        }
        menu_awake(!dark); act = menu_tick(&w); dirty |= menu_dirty();
        if (dirty && !pending && !dark && t >= retry_at) { dirty = present(dirty); frames++; if (refused) break; }
        if (!proved && !dirty && !pending && !refused) { proved = 1; update_shown(); }
        if (act != ACT_NONE) break;
#define WAKE(x) do { double w_ = (x); if (wake < 0 || w_ < wake) wake = w_; } while (0)
        if (w >= 0) WAKE(w > t ? w : pending > 0 ? t_flip + 0.5 : dark ? t + 0.05 : t);         // moving pictures: the panel itself sets the pace
        if(test_keys && *test_keys) WAKE(test_at);
        if(watch_axes) WAKE(axis_at);
        if (held >= 0) WAKE(repeat_at);
        if (rescan_at > 0) WAKE(rescan_at);
        if (inputs_at > 0) WAKE(inputs_at);
        if (idle > 0 && !dark) WAKE(last_input + idle - (light.n_dim || light_tried ? 0 : screen_dim_lead(idle)));
        if (pending > 0) WAKE(t_flip + 0.5); else if (dirty && !dark) WAKE(retry_at > t ? retry_at : t);        // a picture that could not be shown is tried again
        struct pollfd pf[7 + 4 + MENU_FDS]; int np = 0, i_drm, i_watch, i_clock, i_mount, i_touch, i_lid, i_level;
#define FD(i, f, ev) (i = np, pf[np++] = (struct pollfd){f, ev, 0})
        FD(i_drm, drm, POLLIN); FD(i_watch, watch_fd, POLLIN); FD(i_clock, clock_fd, POLLIN); FD(i_mount, mounts, POLLPRI); FD(i_touch, touch_fd, POLLIN); FD(i_lid, lid_fd, POLLIN); FD(i_level, level_fd, POLLIN);
        for (int k = 0; k < n_pad; k++) pf[np++] = (struct pollfd){pad_fd[k], POLLIN, 0};
        np += menu_fds(pf + np);
        t = now(); int ms = wake < 0 ? -1 : wake <= t ? 0 : (int)((wake - t) * 1000) + 1;
        struct timespec ts = {ms / 1000, ms % 1000 * 1000000L}; if (resumed) ts = (struct timespec){0};
        if (ppoll(pf, np, ms < 0 && !resumed ? NULL : &ts, &listen) < 0 && errno != EINTR) { usleep(20000); continue; }
        if (stop) break;
        int woken = went_on(); if (woken) { resumed = 0; asleep(); }    // the handheld was woken: as good as a press
        t = now(); menu_time(t); menu_events();
        if (pf[i_drm].revents & POLLIN) flips();
        if (pending > 0 && t - t_flip > 0.5) pending = 0;               // an answer got lost
        int gone = 0;
        if (n_pad && !pads_read()) gone = 1;
        if (touch_fd >= 0 && (pf[i_touch].revents & (POLLIN | POLLERR | POLLHUP)) && !touch_read(&act)) gone = 1;
        if (woken) { held = -1; n_queue = f_held = hat[0] = hat[1] = t_down = t_was = t_ignore = 0; }      // what was let go of in the dark is never heard of
        if (lid_fd >= 0 && pf[i_lid].revents) lid_read();
        if (pf[i_level].revents & POLLIN) level_read();
        if (pf[i_watch].revents & POLLIN) { char b[4096]; while (read(watch_fd, b, sizeof b) > 0) {} inputs_at = t + 0.2; }
        if (gone) { inputs_close(); inputs_at = t + 0.2; }
        if (inputs_at > 0 && t >= inputs_at) { inputs_at = 0; inputs_open(); }
        if (pf[i_clock].revents & POLLIN) {
            uint64_t v; if (read(clock_fd, &v, sizeof v) < 0) {}
            minute(clock_fd); status_read(); status_at = t; if (slept() > nap + 1) { nap = slept(); asleep(); }      // the lid was closed and is open again
        }
        if (pf[i_mount].revents & (POLLPRI | POLLERR)) rescan_at = t + 0.7;     // a memory card came or went
        if (rescan_at > 0 && t >= rescan_at) { rescan_at = 0; menu_rescan(); }
        if (wake_up) { wake_up = dark = 0; dirty = UPPER | LOWER; held = -1; n_queue = 0; status_read(); status_at = t; minute(clock_fd); say("panels on"); }
        if (n_queue && t - status_at > 5) { status_read(); status_at = t; }
        for (int i = 0; i < n_queue && act == ACT_NONE; i++) act = menu_key(queue[i], 0);
        n_queue = 0;
        if (held >= 0 && act == ACT_NONE && t >= repeat_at) { act = menu_key(held, 1); repeat_at = t + (t - held_since > 2 ? 0.045 : 0.085); }
        if (act != ACT_NONE) break;
        if (light.n_dim && (idle <= 0 || screen_dim_touched(&light))) asleep();
        if (went_on()) continue;                                        // stopped just now: the time since is no idle time, see to it first
        if (idle > 0 && !dark && now() - last_input >= idle) { panels_off(); screen_dim_off(&light); if (dark) minute(clock_fd); last_input = now(); }
        else if (idle > 0 && !dark && !light.n_dim && !light_tried && now() - last_input >= idle - screen_dim_lead(idle) && !screen_dim_on(&light)) light_tried = 1;
    }
    sound_end();
    if (stop) act = ACT_NONE;
    int code = refused ? 2 : act == ACT_PLAY && menu_choice(argv[1]) ? 10 : 0;
    if (frames) say("%d pictures", frames);
    inputs_close();
    if(code==10 && getenv("TWIST_RUNNER")) return launch(getenv("TWIST_RUNNER"),argv[1]);
    panels_close(); menu_close(); sound_wait();
    return code;
}
