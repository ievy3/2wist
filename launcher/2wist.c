// 2wist - 저사양 휴대 기기용 PS2 실행기 (RetroArch 없이 libretro 코어를 패널에 바로 띄운다)
// 두 화면용 3DS 실행기 Peel v1 에서 갈라져 나왔다. 그때의 두 화면 배치와 터치 코드가 아직 들어 있다.
//
//   2wist <core.so> <game>
//
// 그림: 코어가 그리는 400x480(위 400x240 + 아래 320x240) 한 장을 GBM 버퍼에 직접 받고, 그 버퍼 하나를
//       두 패널의 DRM 플레인이 각자 잘라서(SRC) 패널 크기로 늘려(CRTC) 보여 준다. GPU 추가 패스 0, 복사 0.
// 속도: 페이지 플립(수직동기)으로 맞춘다. 화면 올리기는 작은 스레드가 맡아, 주사 때마다 "가장 새로 완성된 그림"을 올린다.
//       게임이 60Hz 보다 밀리면 에뮬레이션은 기다리지 않고 계속 돌고(게임 속도와 소리 유지), 화면은 올릴 수 있는 만큼만 올린다.
// 입력: evdev (패드는 잡지(grab) 않는다), 아래 패널 터치 -> 3DS 터치.
// 단축키 (BananaFront 와 같음): F+START 종료, F+X 또는 F 만 짧게 = 메뉴, F+R2 빨리 감기, F+SELECT 화면 저장, F+Y FPS 표시.
// 소리: ALSA "default" 48 kHz. 버퍼 채움에 맞춰 재생 속도를 ±1% 조절하고, 게임이 느려 소리가 모자라면 끊는 대신 조금 늘여 붙인다.
// 명령: 표준 입력으로 QUIT MENU_TOGGLE FAST_FORWARD SCREENSHOT FPS_TOGGLE (한 줄에 하나). SIGTERM = 세이브 쓰고 종료, SIGUSR1 = 종료, SIGUSR2 = 화면 저장.
// 환경변수: TWIST_SAVE TWIST_SYSTEM TWIST_OPTS TWIST_LOG TWIST_STATS TWIST_SHOTS TWIST_NODROP TWIST_NOAUDIO TWIST_AUDIO_MS
//           TWIST_LOGLEVEL(코어 로그: 0 DEBUG 1 INFO 2 WARN(기본) 3 ERROR) BANANA_TOP(위 패널 커넥터, 기본 DSI-2) BANANA_TOUCH
#define _GNU_SOURCE
#include <dirent.h>
#include <sys/inotify.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include "menu/slots.h"
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>
#include <linux/dma-buf.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <alsa/asoundlib.h>
#include <libretro.h>
#include <math.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "libretro_vulkan.h"
#include "menu/gopts.h"
#include "menu/screen_idle.h"
#include "menu/stick_cal.h"

// ---------------------------------------------------------------- 공통
static FILE *logf_;
static double t_start;
static volatile sig_atomic_t quit_req, shot_req, menu_req, told_to_go;   // told_to_go = by a signal
static void board_touch(double x, double y);          // board.c: the dashboard on the lower panel (TWIST_BOTTOM=dash)
static void board_back(void);
static uint32_t board_fb(void);                       // 0 = no dashboard
static int board_is_dark(void);
static int ff_on, fps_on;                       // 빨리 감기, FPS 표시
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static double tcpu(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void say(const char *f, ...) {
    va_list a; va_start(a, f); fprintf(logf_, "[2wist %8.3f] ", now() - t_start); vfprintf(logf_, f, a); fputc('\n', logf_); va_end(a);
}
static struct screen_idle idle = {.dir = "/sys/class/backlight", .note = "/run/2wist-dark"};      // the light off while nothing is pressed (option twist_screenoff)
static int start_failed; static char start_why = 'E';                  // the core gave up: E = for whatever reason, B = no BIOS, U = a BIOS it cannot use
static void die(const char *f, ...) {
    screen_idle_active(&idle, 0);
    va_list a; va_start(a, f); fprintf(logf_, "[2wist] FATAL: "); vfprintf(logf_, f, a); fputc('\n', logf_); va_end(a); fflush(logf_); _exit(2);
}
static const char *envs(const char *k, const char *d) { const char *v = getenv(k); return v && *v ? v : d; }

// ---------------------------------------------------------------- GL / EGL / GBM (헤더 없이 dlsym)
union gbm_handle { void *ptr; int32_t s32; uint32_t u32; int64_t s64; uint64_t u64; };
static void *lgl, *(*egl_gpa)(const char *);
static void *gl_sym(const char *n) { void *p = dlsym(lgl, n); if (!p && egl_gpa) p = egl_gpa(n); return p; }
#define GLF(ret, n, args) static ret (*n) args
GLF(void, glGenTextures, (int, unsigned *)); GLF(void, glBindTexture, (unsigned, unsigned)); GLF(void, glTexParameteri, (unsigned, unsigned, int));
GLF(void, glEGLImageTargetTexture2DOES, (unsigned, void *)); GLF(void, glGenFramebuffers, (int, unsigned *));
GLF(void, glBindFramebuffer, (unsigned, unsigned)); GLF(void, glFramebufferTexture2D, (unsigned, unsigned, unsigned, unsigned, int));
GLF(unsigned, glCheckFramebufferStatus, (unsigned)); GLF(void, glReadPixels, (int, int, int, int, unsigned, unsigned, void *));
GLF(void, glFlush, (void)); GLF(void, glFinish, (void)); GLF(void, glClearColor, (float, float, float, float)); GLF(void, glClear, (unsigned));
GLF(const char *, glGetString, (unsigned)); GLF(void, glDeleteFramebuffers, (int, const unsigned *)); GLF(void, glDeleteTextures, (int, const unsigned *));
GLF(void, glGenRenderbuffers, (int, unsigned *)); GLF(void, glBindRenderbuffer, (unsigned, unsigned));
GLF(void, glRenderbufferStorage, (unsigned, unsigned, int, int)); GLF(void, glFramebufferRenderbuffer, (unsigned, unsigned, unsigned, unsigned));
GLF(void, glDeleteRenderbuffers, (int, const unsigned *));
GLF(void, glViewport, (int, int, int, int)); GLF(void, glDisable, (unsigned)); GLF(void, glEnable, (unsigned)); GLF(void, glScissor, (int, int, int, int)); GLF(void, glColorMask, (unsigned char, unsigned char, unsigned char, unsigned char));
static void *(*gbm_bo_create)(void *, uint32_t, uint32_t, uint32_t, uint32_t);
static void (*gbm_bo_destroy)(void *);
static union gbm_handle (*gbm_bo_get_handle)(void *);
static uint32_t (*gbm_bo_get_stride)(void *);
static uint64_t (*gbm_bo_get_modifier)(void *);
static void *(*eglCreateImageKHR)(void *, void *, unsigned, void *, const int *);
static unsigned (*eglDestroyImageKHR)(void *, void *);
static int (*eglGetError)(void);
static void *gbm, *egl_dpy, *egl_ctx;

// ---------------------------------------------------------------- 화면 (DRM/KMS)
struct screen {            // 0 = 위 패널, 1 = 아래 패널
    uint32_t conn, crtc, plane, blob;
    drmModeModeInfo mode;
    uint32_t p_fb, p_crtc, p_sx, p_sy, p_sw, p_sh, p_cx, p_cy, p_cw, p_ch, p_rot, p_in_fence;   // 플레인 속성 id
    uint32_t c_mode, c_active, n_crtc;                                              // CRTC / 커넥터 속성 id
    uint64_t rot_reflect_y, rot_0;
    unsigned last_seq; int have_seq;
    char name[32];
};
struct buf { void *bo, *img; unsigned tex, fbo; uint32_t fb;
    // TWIST_VK=1: Vulkan image exported as a dma-buf, its KMS handle, and the sync_fd of the last copy into it.
    VkBuffer vbuf; VkDeviceMemory vmem; uint32_t vk_handle; int vk_sync; size_t vk_off;
    // Diagnostic scanout map, opened only for TWIST_CONTENT_TRACE=2.
    int dma_fd;
    uint8_t *map;
    size_t length, stride;
};
static int got_frame; static unsigned vid_w, vid_h;
static int drm_fd = -1, PW, PH;                 // 패널 크기
static struct screen scr[2];
#define NBUF 4
static struct buf bufs[NBUF];                   // 코어가 그리는 버퍼: 화면에 있는 것 / 플립 대기 / 완성돼 차례를 기다리는 것 / 그리는 중
static unsigned depth_rb;
static int FW, FH;                              // 코어 프레임 크기 (400x480 @1x)
static int cur;                                 // 지금 코어가 그리는 버퍼 (주 스레드만 씀)
// 아래는 주 스레드와 화면 스레드가 같이 쓴다 (mx 로 보호)
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_t pres_thr; static int pres_on, pres_stop, wake_fd = -1;
static int pending;                             // 아직 안 온 플립 이벤트 수
static int b_front = -1, b_queued = -1, b_ready = -1;   // 화면에 있는 버퍼 / 플립 대기 / 완성돼 차례를 기다리는 것
static long ready_frame;
static double ready_t0;                         // b_ready 의 프레임이 입력을 읽은 때
static long shown, dropped;
static int modeset_done, need_rects = 1;
static double period = 1.0 / 60, flip_ts;       // 주사 주기, 마지막 플립 시각
static FILE *trf;                               // 시험용 (TWIST_TRACE): 프레임·플립마다 한 줄
static int trace_images;
static long shown_frame;                        // 화면에 올라가려고 대기 중인 그림의 프레임 번호
static long flips, missed_vbl, hitches;         // hitches: 새 그림 사이가 3 주사(50 ms) 이상 벌어진 횟수
static unsigned gap_max;                        // 구간 안에서 가장 길게 벌어진 간격 (주사 수)
static double lat_sum, bot_ts; static long lat_n;      // 입력을 읽은 때 -> 그 그림이 패널에 나간 때
static struct retro_hw_render_callback hw;
static int have_hw;

static uint32_t prop_id(uint32_t obj, uint32_t type, const char *name, uint64_t *reflect_y, uint64_t *rot0) {
    uint32_t id = 0;
    drmModeObjectProperties *pp = drmModeObjectGetProperties(drm_fd, obj, type);
    if (!pp) return 0;
    for (uint32_t i = 0; i < pp->count_props && !id; i++) {
        drmModePropertyRes *p = drmModeGetProperty(drm_fd, pp->props[i]);
        if (!p) continue;
        if (!strcmp(p->name, name)) {
            id = p->prop_id;
            if (reflect_y) for (int e = 0; e < p->count_enums; e++) {
                if (!strcmp(p->enums[e].name, "reflect-y")) *reflect_y = 1ull << p->enums[e].value;
                if (!strcmp(p->enums[e].name, "rotate-0")) *rot0 = 1ull << p->enums[e].value;
            }
        }
        drmModeFreeProperty(p);
    }
    drmModeFreeObjectProperties(pp);
    return id;
}
static uint64_t prop_val(uint32_t obj, uint32_t type, const char *name) {
    uint64_t v = 0;
    drmModeObjectProperties *pp = drmModeObjectGetProperties(drm_fd, obj, type);
    if (!pp) return 0;
    for (uint32_t i = 0; i < pp->count_props; i++) {
        drmModePropertyRes *p = drmModeGetProperty(drm_fd, pp->props[i]);
        if (p && !strcmp(p->name, name)) v = pp->prop_values[i];
        if (p) drmModeFreeProperty(p);
    }
    drmModeFreeObjectProperties(pp);
    return v;
}

static int handoff_fd=-1;
static void display_acquire(void) {
    if(handoff_fd>=0) {
        char ack;
        struct pollfd p={handoff_fd,POLLIN,0};
        if(send(handoff_fd,"R",1,MSG_NOSIGNAL)!=1 || poll(&p,1,3000)<=0 ||
           read(handoff_fd,&ack,1)!=1 || ack!='Y') die("menu handoff failed");
    }
    int ok = 0;
    for (int t = 0; t < 300 && !ok; t++) { if (drmSetMaster(drm_fd) == 0) ok = 1; else usleep(10000); }
    if (!ok) die("DRM master 를 못 얻음 (다른 프로그램이 패널을 쥐고 있음): %s", strerror(errno));
}
static void drm_open(void) {
    int fd=atoi(envs("TWIST_HANDOFF","-1"));
    if(fd>2 && fcntl(fd,F_SETFD,FD_CLOEXEC)==0) handoff_fd=fd;
    drm_fd=open("/dev/dri/card0",O_RDWR|O_CLOEXEC);
    if(drm_fd<0) die("open /dev/dri/card0: %s",strerror(errno));
    if(handoff_fd<0) display_acquire();
    if (drmSetClientCap(drm_fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(drm_fd, DRM_CLIENT_CAP_ATOMIC, 1)) die("atomic KMS 안 됨");
    drmModeRes *res = drmModeGetResources(drm_fd);
    if (!res) die("drmModeGetResources");
    const char *top = envs("BANANA_TOP", "DSI-2");
    int n = 0; uint32_t used_crtc = 0;
    for (int i = 0; i < res->count_connectors && n < 2; i++) {
        drmModeConnector *c = drmModeGetConnector(drm_fd, res->connectors[i]);
        if (!c) continue;
        if (c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) {
            struct screen *s = &scr[n];
            memset(s, 0, sizeof *s);
            snprintf(s->name, sizeof s->name, "%s-%u", drmModeGetConnectorTypeName(c->connector_type), c->connector_type_id);
            s->conn = c->connector_id; s->mode = c->modes[0];
            for (int m = 0; m < c->count_modes; m++) if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { s->mode = c->modes[m]; break; }
            for (int e = 0; e < c->count_encoders && !s->crtc; e++) {
                drmModeEncoder *en = drmModeGetEncoder(drm_fd, c->encoders[e]);
                if (!en) continue;
                for (int k = 0; k < res->count_crtcs; k++)
                    if ((en->possible_crtcs & (1u << k)) && !(used_crtc & (1u << k))) { s->crtc = res->crtcs[k]; used_crtc |= 1u << k; s->blob = k; break; }
                drmModeFreeEncoder(en);
            }
            if (s->crtc) n++;
        }
        drmModeFreeConnector(c);
    }
    if (n < 2) die("연결된 패널이 2개가 아님 (%d)", n);
    if (strcmp(scr[0].name, top)) { struct screen t = scr[0]; scr[0] = scr[1]; scr[1] = t; }   // 위 = 이름이 맞는 것, 없으면 두 번째
    drmModePlaneRes *pr = drmModeGetPlaneResources(drm_fd);
    for (int k = 0; k < 2; k++) {
        struct screen *s = &scr[k]; unsigned idx = s->blob; s->blob = 0;
        for (uint32_t i = 0; pr && i < pr->count_planes && !s->plane; i++) {
            drmModePlane *p = drmModeGetPlane(drm_fd, pr->planes[i]);
            if (!p) continue;
            if ((p->possible_crtcs & (1u << idx)) && prop_val(p->plane_id, DRM_MODE_OBJECT_PLANE, "type") == DRM_PLANE_TYPE_PRIMARY) s->plane = p->plane_id;
            drmModeFreePlane(p);
        }
        if (!s->plane) die("%s: 기본 플레인 없음", s->name);
#define PP(f, nm) s->f = prop_id(s->plane, DRM_MODE_OBJECT_PLANE, nm, NULL, NULL)
        PP(p_fb, "FB_ID"); PP(p_crtc, "CRTC_ID"); PP(p_sx, "SRC_X"); PP(p_sy, "SRC_Y"); PP(p_sw, "SRC_W"); PP(p_sh, "SRC_H");
        PP(p_cx, "CRTC_X"); PP(p_cy, "CRTC_Y"); PP(p_cw, "CRTC_W"); PP(p_ch, "CRTC_H"); PP(p_in_fence, "IN_FENCE_FD");
        s->p_rot = prop_id(s->plane, DRM_MODE_OBJECT_PLANE, "rotation", &s->rot_reflect_y, &s->rot_0);
        s->c_mode = prop_id(s->crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", NULL, NULL);
        s->c_active = prop_id(s->crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE", NULL, NULL);
        s->n_crtc = prop_id(s->conn, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID", NULL, NULL);
        if (drmModeCreatePropertyBlob(drm_fd, &s->mode, sizeof s->mode, &s->blob)) die("mode blob");
        say("%s 패널 %s: conn %u crtc %u plane %u, %ux%u, reflect-y %s", k ? "아래" : "위", s->name, s->conn, s->crtc, s->plane,
            s->mode.hdisplay, s->mode.vdisplay, s->rot_reflect_y ? "있음" : "없음");
    }
    if (pr) drmModeFreePlaneResources(pr);
    drmModeFreeResources(res);
    PW = scr[0].mode.hdisplay; PH = scr[0].mode.vdisplay;
    period = (double)scr[0].mode.htotal * scr[0].mode.vtotal / (scr[0].mode.clock * 1000.0);
    say("주사율 %.3f Hz", 1 / period);
}

static void egl_open(void) {
    void *lgbm = dlopen("libgbm.so.1", RTLD_NOW | RTLD_GLOBAL), *legl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    lgl = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_GLOBAL);
    if (!lgbm || !legl || !lgl) die("dlopen gl: %s", dlerror());
    void *(*gbm_create_device)(int) = dlsym(lgbm, "gbm_create_device");
    gbm_bo_create = dlsym(lgbm, "gbm_bo_create"); gbm_bo_destroy = dlsym(lgbm, "gbm_bo_destroy");
    gbm_bo_get_handle = dlsym(lgbm, "gbm_bo_get_handle"); gbm_bo_get_stride = dlsym(lgbm, "gbm_bo_get_stride");
    gbm_bo_get_modifier = dlsym(lgbm, "gbm_bo_get_modifier");
    void *(*eglGetPlatformDisplay)(unsigned, void *, const long *) = dlsym(legl, "eglGetPlatformDisplay");
    unsigned (*eglInitialize)(void *, int *, int *) = dlsym(legl, "eglInitialize");
    unsigned (*eglBindAPI)(unsigned) = dlsym(legl, "eglBindAPI");
    void *(*eglCreateContext)(void *, void *, void *, const int *) = dlsym(legl, "eglCreateContext");
    unsigned (*eglMakeCurrent)(void *, void *, void *, void *) = dlsym(legl, "eglMakeCurrent");
    eglGetError = dlsym(legl, "eglGetError"); egl_gpa = dlsym(legl, "eglGetProcAddress");
    gbm = gbm_create_device(drm_fd);        // 화면 장치로 만든다 (RetroArch 와 같은 길: Mesa 가 Panfrost 를 뒤에 붙임)
    if (!gbm) die("gbm_create_device");
    egl_dpy = eglGetPlatformDisplay(0x31D7 /*EGL_PLATFORM_GBM_KHR*/, gbm, NULL);
    int a, b; if (!egl_dpy || !eglInitialize(egl_dpy, &a, &b)) die("eglInitialize 0x%x", eglGetError());
    eglBindAPI(0x30A0);
    const int ca[] = {0x3098, 3, 0x30FB, 1, 0x3038};
    egl_ctx = eglCreateContext(egl_dpy, NULL, NULL, ca);
    if (!egl_ctx || !eglMakeCurrent(egl_dpy, NULL, NULL, egl_ctx)) die("EGL context 0x%x", eglGetError());
    eglCreateImageKHR = egl_gpa("eglCreateImageKHR"); eglDestroyImageKHR = egl_gpa("eglDestroyImageKHR");
#define L(n) n = gl_sym(#n); if (!n) die("GL 함수 없음: " #n)
    L(glGenTextures); L(glBindTexture); L(glTexParameteri); L(glEGLImageTargetTexture2DOES); L(glGenFramebuffers); L(glBindFramebuffer);
    L(glFramebufferTexture2D); L(glCheckFramebufferStatus); L(glReadPixels); L(glFlush); L(glFinish); L(glClearColor); L(glClear); L(glGetString);
    L(glDeleteFramebuffers); L(glDeleteTextures); L(glGenRenderbuffers); L(glBindRenderbuffer); L(glRenderbufferStorage); L(glFramebufferRenderbuffer);
    L(glDeleteRenderbuffers); L(glViewport); L(glDisable); L(glColorMask); L(glEnable); L(glScissor);
    say("GL: %s / %s", glGetString(0x1F02), glGetString(0x1F01));
}

static void buf_make(struct buf *b, int w, int h, int with_depth) {
    b->bo = gbm_bo_create(gbm, w, h, DRM_FORMAT_XRGB8888, 1 /*SCANOUT*/ | 4 /*RENDERING*/ | 16 /*LINEAR*/);
    if (!b->bo) die("gbm_bo_create %dx%d", w, h);
    uint32_t hd[4] = {gbm_bo_get_handle(b->bo).u32}, st[4] = {gbm_bo_get_stride(b->bo)}, of[4] = {0};
    if (trace_images == 2) {
        b->stride = st[0];
        b->length = b->stride * h;
        if (drmPrimeHandleToFD(drm_fd, hd[0], DRM_CLOEXEC, &b->dma_fd))
            die("scanout probe export: %s", strerror(errno));
        b->map = mmap(NULL, b->length, PROT_READ, MAP_SHARED, b->dma_fd, 0);
        if (b->map == MAP_FAILED) die("scanout probe map: %s", strerror(errno));
    }
    if (drmModeAddFB2(drm_fd, w, h, DRM_FORMAT_XRGB8888, hd, st, of, &b->fb, 0)) die("drmModeAddFB2: %s", strerror(errno));
    b->img = eglCreateImageKHR(egl_dpy, NULL, 0x30B0 /*EGL_NATIVE_PIXMAP_KHR*/, b->bo, NULL);
    if (!b->img) die("eglCreateImage 0x%x", eglGetError());
    glGenTextures(1, &b->tex); glBindTexture(0x0DE1, b->tex);
    glTexParameteri(0x0DE1, 0x2801, 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601);
    glEGLImageTargetTexture2DOES(0x0DE1, b->img);
    glGenFramebuffers(1, &b->fbo); glBindFramebuffer(0x8D40, b->fbo);
    glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, b->tex, 0);
    if (with_depth && depth_rb) glFramebufferRenderbuffer(0x8D40, 0x821A, 0x8D41, depth_rb);
    unsigned st2 = glCheckFramebufferStatus(0x8D40);
    if (st2 != 0x8CD5) die("FBO 불완전 0x%x", st2);
    glViewport(0, 0, w, h); glDisable(0x0C11); glColorMask(1, 1, 1, 1); glClearColor(0, 0, 0, 1); glClear(0x4000);
    glBindFramebuffer(0x8D40, 0); glBindTexture(0x0DE1, 0);
}
static void buf_free(struct buf *b) {
    if (!b->bo) return;
    if (b->map) { munmap(b->map, b->length); close(b->dma_fd); }
    glDeleteFramebuffers(1, &b->fbo); glDeleteTextures(1, &b->tex);
    if (b->img) eglDestroyImageKHR(egl_dpy, b->img);
    drmModeRmFB(drm_fd, b->fb); gbm_bo_destroy(b->bo); memset(b, 0, sizeof *b);
}

// ---------------------------------------------------------------- Vulkan (TWIST_VK=1, 시험용)
// 코어가 Vulkan 으로 그린 그림(set_image)을 화면 버퍼로 한 번 복사(blit)한다. 화면 버퍼는 Vulkan 이 만든 linear 이미지를
// dma-buf 로 내보내 KMS 에 붙인 것이고, 복사가 끝났다는 신호(sync_fd)를 플레인의 IN_FENCE_FD 로 넘긴다: CPU 는 기다리지 않는다.
// GL 쪽(EGL·메뉴·FPS 표시)은 열지 않는다.
static int vk_on;
static PFN_vkGetInstanceProcAddr vk_gipa;
static PFN_vkGetDeviceProcAddr vk_gdpa;
static VkInstance vk_inst; static VkPhysicalDevice vk_gpu; static VkDevice vk_dev; static VkQueue vk_q; static uint32_t vk_qf;
static const struct retro_hw_render_context_negotiation_interface_vulkan *vk_neg;
static struct retro_hw_render_interface_vulkan vk_if;
static pthread_mutex_t vk_qmx = PTHREAD_MUTEX_INITIALIZER;
static struct retro_vulkan_image vk_src; static int vk_src_ok;
static VkCommandPool vk_pool; static VkCommandBuffer vk_cmd[NBUF]; static VkFence vk_fen[NBUF]; static VkSemaphore vk_sem[NBUF];
static VkPhysicalDeviceMemoryProperties vk_mp;
static long vk_copies;
#define VKFN(X) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindBufferMemory) \
    X(vkGetMemoryFdPropertiesKHR) X(vkCreateCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) \
    X(vkEndCommandBuffer) X(vkCmdPipelineBarrier) X(vkCmdCopyImageToBuffer) X(vkQueueSubmit) X(vkCreateFence) X(vkWaitForFences) X(vkResetFences) \
    X(vkCreateSemaphore) X(vkGetSemaphoreFdKHR) X(vkQueueWaitIdle)
#define VKX(n) static PFN_##n n##_;
VKFN(VKX)
#undef VKX
static void vkcb_set_image(void *h, const struct retro_vulkan_image *img, uint32_t n, const VkSemaphore *sem, uint32_t qf) {
    (void)h; (void)n; (void)sem; (void)qf;
    if (img) { vk_src = *img; vk_src_ok = 1; } else vk_src_ok = 0;
}
static uint32_t vkcb_sync_index(void *h) { (void)h; return 0; }
static uint32_t vkcb_sync_mask(void *h) { (void)h; return 1; }
static void vkcb_set_cmds(void *h, uint32_t n, const VkCommandBuffer *c) { (void)h; (void)n; (void)c; }
static void vkcb_wait_sync(void *h) { (void)h; }
static void vkcb_lock(void *h) { (void)h; pthread_mutex_lock(&vk_qmx); }
static void vkcb_unlock(void *h) { (void)h; pthread_mutex_unlock(&vk_qmx); }
static void vkcb_signal(void *h, VkSemaphore s) { (void)h; (void)s; }
static void vk_open(void) {
    void *l = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!l) die("dlopen libvulkan.so.1: %s", dlerror());
    vk_gipa = (PFN_vkGetInstanceProcAddr)dlsym(l, "vkGetInstanceProcAddr");
    if (!vk_gipa) die("vkGetInstanceProcAddr 없음");
    PFN_vkCreateInstance cinst = (PFN_vkCreateInstance)vk_gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "2wist", .apiVersion = VK_API_VERSION_1_1};
    const VkApplicationInfo *ai = vk_neg && vk_neg->get_application_info ? vk_neg->get_application_info() : &app;
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = ai};
    VkResult r = cinst(&ici, NULL, &vk_inst);
    if (r) die("vkCreateInstance %d", r);
    PFN_vkEnumeratePhysicalDevices epd = (PFN_vkEnumeratePhysicalDevices)vk_gipa(vk_inst, "vkEnumeratePhysicalDevices");
    uint32_t n = 1; r = epd(vk_inst, &n, &vk_gpu);
    if ((r && r != VK_INCOMPLETE) || !n) die("Vulkan 장치 없음 (%d)", r);
    const char *ext[] = {"VK_KHR_external_memory_fd", "VK_EXT_external_memory_dma_buf", "VK_KHR_external_semaphore_fd"};
    struct retro_vulkan_context ctx = {0};
    if (!vk_neg || !vk_neg->create_device) die("코어가 Vulkan 장치 만들기를 안 넘김");
    if (!vk_neg->create_device(&ctx, vk_inst, vk_gpu, VK_NULL_HANDLE, vk_gipa, ext, 3, NULL, 0, NULL)) die("코어의 Vulkan 장치 만들기 실패");
    vk_dev = ctx.device; vk_q = ctx.queue; vk_qf = ctx.queue_family_index; vk_gpu = ctx.gpu;
    vk_gdpa = (PFN_vkGetDeviceProcAddr)vk_gipa(vk_inst, "vkGetDeviceProcAddr");
#define VKX(n) n##_ = (PFN_##n)vk_gdpa(vk_dev, #n); if (!n##_) die("Vulkan 함수 없음: " #n);
    VKFN(VKX)
#undef VKX
    ((PFN_vkGetPhysicalDeviceMemoryProperties)vk_gipa(vk_inst, "vkGetPhysicalDeviceMemoryProperties"))(vk_gpu, &vk_mp);
    VkPhysicalDeviceProperties pr; ((PFN_vkGetPhysicalDeviceProperties)vk_gipa(vk_inst, "vkGetPhysicalDeviceProperties"))(vk_gpu, &pr);
    say("Vulkan: %s, API %u.%u.%u, 드라이버 %08x, 큐 %u", pr.deviceName, VK_API_VERSION_MAJOR(pr.apiVersion), VK_API_VERSION_MINOR(pr.apiVersion),
        VK_API_VERSION_PATCH(pr.apiVersion), pr.driverVersion, vk_qf);
    VkCommandPoolCreateInfo pci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = vk_qf};
    if (vkCreateCommandPool_(vk_dev, &pci, NULL, &vk_pool)) die("vkCreateCommandPool");
    VkCommandBufferAllocateInfo cai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = vk_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = NBUF};
    if (vkAllocateCommandBuffers_(vk_dev, &cai, vk_cmd)) die("vkAllocateCommandBuffers");
    for (int i = 0; i < NBUF; i++) {
        VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
        VkExportSemaphoreCreateInfo esi = {.sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, .handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT};
        VkSemaphoreCreateInfo sci = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &esi};
        if (vkCreateFence_(vk_dev, &fci, NULL, &vk_fen[i]) || vkCreateSemaphore_(vk_dev, &sci, NULL, &vk_sem[i])) die("Vulkan 펜스/세마포어");
    }
    vk_if = (struct retro_hw_render_interface_vulkan){
        .interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN, .interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION,
        .handle = NULL, .instance = vk_inst, .gpu = vk_gpu, .device = vk_dev, .get_device_proc_addr = vk_gdpa, .get_instance_proc_addr = vk_gipa,
        .queue = vk_q, .queue_index = vk_qf, .set_image = vkcb_set_image, .get_sync_index = vkcb_sync_index, .get_sync_index_mask = vkcb_sync_mask,
        .set_command_buffers = vkcb_set_cmds, .wait_sync_index = vkcb_wait_sync, .lock_queue = vkcb_lock, .unlock_queue = vkcb_unlock,
        .set_signal_semaphore = vkcb_signal};
}
static void vk_buf_make(struct buf *b, int w, int h) {
    b->vk_sync = b->dma_fd = -1;
    struct drm_mode_create_dumb c = {.width = w, .height = h, .bpp = 32};
    if (ioctl(drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &c)) die("화면 버퍼 만들기 %dx%d: %s", w, h, strerror(errno));
    b->vk_handle = c.handle; b->stride = c.pitch; b->length = c.size; b->vk_off = 0;
    if (drmPrimeHandleToFD(drm_fd, c.handle, DRM_CLOEXEC | DRM_RDWR, &b->dma_fd)) die("화면 버퍼 내보내기: %s", strerror(errno));
    uint32_t hd[4] = {c.handle}, st[4] = {c.pitch}, of[4] = {0};
    if (drmModeAddFB2(drm_fd, w, h, DRM_FORMAT_XBGR8888, hd, st, of, &b->fb, 0)) die("Vulkan 화면 버퍼 drmModeAddFB2: %s", strerror(errno));
    VkExternalMemoryBufferCreateInfo emi = {.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT};
    VkBufferCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .pNext = &emi, .size = c.size, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    if (vkCreateBuffer_(vk_dev, &ci, NULL, &b->vbuf)) die("화면 버퍼 vkCreateBuffer %dx%d", w, h);
    VkMemoryRequirements req; vkGetBufferMemoryRequirements_(vk_dev, b->vbuf, &req);
    VkMemoryFdPropertiesKHR fp = {.sType = VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR};
    uint32_t bits = req.memoryTypeBits;
    if (!vkGetMemoryFdPropertiesKHR_(vk_dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, b->dma_fd, &fp)) bits &= fp.memoryTypeBits;
    if (!bits || req.size > c.size) die("화면 버퍼를 가져올 메모리 종류 없음 (%x, %zu/%zu)", req.memoryTypeBits, (size_t)req.size, (size_t)c.size);
    VkImportMemoryFdInfoKHR im = {.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, .fd = dup(b->dma_fd)};
    VkMemoryAllocateInfo mai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &im, .allocationSize = c.size, .memoryTypeIndex = (uint32_t)__builtin_ctz(bits)};
    VkResult r = vkAllocateMemory_(vk_dev, &mai, NULL, &b->vmem);      // 성공하면 im.fd 는 드라이버 것이 된다
    if (r || vkBindBufferMemory_(vk_dev, b->vbuf, b->vmem, 0)) die("화면 버퍼 가져오기 실패 (%d)", r);
}
static void vk_buf_free(struct buf *b) {
    if (!b->vbuf) return;
    if (b->vk_sync >= 0) close(b->vk_sync);
    if (b->map) munmap(b->map, b->length);
    drmModeRmFB(drm_fd, b->fb);
    close(b->dma_fd);
    vkDestroyBuffer_(vk_dev, b->vbuf, NULL); vkFreeMemory_(vk_dev, b->vmem, NULL);
    struct drm_mode_destroy_dumb dd = {.handle = b->vk_handle}; ioctl(drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dd);
    memset(b, 0, sizeof *b); b->vk_sync = b->dma_fd = -1;
}
// 코어 그림을 화면 버퍼 bi 로 복사한다 (주 스레드). 1 = 복사함
static int vk_frame(int bi) {
    if (!vk_src_ok || !vk_src.create_info.image) return 0;
    struct buf *b = &bufs[bi];
    vkWaitForFences_(vk_dev, 1, &vk_fen[bi], VK_TRUE, UINT64_MAX); vkResetFences_(vk_dev, 1, &vk_fen[bi]);
    VkCommandBuffer c = vk_cmd[bi];
    VkCommandBufferBeginInfo cbi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vkBeginCommandBuffer_(c, &cbi);
    VkImage src = vk_src.create_info.image;
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageMemoryBarrier pre = {
         .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_READ_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
         .oldLayout = vk_src.image_layout, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = src, .subresourceRange = rng};
    vkCmdPipelineBarrier_(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &pre);
    // 크기가 막 바뀐 첫 장은 겹치는 부분만 (버퍼는 다음 장부터 새 크기다)
    uint32_t cw = (int)vid_w < FW ? vid_w : (unsigned)FW, ch = (int)vid_h < FH ? vid_h : (unsigned)FH;
    VkBufferImageCopy cp = {.bufferRowLength = (uint32_t)(b->stride / 4), .bufferImageHeight = (uint32_t)FH,
                            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {cw, ch, 1}};
    vkCmdCopyImageToBuffer_(c, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b->vbuf, 1, &cp);
    VkImageMemoryBarrier post = {
         .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
         .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .newLayout = vk_src.image_layout,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = src, .subresourceRange = rng};
    VkBufferMemoryBarrier pb = {.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .buffer = b->vbuf, .size = VK_WHOLE_SIZE};
    vkCmdPipelineBarrier_(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 1, &pb, 1, &post);
    vkEndCommandBuffer_(c);
    VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c, .signalSemaphoreCount = 1, .pSignalSemaphores = &vk_sem[bi]};
    pthread_mutex_lock(&vk_qmx);
    VkResult r = vkQueueSubmit_(vk_q, 1, &si, vk_fen[bi]);
    pthread_mutex_unlock(&vk_qmx);
    if (r) die("vkQueueSubmit %d", r);
    VkSemaphoreGetFdInfoKHR sgi = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, .semaphore = vk_sem[bi], .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT};
    int fd = -1;
    if (vkGetSemaphoreFdKHR_(vk_dev, &sgi, &fd)) fd = -1;
    pthread_mutex_lock(&mx);
    if (b->vk_sync >= 0) close(b->vk_sync);
    b->vk_sync = fd;
    pthread_mutex_unlock(&mx);
    vk_copies++;
    return 1;
}
// 화면 저장용: 화면 버퍼를 GL 순서(아래 줄부터) RGBA 로 읽는다
static void vk_read(int bi, unsigned char *px) {
    struct buf *b = &bufs[bi];
    vkWaitForFences_(vk_dev, 1, &vk_fen[bi], VK_TRUE, UINT64_MAX);
    if (!b->map) { struct drm_mode_map_dumb md = {.handle = b->vk_handle}; b->map = ioctl(drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &md) ? MAP_FAILED : mmap(NULL, b->length, PROT_READ, MAP_SHARED, drm_fd, md.offset); if (b->map == MAP_FAILED) { b->map = NULL; return; } }
    struct dma_buf_sync sy = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ}; ioctl(b->dma_fd, DMA_BUF_IOCTL_SYNC, &sy);
    for (int y = 0; y < FH; y++) memcpy(px + (size_t)(FH - 1 - y) * FW * 4, b->map + b->vk_off + (size_t)y * b->stride, (size_t)FW * 4);
    sy.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ; ioctl(b->dma_fd, DMA_BUF_IOCTL_SYNC, &sy);
}
static void bufs_make(int w, int h) {
    FW = w; FH = h;
    if (vk_on) {
        for (int i = 0; i < NBUF; i++) vk_buf_make(&bufs[i], w, h);
        cur = 0; need_rects = 1;
        say("Vulkan 화면 버퍼 %dx%d x%d, pitch %zu, KMS 펜스 %s", w, h, NBUF, bufs[0].stride, scr[0].p_in_fence ? "있음" : "없음");
        return;
    }
    if (have_hw && (hw.depth || hw.stencil)) {
        glGenRenderbuffers(1, &depth_rb); glBindRenderbuffer(0x8D41, depth_rb); glRenderbufferStorage(0x8D41, 0x88F0, w, h);
    }
    for (int i = 0; i < NBUF; i++) buf_make(&bufs[i], w, h, 1);
    glFinish();
    cur = 0; need_rects = 1;
    say("버퍼 %dx%d x%d (%.1f MB)", w, h, NBUF, w * h * 4 * NBUF / 1048576.0);
}
static uintptr_t get_fb(void) { return bufs[cur].fbo; }
static retro_proc_address_t get_proc(const char *n) { return (retro_proc_address_t)gl_sym(n); }

// 코어 프레임 안에서 위/아래 화면이 있는 곳 (기본 배치: 위 400x240, 그 아래 가운데 320x240). 화면 좌표(위가 0).
// TWIST_LAYOUT=single = one-screen cores (PS2): the whole core frame on both panels (4:3, centred).
static int layout_single = -1;
// TWIST_BOTTOM=off: the lower panel is switched off (CRTC inactive) while the game runs and switched back on at exit.
// Only the top panel gets frames. 2wist uses this until the lower screen has a job.
static int bottom_off = -1;
static int bottom_is_off(void) {
    if (bottom_off < 0) { const char *b = getenv("TWIST_BOTTOM"); bottom_off = b && !strcmp(b, "off"); }
    return bottom_off;
}
static void screen_rect(int s, int *x, int *y, int *w, int *h) {
    if (layout_single < 0) { const char *l = getenv("TWIST_LAYOUT"); layout_single = l && !strcmp(l, "single"); }
    if (layout_single) { *x = 0; *y = 0; *w = FW; *h = FH; return; }
    double k = FW / 400.0;
    if (s == 0) { *x = 0; *y = 0; *w = FW; *h = (int)(240 * k); }
    else { *x = (int)(40 * k); *y = (int)(240 * k); *w = (int)(320 * k); *h = FH - (int)(240 * k); }
}
// 패널 안에서 그 화면이 놓일 곳 (비율 유지, 가운데)
static int panel_wide;
static void panel_rect(int s, int *x, int *y, int *w, int *h) {
    int sx, sy, sw, sh; screen_rect(s, &sx, &sy, &sw, &sh);
    if (layout_single) { sw = panel_wide?16:4; sh = panel_wide?9:3; }
    *w = PW; *h = PW * sh / sw;
    if (*h > PH) { *h = PH; *w = PH * sw / sh; }
    *w &= ~1; *h &= ~1;
    *x = (PW - *w) / 2; *y = (PH - *h) / 2;
}

static void trace_scanout(const struct buf *b, long frame) {
    int x, y, width, height;
    screen_rect(0, &x, &y, &width, &height);
    double start = now();
    struct dma_buf_sync sync = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
    if (ioctl(b->dma_fd, DMA_BUF_IOCTL_SYNC, &sync)) die("scanout probe read: %s", strerror(errno));
    uint64_t hash = UINT64_C(14695981039346656037);
    // Reading every word of uncached scanout memory can cost a VBlank.
    // Use a fixed 4x4 sampling grid. Mode 1 is the full-image reference.
    for (int row = FH - y - height; row < FH - y; row += 4) {
        const uint32_t *pixels = (const uint32_t *)(b->map + row * b->stride) + x;
        for (int i = 0; i < width; i += 4) {
            hash ^= pixels[i] & 0xffffff;
            hash *= UINT64_C(1099511628211);
        }
    }
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    if (ioctl(b->dma_fd, DMA_BUF_IOCTL_SYNC, &sync)) die("scanout probe end: %s", strerror(errno));
    fprintf(trf, "H %ld %016llx %.3f\n", frame, (unsigned long long)hash, (now()-start)*1000);
}
static double commit_cost, queued_t0;
static void on_flip(int fd, unsigned seq, unsigned sec, unsigned usec, unsigned crtc, void *u) {
    (void)fd; (void)u;
    if (pending > 0 && --pending == 0) {            // 두 패널 모두 넘어감: 대기하던 버퍼가 화면에, 그 전 버퍼는 다시 쓸 수 있음
        if (b_queued >= 0) { b_front = b_queued; b_queued = -1; }
        pthread_cond_broadcast(&cv);
    }
    for (int s = 0; s < 2; s++) if (scr[s].crtc == crtc) {
        if (scr[s].have_seq && seq - scr[s].last_seq > 1 && s == 0) { unsigned g = seq - scr[s].last_seq; missed_vbl += g - 1; if (g >= 3) hitches++; if (g > gap_max) gap_max = g; }
        scr[s].last_seq = seq; scr[s].have_seq = 1;
        if (s == 1) bot_ts = sec + usec * 1e-6;
        if (s == 0 && trace_images == 2) {
            int displayed = b_queued >= 0 ? b_queued : b_front;
            if (displayed >= 0) trace_scanout(&bufs[displayed], shown_frame);
        }
        if (s == 0 && trf) fprintf(trf, "F %u %.4f %ld\n", seq, sec + usec * 1e-6 - t_start, shown_frame);
        if (s == 0) { flip_ts = sec + usec * 1e-6; flips++; if (queued_t0) { lat_sum += flip_ts - queued_t0; lat_n++; queued_t0 = 0; } }
    }
}
static void board_plane(drmModeAtomicReq *r, struct screen *c) {
    drmModeAtomicAddProperty(r, c->plane, c->p_fb, board_fb()); drmModeAtomicAddProperty(r, c->plane, c->p_crtc, c->crtc);
    drmModeAtomicAddProperty(r, c->plane, c->p_sx, 0); drmModeAtomicAddProperty(r, c->plane, c->p_sy, 0);
    drmModeAtomicAddProperty(r, c->plane, c->p_sw, (uint64_t)PW << 16); drmModeAtomicAddProperty(r, c->plane, c->p_sh, (uint64_t)PH << 16);
    drmModeAtomicAddProperty(r, c->plane, c->p_cx, 0); drmModeAtomicAddProperty(r, c->plane, c->p_cy, 0);
    drmModeAtomicAddProperty(r, c->plane, c->p_cw, PW); drmModeAtomicAddProperty(r, c->plane, c->p_ch, PH);
    if (c->p_rot && c->rot_0) drmModeAtomicAddProperty(r, c->plane, c->p_rot, c->rot_0);
}
// While the light of the lower panel is off nothing needs to be read out of memory for it 60 times a second: its plane goes, and comes back with the light. (with mx held, no flip pending)
static int lower_shown = 1;
static void lower_plane(void) {
    int want = !board_is_dark(); if (want == lower_shown) return;
    struct screen *c = &scr[1]; drmModeAtomicReq *r = drmModeAtomicAlloc();
    if (want) board_plane(r, c); else { drmModeAtomicAddProperty(r, c->plane, c->p_fb, 0); drmModeAtomicAddProperty(r, c->plane, c->p_crtc, 0); }
    int e = drmModeAtomicCommit(drm_fd, r, DRM_MODE_ATOMIC_NONBLOCK, NULL); drmModeAtomicFree(r);
    if (e && e != -EBUSY) say("아래 화면 플레인: %s", strerror(-e));
    if (e != -EBUSY) lower_shown = want;
}
// 코어 버퍼 b 를 두 패널에 올린다. 0 = 됨. (mx 를 쥔 채 부른다)
static int present(int b) {
    drmModeAtomicReq *r = drmModeAtomicAlloc();
    // 첫 번째는 패널을 켜는 일(오래 걸릴 수 있음)이라 끝날 때까지 기다린다. 그 뒤는 기다리지 않고 플립 이벤트를 받는다
    unsigned flags = modeset_done ? DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT : DRM_MODE_ATOMIC_ALLOW_MODESET;
    for (int s = 0; s < 2; s++) {
        struct screen *c = &scr[s];
        if (s == 1 && bottom_is_off()) {
            if (!modeset_done) {        // 아래 패널: 플레인을 떼고 CRTC 를 끈다 (패널 꺼짐)
                drmModeAtomicAddProperty(r, c->plane, c->p_fb, 0); drmModeAtomicAddProperty(r, c->plane, c->p_crtc, 0);
                drmModeAtomicAddProperty(r, c->crtc, c->c_active, 0);
                say("%s: 꺼 둠 (TWIST_BOTTOM=off)", c->name);
            }
            continue;
        }
        if (s == 1 && board_fb() && modeset_done) continue;            // the dashboard has its own buffer and stays
        if (!modeset_done) {
            drmModeAtomicAddProperty(r, c->conn, c->n_crtc, c->crtc);
            drmModeAtomicAddProperty(r, c->crtc, c->c_mode, c->blob);
            drmModeAtomicAddProperty(r, c->crtc, c->c_active, 1);
        }
        if (s == 1 && board_fb()) {
            board_plane(r, c);
            continue;
        }
        drmModeAtomicAddProperty(r, c->plane, c->p_fb, bufs[b].fb);
        if (vk_on && c->p_in_fence && bufs[b].vk_sync >= 0) drmModeAtomicAddProperty(r, c->plane, c->p_in_fence, (uint64_t)bufs[b].vk_sync);
        if (need_rects) {
            int sx, sy, sw, sh, dx, dy, dw, dh;
            screen_rect(s, &sx, &sy, &sw, &sh); panel_rect(s, &dx, &dy, &dw, &dh);
            // 코어는 아래가 원점(GL)으로 그리므로 버퍼 안에서는 위아래가 뒤집혀 있다: 자를 곳을 뒤집어 잡고, 플레인이 다시 뒤집는다
            int my = vk_on ? sy : FH - (sy + sh);     // Vulkan 그림은 위가 원점: 뒤집지 않는다
            drmModeAtomicAddProperty(r, c->plane, c->p_crtc, c->crtc);
            drmModeAtomicAddProperty(r, c->plane, c->p_sx, (uint64_t)sx << 16); drmModeAtomicAddProperty(r, c->plane, c->p_sy, (uint64_t)my << 16);
            drmModeAtomicAddProperty(r, c->plane, c->p_sw, (uint64_t)sw << 16); drmModeAtomicAddProperty(r, c->plane, c->p_sh, (uint64_t)sh << 16);
            drmModeAtomicAddProperty(r, c->plane, c->p_cx, dx); drmModeAtomicAddProperty(r, c->plane, c->p_cy, dy);
            drmModeAtomicAddProperty(r, c->plane, c->p_cw, dw); drmModeAtomicAddProperty(r, c->plane, c->p_ch, dh);
            drmModeAtomicAddProperty(r, c->plane, c->p_rot, c->rot_0 | (vk_on ? 0 : c->rot_reflect_y));
            if (!modeset_done) say("%s: 버퍼 (%d,%d %dx%d) -> 패널 (%d,%d %dx%d)", c->name, sx, my, sw, sh, dx, dy, dw, dh);
        }
    }
    double t = now();
    int e = drmModeAtomicCommit(drm_fd, r, flags, NULL);
    commit_cost += now() - t;
    drmModeAtomicFree(r);
    if (e) return e;
    if (vk_on && bufs[b].vk_sync >= 0) { close(bufs[b].vk_sync); bufs[b].vk_sync = -1; }   // 커널이 펜스를 붙잡았다
    if (modeset_done) { pending = bottom_is_off() || board_fb() ? 1 : 2; b_queued = b; } else b_front = b;
    modeset_done = 1; need_rects = 0;
    return 0;
}
// 화면 스레드: 플립 이벤트를 받고, 앞 플립이 끝나 있으면 기다리던 그림(b_ready)을 바로 올린다
static void *presenter(void *arg) {
    (void)arg;
    prctl(PR_SET_NAME, "2wist:present");
    struct pollfd pf[2] = {{drm_fd, POLLIN, 0}, {wake_fd, POLLIN, 0}};
    pthread_mutex_lock(&mx);
    while (!pres_stop) {
        int retry = pending == 0 && (b_ready >= 0 || (modeset_done && board_fb() && lower_shown == board_is_dark()));       // 올릴 것이 남아 있으면(commit 이 EBUSY 였음) 곧 다시 해 본다
        pthread_mutex_unlock(&mx);
        poll(pf, 2, retry ? 2 : 500);
        pthread_mutex_lock(&mx);
        if (pf[1].revents & POLLIN) { uint64_t v; if (read(wake_fd, &v, sizeof v) < 0) {} }
        if (pf[0].revents & POLLIN) { drmEventContext ev = {.version = 3, .page_flip_handler2 = on_flip}; drmHandleEvent(drm_fd, &ev); }
        if (pending == 0 && modeset_done && board_fb()) lower_plane();
        if (pending == 0 && b_ready >= 0 && !pres_stop) {
            int e = present(b_ready);
            if (e == 0) { queued_t0 = ready_t0; shown_frame = ready_frame; b_ready = -1; shown++; pthread_cond_broadcast(&cv); }
            else if (e != -EBUSY) { say("commit 실패: %s", strerror(-e)); b_ready = -1; pthread_cond_broadcast(&cv); }
        }
    }
    pthread_mutex_unlock(&mx);
    return NULL;
}
static void presenter_start(void) {
    if (wake_fd < 0) wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    pres_stop = 0;
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256 * 1024);   // 기본 8 MB 스택은 필요 없다
    if (pthread_create(&pres_thr, &at, presenter, NULL)) die("pthread_create");
    pthread_attr_destroy(&at);
    struct sched_param sp = {.sched_priority = 2};
    pthread_setschedparam(pres_thr, SCHED_FIFO, &sp);     // 하는 일이 아주 짧다: 주사 직후 바로 깨어나게 (안 되면 그냥 둔다)
    pres_on = 1;
}
// 화면 스레드를 멈춘다. 남은 플립 이벤트는 여기서 받아 낸다
static void presenter_stop(void) {
    if (!pres_on) return;
    pthread_mutex_lock(&mx); pres_stop = 1; pthread_mutex_unlock(&mx);
    uint64_t one = 1; if (write(wake_fd, &one, sizeof one) < 0) {}
    pthread_join(pres_thr, NULL); pres_on = 0;
    double t = now(); struct pollfd pf = {drm_fd, POLLIN, 0};
    while (pending > 0 && now() - t < 0.3) if (poll(&pf, 1, 50) > 0) { drmEventContext ev = {.version = 3, .page_flip_handler2 = on_flip}; drmHandleEvent(drm_fd, &ev); }
    pending = 0; b_ready = b_queued = -1;
}
// 주 스레드: 방금 그린 버퍼(cur)를 내놓고, 다음에 그릴 빈 버퍼를 고른다
static long pub_frame;
static void publish(double t0) {
    pthread_mutex_lock(&mx);
    if (b_ready >= 0) dropped++;                        // 차례를 기다리던 그림이 아직 못 나갔다: 더 새 그림으로 바꾼다
    b_ready = cur; ready_t0 = t0; ready_frame = pub_frame;
    for (int i = 0; i < NBUF; i++) if (i != b_front && i != b_queued && i != b_ready) { cur = i; break; }
    pthread_mutex_unlock(&mx);
    uint64_t one = 1; if (write(wake_fd, &one, sizeof one) < 0) {}
}
// 내놓은 그림을 화면 스레드가 가져갈 때까지(= 앞 플립이 끝날 때까지) 기다린다
static void wait_taken(void) {
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += 250000000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
    pthread_mutex_lock(&mx);
    while (b_ready >= 0) if (pthread_cond_timedwait(&cv, &mx, &ts)) break;
    pthread_mutex_unlock(&mx);
}

// ---------------------------------------------------------------- 소리 (ALSA)
// 코어는 에뮬레이션이 간 만큼만 소리를 낸다. 게임이 60 을 못 내면 그만큼 소리가 모자란다.
//  - 버퍼(기본 170 ms)에 a_target(64 ms)쯤 차 있게 재생 속도를 ±1% 조절한다 (시계 차이와 작은 흔들림).
//  - 그래도 a_low(40 ms) 아래로 내려가면, 방금 낸 소리 끝에서 가장 비슷하게 이어지는 8~25 ms 를 찾아 한 번 더 붙인다
//    (음높이는 그대로, 길이만 늘어남). 버퍼가 비어 뚝 끊기고 다시 채우는 것보다 훨씬 덜 거슬린다.
//  - 긴 멈춤(셰이더·장면 전환)으로 정말 비면 짧은 무음(24 ms) 뒤에 서서히 키워 다시 시작한다.
static snd_pcm_t *pcm;
static double a_in_rate = 32728, a_pos;          // a_pos: 다음 출력 샘플의 입력 위치 (-1..0 = 앞 묶음의 마지막 샘플과 사이)
static int16_t a_prev[2];
static snd_pcm_uframes_t a_buf;
static long a_target, a_low, a_fill;
static long a_under, a_drop, a_frames, a_stretch;
static int a_fade, a_since, a_grain;
#define AH 2048
static int16_t a_hist[2 * AH]; static int a_hn; // 방금 내보낸 소리 (늘여 붙일 재료)
static void audio_restart(int err) {
    static const int16_t z[2 * 1024];
    a_under++; snd_pcm_recover(pcm, err, 1);
    long want = a_low * 6 / 10;
    while (want > 0) { snd_pcm_sframes_t n = snd_pcm_writei(pcm, z, want > 1024 ? 1024 : want); if (n <= 0) break; want -= n; }
    a_hn = 0; a_fade = 128; a_since = 0; a_grain = 0;
}
// 0 = 다 씀. 버퍼가 꽉 차서 못 쓴 것은 버린다
static void a_write(const int16_t *s, int n, int real) {
    snd_pcm_sframes_t w = snd_pcm_writei(pcm, s, n);
    if (w == -EPIPE || w == -ESTRPIPE) { audio_restart((int)w); return; }
    if (w < 0) w = 0;
    if (w < n) a_drop += n - w;
    a_fill += w; if (real) a_since += w;
    n = (int)w; if (!n) return;
    if (n >= AH) { memcpy(a_hist, s + 2 * (n - AH), sizeof a_hist); a_hn = AH; return; }
    if (a_hn + n > AH) { int d = a_hn + n - AH; memmove(a_hist, a_hist + 2 * d, 4 * (a_hn - d)); a_hn -= d; }
    memcpy(a_hist + 2 * a_hn, s, 4 * n); a_hn += n;
}
static void audio_stretch(void) {
    enum { W = 192, KMIN = 384, KMAX = 1200 };
    static int16_t g[2 * KMAX];
    if (a_hn < KMAX + W) return;
    const int16_t *e = a_hist + 2 * a_hn, *a = e - 2 * W;
    long best = 0x7fffffff; int bk = 0;
    for (int k = KMIN; k <= KMAX; k += 2) {
        const int16_t *b = a - 2 * k; long sad = 0;
        for (int i = 0; i < 2 * W && sad < best; i += 4) { int d = (a[i] + a[i + 1]) - (b[i] + b[i + 1]); sad += d < 0 ? -d : d; }
        if (sad < best) { best = sad; bk = k; }
    }
    memcpy(g, e - 2 * bk, 4 * bk);
    a_write(g, bk, 0); a_stretch += bk; a_since = 0; a_grain = bk;
}
static void audio_open(double rate) {
    a_in_rate = rate;
    if (getenv("TWIST_NOAUDIO")) return;
    // The list's own sound may still be playing out: that process gives the device back within a second
    int e = 0, tries = 0; while ((e = snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK)) == -EBUSY && tries < 150) { tries++; usleep(10000); }
    if (tries) say("소리 장치를 %d ms 기다림", tries * 10);
    if (e < 0) { say("소리 장치를 못 엶: %s", snd_strerror(e)); pcm = NULL; return; }
    snd_pcm_uframes_t bs = atoi(envs("TWIST_AUDIO_MS", "170")) * 48, per = 480;
    snd_pcm_hw_params_t *hp; snd_pcm_hw_params_alloca(&hp);
    unsigned r = 48000; int ok = 0;
    if (snd_pcm_hw_params_any(pcm, hp) >= 0 && snd_pcm_hw_params_set_access(pcm, hp, SND_PCM_ACCESS_RW_INTERLEAVED) >= 0 &&
        snd_pcm_hw_params_set_format(pcm, hp, SND_PCM_FORMAT_S16_LE) >= 0 && snd_pcm_hw_params_set_channels(pcm, hp, 2) >= 0 &&
        snd_pcm_hw_params_set_rate_near(pcm, hp, &r, 0) >= 0 && r == 48000 && snd_pcm_hw_params_set_buffer_size_near(pcm, hp, &bs) >= 0) {
        snd_pcm_hw_params_set_period_size_near(pcm, hp, &per, 0);
        ok = snd_pcm_hw_params(pcm, hp) >= 0;
    }
    if (!ok && snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 48000, 1, 170000) < 0) {
        say("소리 설정 실패"); snd_pcm_close(pcm); pcm = NULL; return;
    }
    snd_pcm_get_params(pcm, &a_buf, &per);
    snd_pcm_sw_params_t *sp; snd_pcm_sw_params_alloca(&sp);
    if (snd_pcm_sw_params_current(pcm, sp) >= 0) { snd_pcm_sw_params_set_start_threshold(pcm, sp, 1); snd_pcm_sw_params(pcm, sp); }
    a_target = 64 * 48; a_low = 40 * 48;
    if (a_target > (long)a_buf / 2) { a_target = a_buf / 2; a_low = a_target * 5 / 8; }
    say("소리: 코어 %.0f Hz -> 48000 Hz, 버퍼 %lu 프레임 (%.0f ms), 주기 %lu, 목표 %ld ms", rate, (unsigned long)a_buf, a_buf / 48.0, (unsigned long)per, a_target / 48);
    a_under--; audio_restart(0);
}
// 메뉴를 열 때 소리를 멈추고, 닫을 때 다시 시작한다
static void audio_pause(int on) {
    if (!pcm) return;
    if (on) snd_pcm_drop(pcm); else { snd_pcm_prepare(pcm); a_under--; audio_restart(0); }
}
static size_t audio_batch(const int16_t *d, size_t n) {
    a_frames += n;
    if (!pcm || !n) return n;
    static int16_t out[2 * 2048];
    snd_pcm_sframes_t av = snd_pcm_avail(pcm);
    if (av < 0) { audio_restart((int)av); av = snd_pcm_avail(pcm); if (av < 0) return n; }
    a_fill = (long)a_buf - av;
    if (ff_on && a_fill > a_target) return n;                    // 빨리 감기: 버퍼가 받을 만큼만 낸다
    double e = (double)(a_fill - a_target) / a_target; e = e < -1 ? -1 : e > 1 ? 1 : e;
    double step = a_in_rate / 48000.0 * (1.0 + 0.01 * e);        // 버퍼가 차면 조금 빨리, 비면 조금 천천히
    size_t o = 0;
    double p = a_pos;
    for (;;) {
        long i = (long)(p < 0 ? -1 : p);
        if (i + 1 >= (long)n) break;
        double f = p - i;
        const int16_t *x = i < 0 ? a_prev : d + 2 * i, *y = d + 2 * (i + 1);
        int l = (int)(x[0] + (y[0] - x[0]) * f), r = (int)(x[1] + (y[1] - x[1]) * f);
        if (a_fade) { l = l * (128 - a_fade) / 128; r = r * (128 - a_fade) / 128; a_fade--; }
        out[2 * o] = (int16_t)l; out[2 * o + 1] = (int16_t)r;
        p += step;
        if (++o == 2048) { a_write(out, o, 1); o = 0; }
    }
    a_pos = p - n; a_prev[0] = d[2 * n - 2]; a_prev[1] = d[2 * n - 1];
    if (o) a_write(out, o, 1);
    if (a_fill < a_low && a_since >= a_grain && !ff_on) audio_stretch();
    return n;
}
static void audio_one(int16_t l, int16_t r) { int16_t s[2] = {l, r}; audio_batch(s, 1); }

// ---------------------------------------------------------------- 입력 (evdev)
enum { PAD_PORTS=8, PAD_FDS=PAD_PORTS+1 };
static int pad_fd[PAD_FDS], pad_port[PAD_FDS], n_pad, touch_fd = -1, pad_watch = -1;      // pad_port: -1 = not a pad (the back button beside F)
static char pad_dev[PAD_FDS][32]; static unsigned pad_used;             // the device of each, and one bit for every port that is taken
static struct extra_pad {
    uint16_t buttons;
    int hat[2], min[4], max[4];
    int16_t axes[4];
} extra[PAD_PORTS];
static uint16_t pad;                      // RETRO_DEVICE_ID_JOYPAD_* 비트
static int f_held, f_combo, pad_block, hat_x, hat_y;
static double f_t0;
static int16_t stick[4];                  // 왼쪽 x y, 오른쪽 x y
static int stick_in[4];                                                 // the same before the player's calibration (menu/stick_cal.h)
static struct stick_cal cal; static struct stick_try cal_try;           // cal_try.phase: the player is calibrating right now
static void axis_in(int a, int v, int min, int max) {
    double x = (v - (min + max) / 2.0) / ((max - min) / 2.0); x = x < -1 ? -1 : x > 1 ? 1 : x;
    stick_in[a] = (int)(x * 32767); stick[a] = (int16_t)stick_cal_apply(&cal, a, stick_in[a]);
}
static struct { int min, max; } st_rng[4];
static int t_down, t_x, t_y, t_slot, t_minx, t_maxx = 1023, t_miny, t_maxy = 767;
static long frame_no;
#define TB(a, b) ((a)[(b) / (8 * sizeof(long))] >> ((b) % (8 * sizeof(long))) & 1)
static int key_bit(int code) {
    switch (code) {
    case BTN_SOUTH: return 0; case BTN_WEST: return 1; case BTN_SELECT: return 2; case BTN_START: return 3;
    case BTN_DPAD_UP: return 4; case BTN_DPAD_DOWN: return 5; case BTN_DPAD_LEFT: return 6; case BTN_DPAD_RIGHT: return 7;
    case BTN_EAST: return 8; case BTN_NORTH: return 9; case BTN_TL: return 10; case BTN_TR: return 11;
    case BTN_TL2: return 12; case BTN_TR2: return 13; case BTN_THUMBL: return 14; case BTN_THUMBR: return 15;
    }
    return -1;
}
// The handheld's own buttons are always the first pad and the only one with shortcuts. Pads from outside (USB, Bluetooth)
// follow in libretro's multitap order: whichever /dev/input lists first must not take F away from the handheld.
static void extra_input(struct extra_pad *p,int type,int code,int value) {
    if (type==EV_KEY) {
        int b=key_bit(code);
        if (b>=0) p->buttons=(p->buttons & ~(1u<<b)) | (!!value<<b);
    } else if (type==EV_ABS) {
        if (code==ABS_HAT0X || code==ABS_HAT0Y) p->hat[code==ABS_HAT0Y]=value;
        int a=code==ABS_X?0:code==ABS_Y?1:code==ABS_RX?2:code==ABS_RY?3:-1;
        if (a<0 || p->max[a]<=p->min[a]) return;
        double v=2.*(value-(double)p->min[a])/(p->max[a]-(double)p->min[a])-1.;
        p->axes[a]=(int16_t)(32767*(v<-1?-1:v>1?1:v));
    }
}
static int16_t extra_state(unsigned port,unsigned dev,unsigned idx,unsigned id) {
    if (port>=PAD_PORTS) return 0;
    const struct extra_pad *p=&extra[port];
    if (dev==RETRO_DEVICE_ANALOG && idx<2 && id<2) return p->axes[2*idx+id];
    if (dev!=RETRO_DEVICE_JOYPAD) return 0;
    uint16_t mask=p->buttons | ((p->hat[1]<0)<<4) | ((p->hat[1]>0)<<5)
        | ((p->hat[0]<0)<<6) | ((p->hat[0]>0)<<7);
    return id==RETRO_DEVICE_ID_JOYPAD_MASK?(int16_t)mask:id<16?(mask>>id)&1:0;
}
static int pad_outside(int fd) { struct input_id id = {0}; return ioctl(fd, EVIOCGID, &id) == 0 && (id.bustype == BUS_USB || id.bustype == BUS_BLUETOOTH); }
static void pad_gone(int k) {                                           // pulled out, or asleep and back as a new device
    int port = pad_port[k]; say("패드 빠짐: %s", pad_dev[k]); close(pad_fd[k]); n_pad--;
    if (port > 0) memset(&extra[port], 0, sizeof extra[port]);          // nothing stays pressed
    else if (!port) { pad = 0; f_held = hat_x = hat_y = 0; for (int a = 0; a < 4; a++) { stick[a] = 0; stick_in[a] = 0; st_rng[a].min = st_rng[a].max = 0; } }
    if (port >= 0) pad_used &= ~(1u << port);
    for (int i = k; i < n_pad; i++) { pad_fd[i] = pad_fd[i + 1]; pad_port[i] = pad_port[i + 1]; memcpy(pad_dev[i], pad_dev[i + 1], sizeof pad_dev[i]); }
}
static void input_scan(int pass, int again) {                           // pass 0: the handheld's own devices, 1: pads from outside. again: during a game, only what is new
    const char *want_touch = envs("BANANA_TOUCH", "fe5e0000.i2c");
    DIR *d = opendir("/dev/input"); struct dirent *e;
    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        int known = 0; for (int i = 0; i < n_pad; i++) known |= !strcmp(pad_dev[i], e->d_name);
        if (known) continue;
        char p[300]; snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (pad_outside(fd) != pass) { close(fd); continue; }
        unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0}, ab[ABS_MAX / (8 * sizeof(long)) + 1] = {0};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys); ioctl(fd, EVIOCGBIT(EV_ABS, sizeof ab), ab);
        char name[80] = ""; ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (TB(ab, ABS_MT_POSITION_X) && TB(ab, ABS_MT_POSITION_Y)) {
            if (again) { close(fd); continue; }
            char sp[300], rp[4096] = ""; snprintf(sp, sizeof sp, "/sys/class/input/%s/device", e->d_name);
            if (touch_fd < 0 && realpath(sp, rp) && strstr(rp, want_touch)) {
                struct input_absinfo ax = {0}, ay = {0};
                ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax); ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay);
                if (ax.maximum > ax.minimum) { t_minx = ax.minimum; t_maxx = ax.maximum; }
                if (ay.maximum > ay.minimum) { t_miny = ay.minimum; t_maxy = ay.maximum; }
                ioctl(fd, EVIOCGABS(ABS_X), &ax); ioctl(fd, EVIOCGABS(ABS_Y), &ay); t_x = ax.value; t_y = ay.value;
                touch_fd = fd; say("터치: %s (%s) %d..%d x %d..%d", p, name, t_minx, t_maxx, t_miny, t_maxy);
                continue;
            }
        } else if (TB(keys, BTN_SOUTH) && n_pad < PAD_FDS) {
            // 패드: 읽기만 한다 (EVIOCGRAB 안 함: bananad 가 같은 장치에서 덮개/전원/음량을 읽는다)
            static const int axes[4] = {ABS_X, ABS_Y, ABS_RX, ABS_RY};
            int port = 0; while (port < PAD_PORTS && pad_used >> port & 1) port++;
            if (port == PAD_PORTS) { close(fd); continue; }
            pad_used |= 1u << port; pad_port[n_pad] = port; snprintf(pad_dev[n_pad], sizeof pad_dev[0], "%.31s", e->d_name);
            for (int a = 0; a < 4; a++) {
                struct input_absinfo ai = {0}; if (!pass && a >= 2 && stick_only_one()) break;      // no range = its events are left out below
                if (TB(ab, axes[a]) && ioctl(fd, EVIOCGABS(axes[a]), &ai) == 0 && ai.maximum > ai.minimum) {
                    if(!port) { st_rng[a].min=ai.minimum; st_rng[a].max=ai.maximum; if(ai.maximum>ai.minimum) axis_in(a,ai.value,ai.minimum,ai.maximum); }     // a stick that rests off its middle sends no event
                    else {
                        extra[port].min[a]=ai.minimum; extra[port].max[a]=ai.maximum;
                        extra_input(&extra[port],EV_ABS,axes[a],ai.value);
                    }
                }
            }
            unsigned long down[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
            ioctl(fd, EVIOCGKEY(sizeof down), down);      // 메뉴에서 누른 채 들어온 버튼
            for (int c = BTN_SOUTH; c <= BTN_DPAD_RIGHT; c++) if (TB(down, c)) { if(port) { extra_input(&extra[port],EV_KEY,c,1); continue; } int b = key_bit(c); if (b >= 0) pad |= 1u << b; if (c == BTN_MODE) f_held = 1; }
            pad_fd[n_pad++] = fd; say("패드: %s (%s), %d번%s", p, name, port + 1, !pass && stick_only_one() ? ", 스틱 하나" : "");
            continue;
        } else if (!pass && TB(keys, BTN_Z) && !TB(keys, BTN_SOUTH) && n_pad < PAD_FDS) {     // F 옆의 뒤로가기 버튼은 패드와 다른 장치다 (adc-keys-home)
            pad_port[n_pad] = -1; snprintf(pad_dev[n_pad], sizeof pad_dev[0], "%.31s", e->d_name); pad_fd[n_pad++] = fd; say("뒤로가기 버튼: %s (%s)", p, name);
            continue;
        }
        close(fd);
    }
    if (d) closedir(d);
}
static void input_open(void) {
    pad_watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (pad_watch >= 0 && inotify_add_watch(pad_watch, "/dev/input", IN_CREATE | IN_ATTRIB) < 0) { close(pad_watch); pad_watch = -1; }
    input_scan(0, 0); input_scan(1, 0);
}
static void input_news(void) {                                          // a pad plugged in during the game; its device file needs a moment until it can be read
    static double at; char b[1024]; int hit = 0; if (pad_watch < 0) return;
    while (read(pad_watch, b, sizeof b) > 0) hit = 1;
    if (hit) at = now() + 0.3;
    if (at && now() >= at) { at = 0; input_scan(0, 1); input_scan(1, 1); }
}
static void set_bit(int b, int v) { if (v) pad |= 1u << b; else pad &= ~(1u << b); }
static int touch_woke; static volatile int level_news;
static int woke(void) { if (!screen_idle_active(&idle, now())) return 0; say("화면 불빛 켬"); return 1; }
// Stopped and going on again: the handheld slept, or lay dark on its charger with the game stopped (the ordinary clock runs on there).
// SIGCONT is blocked in every thread (main), so it disturbs nothing and waits here until it is taken.
static int went_on(void) { sigset_t s; sigemptyset(&s); sigaddset(&s, SIGCONT); struct timespec z = {0}; return sigtimedwait(&s, NULL, &z) == SIGCONT; }
static void pad_again(int k) {                                          // what is held down now: the system keeps the buttons to itself while dark, so a release then is never heard of
    static const int axes[6] = {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_HAT0X, ABS_HAT0Y};
    unsigned long down[KEY_MAX / (8 * sizeof(long)) + 1] = {0}; int port = pad_port[k];
    if (port < 0 || ioctl(pad_fd[k], EVIOCGKEY(sizeof down), down) < 0) return;
    uint16_t b = 0; for (int c = BTN_SOUTH; c <= BTN_DPAD_RIGHT; c++) if (TB(down, c) && key_bit(c) >= 0) b |= 1u << key_bit(c);
    if (port) extra[port].buttons = b; else { pad = b; if (!TB(down, BTN_MODE)) f_held = 0; }
    for (int a = 0; a < 6; a++) {
        struct input_absinfo ai = {0}; if (ioctl(pad_fd[k], EVIOCGABS(axes[a]), &ai) < 0 || ai.maximum <= ai.minimum) continue;
        if (port) extra_input(&extra[port], EV_ABS, axes[a], ai.value);
        else if (a < 4) { if (st_rng[a].max > st_rng[a].min) axis_in(a, ai.value, ai.minimum, ai.maximum); } else if (a == 4) hat_x = ai.value; else hat_y = ai.value;
    }
}
static void idle_step(void) {
    if (went_on()) { woke(); t_down = 0; for (int k = 0; k < n_pad; k++) pad_again(k); }      // that wake was a press too: the time until the light goes off starts anew
    int low = idle.n_dim;
    int held = pad || f_held || hat_x || hat_y || t_down || level_news; for (int a = 0; a < 4; a++) held |= abs(stick[a]) > 16000;
    for (int p = 1; p < PAD_PORTS; p++) if (pad_used >> p & 1) { held |= extra[p].buttons || extra[p].hat[0] || extra[p].hat[1]; for (int a = 0; a < 4; a++) held |= abs(extra[p].axes[a]) > 16000; }
    level_news = 0; if (held) woke();                                      // the volume keys are another program's, but a press all the same
    if (screen_idle_tick(&idle, now(), 0)) say("화면 불빛 끔 (%.0f초 동안 입력 없음), 게임은 계속", idle.limit);
    else if (!low && idle.n_dim) say("화면 어둡게, 곧 꺼짐");
}
static void input_poll(void) {
    struct input_event ev[32]; input_news();
    for (int k = 0; k < n_pad; k++) {
        ssize_t n; errno = 0;
        while ((n = read(pad_fd[k], ev, sizeof ev)) > 0)
            for (unsigned i = 0; i < n / sizeof ev[0]; i++) {
                // The press that lights the panels does nothing else, nor does its release
                if (ev[i].type == EV_KEY && ev[i].value == 1 && woke()) continue;
                if(pad_port[k] > 0) { extra_input(&extra[pad_port[k]],ev[i].type,ev[i].code,ev[i].value); continue; }
                if (ev[i].type == EV_KEY && ev[i].value != 2) {
                    int b = key_bit(ev[i].code), v = ev[i].value;
                    if (b >= 0) set_bit(b, v);
                    else if (ev[i].code == BTN_Z) { if (v) board_back(); }
                    else if (ev[i].code == BTN_MODE) {
                        // F 만 짧게 눌렀다 떼면 메뉴 (F+음량 = 밝기 는 bananad 가 다른 장치에서 읽으므로, 오래 쥐고 있었으면 메뉴를 열지 않는다)
                        if (v) { f_held = 1; f_combo = 0; f_t0 = now(); }
                        else { if (f_held && !f_combo && now() - f_t0 < 0.5) menu_req = 1; f_held = 0; }
                    }
                    if (f_held && v && ev[i].code != BTN_MODE) {                    // F + 버튼: BananaFront 와 같은 단축키
                        f_combo = 1;
                        switch (ev[i].code) {
                        case BTN_START: quit_req = 1; break;
                        case BTN_SELECT: shot_req = 1; break;
                        case BTN_NORTH: menu_req = 1; break;
                        case BTN_TR2: ff_on = !ff_on; say("빨리 감기 %s", ff_on ? "켬" : "끔"); break;
                        case BTN_WEST: fps_on = !fps_on; break;
                        }
                    }
                } else if (ev[i].type == EV_ABS) {
                    int a = ev[i].code == ABS_X ? 0 : ev[i].code == ABS_Y ? 1 : ev[i].code == ABS_RX ? 2 : ev[i].code == ABS_RY ? 3 : -1;
                    if (a >= 0 && st_rng[a].max > st_rng[a].min) {
                        axis_in(a, ev[i].value, st_rng[a].min, st_rng[a].max); if (cal_try.phase) stick_try_see(&cal_try, stick_in, now());
                    } else if (ev[i].code == ABS_HAT0X) hat_x = ev[i].value;
                    else if (ev[i].code == ABS_HAT0Y) hat_y = ev[i].value;
                }
            }
        if (n < 0 && errno == ENODEV) pad_gone(k--);
    }
    if (touch_fd >= 0) {
        ssize_t n;
        while ((n = read(touch_fd, ev, sizeof ev)) > 0)
            for (unsigned i = 0; i < n / sizeof ev[0]; i++) {
                if (ev[i].type != EV_ABS) continue;
                if (ev[i].code == ABS_MT_SLOT) t_slot = ev[i].value;
                else if (t_slot != 0) continue;                    // 첫 손가락만
                else if (ev[i].code == ABS_MT_TRACKING_ID) { t_down = ev[i].value >= 0; if (t_down) touch_woke = woke(); }
                else if (ev[i].code == ABS_MT_POSITION_X) t_x = ev[i].value;
                else if (ev[i].code == ABS_MT_POSITION_Y) t_y = ev[i].value;
            }
        static int was; if (t_down && !was && !touch_woke) board_touch((double)(t_x - t_minx) / (t_maxx - t_minx), (double)(t_y - t_miny) / (t_maxy - t_miny));
        was = t_down;
    }
    idle_step();
}
// 시험용 자동 입력 (headless 와 같은 형식): TWIST_KEYS="프레임:버튼:유지;..." TWIST_AUTO_A="시작:주기". 시작할 때 한 번만 읽는다
// 이름 "SAVE"/"LOAD" = 그 프레임에 상태 저장/불러오기.
// TWIST_KEYS 가 "@파일" 이면 그 파일에서 읽는다(줄바꿈도 구분자). 이름 "T<x>,<y>" = 3DS 아래 화면(320x240) 터치, "FF" = 그 동안 빨리 감기.
// TWIST_CTL=<fifo> 를 주면 실행 중에 한 줄씩 받는다: "K <이름> <프레임수>", "SHOT", "FF 0|1", "SAVE", "LOAD", "QUIT" (시험용. 받은 것은 프레임 번호와 함께 로그에 적는다)
#define NAK 4096
static struct { int id, from, to, x, y; } akeys[NAK]; static int n_akeys, auto_a_from = -1, auto_a_per, n_ffkeys;   // id 16..19 = 왼쪽 스틱 위/아래/왼쪽/오른쪽, 20 = 터치, 21 = 빨리 감기
static int ctl_fd = -1;
static int auto_add(int f, const char *b, int h) {
    static const char *nm[] = {"B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT", "A", "X", "L", "R", "L2", "R2", "L3", "R3", "SU", "SD", "SL", "SR"};
    if (n_akeys >= NAK) return 0;
    int id = -1, x = 0, y = 0;
    for (int i = 0; i < 20; i++) if (!strcmp(b, nm[i])) id = i;
    if (id < 0 && b[0] == 'T' && sscanf(b + 1, "%d,%d", &x, &y) == 2) id = 20;
    if (id < 0 && !strcmp(b, "FF")) { id = 21; n_ffkeys++; }
    if (id < 0 && !strcmp(b, "SAVE")) id = 22;          // 그 프레임에 상태 저장 / 불러오기 (유지 값은 무시)
    if (id < 0 && !strcmp(b, "LOAD")) id = 23;
    if (id < 0) return 0;
    akeys[n_akeys].id = id; akeys[n_akeys].from = f; akeys[n_akeys].to = f + h; akeys[n_akeys].x = x; akeys[n_akeys].y = y; n_akeys++;
    return 1;
}
static void auto_init(void) {
    const char *k = getenv("TWIST_KEYS"), *aa = getenv("TWIST_AUTO_A"), *ctl = getenv("TWIST_CTL");
    if (k) {
        static char buf[131072];
        if (k[0] == '@') { FILE *f = fopen(k + 1, "r"); size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0; buf[n] = 0; if (f) fclose(f); }
        else snprintf(buf, sizeof buf, "%s", k);
        for (char *sv, *p = strtok_r(buf, ";\r\n", &sv); p; p = strtok_r(NULL, ";\r\n", &sv)) {
            int f, h; char b[16];
            if (sscanf(p, "%d:%15[^:]:%d", &f, b, &h) != 3) continue;
            auto_add(f, b, h);
        }
    }
    if (aa && sscanf(aa, "%d:%d", &auto_a_from, &auto_a_per) != 2) auto_a_from = -1;
    if (ctl) ctl_fd = open(ctl, O_RDWR | O_NONBLOCK);
}
static int auto_on(int id, int *x, int *y) {
    for (int i = 0; i < n_akeys; i++) if (akeys[i].id == id && frame_no >= akeys[i].from && frame_no < akeys[i].to) { if (x) { *x = akeys[i].x; *y = akeys[i].y; } return 1; }
    return 0;
}
static int auto_stick(int axis) {             // 0 = x, 1 = y
    int v = 0;
    for (int i = 0; i < n_akeys; i++) if (akeys[i].id >= 16 && akeys[i].id <= 19 && frame_no >= akeys[i].from && frame_no < akeys[i].to) {
        int d = akeys[i].id - 16;
        if (axis == 1 && d < 2) v = d ? 32767 : -32767;
        if (axis == 0 && d >= 2) v = d == 3 ? 32767 : -32767;
    }
    return v;
}
static uint16_t auto_mask(void) {
    uint16_t m = 0;
    for (int i = 0; i < n_akeys; i++) if (akeys[i].id < 16 && frame_no >= akeys[i].from && frame_no < akeys[i].to) m |= 1u << akeys[i].id;
    if (auto_a_from >= 0 && auto_a_per > 0 && frame_no >= auto_a_from && (frame_no - auto_a_from) % auto_a_per < 6) m |= 1u << 8;
    return m;
}
static int have_auto, gl_diag;
static uint16_t pad_raw(void) {
    uint16_t m = pad;
    if (hat_y < 0) m |= 1 << 4;
    if (hat_y > 0) m |= 1 << 5;
    if (hat_x < 0) m |= 1 << 6;
    if (hat_x > 0) m |= 1 << 7;
    return m;
}
static uint16_t pad_state(void) {
    uint16_t m = pad_raw();
    if (pad_block) { if (m) m = 0; else pad_block = 0; }     // 메뉴에서 누르고 있던 버튼은 뗄 때까지 게임에 안 넘긴다
    if (f_held) m = 0;                                        // F 를 누르고 있는 동안은 게임에 버튼을 안 넘긴다
    if (have_auto) m |= auto_mask();
    return m;
}
// 터치 위치를 프레임 픽셀로 (3DS 아래 화면 안으로 잘라서). 1 = 됨
static int touch_frame(double *fx, double *fy) {
    int sx, sy, sw, sh, dx, dy, dw, dh; screen_rect(1, &sx, &sy, &sw, &sh); panel_rect(1, &dx, &dy, &dw, &dh);
    double px = (double)(t_x - t_minx) / (t_maxx - t_minx) * (PW - 1), py = (double)(t_y - t_miny) / (t_maxy - t_miny) * (PH - 1);
    *fx = sx + (px - dx) / dw * sw; *fy = sy + (py - dy) / dh * sh;
    *fx = *fx < sx ? sx : *fx > sx + sw - 1 ? sx + sw - 1 : *fx; *fy = *fy < sy ? sy : *fy > sy + sh - 1 ? sy + sh - 1 : *fy;
    return 1;
}
// The player's controls (menu/gopts.h): which device button each button of the game listens to, the d-pad as the right stick, the dead zone.
// Only what goes to the game; the menus read the device as it is.
static int8_t key_src[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};      // game button i reads device button key_src[i], -1 = none
static int dpad_mode, dead_zone, rsens = 100;                  // d-pad: 0 itself, 1 right stick, 2 changes places with the left stick. dead_zone, rsens in percent
static int abxy_hold = -1;                                       // device button (L2 or R2) that turns X B Y A into the right stick while it is down; -1 = none
static int ff_speed;                                             // highest speed of fast forward in percent, 0 = no limit
static uint16_t pad_game(void) {
    uint16_t m = pad_state(), o = 0;
    if (abxy_hold >= 0) { if (m >> abxy_hold & 1) m &= ~(1 << 0 | 1 << 1 | 1 << 8 | 1 << 9); m &= ~(1 << abxy_hold); }
    for (int i = 0; i < 16; i++) if (key_src[i] >= 0 && m >> key_src[i] & 1) o |= 1u << i;
    if (dpad_mode) o &= ~0x00f0;
    if (dpad_mode == 2 && !cal_try.phase) o |= (stick[1] < -16384) << 4 | (stick[1] > 16384) << 5 | (stick[0] < -16384) << 6 | (stick[0] > 16384) << 7;    // half way = pressed
    return o;
}
static int16_t stick_raw(unsigned idx, unsigned id) {
    uint16_t m = pad_state();
    if (idx == 1 && abxy_hold >= 0 && m >> abxy_hold & 1) {                           // right A(8) left Y(1), down B(0) up X(9)
        int v = (m >> (id ? 0 : 8) & 1) - (m >> (id ? 9 : 1) & 1);
        if (v) return (int16_t)(v * 32767);
    }
    int dir = (m >> (id ? 5 : 7) & 1) - (m >> (id ? 4 : 6) & 1);
    if (idx == 0 && dpad_mode == 2) return (int16_t)(dir * 32767);
    if (idx == 1 && dpad_mode == 1 && dir) return (int16_t)(dir * 32767);
    int16_t v = stick[idx * 2 + id];
    if (!dead_zone) return v;
    double x = stick[idx * 2], y = stick[idx * 2 + 1], r = sqrt(x * x + y * y), dz = 32767 * dead_zone / 100.0;
    if (r <= dz) return 0;
    double out = v * ((r - dz) / (32767 - dz) * 32767 / r);              // round, and from 0 again at the edge of the dead zone
    return (int16_t)(out > 32767 ? 32767 : out < -32767 ? -32767 : out);
}
static int16_t stick_game(unsigned idx, unsigned id) {
    int v = stick_raw(idx, id);
    if (idx == 1) v = v * rsens / 100;
    return (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
}
static int16_t input_state(unsigned port, unsigned dev, unsigned idx, unsigned id) {
    if (port) return extra_state(port,dev,idx,id);
    if (dev == RETRO_DEVICE_JOYPAD) { uint16_t m = pad_game(); return id == RETRO_DEVICE_ID_JOYPAD_MASK ? (int16_t)m : id < 16 ? (m >> id) & 1 : 0; }
    if (dev == RETRO_DEVICE_ANALOG && idx < 2 && id < 2) { int a = have_auto && idx == 0 ? auto_stick(id) : 0; return a ? (int16_t)a : stick_game(idx, id); }
    if (dev == RETRO_DEVICE_POINTER) {
        int ax = 0, ay = 0, at = have_auto && auto_on(20, &ax, &ay);
        if (id == RETRO_DEVICE_ID_POINTER_PRESSED) return t_down || at;
        // 아래 패널 전체 = 3DS 아래 화면. 코어는 프레임 전체(400x480)를 -0x7fff..0x7fff 로 받는다
        double fx, fy;
        if (at) { int sx, sy, sw, sh; screen_rect(1, &sx, &sy, &sw, &sh); fx = sx + (ax + 0.5) * sw / 320.0; fy = sy + (ay + 0.5) * sh / 240.0; }
        else touch_frame(&fx, &fy);
        double v = id == RETRO_DEVICE_ID_POINTER_X ? (fx + 0.5) / FW : (fy + 0.5) / FH;
        int r = (int)(v * 0xfffe) - 0x7fff;
        return (int16_t)(r ? r : 1);
    }
    return 0;
}

// ---------------------------------------------------------------- libretro 환경
static char sysdir[256], savedir[256];
static struct { char k[64], v[256]; int own; } opts[128]; static int n_opts, opts_new;      // own = the player's choice for this game (board.c); opts_new = tell the core
static struct { char k[64], v[64]; } told[128]; static int n_told;                          // the options the core has, with their defaults
static void opts_load(const char *path) {
    FILE *f = fopen(path, "r"); char line[512];
    while (f && fgets(line, sizeof line, f) && n_opts < 128)
        if (sscanf(line, " %63[^ =] = \"%255[^\"]\"", opts[n_opts].k, opts[n_opts].v) == 2) n_opts++;
    if (f) fclose(f);
    say("코어 설정 %d개 (%s)", n_opts, path);
}
static int log_min = RETRO_LOG_WARN;    // 코어는 DEBUG 까지 다 보낸다 (13분에 3천 줄): 기본은 WARN 부터만 적는다
static int core_up;                     // a picture has come
enum { LOST_NONE, LOST_STATE, LOST_CARD, NO_CARD };      // what could not be saved: a slot, the game's own save, or there is no memory card to save on
static void save_trouble(int what, int err);              // level.c, from any thread
// The core does not tell the game that its memory card could not be written, it only says so here
static void core_trouble(const char *f, va_list a) {
    char b[300]; vsnprintf(b, sizeof b, f, a);
    if (strstr(b, "(FileMcd) Cannot write to")) save_trouble(LOST_CARD, -1);
    else if (strstr(b, "Memory Card Creation Failed") || strstr(b, "Unable to access memory card")) save_trouble(NO_CARD, -1);
}
static void core_log(enum retro_log_level l, const char *f, ...) {
    static const char *lv[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    if (!core_up && l >= RETRO_LOG_INFO) {      // until the first picture: the core has no other way to say that the game will not start (it calls this INFO)
        char b[300]; va_list q; va_start(q, f); vsnprintf(b, sizeof b, f, q); va_end(q); const char *r = strstr(b, "VMManager::Initialize failed (result "); int n;
        if (r && sscanf(r + 37, "%d", &n) == 1) { start_why = n == 3 ? 'B' : n == 4 ? 'U' : 'E'; start_failed = 1; }
    }
    if (l == RETRO_LOG_ERROR) { va_list q; va_start(q, f); core_trouble(f, q); va_end(q); }
    if ((int)l < log_min) return;
    va_list a; va_start(a, f); fprintf(logf_, "[libretro %s] ", lv[l & 3]); vfprintf(logf_, f, a); va_end(a);
}
static long dupes;
static void video_cb(const void *p, unsigned w, unsigned h, size_t pitch) {
    if (p) core_up = 1;
    (void)pitch;
    if (!p) { dupes++; return; }
    got_frame = 1; vid_w = w; vid_h = h;
}
static int new_geom_w, new_geom_h;
static bool env_cb(unsigned cmd, void *d) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)d)->log = core_log; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)d = sysdir; return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = savedir; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER: *(unsigned *)d = vk_on ? RETRO_HW_CONTEXT_VULKAN : RETRO_HW_CONTEXT_OPENGLES3; return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE:
        if (!vk_on) return false;
        vk_neg = d; say("Vulkan 협상 인터페이스 v%u", vk_neg->interface_version); return true;
    case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
        if (!vk_on || !vk_dev) return false;
        *(const struct retro_hw_render_interface **)d = (const struct retro_hw_render_interface *)&vk_if; return true;
    case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT: return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned *)d = 2; return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: {
        const struct retro_core_option_v2_definition *o = d ? ((struct retro_core_options_v2 *)d)->definitions : NULL;
        for (n_told = 0; o && o->key && n_told < 128; o++, n_told++) { snprintf(told[n_told].k, sizeof told[0].k, "%s", o->key); snprintf(told[n_told].v, sizeof told[0].v, "%s", o->default_value ? o->default_value : ""); }
        return true; }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS: case RETRO_ENVIRONMENT_SET_VARIABLES:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY: case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS: case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS: case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL: return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)d = opts_new; opts_new = 0; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = d; v->value = NULL;
        for (int i = 0; i < n_opts; i++) if (!strcmp(opts[i].k, v->key)) { v->value = opts[i].v; return true; }
        // The core keeps what it was told in an ini that all games share: without an answer it would go on with the last game's own setting.
        for (int i = 0; i < n_told; i++) if (!strcmp(told[i].k, v->key) && told[i].v[0]) { v->value = told[i].v; return true; }
        return false; }
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: say("[msg] %s", ((struct retro_message *)d)->msg); return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: { struct retro_game_geometry *g = d; new_geom_w = g->base_width; new_geom_h = g->base_height; return true; }
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: { struct retro_system_av_info *a = d; new_geom_w = a->geometry.base_width; new_geom_h = a->geometry.base_height; return true; }
    case RETRO_ENVIRONMENT_SHUTDOWN: quit_req = 1; return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        struct retro_hw_render_callback *h = d;
        say("hw_render type=%d %u.%u depth=%d stencil=%d bottom_left=%d", h->context_type, h->version_major, h->version_minor, h->depth, h->stencil, h->bottom_left_origin);
        if (vk_on ? h->context_type != RETRO_HW_CONTEXT_VULKAN : (h->context_type != RETRO_HW_CONTEXT_OPENGLES3 && h->context_type != RETRO_HW_CONTEXT_OPENGLES_VERSION)) return false;
        h->get_current_framebuffer = get_fb; h->get_proc_address = get_proc; hw = *h; have_hw = 1; return true; }
    default: return false;
    }
}

// ---------------------------------------------------------------- PNG (압축 없이 저장: zlib 을 붙이지 않는다)
static uint32_t crc_tab[256];
static uint32_t crc_upd(uint32_t c, const unsigned char *p, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1; crc_tab[i] = k; }
    while (n--) c = crc_tab[(c ^ *p++) & 255] ^ (c >> 8);
    return c;
}
static void png_chunk(FILE *f, const char *type, const unsigned char *d, uint32_t n) {
    unsigned char h[8] = {n >> 24, n >> 16, n >> 8, n, type[0], type[1], type[2], type[3]};
    fwrite(h, 1, 8, f); if (n) fwrite(d, 1, n, f);
    uint32_t c = crc_upd(crc_upd(~0u, h + 4, 4), d, n) ^ ~0u;
    unsigned char t[4] = {c >> 24, c >> 16, c >> 8, c}; fwrite(t, 1, 4, f);
}
// rgba: 아래 줄부터(GL 순서) w*h*4. 위 줄부터 RGB 로 쓴다
static int png_write(const char *path, const unsigned char *rgba, int w, int h) {
    size_t row = 1 + (size_t)w * 3, raw = row * h, nblk = (raw + 65534) / 65535, zn = 2 + raw + nblk * 5 + 4;
    unsigned char *z = malloc(zn); FILE *f = z ? fopen(path, "wb") : NULL;
    if (!f) { free(z); return -1; }
    size_t o = 0, left = raw, col = 0; int y = h - 1; uint32_t s1 = 1, s2 = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    const unsigned char *src = rgba + (size_t)y * w * 4;
    while (left) {
        size_t n = left > 65535 ? 65535 : left;
        z[o++] = left == n; z[o++] = n; z[o++] = n >> 8; z[o++] = ~n; z[o++] = ~n >> 8;
        for (size_t i = 0; i < n; i++) {
            unsigned char v;
            if (col == 0) v = 0; else { size_t c = col - 1; v = src[c / 3 * 4 + c % 3]; }
            if (++col == row) { col = 0; y--; src = rgba + (size_t)(y < 0 ? 0 : y) * w * 4; }
            z[o++] = v; s1 += v; if (s1 >= 65521) s1 -= 65521; s2 += s1; if (s2 >= 65521) s2 -= 65521;
        }
        left -= n;
    }
    z[o++] = s2 >> 8; z[o++] = s2; z[o++] = s1 >> 8; z[o++] = s1;
    unsigned char ih[13] = {w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 2, 0, 0, 0};
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    png_chunk(f, "IHDR", ih, 13); png_chunk(f, "IDAT", z, (uint32_t)o); png_chunk(f, "IEND", NULL, 0);
    free(z);
    return fclose(f);
}

// ---------------------------------------------------------------- 화면 저장
static const char *game_path;
// Test probe. Match H records to the top panel's F records by frame number.
static void trace_top_image(int b) {
    static uint32_t *pixels;
    static size_t capacity;
    int x, y, width, height;
    screen_rect(0, &x, &y, &width, &height);
    size_t count = (size_t)width * height;
    if (count > capacity) {
        uint32_t *larger = realloc(pixels, count * sizeof *pixels);
        if (!larger) die("top image probe allocation failed");
        pixels = larger;
        capacity = count;
    }
    double start = now();
    glBindFramebuffer(0x8D40, bufs[b].fbo);
    glReadPixels(x, FH - y - height, width, height, 0x1908, 0x1401, pixels);
    glBindFramebuffer(0x8D40, 0);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < count; ++i) {
        hash ^= pixels[i] & 0x00ffffff;
        hash *= UINT64_C(1099511628211);
    }
    fprintf(trf, "H %ld %016llx %.3f\n", frame_no, (unsigned long long)hash, (now() - start) * 1000);
}
// 시험(TWIST_SHOT_AT)에서는 TWIST_SHOTS/2wist-<프레임>.png, 평소에는 BananaOS 약속대로 /data/screenshots/<게임>-YYMMDD-HHMMSS.png
static void screenshot(int b, int test) {
    const char *dir = envs("TWIST_SHOTS", "/data/screenshots");
    mkdir(dir, 0777);
    char p[600];
    if (test) snprintf(p, sizeof p, "%s/2wist-%06ld.png", dir, frame_no);
    else {
        const char *g = strrchr(game_path, '/'); g = g ? g + 1 : game_path;
        const char *dot = strrchr(g, '.'); int gl = dot ? (int)(dot - g) : (int)strlen(g);
        time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); char ts[32]; strftime(ts, sizeof ts, "%y%m%d-%H%M%S", &tm);
        snprintf(p, sizeof p, "%s/%.*s-%s.png", dir, gl, g, ts);
    }
    unsigned char *px = malloc((size_t)FW * FH * 4);
    if (!px) return;
    if (vk_on) vk_read(b, px);
    else { glBindFramebuffer(0x8D40, bufs[b].fbo); glReadPixels(0, 0, FW, FH, 0x1908, 0x1401, px); glBindFramebuffer(0x8D40, 0); }
    if (png_write(p, px, FW, FH) == 0) say("화면 저장 %s", p); else say("화면 저장 실패 %s: %s", p, strerror(errno));
    free(px);
}

// ---------------------------------------------------------------- FPS 표시 (F+Y): 위 화면 왼쪽 위에 숫자. 셰이더 없이 가위(scissor) + 지우기로 그린다
static void fps_draw(int v) {
    static const uint16_t dg[10] = {075557, 022222, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717};   // 3x5, 위 줄부터 3비트씩
    int k = FW / 200 > 2 ? FW / 200 : 2, x0 = 2 * k, yt = 2 * k;       // 점 하나의 크기, 왼쪽 위
    v = v > 99 ? 99 : v < 0 ? 0 : v;
    glBindFramebuffer(0x8D40, bufs[cur].fbo); glEnable(0x0C11);
    glScissor(x0 - k, FH - (yt + 6 * k), 9 * k, 7 * k); glClearColor(0, 0, 0, 1); glClear(0x4000);
    glClearColor(1, 0.85f, 0.1f, 1);
    for (int d = 0; d < 2; d++) {
        uint16_t m = dg[d ? v % 10 : v / 10];
        for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) if (m >> (14 - (r * 3 + c)) & 1) {
            glScissor(x0 + (d * 4 + c) * k, FH - (yt + (r + 1) * k), k, k); glClear(0x4000);
        }
    }
    glDisable(0x0C11); glClearColor(0, 0, 0, 1); glBindFramebuffer(0x8D40, 0);
}

// ---------------------------------------------------------------- 메뉴 (F): 게임을 멈추고 두 패널에 그린다
// 그림은 CPU 로 작은 버퍼(게임 프레임과 같은 크기 한 장) 하나에 그리고, 두 패널의 플레인이 게임 그림 대신 그 버퍼를 보여 준다.
// 메뉴를 닫으면 버퍼를 돌려준다 (평소 메모리 0).
#include "font.h"

// TWIST_CRASHLOG=1: on SIGSEGV/SIGBUS/SIGILL write where it happened (thread, fault address, pc and the frame-pointer
// chain, each as library+offset) to stderr, then die with the same signal. Installed before the core loads, so a core
// that chains to the previous handler (the PS2 core does) still lands here.
#include <ucontext.h>
static void crash_where(const char *tag, uintptr_t a) {
    Dl_info di; char line[256];
    if (a && dladdr((void *)a, &di) && di.dli_fname)
        snprintf(line, sizeof line, "  %s %#lx %s+%#lx (%s)\n", tag, (unsigned long)a, strrchr(di.dli_fname, '/') ? strrchr(di.dli_fname, '/') + 1 : di.dli_fname,
                 (unsigned long)(a - (uintptr_t)di.dli_fbase), di.dli_sname ? di.dli_sname : "?");
    else snprintf(line, sizeof line, "  %s %#lx\n", tag, (unsigned long)a);
    ssize_t r = write(2, line, strlen(line)); (void)r;
}
static void on_crash(int sig, siginfo_t *si, void *ctx) {
    char head[160], nm[32] = "?"; prctl(PR_GET_NAME, nm);
    snprintf(head, sizeof head, "2WIST CRASH: signal %d in thread '%s' (tid %ld), fault address %p\n", sig, nm, (long)syscall(SYS_gettid), si->si_addr);
    ssize_t r = write(2, head, strlen(head)); (void)r;
#if defined(__aarch64__)
    ucontext_t *uc = ctx; crash_where("pc", uc->uc_mcontext.pc); crash_where("lr", uc->uc_mcontext.regs[30]);
    uintptr_t fp = uc->uc_mcontext.regs[29];
    for (int i = 0; i < 24 && fp && !(fp & 7); i++) {
        uintptr_t *f = (uintptr_t *)fp;
        if (msync((void *)(fp & ~(uintptr_t)4095), 4096, MS_ASYNC)) break;   // stop at an unmapped frame
        crash_where("fp", f[1]); if (f[0] <= fp) break; fp = f[0];
    }
#endif
    signal(sig, SIG_DFL); raise(sig);
}
static uint32_t *m_px; static uint32_t m_handle, m_fb; static size_t m_size; static int m_pitch;
static int m_make(int width, int height) {
    struct drm_mode_create_dumb c = {.width = width, .height = height, .bpp = 32};
    if (drmIoctl(drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &c)) return -1;
    m_handle = c.handle; m_size = c.size; m_pitch = c.pitch / 4;
    uint32_t hd[4] = {c.handle}, st[4] = {c.pitch}, of[4] = {0};
    struct drm_mode_map_dumb mp = {.handle = c.handle};
    if (drmModeAddFB2(drm_fd, width, height, DRM_FORMAT_XRGB8888, hd, st, of, &m_fb, 0) || drmIoctl(drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &mp)) return -1;
    m_px = mmap(NULL, m_size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, mp.offset);
    return m_px == MAP_FAILED ? -1 : 0;
}
static void m_free(void) {
    if (m_px && m_px != MAP_FAILED) munmap(m_px, m_size);
    if (m_fb) drmModeRmFB(drm_fd, m_fb);
    if (m_handle) { struct drm_mode_destroy_dumb d = {.handle = m_handle}; drmIoctl(drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d); }
    m_px = NULL; m_fb = m_handle = 0;
}
// 좌표는 프레임 픽셀, 위가 0 (버퍼 안에서는 게임 그림처럼 위아래가 뒤집혀 있다)
static void m_rect(int x, int y, int w, int h, uint32_t c) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < FH; j++) { uint32_t *r = m_px + (size_t)(FH - 1 - j) * m_pitch; for (int i = x < 0 ? 0 : x; i < x + w && i < FW; i++) r[i] = c; }
}
static const struct glyph *m_glyph(unsigned cp) {
    for (unsigned i = 0; i < sizeof font / sizeof font[0]; i++) if (font[i].cp == cp) return &font[i];
    return &font[0];
}
static unsigned utf8(const char **s) {
    const unsigned char *p = (const unsigned char *)*s; unsigned c = *p++;
    if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63); p++; }
    *s = (const char *)p; return c;
}
static int m_textw(const char *s, int k) { int w = 0; while (*s) w += m_glyph(utf8(&s))->adv * k; return w; }
static void m_text(int x, int y, int k, uint32_t c, const char *s) {
    while (*s) {
        const struct glyph *g = m_glyph(utf8(&s));
        for (int r = 0; r < 16; r++) for (int b = 0; b < 16; b++) if (g->rows[r] >> (15 - b) & 1) m_rect(x + b * k, y + r * k, k, k, c);
        x += g->adv * k;
    }
}
static void m_ctext(int cx, int y, int k, uint32_t c, const char *s) { m_text(cx - m_textw(s, k) / 2, y, k, c, s); }

static int bl_get(const char *n, int *max) {
    char p[96]; int v = -1; *max = 0; FILE *f;
    snprintf(p, sizeof p, "/sys/class/backlight/%s/max_brightness", n); if ((f = fopen(p, "r"))) { if (fscanf(f, "%d", max) != 1) *max = 0; fclose(f); }
    snprintf(p, sizeof p, "/sys/class/backlight/%s/brightness", n); if ((f = fopen(p, "r"))) { if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); }
    return v;
}
// 두 패널 밝기를 dir*5% 만큼. 돌려주는 값 = 위 패널의 % (-1 = 모름)
static int bright(int dir) {
    static const char *bl[2] = {"backlight1", "backlight0"}; int pct = -1;
    for (int i = 0; i < 2; i++) {
        int max, v = bl_get(bl[i], &max); if (v < 0 || max <= 0) continue;
        if (dir) {
            v += dir * (max / 20 > 0 ? max / 20 : 1); v = v < max / 20 ? max / 20 : v > max ? max : v;
            char p[96]; snprintf(p, sizeof p, "/sys/class/backlight/%s/brightness", bl[i]);
            FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%d\n", v); fclose(f); }
        }
        if (pct < 0) pct = (v * 100 + max / 2) / max;
    }
    return pct;
}
// BananaOS 의 음량 스크립트 (음량 키와 설정 화면이 쓰는 것과 같은 것). 돌려주는 값 = % (-1 = 모름)
static int volume(int dir) {
    char cmd[96]; int v = -1;
    snprintf(cmd, sizeof cmd, "/usr/libexec/banana/volume %s 2>/dev/null", dir > 0 ? "up 5" : dir < 0 ? "down 5" : "get");
    FILE *f = popen(cmd, "r"); if (!f) return -1;
    if (fscanf(f, "%d", &v) != 1) v = -1;
    pclose(f); return v;
}
static void stdin_poll(void); static int stdin_on;
static void commit_fb(uint32_t fb) {
    drmModeAtomicReq *r = drmModeAtomicAlloc();
    for (int s = 0; s < 2; s++) if (!(s == 1 && bottom_is_off())) drmModeAtomicAddProperty(r, scr[s].plane, scr[s].p_fb, fb);
    int e = drmModeAtomicCommit(drm_fd, r, 0, NULL);
    if (e) say("메뉴 commit 실패: %s", strerror(-e));
    drmModeAtomicFree(r);
}
// One state per slot, with an optional image next to the committed state.
static volatile int state_req;                    // 1 = 저장, 2 = 불러오기
static size_t (*st_size)(void); static bool (*st_save)(void *, size_t); static bool (*st_load)(const void *, size_t);
static int state_slot_no(void);                  // 1..10; the first one keeps the old file name
static void own_name(char *o, size_t n) {         // the name of this game's own files; the list gives another one than the file's to the second of two games that are called the same
    const char *k = envs("TWIST_KEY", ""); if (*k && !strchr(k, '/')) snprintf(o, n, "%s", k); else gopt_game_name(game_path, o, n);
}
static void state_path(char *o, size_t n) {
    char name[300]; own_name(name, sizeof name); if(!slot_path(o,n,savedir,name,state_slot_no())) o[0]=0;
}
static int st_busy_;                             // a state is being written
struct st_job { void *buf; size_t size; char path[1024], tmp[1032]; };
static pthread_t st_writer; static double st_bad;  // st_bad = when a state last failed to be written
static void st_failed(int err) { st_bad = now(); save_trouble(LOST_STATE, err); }
static void *st_write_job(void *arg) {
    struct st_job *j = arg; double a = now();
    FILE *f = fopen(j->tmp, "wb"); size_t w = f ? fwrite(j->buf, 1, j->size, f) : 0;
    int ok = f && w == j->size && fflush(f) == 0 && fsync(fileno(f)) == 0, e = errno;
    if (f) fclose(f);
    if (ok && rename(j->tmp, j->path)) { ok = 0; e = errno; }
    if (!ok) { unlink(j->tmp); say("상태 저장 실패: 파일 %s: %s", j->path, strerror(e)); st_failed(e); }
    else say("상태 저장 %s 파일 쓰기 %.0f ms", j->path, (now() - a) * 1000);
    free(j->buf); free(j); __atomic_store_n(&st_busy_, 0, __ATOMIC_RELAXED);
    return NULL;
}
#include "pages.c"
static int state_do(int what) {
    char path[1024], tmp[1032]; state_path(path, sizeof path); if(!path[0]) return 0; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    double a = now();
    if (what == 1) {
        size_t sz = st_size ? st_size() : 0; void *b = sz ? malloc(sz) : NULL;
        if (!b || !st_save(b, sz)) { say("상태 저장 실패 (크기 %zu)", sz); free(b); st_failed(0); return 0; }
        double made = now();
        // 파일 쓰기는 뒤에서: 게임은 코어가 상태를 만드는 동안만 멈춘다. 이전 쓰기가 아직이면 끝나기를 기다린다
        if (st_writer) { pthread_join(st_writer, NULL); st_writer = 0; }
        struct st_job *j = malloc(sizeof *j);
        if (!j) { free(b); st_failed(0); return 0; }
        j->buf = b; j->size = sz; snprintf(j->path, sizeof j->path, "%s", path); snprintf(j->tmp, sizeof j->tmp, "%s", tmp);
        st_busy_ = 1;
        if (pthread_create(&st_writer, NULL, st_write_job, j)) { st_writer = 0; st_write_job(j); }
        say("상태 저장: 만들기 %.1f MB %.0f ms, 파일 쓰기는 뒤에서", sz / 1048576.0, (made - a) * 1000);
    } else {
        if (st_writer) { pthread_join(st_writer, NULL); st_writer = 0; }
        FILE *f = fopen(path, "rb"); if (!f) { say("상태 파일 없음: %s", path); return 0; }
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if(sz<=0 || !st_load || !st_size || (size_t)sz!=st_size()) {
            fclose(f); say("상태 파일 크기 오류 %s (%ld)",path,sz); return 0;
        }
        int ok = st_load_file(fileno(f), (size_t)sz, st_load); fclose(f);
        say("상태 불러오기 %s %s, %.0f ms", path, ok ? "됨" : "실패", (now() - a) * 1000);
        return ok;
    }
    return 1;
}
// The player leaves, and the state saved just before could not be written: 1 = stay in the game, where the notice tells it.
// The list would look as if all were well, and what was played would be gone. Asked once more, or by a signal, it goes.
static int st_stay(void) {
    double asked = now(); if (st_writer) { pthread_join(st_writer, NULL); st_writer = 0; }
    return !told_to_go && st_bad > asked - 2;
}
static void ctl_poll(void);
#include "board.c"
#include "ram_mode.c"
#include "level.c"
static uint32_t board_fb(void) { return bd.on ? bd.fb : 0; }
static int board_is_dark(void) { return bd.dark; }
static int state_slot_no(void) { return state_slot; }
enum { M_RESUME, M_SAVE, M_LOAD, M_VOL, M_BRIGHT, M_QUIT, M_N };
static void menu_run(void) {
    // 화면 스레드가 올리던 것이 끝나기를 기다린다
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += 1;
    pthread_mutex_lock(&mx);
    while (b_ready >= 0 || pending > 0) if (pthread_cond_timedwait(&cv, &mx, &ts)) break;
    int src = b_front; b_ready = -1;
    pthread_mutex_unlock(&mx);
    if (pending > 0 || src < 0 || m_make(FW,FH)) { say("메뉴를 못 엶"); m_free(); return; }
    audio_pause(1);
    // 배경: 지금 화면에 있는 게임 그림을 어둡게
    unsigned char *bg = malloc((size_t)FW * FH * 4);
    if (bg) { glBindFramebuffer(0x8D40, bufs[src].fbo); glReadPixels(0, 0, FW, FH, 0x1908, 0x1401, bg); glBindFramebuffer(0x8D40, 0); }
    int sel = 0, vol = volume(0), bri = bright(0), redraw = 1, shown_once = 0, done = 0;
    uint16_t prev = pad_raw(); int ptouch = t_down;
    int k = FW / 400 > 0 ? FW / 400 : 1;
    int tx, ty, tw, th, bx, by, bw, bh; screen_rect(0, &tx, &ty, &tw, &th); screen_rect(1, &bx, &by, &bw, &bh);
    int rh = bh / (M_N + 1), ry0 = by + rh / 2;              // 아래 화면: 줄 M_N 개
    menu_req = 0;
    say("메뉴 열림");
    while (!done && !quit_req) {
        if (redraw) {
            for (int y = 0; y < FH; y++) { uint32_t *r = m_px + (size_t)y * m_pitch; const unsigned char *b = bg ? bg + (size_t)y * FW * 4 : NULL;
                for (int x = 0; x < FW; x++) r[x] = b ? (b[x * 4] / 4) << 16 | (b[x * 4 + 1] / 4) << 8 | (b[x * 4 + 2] / 4) : 0; }
            m_rect(tx + tw / 2 - 70 * k, ty + th / 2 - 62 * k, 140 * k, 94 * k, 0x181818);
            m_rect(tx + 20 * k, ty + th - 70 * k, tw - 40 * k, 66 * k, 0x181818);
            m_ctext(tx + tw / 2, ty + th / 2 - 52 * k, 3 * k, 0xFF4660, "2wist");
            m_ctext(tx + tw / 2, ty + th / 2 - 2 * k, 2 * k, 0xFFFFFF, "일시정지");
            m_ctext(tx + tw / 2, ty + th - 62 * k, k, 0xC0C0C0, "F+START 끝내기   F+SELECT 화면 저장");
            m_ctext(tx + tw / 2, ty + th - 44 * k, k, 0xC0C0C0, "F+R2 빨리 감기   F+Y FPS 표시");
            m_ctext(tx + tw / 2, ty + th - 22 * k, k, 0x909090, "위아래 선택  좌우 조절  A 확인  B 닫기");
            for (int i = 0; i < M_N; i++) {
                char t[64];
                if (i == M_RESUME) snprintf(t, sizeof t, "계속하기");
                else if (i == M_SAVE) snprintf(t, sizeof t, "상태 저장");
                else if (i == M_LOAD) snprintf(t, sizeof t, "상태 불러오기");
                else if (i == M_VOL) { if (vol >= 0) snprintf(t, sizeof t, "음량  < %d%% >", vol); else snprintf(t, sizeof t, "음량  < >"); }
                else if (i == M_BRIGHT) { if (bri >= 0) snprintf(t, sizeof t, "밝기  < %d%% >", bri); else snprintf(t, sizeof t, "밝기  < >"); }
                else snprintf(t, sizeof t, "끝내기");
                int y = ry0 + i * rh;
                m_rect(bx + 16 * k, y + 3 * k, bw - 32 * k, rh - 6 * k, i == sel ? 0xFF4660 : 0x303030);
                m_ctext(bx + bw / 2, y + (rh - 32 * k) / 2 + k, 2 * k, i == sel ? 0x101010 : 0xF0F0F0, t);
            }
            if (!shown_once) { commit_fb(m_fb); shown_once = 1; }
            const char *dump = getenv("TWIST_MENU_DUMP");                 // 시험용: 메뉴 그림을 PNG 로
            if (dump) {
                unsigned char *t = malloc((size_t)FW * FH * 4);
                for (int y = 0; t && y < FH; y++) for (int x = 0; x < FW; x++) { uint32_t v = m_px[(size_t)y * m_pitch + x]; unsigned char *o = t + ((size_t)y * FW + x) * 4; o[0] = v >> 16; o[1] = v >> 8; o[2] = v; }
                if (t) png_write(dump, t, FW, FH);
                free(t);
            }
            redraw = 0;
        }
        struct pollfd pf_[PAD_FDS+2]; int np = 0;
        for (int i = 0; i < n_pad; i++) pf_[np++] = (struct pollfd){pad_fd[i], POLLIN, 0};
        if (touch_fd >= 0) pf_[np++] = (struct pollfd){touch_fd, POLLIN, 0};
        poll(pf_, np, 100);
        input_poll();
        if (stdin_on) stdin_poll();
        uint16_t now_ = pad_raw(), down = now_ & ~prev; prev = now_;
        int act = 0, adj = 0;
        if (menu_req) { menu_req = 0; done = 1; }
        if (down & 1 << 4) { sel = (sel + M_N - 1) % M_N; redraw = 1; }
        if (down & 1 << 5) { sel = (sel + 1) % M_N; redraw = 1; }
        if (down & 1 << 6) adj = -1;
        if (down & 1 << 7) adj = 1;
        if (down & 1 << 8) act = 1;                              // A
        if (down & (1 << 0 | 1 << 3)) done = 1;                  // B, START
        if (t_down && !ptouch) {
            double fx, fy;
            if (touch_frame(&fx, &fy)) { int i = ((int)fy - ry0) / rh; if (fy >= ry0 && i < M_N) { sel = i; redraw = 1; if (i == M_VOL || i == M_BRIGHT) adj = fx < bx + bw / 2 ? -1 : 1; else act = 1; } }
        }
        ptouch = t_down;
        if (act && sel == M_RESUME) done = 1;
        if (act && (sel == M_SAVE || sel == M_LOAD)) { state_req = sel == M_SAVE ? 1 : 2; done = 1; }
        if (act && sel == M_QUIT) { quit_req = 1; done = 1; }
        if (act && (sel == M_VOL || sel == M_BRIGHT)) adj = 1;
        if (adj && sel == M_VOL) { vol = volume(adj); redraw = 1; }
        if (adj && sel == M_BRIGHT) { bri = bright(adj); redraw = 1; }
    }
    free(bg);
    if (!quit_req) { commit_fb(bufs[src].fb); audio_pause(0); }
    pthread_mutex_lock(&mx); scr[0].have_seq = scr[1].have_seq = 0; pthread_mutex_unlock(&mx);   // 멈춰 있던 동안은 놓친 주사로 세지 않는다
    pad_block = 1;
    m_free();
    say("메뉴 닫힘");
}
static long rss_kb(void) {
    long v = 0; char l[128]; FILE *f = fopen("/proc/self/status", "r");
    while (f && fgets(l, sizeof l, f)) if (!strncmp(l, "VmRSS:", 6)) v = atol(l + 6);
    if (f) fclose(f);
    return v;
}
static volatile sig_atomic_t ctl_shot;
static void ctl_poll(void) {
    static char buf[256]; static int n;
    ssize_t r = read(ctl_fd, buf + n, sizeof buf - 1 - n);
    if (r <= 0) return;
    n += r; buf[n] = 0;
    for (char *nl; (nl = strchr(buf, '\n')); ) {
        *nl = 0; char nm[16]; int h = 0;
        if (sscanf(buf, "K %15s %d", nm, &h) == 2) {
            int w = 0; for (int i = 0; i < n_akeys; i++) if (akeys[i].to > frame_no) akeys[w++] = akeys[i];   // 지난 것은 비운다
            n_akeys = w;
            if (auto_add((int)frame_no, nm, h)) say("ctl %ld:%s:%d", frame_no, nm, h);
        } else if (!strcmp(buf, "SHOT")) { shot_req = 1; ctl_shot = 1; }
        else if (sscanf(buf, "FF %d", &h) == 1) { ff_on = h; say("ctl %ld FF %d", frame_no, h); }
        else if (!strcmp(buf, "QUIT")) quit_req = 1;
        else if (!strncmp(buf, "GSHOT ", 6)) guide_shot(buf+6);
        else if (!strncmp(buf, "BSHOT ", 6)) board_shot(buf + 6);
        else if (!strncmp(buf, "TAP ", 4)) { double x, y; if (sscanf(buf + 4, "%lf %lf", &x, &y) == 2) board_touch(x, y); }      // 0..1 of the lower panel
        else if (!strcmp(buf, "MENU")) menu_req = 1;
        else if (!strcmp(buf, "BACK")) board_back();
        else if (!strcmp(buf, "SAVE")) { state_req = 1; say("ctl %ld SAVE", frame_no); }
        else if (!strcmp(buf, "LOAD")) { state_req = 2; say("ctl %ld LOAD", frame_no); }
        else if (sscanf(buf, "AA %d", &h) == 1) { auto_a_from = h > 0 ? (int)frame_no : -1; auto_a_per = h; say("ctl %ld AA %d", frame_no, h); }
        n -= (int)(nl + 1 - buf); memmove(buf, nl + 1, n + 1);
    }
    if (n >= (int)sizeof buf - 1) n = 0;
}
static void on_sig(int s) { if (s == SIGUSR2) shot_req = 1; else told_to_go = quit_req = 1; }   // SIGTERM/SIGUSR1: 주 루프가 끝나며 코어가 세이브를 쓴다
// 표준 입력 명령 (BananaFront / RetroArch 와 같은 낱말). /dev/null 이면 첫 읽기에서 끝(EOF)이 와서 그만 본다
static int stdin_on = 1;
static void stdin_poll(void) {
    static char buf[128]; static int n;
    ssize_t r = read(0, buf + n, sizeof buf - 1 - n);
    if (r == 0 || (r < 0 && errno != EAGAIN)) { stdin_on = 0; return; }
    if (r < 0) return;
    n += r; buf[n] = 0;
    for (char *nl; (nl = strchr(buf, '\n')); ) {
        *nl = 0; char *c = buf; while (*c == ' ') c++;
        size_t l = strlen(c); while (l && (c[l - 1] == '\r' || c[l - 1] == ' ')) c[--l] = 0;
        if (!strcmp(c, "QUIT")) quit_req = 1;
        else if (!strcmp(c, "MENU_TOGGLE")) menu_req = 1;
        else if (!strcmp(c, "FAST_FORWARD")) ff_on = !ff_on;
        else if (!strcmp(c, "SCREENSHOT")) shot_req = 1;
        else if (!strcmp(c, "FPS_TOGGLE")) fps_on = !fps_on;
        else if (!strncmp(c, "SAVE_STATE", 10) || !strncmp(c, "LOAD_STATE", 10)) { printf("%s UNSUPPORTED\n", c); fflush(stdout); }
        else if (*c) say("모르는 명령: %s", c);
        n -= (int)(nl + 1 - buf); memmove(buf, nl + 1, n + 1);
    }
    if (n >= (int)sizeof buf - 1) n = 0;
}

// 시험용 (TWIST_PIN): 일이 많은 두 스레드(에뮬레이션 = 주 스레드, 코어의 GpuDecoder)를 코어 하나씩에 묶는다. 2 = 우선순위도 올린다
static void pin_threads(int mode) {
    DIR *d = opendir("/proc/self/task"); struct dirent *e; int me = (int)syscall(SYS_gettid);
    while (d && (e = readdir(d))) {
        int tid = atoi(e->d_name); if (tid <= 0) continue;
        char p[64], nm[32] = ""; snprintf(p, sizeof p, "/proc/self/task/%d/comm", tid);
        FILE *f = fopen(p, "r"); if (f) { if (!fgets(nm, sizeof nm, f)) nm[0] = 0; fclose(f); }
        int cpu = tid == me ? 3 : !strncmp(nm, "GpuDecoder", 10) ? 2 : -1;
        cpu_set_t cs; CPU_ZERO(&cs);
        if (cpu >= 0) CPU_SET(cpu, &cs); else { CPU_SET(0, &cs); CPU_SET(1, &cs); }
        int r = sched_setaffinity(tid, sizeof cs, &cs);
        if (cpu >= 0 && mode >= 2) setpriority(PRIO_PROCESS, tid, -10);
        if (cpu >= 0) say("스레드 %d (%.*s) -> CPU %d%s", tid, (int)strcspn(nm, "\n"), nm, cpu, r ? " 실패" : "");
    }
    if (d) closedir(d);
}
#define SYM(T, n) __typeof__(T) n##_p = (T)dlsym(core, #n); if (!n##_p) die("코어에 %s 없음", #n)
#define NH 2000
int main(int argc, char **argv) {
    t_start = now();
    const char *lp = getenv("TWIST_LOG");
    logf_ = lp ? fopen(lp, "w") : NULL; if (!logf_) logf_ = stderr;
    setvbuf(logf_, NULL, _IOLBF, 0);
    if (argc < 3) { fprintf(stderr, "usage: 2wist core.so game\n"); return 1; }
    snprintf(savedir, sizeof savedir, "%s", envs("TWIST_SAVE", "/data/2wist/save"));
    snprintf(sysdir, sizeof sysdir, "%s", envs("TWIST_SYSTEM", "/data/2wist/system"));
    mkdir(savedir, 0777); mkdir(sysdir, 0777);
    have_auto = getenv("TWIST_KEYS") || getenv("TWIST_AUTO_A") || getenv("TWIST_CTL"); auto_init();
    gl_diag = getenv("TWIST_GLDIAG") != NULL;
    int nodrop = getenv("TWIST_NODROP") != NULL;
    // TWIST_PACE_DUPE_FIX=1 (default off): when the game runs slower than the panel, keep it marked "behind" instead of
    // resetting debt to 0 every ~3 periods (the reset made the next got-frame VBlanks wait for the flip and the next
    // no-frame/dupe VBlanks sleep, ~4.5-5% of wall time with dupe frames). A single stalled VBlank (> 3 periods) is not
    // caught up (same intent as the old reset: no fast-forward after shader/scene stalls).
    int pace_fix = !strcmp(envs("TWIST_PACE_DUPE_FIX", "0"), "1");
    if (pace_fix) say("pace: dupe fix on (debt saturates at 3 periods, stalls are not caught up)");
    long max_frames = atol(envs("TWIST_FRAMES", "0"));                 // 시험용: 이 프레임 수에서 스스로 끝낸다
    const char *shot_at = getenv("TWIST_SHOT_AT");                     // 시험용: "4800,8400,..." 프레임에서 화면 저장
    int dbg_in = getenv("TWIST_DEBUG_INPUT") != NULL; uint16_t dbg_pad = 0; int dbg_touch = 0;
    { sigset_t s; sigemptyset(&s); sigaddset(&s, SIGCONT); sigprocmask(SIG_BLOCK, &s, NULL); }      // before any thread: see went_on()
    struct sigaction sa = {0}; sa.sa_handler = on_sig;
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL); sigaction(SIGUSR1, &sa, NULL); sigaction(SIGUSR2, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    if (getenv("TWIST_CRASHLOG")) {
        struct sigaction cs = {0}; cs.sa_sigaction = on_crash; cs.sa_flags = SA_SIGINFO | SA_NODEFER;
        sigaction(SIGSEGV, &cs, NULL); sigaction(SIGBUS, &cs, NULL); sigaction(SIGILL, &cs, NULL);
    }
    game_path = argv[2]; log_min = atoi(envs("TWIST_LOGLEVEL", "2"));
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    long probe_at = atol(envs("TWIST_STATE_PROBE", "0"));              // 시험용: 이 프레임에서 상태 저장 크기를 재 본다
    say("2wist: core=%s game=%s save=%s", argv[1], argv[2], savedir);
    opts_load(envs("TWIST_OPTS", "/data/2wist/app/normal.cfg"));
    ram_mode();
    vk_on = !strcmp(envs("TWIST_VK", "0"), "1");
    idle.dir = envs("TWIST_BACKLIGHTS", idle.dir); idle.note = envs("TWIST_DARK_NOTE", idle.note); screen_idle_recover(&idle); drm_open(); if (!vk_on) egl_open(); input_open(); board_open();
    int resume=atoi(envs("TWIST_RESUME","0"));
    if(resume<0 || resume>10) die("invalid resume slot");
    if(resume) state_slot=resume;

    void *core = dlopen(argv[1], RTLD_NOW);
    if (!core) die("dlopen core: %s", dlerror());
    SYM(void (*)(retro_environment_t), retro_set_environment); SYM(void (*)(retro_video_refresh_t), retro_set_video_refresh);
    SYM(void (*)(retro_audio_sample_t), retro_set_audio_sample); SYM(void (*)(retro_audio_sample_batch_t), retro_set_audio_sample_batch);
    SYM(void (*)(retro_input_poll_t), retro_set_input_poll); SYM(void (*)(retro_input_state_t), retro_set_input_state);
    SYM(void (*)(void), retro_init); SYM(void (*)(struct retro_system_av_info *), retro_get_system_av_info);
    SYM(bool (*)(const struct retro_game_info *), retro_load_game); SYM(void (*)(void), retro_run);
    SYM(void (*)(void), retro_unload_game); SYM(void (*)(void), retro_deinit); SYM(size_t (*)(void), retro_serialize_size);
    SYM(bool (*)(void *, size_t), retro_serialize); SYM(bool (*)(const void *, size_t), retro_unserialize);
    speed_p = (void (*)(void *))dlsym(core, "retro_twist_speed");      // our own core only
    st_size = retro_serialize_size_p; st_save = retro_serialize_p; st_load = retro_unserialize_p;
    retro_set_environment_p(env_cb); retro_init_p();
    retro_set_video_refresh_p(video_cb); retro_set_audio_sample_p(audio_one); retro_set_audio_sample_batch_p(audio_batch);
    retro_set_input_poll_p(input_poll); retro_set_input_state_p(input_state);
    struct retro_game_info gi = {.path = argv[2]};
    if (!retro_load_game_p(&gi)) die("retro_load_game 실패");
    struct retro_system_av_info av = {0}; retro_get_system_av_info_p(&av);
    say("geometry %ux%u max %ux%u fps %.3f audio %.0f Hz", av.geometry.base_width, av.geometry.base_height, av.geometry.max_width, av.geometry.max_height, av.timing.fps, av.timing.sample_rate);
    new_geom_w = new_geom_h = 0;
    { const char *tp = getenv("TWIST_TRACE"); if (tp && (trf = fopen(tp, "w"))) setvbuf(trf, NULL, _IOFBF, 1 << 16); }
    trace_images = trf ? atoi(envs("TWIST_CONTENT_TRACE", "0")) : 0;
    if (vk_on) { if (!have_hw) die("코어가 Vulkan 을 고르지 않음"); vk_open(); }
    bufs_make(av.geometry.base_width, av.geometry.base_height);
    if (handoff_fd<0 && present(0)) die("화면을 못 켬 (플레인 확대/뒤집기가 안 되는 기기?): %s", strerror(errno));
    audio_open(av.timing.sample_rate);
    if (have_hw) hw.context_reset();
    cur = 1;
    int load_pending=resume;
    if(handoff_fd<0) presenter_start();
    board_start(); level_start(); pages_start();
    say("준비 끝 %.2f s", now() - t_start);

    // 주 루프
    static unsigned hist[NH + 1];            // retro_run 시간 분포 (0.05 ms 칸)
    const char *sp = getenv("TWIST_STATS"); FILE *stf = sp ? fopen(sp, "w") : NULL;
    int seg = atoi(envs("TWIST_SEG", "600"));
    int pin = atoi(envs("TWIST_PIN", "0")), pinned = 0;
    // 속도 맞춤: 보통은 내놓은 그림이 화면에 올라갈 때(= 앞 플립이 끝날 때)까지 기다렸다가 다음 프레임을 돌린다 = 주사율에 맞음.
    // debt = 60Hz 일정보다 밀린 시간. 반 프레임 넘게 밀렸으면 기다리지 않고 바로 다음 프레임을 돌린다 (그림은 화면 스레드가 되는 대로 올림).
    double t_prev = now(), debt = 0, seg_t0 = t_prev, seg_cpu0 = tcpu(), seg_run = 0, seg_max = 0, first_frame = 0;
    long seg_over = 0, resync = 0, seg_shown0 = 0, seg_drop0 = 0, seg_dupe0 = 0, seg_miss0 = 0, seg_flip0 = 0;
    long seg_over33 = 0, tot_over33 = 0, seg_hitch0 = 0, seg_str0 = 0; int fps_now = 60; double fps_t0 = t_prev; long fps_f0 = 0;
    double seg_commit0 = 0;
    double pace_wait = 0, pace_sleep = 0, seg_pwait0 = 0, seg_psleep0 = 0;   // time spent in wait_taken / nanosleep (diagnostic)
    for (;;) {
        if (quit_req) {
            if (!st_stay()) break;
            quit_req = 0; if (told_to_go) break;
            st_bad = 0; say("저장하지 못해 게임에 남음"); audio_pause(0); t_prev = now(); debt = 0;
        }
        if (stdin_on) stdin_poll();
        if (ctl_fd >= 0) ctl_poll();
        if (n_ffkeys) ff_on = auto_on(21, NULL, NULL);
        if(handoff_fd>=0) { menu_req=0; state_req=0; }
        if (menu_req && vk_on) { menu_req = 0; say("Vulkan 시험 모드: 메뉴 없음"); }
        if (menu_req) {
            if (bd.on) board_menu(); else menu_run();                                                  // 게임이 멈춰 있는 동안의 시간은 속도 맞춤에서 뺀다
            if (quit_req) continue;
            t_prev = now(); debt = 0; fps_t0 = t_prev; fps_f0 = frame_no;
        }
        for (int i = 0; i < n_akeys; i++) if (akeys[i].id >= 22 && akeys[i].from == frame_no) state_req = akeys[i].id == 22 ? 1 : 2;
        if (state_req) { int w = state_req; state_req = 0; state_do(w); t_prev = now(); debt = 0; }
        if (probe_at && frame_no == probe_at) {
            long r0 = rss_kb(); double a = now(); size_t sz = retro_serialize_size_p();
            say("상태 저장 크기 %.1f MB, 재는 데 %.0f ms, RSS %ld -> %ld MB", sz / 1048576.0, (now() - a) * 1000, r0 / 1024, rss_kb() / 1024);
            t_prev = now(); debt = 0;
        }
        got_frame = 0;
        double t0 = now();
        retro_run_p();
        // Nothing will come: tell the menu why, or it would turn its disc for ever
        if (handoff_fd >= 0 && (start_failed || now() - t_start > 60)) {
            say("게임을 시작하지 못함 (%c)", start_why); send(handoff_fd, &start_why, 1, MSG_NOSIGNAL); close(handoff_fd); handoff_fd = -1; break;
        }
        if (start_failed) { say("게임을 시작하지 못함 (%c)", start_why); break; }
        // The core creates the VM asynchronously. Wait for its first render
        // before restoring, and never publish the discarded boot frame.
        if(load_pending) {
            if(got_frame && st_size()) {
                if(!state_do(2)) die("resume failed, slot %d",resume);
                load_pending=0;
                t_prev=now(); debt=0;
            } else if(now()-t_start>30) die("timed out waiting for VM");
            got_frame=0;
        }
        double t1 = now(), dt = t1 - t0;
        frame_no++;
        if (max_frames && frame_no >= max_frames) quit_req = 1;
        if (shot_at) { char b[24]; snprintf(b, sizeof b, "%ld", frame_no); const char *q = strstr(shot_at, b); size_t bl = strlen(b);
            if (q && (q == shot_at || q[-1] == ',') && (q[bl] == ',' || !q[bl])) shot_req = 1; }
        if (dbg_in && (pad_state() != dbg_pad || t_down != dbg_touch || (t_down && frame_no % 30 == 0))) {
            dbg_pad = pad_state(); dbg_touch = t_down;
            int sx, sy, sw, sh; screen_rect(1, &sx, &sy, &sw, &sh);
            double fx = (input_state(0, RETRO_DEVICE_POINTER, 0, 0) + 0x7fff) / (double)0xfffe * FW - sx, fy = (input_state(0, RETRO_DEVICE_POINTER, 0, 1) + 0x7fff) / (double)0xfffe * FH - sy;
            say("입력: 프레임 %ld 패드 %04x F %d 스틱 %d,%d %d,%d 터치 %d 패널(%d,%d) -> 3DS 아래 화면(%.1f,%.1f)", frame_no, dbg_pad, f_held, stick[0], stick[1], stick[2], stick[3], t_down, t_x, t_y, fx, fy);
        }
        if (trf) fprintf(trf, "R %ld %.4f %.2f %d\n", frame_no, t0 - t_start, dt * 1000, got_frame);
        seg_run += dt; if (dt > seg_max) seg_max = dt; if (dt > period) seg_over++; if (dt > 2 * period) { seg_over33++; tot_over33++; }
        // FPS 표시 = 코어가 낸 새 프레임 수(게임 속도). 루프 횟수는 코어가 늦어 빈 프레임을 줄 때도 늘 60 이다
        if (t1 - fps_t0 >= 0.5) { fps_now = (int)((frame_no - dupes - fps_f0) / (t1 - fps_t0) + 0.5); fps_t0 = t1; fps_f0 = frame_no - dupes; }
        unsigned hb = (unsigned)(dt * 20000); hist[hb > NH ? NH : hb]++;
        int waited = 0;
        double d = debt + (now() - t_prev) - period;
        if (got_frame) {
            if ((int)vid_w != FW || (int)vid_h != FH) { new_geom_w = vid_w; new_geom_h = vid_h; }
            if (vk_on) vk_frame(cur);
            if (gl_diag && !vk_on && frame_no % 300 == 0) {           // TWIST_GLDIAG=1: GL error, frame size and a few pixels of the buffer the core drew into
                static unsigned (*glGetError_)(void); if (!glGetError_) glGetError_ = (void *)gl_sym("glGetError");
                unsigned e = glGetError_(); unsigned char px[3][4] = {{0}};
                glBindFramebuffer(0x8D40, bufs[cur].fbo);
                glReadPixels(FW / 2, FH / 2, 1, 1, 0x1908, 0x1401, px[0]); glReadPixels(FW / 4, FH / 4, 1, 1, 0x1908, 0x1401, px[1]);
                glReadPixels(vid_w ? vid_w / 2 : 0, vid_h ? vid_h / 2 : 0, 1, 1, 0x1908, 0x1401, px[2]);
                glBindFramebuffer(0x8D40, 0);
                say("GLDIAG 프레임 %ld err 0x%x(after 0x%x) vid %ux%u buf %dx%d fbo %u px %02x%02x%02x %02x%02x%02x %02x%02x%02x", frame_no, e, glGetError_(),
                    vid_w, vid_h, FW, FH, bufs[cur].fbo, px[0][0], px[0][1], px[0][2], px[1][0], px[1][1], px[1][2], px[2][0], px[2][1], px[2][2]);
            }
            if (shot_at) level_draw(cur);                              // a test looks at the notice too, a player's picture is without it
            if (shot_req) { int test = shot_at != NULL || ctl_shot; shot_req = 0; ctl_shot = 0; screenshot(cur, test); }
            if (trace_images == 1 && !vk_on) trace_top_image(cur);
            if (fps_on && !vk_on) fps_draw(fps_now);
            if (!shot_at) level_draw(cur);
            if (!vk_on) glFlush();
            pub_frame = frame_no;
            if(handoff_fd>=0) {
                display_acquire();
                if(present(cur)) die("first frame commit failed");
                send(handoff_fd,"F",1,MSG_NOSIGNAL);
                close(handoff_fd); handoff_fd=-1;
                shown++; cur=0;
                presenter_start();
                say("menu handoff frame %ld, slot %d",frame_no,resume);
            } else publish(t0);
            if (!ff_on && (nodrop || d <= 0.5 * period)) { double tw = now(); wait_taken(); waited = 1; pace_wait += now() - tw; }
            if (!first_frame && shown) { first_frame = now() - t_start; say("첫 화면 %.2f s", first_frame); }
            if (pin && !pinned && frame_no > 120) { pinned = 1; pin_threads(pin); }
        } else if (d < 0 && !ff_on) {                                    // 코어가 새 그림을 안 냄: 일정보다 앞서 있으면 쉰다
            struct timespec ts = {0, (long)(-d * 1e9)}; double tw = now(); nanosleep(&ts, NULL); pace_sleep += now() - tw;
        }
        // PACE-UPDATE-BEGIN (pace-fix/sim/pacesim.c includes these lines)
        { double t = now(), el = t - t_prev; t_prev = t;
          if (pace_fix && el > 3 * period) { resync++; if (debt < period) debt = period; }   // fix: a stalled VBlank is not caught up
          else debt += el - period; }                                    //   (at most 1 period of catch-up after it)
        if (ff_on) debt = 0;
        if (pace_fix) { if (debt > 3 * period) debt = 3 * period; }      // fix: slow running saturates instead of resetting to "on time"
        else if (debt > 3 * period) { debt = 0; resync++; }             // 크게 밀렸으면 따라잡기를 포기 (빨리 감기 방지)
        if (debt < -period) debt = -period;
        if (waited) debt *= 0.98;                                        // 제때 가는 동안은 패널 주사에 맞춘다 (시계 오차 흡수)
        // PACE-UPDATE-END
        { static double ff_due; if (ff_on && ff_speed) { double t = now(), step = period * 100 / ff_speed;   // a limit on fast forward: wait for the frame's turn
              if (ff_due < t - step) ff_due = t - step;
              ff_due += step; if (ff_due > t) { struct timespec ts = {0, (long)((ff_due - t) * 1e9)}; nanosleep(&ts, NULL); t_prev = now(); } } }
        if (new_geom_w && (new_geom_w != FW || new_geom_h != FH) && got_frame) {
            say("프레임 크기 바뀜 %dx%d -> %dx%d", FW, FH, new_geom_w, new_geom_h);
            presenter_stop();
            if (vk_on) { pthread_mutex_lock(&vk_qmx); vkQueueWaitIdle_(vk_q); pthread_mutex_unlock(&vk_qmx); }
            for (int i = 0; i < NBUF; i++) { if (vk_on) vk_buf_free(&bufs[i]); else buf_free(&bufs[i]); }
            if (depth_rb) { glDeleteRenderbuffers(1, &depth_rb); depth_rb = 0; }
            bufs_make(new_geom_w, new_geom_h);
            b_front = -1; modeset_done = 0;
            if (present(0)) die("화면을 다시 못 켬: %s", strerror(errno));
            cur = 1; presenter_start();
        }
        new_geom_w = new_geom_h = 0;
        if (seg && frame_no % seg == 0) {
            double t = now(), c = tcpu();
            char line[640];
            snprintf(line, sizeof line, "seg %6ld  emu %5.1f fps  shown %3ld drop %3ld dupe %3ld missvbl %3ld flips %3ld  run avg %5.2f max %6.1f ms  over %3ld/%d  maincpu %4.1f%%  commit %.3f ms  rss %ld MB  under %ld adrop %ld resync %ld  lat %.1f  botphase %.1f  over33 %ld hitch %ld maxgap %u  stretch %ld ms  pace wait %.1f sleep %.1f ms",
                     frame_no, seg / (t - seg_t0), shown - seg_shown0, dropped - seg_drop0, dupes - seg_dupe0, missed_vbl - seg_miss0, flips - seg_flip0,
                     seg_run * 1000 / seg, seg_max * 1000, seg_over, seg, (c - seg_cpu0) / (t - seg_t0) * 100,
                     (commit_cost - seg_commit0) * 1000 / (shown - seg_shown0 ? shown - seg_shown0 : 1), rss_kb() / 1024, a_under, a_drop / 48, resync, lat_n ? lat_sum * 1000 / lat_n : 0.0, (bot_ts - flip_ts) * 1000,
                     seg_over33, hitches - seg_hitch0, gap_max, (a_stretch - seg_str0) / 48, (pace_wait - seg_pwait0) * 1000, (pace_sleep - seg_psleep0) * 1000);
            seg_pwait0 = pace_wait; seg_psleep0 = pace_sleep;
            seg_over33 = 0; seg_hitch0 = hitches; gap_max = 0; seg_str0 = a_stretch;
            lat_sum = 0; lat_n = 0;
            say("%s", line);
            if (stf) { fprintf(stf, "%.2f %s\n", t - t_start, line); fflush(stf); }
            seg_t0 = t; seg_cpu0 = c; seg_run = seg_max = 0; seg_over = 0; seg_shown0 = shown; seg_drop0 = dropped; seg_dupe0 = dupes;
            seg_miss0 = missed_vbl; seg_flip0 = flips; seg_commit0 = commit_cost;
        }
    }
    // 끝: 세이브는 코어가 unload/deinit 에서 쓴다
    double t_end = now();
    say("종료 요청. 프레임 %ld, 보여 준 것 %ld, 버린 것 %ld, 코어가 안 낸 것 %ld, 놓친 주사 %ld, 50ms 넘게 멈춘 화면 %ld, 33ms 넘긴 프레임 %ld, 소리 끊김 %ld, 늘여 붙인 소리 %ld ms, 버린 소리 %ld ms",
        frame_no, shown, dropped, dupes, missed_vbl, hitches, tot_over33, a_under, a_stretch / 48, a_drop / 48);
    if (vk_on) say("Vulkan 복사 %ld 번", vk_copies);
    say("pace: wait %.2f s, sleep %.2f s, resync %ld (dupe fix %s)", pace_wait, pace_sleep, resync, pace_fix ? "on" : "off");
    long tot = 0, acc = 0; for (int i = 0; i <= NH; i++) tot += hist[i];
    double p50 = 0, p99 = 0; for (int i = 0; i <= NH; i++) { acc += hist[i]; if (!p50 && acc >= tot / 2) p50 = i * 0.05; if (!p99 && acc >= tot * 99 / 100) { p99 = i * 0.05; break; } }
    struct rusage ru; getrusage(RUSAGE_SELF, &ru);
    say("retro_run p50 %.2f ms p99 %.2f ms, 평균 %.1f fps, maxrss %ld MB, cpu %.1f s user %.1f s sys, 첫 화면 %.2f s", p50, p99, frame_no / (t_end - t_start - first_frame),
        ru.ru_maxrss / 1024, ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6, ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6, first_frame);
    if (stf) fclose(stf);
    if (st_writer) { pthread_join(st_writer, NULL); st_writer = 0; }   // 상태 파일을 다 쓰고 끝낸다
    board_stop();
    alarm(8);                                // 코어 정리가 멈추면 그냥 끝낸다
    presenter_stop();
    if (trf) { fclose(trf); trf = NULL; }           // 화면 스레드가 멈춘 뒤에 닫는다
    if (pcm) { snd_pcm_drop(pcm); snd_pcm_close(pcm); }
    // TWIST_UNLOAD_FIRST=1: unload the game while the GL context is still whole, then tell the core it is going.
    // Cores whose GS thread keeps its own shared context (the PS2 core) tear that down in unload.
    if (!strcmp(envs("TWIST_UNLOAD_FIRST", "0"), "1")) {
        retro_unload_game_p();
        if (have_hw && hw.context_destroy) hw.context_destroy();
        retro_deinit_p();
    } else {
        if (have_hw && hw.context_destroy) hw.context_destroy();
        retro_unload_game_p(); retro_deinit_p();
    }
    say("코어 정리 끝"); screen_idle_active(&idle, 0);
    // 플레인을 원래대로(뒤집기 없음) 돌려놓고 화면 장치를 닫는다: 메뉴가 다시 가져간다
    drmModeAtomicReq *r = drmModeAtomicAlloc();
    for (int s = 0; s < 2; s++) {
        drmModeAtomicAddProperty(r, scr[s].plane, scr[s].p_fb, 0); drmModeAtomicAddProperty(r, scr[s].plane, scr[s].p_crtc, 0);
        if (scr[s].p_rot && scr[s].rot_0) drmModeAtomicAddProperty(r, scr[s].plane, scr[s].p_rot, scr[s].rot_0);
    }
    drmModeAtomicCommit(drm_fd, r, 0, NULL); drmModeAtomicFree(r);
    if (bottom_is_off() && modeset_done) {   // 꺼 두었던 아래 패널을 다시 켠다: 메뉴는 켜진 패널을 받는다
        r = drmModeAtomicAlloc();
        drmModeAtomicAddProperty(r, scr[1].conn, scr[1].n_crtc, scr[1].crtc);
        drmModeAtomicAddProperty(r, scr[1].crtc, scr[1].c_mode, scr[1].blob);
        drmModeAtomicAddProperty(r, scr[1].crtc, scr[1].c_active, 1);
        int e = drmModeAtomicCommit(drm_fd, r, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL); drmModeAtomicFree(r);
        say("아래 패널 다시 켬%s", e ? " 실패" : "");
    }
    drmDropMaster(drm_fd); close(drm_fd);
    say("clean exit");
    fflush(logf_);
    _exit(0);
}
