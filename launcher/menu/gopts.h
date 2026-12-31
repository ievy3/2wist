// The settings a player can keep, for the game list (menu.c) and for the dashboard while a game runs (board.c): one table and one file format.
// A value comes from the game's own file (<home>/options/<game>.cfg), else from the file for all games (<home>/global.cfg), else from the options
// file the game is started with, else it is the one here. Keys that start with twist_ are 2wist's own; the others are options of the core.
#ifndef TWIST_GOPTS_H
#define TWIST_GOPTS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

enum { GOPT_GAME_ONLY = 1, GOPT_ADVANCED = 2 };                                            // can break a game: never set for all games at once
enum { GOPT_VALUES = 15 };
struct gopt { const char *key, *name, *name_en, *hint, *def; int flags; const char *val[GOPT_VALUES + 1], *word[GOPT_VALUES], *en[GOPT_VALUES]; };

#define GOPT_SOURCES {"b", "a", "y", "x", "l1", "r1", "l2", "r2", "l3", "r3", "select", "start", "none"}
#define GOPT_SOURCE_KO {"B", "A", "Y", "X", "L1", "R1", "L2", "R2", "L3", "R3", "SELECT", "START", "없음"}
#define GOPT_SOURCE_EN {"B", "A", "Y", "X", "L1", "R1", "L2", "R2", "L3", "R3", "SELECT", "START", "None"}
#define GOPT_BUTTON(key, name, def) {"twist_map_" key, "게임의 " name " 버튼", "Game's " name, "누를 기기 버튼", def, 0, GOPT_SOURCES, GOPT_SOURCE_KO, GOPT_SOURCE_EN}
#define GOPT_SWITCH_KO {"꺼짐", "켜짐"}
#define GOPT_SWITCH_EN {"Off", "On"}

static const struct gopt gopts[] = {
    {"armsx2_half_drawing", "절반 그리기", "Half drawing", "속도를 위해 그림 일부를 건너뜀", "automatic", 0,
     {"off", "automatic", "always"}, {"꺼짐", "느릴 때만", "항상"}, {"Off", "When slow", "Always"}},
    {"armsx2_pixel_method", "새 픽셀 방식", "New pixel method", "빠름, 색이 아주 조금 달라짐", "enabled", 0,
     {"enabled", "disabled"}, {"켜짐", "꺼짐"}, {"On", "Off"}},
    {"armsx2_ee_cycle_rate", "EE 클럭 비율", "EE cycle rate", "낮추면 빨라질 수 있고 게임이 깨질 수 있음", "100%", GOPT_GAME_ONLY,
     {"50%", "60%", "75%", "100%", "130%", "180%", "300%"}, {"50%", "60%", "75%", "100%", "130%", "180%", "300%"}, {"50%", "60%", "75%", "100%", "130%", "180%", "300%"}},
    {"armsx2_ee_cycle_skip", "EE 사이클 건너뛰기", "EE cycle skip", "무거운 게임용, 게임이 깨질 수 있음", "disabled", GOPT_GAME_ONLY,
     {"disabled", "mild", "moderate", "maximum"}, {"꺼짐", "약하게", "중간", "최대"}, {"Off", "Mild", "Moderate", "Maximum"}},
    {"armsx2_game_speed", "게임별 속도 개선", "Per-game speed", "무거운 게임 몇 개만, 다시 켤 때 적용", "enabled", 0,
     {"enabled", "disabled"}, {"켜짐", "꺼짐"}, {"On", "Off"}},
    {"twist_fps", "속도 숫자 보기", "Speed numbers", "위 화면 구석에", "off", 0, {"off", "on"}, GOPT_SWITCH_KO, GOPT_SWITCH_EN},
    {"twist_screenoff", "화면 자동 끄기", "Screen off when idle", "누르지 않으면 불빛만 끔, 게임은 계속", "5", 0,
     {"off", "1", "3", "5", "10", "15", "30"}, {"꺼짐", "1분", "3분", "5분", "10분", "15분", "30분"}, {"Off", "1 min", "3 min", "5 min", "10 min", "15 min", "30 min"}},
    {"twist_ffspeed", "빨리 감기 속도", "Fast forward speed", "빨리 감기를 켰을 때의 최고 속도", "max", 0,
     {"max", "150", "200", "300"}, {"제한 없음", "1.5배", "2배", "3배"}, {"No limit", "1.5x", "2x", "3x"}},
    {"armsx2_deinterlacing", "줄무늬 없애기", "Deinterlacing", "움직일 때 생기는 가로줄", "Automatic", 0,
     {"Automatic", "Off", "Weave TFF", "Bob TFF", "Blend TFF", "Adaptive TFF","Weave BFF","Bob BFF","Blend BFF","Adaptive BFF"}, {"자동", "끔", "그대로 겹침", "줄 나누기", "섞기", "섞기 (정밀)","Weave BFF","Bob BFF","Blend BFF","Adaptive BFF"},
     {"Automatic", "Off", "Weave", "Bob", "Blend", "Adaptive","Weave BFF","Bob BFF","Blend BFF","Adaptive BFF"}},
    {"armsx2_blending_accuracy", "색 섞기", "Blending accuracy", "높을수록 정확하고 느림", "Basic", 0,
     {"Minimum", "Basic", "Medium", "High", "Full", "Maximum"}, {"최소", "기본", "중간", "높음", "Full", "Maximum"}, {"Minimum", "Basic", "Medium", "High", "Full", "Maximum"}},
    {"armsx2_texture_filtering", "그림 매끈하게", "Texture filtering", NULL, "Bilinear (PS2)", 0,
     {"Bilinear (PS2)", "Nearest", "Bilinear (Forced)","Bilinear (Forced excluding sprites)"}, {"원래대로", "끔", "항상","스프라이트 제외"}, {"As the game", "Off", "Always","Except sprites"}},
    {"armsx2_widescreen_patches", "넓은 화면 패치", "Widescreen patches", "게임을 다시 켤 때 적용", "disabled", 0, {"disabled", "enabled"}, GOPT_SWITCH_KO, GOPT_SWITCH_EN},
    {"armsx2_fast_boot", "빠른 시작", "Fast boot", "게임을 다시 켤 때 적용", "enabled", 0, {"enabled", "disabled"}, {"켜짐", "꺼짐"}, {"On", "Off"}},
    {"armsx2_cheats", "치트", "Cheats", "치트 파일이 있는 게임만", "disabled", 0, {"disabled", "enabled"}, GOPT_SWITCH_KO, GOPT_SWITCH_EN},
    {"twist_ram", "램 사용", "Memory use", "게임을 다시 켤 때 적용", "auto", 0,
     {"auto", "normal", "save"}, {"자동", "보통", "절약"}, {"Automatic", "Normal", "Saving"}},
    {"twist_dpad", "십자키", "D-pad", "우스틱이 없는 기기는 오른쪽 스틱으로", "dpad", 0,
     {"dpad", "rstick", "swap"}, {"십자키", "오른쪽 스틱", "왼쪽 스틱과 교체"}, {"D-pad", "Right stick", "Swap with left stick"}},
    {"twist_abxy", "버튼으로 시점 조작", "Camera on buttons", "누른 채 X B Y A = 위 아래 왼쪽 오른쪽", "off", 0,
     {"off", "l2", "r2"}, {"꺼짐", "L2 누른 채", "R2 누른 채"}, {"Off", "Hold L2", "Hold R2"}},
    {"twist_deadzone", "스틱 데드존", "Stick dead zone", "스틱이 저절로 움직이면 올리기", "0", 0,
     {"0", "5", "10", "15", "20", "25", "30"}, {"0%", "5%", "10%", "15%", "20%", "25%", "30%"}, {"0%", "5%", "10%", "15%", "20%", "25%", "30%"}},
    {"twist_rsens", "오른쪽 스틱 감도", "Right stick sensitivity", "낮추면 시점이 천천히 돎", "100", 0,
     {"30", "40", "50", "60", "70", "80", "90", "100", "125", "150"}, {"30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%", "125%", "150%"},
     {"30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%", "125%", "150%"}},
    {"armsx2_upscale", "내부 해상도", "Internal resolution", "배율이 높을수록 GPU 부하 증가", "1x", GOPT_ADVANCED,
     {"1x","2x","3x","4x"}, {"1x","2x","3x","4x"}, {"1x","2x","3x","4x"}},
    {"armsx2_aspect_ratio", "화면비", "Aspect ratio", "게임을 다시 켤 때 적용", "Auto 4:3/3:2", GOPT_ADVANCED,
     {"Auto 4:3/3:2","4:3","16:9","Stretch"}, {"자동","4:3","16:9","화면 채우기"}, {"Auto 4:3/3:2","4:3","16:9","Stretch"}},
    {"armsx2_no_interlacing_patches", "비인터레이스 패치", "No-interlacing patches", "지원 게임에서 재시작 후 적용", "disabled", GOPT_ADVANCED,
     {"disabled","enabled"}, {"꺼짐","켜짐"}, {"disabled","enabled"}},
    {"armsx2_dithering", "디더링", "Dithering", "작은 점으로 색 띠를 줄임", "Unscaled", GOPT_ADVANCED,
     {"Unscaled","Off","Scaled"}, {"원본 크기","꺼짐","배율 연동"}, {"Unscaled","Off","Scaled"}},
    {"armsx2_trilinear_filtering", "삼선형 필터링", "Trilinear filtering", "멀어지는 표면의 경계를 부드럽게", "Automatic", GOPT_ADVANCED,
     {"Automatic","Off","Trilinear (PS2)","Trilinear (Forced)"}, {"자동","꺼짐","원래대로","항상"}, {"Automatic","Off","Trilinear (PS2)","Trilinear (Forced)"}},
    {"armsx2_mipmapping", "밉매핑", "Mipmapping", "멀리 있는 물체에 작은 그림 사용", "enabled", GOPT_ADVANCED,
     {"disabled","enabled"}, {"꺼짐","켜짐"}, {"disabled","enabled"}},
    {"armsx2_fxaa", "FXAA", "FXAA", "윤곽선의 계단 현상 완화", "disabled", GOPT_ADVANCED,
     {"disabled","enabled"}, {"꺼짐","켜짐"}, {"disabled","enabled"}},
    {"armsx2_anisotropic_filtering", "이방성 필터링", "Anisotropic filtering", "비스듬한 바닥을 선명하게", "0", GOPT_ADVANCED,
     {"0","2","4","8","16"}, {"꺼짐","2x","4x","8x","16x"}, {"0","2x","4x","8x","16x"}},
    {"armsx2_hw_download_mode", "GPU 읽기 방식", "GPU readback", "변경하면 화면이 깨질 수 있음", "Accurate", GOPT_ADVANCED,
     {"Accurate","Disable Readbacks","Unsynchronized","Disabled"}, {"정확","읽기 차단","비동기","꺼짐"}, {"Accurate","Disable Readbacks","Unsynchronized","Disabled"}},
    {"armsx2_vu1_thread", "VU1 스레드", "VU1 thread", "벡터 계산을 별도 스레드에서 처리", "auto", GOPT_ADVANCED,
     {"auto","on","off"}, {"자동","켜짐","꺼짐"}, {"auto","on","off"}},
    {"armsx2_iop_thread", "IOP 스레드", "IOP thread", "입출력을 별도 스레드에서 처리", "on", GOPT_ADVANCED,
     {"auto","on","off"}, {"자동","켜짐","꺼짐"}, {"auto","on","off"}},
    {"armsx2_instant_vu1", "VU1 즉시 처리", "Instant VU1", "벡터 계산 대기 시간 단축", "enabled", GOPT_ADVANCED,
     {"disabled","enabled"}, {"꺼짐","켜짐"}, {"disabled","enabled"}},
    {"armsx2_renderer", "렌더러", "Renderer", "게임을 다시 켤 때 적용", "OpenGL", GOPT_ADVANCED,
     {"OpenGL","Software"}, {"OpenGL","소프트웨어"}, {"OpenGL","Software"}},
    {"armsx2_sw_threads", "소프트웨어 스레드", "Software threads", "소프트웨어 렌더러 전용", "2", GOPT_ADVANCED,
     {"0","1","2","3","4"}, {"0","1","2","3","4"}, {"0","1","2","3","4"}},
    {"armsx2_show_fps", "코어 FPS 표시", "Core FPS", "2wist 속도 표시와 별도", "disabled", GOPT_ADVANCED,
     {"disabled","enabled"}, {"꺼짐","켜짐"}, {"disabled","enabled"}},
    {"armsx2_bios", "BIOS", "BIOS", "게임을 다시 켤 때 적용", "auto", GOPT_ADVANCED,
     {"auto"}, {"자동"}, {"auto"}},
    {"armsx2_multitap", "멀티탭", "Multitap", "추가 패드를 연결한 뒤 게임 재시작", "disabled", GOPT_ADVANCED,
     {"disabled","port1","port2","both"}, {"꺼짐","1","2","1 + 2"}, {"disabled","1","2","1 + 2"}},
    GOPT_BUTTON("cross", "×", "b"), GOPT_BUTTON("circle", "○", "a"), GOPT_BUTTON("square", "□", "y"), GOPT_BUTTON("triangle", "△", "x"),
    GOPT_BUTTON("l1", "L1", "l1"), GOPT_BUTTON("r1", "R1", "r1"), GOPT_BUTTON("l2", "L2", "l2"), GOPT_BUTTON("r2", "R2", "r2"),
    GOPT_BUTTON("l3", "L3", "l3"), GOPT_BUTTON("r3", "R3", "r3"), GOPT_BUTTON("select", "SELECT", "select"), GOPT_BUTTON("start", "START", "start"),
};
enum { GOPTS = sizeof gopts / sizeof gopts[0] };

// The pages of the settings, the same in the game list and in the dashboard.
enum { GOPT_CATS = 4, CAT_COMMON = 0, CAT_GRAPHICS, CAT_CONTROLS, CAT_SYSTEM };
static const char *const gopt_cats[GOPT_CATS] = {"공통", "그래픽", "조작", "시스템"}, *const gopt_cats_en[GOPT_CATS] = {"General", "Graphics", "Controls", "System"};
static inline int gopt_cat(int i) {
    static const char *const graphics[] = {"armsx2_half_drawing", "armsx2_pixel_method", "armsx2_deinterlacing", "armsx2_blending_accuracy", "armsx2_texture_filtering", "armsx2_widescreen_patches"};
    static const char *const sys[] = {"armsx2_ee_cycle_rate", "armsx2_ee_cycle_skip", "armsx2_game_speed", "armsx2_fast_boot", "armsx2_cheats", "twist_ram"};
    if (gopts[i].flags & GOPT_ADVANCED) return CAT_SYSTEM;
    const char *k = gopts[i].key;
    if (!strncmp(k, "twist_map_", 10) || !strcmp(k, "twist_dpad") || !strcmp(k, "twist_deadzone") || !strcmp(k, "twist_rsens") || !strcmp(k, "twist_abxy")) return CAT_CONTROLS;
    for (int n = 0; n < (int)(sizeof graphics / sizeof *graphics); n++) if (!strcmp(k, graphics[n])) return CAT_GRAPHICS;
    for (int n = 0; n < (int)(sizeof sys / sizeof *sys); n++) if (!strcmp(k, sys[n])) return CAT_SYSTEM;
    return CAT_COMMON;
}

// Only a long run of settings that belong together opens from one row of its page, as a page of its own.
enum { SUB_NONE = 0, SUB_BUTTONS, SUB_ADVANCED, GOPT_SUBS };
static const char *const gopt_subs[GOPT_SUBS] = {"", "버튼 배치", "고급 설정"}, *const gopt_subs_en[GOPT_SUBS] = {"", "Button layout", "Advanced"}, *const gopt_sub_hints[GOPT_SUBS] = {"", "게임 버튼마다 누를 기기 버튼", "그래픽, 처리 속도, 기기 연결"};
static inline int gopt_sub(int i) { return gopts[i].flags & GOPT_ADVANCED ? SUB_ADVANCED : strncmp(gopts[i].key, "twist_map_", 10) ? SUB_NONE : SUB_BUTTONS; }

struct gfile { int n, bad; struct { char k[64], v[256]; } e[96]; };      // bad = the file is there but could not be read: never written over
static inline const char *gfile_get(const struct gfile *f, const char *k) {
    for (int i = 0; i < f->n; i++) if (!strcmp(f->e[i].k, k)) return f->e[i].v;
    return NULL;
}
static inline void gfile_set(struct gfile *f, const char *k, const char *v) {
    int i = 0; while (i < f->n && strcmp(f->e[i].k, k)) i++;
    if (i == f->n) { if (f->n >= (int)(sizeof f->e / sizeof f->e[0])) return; f->n++; snprintf(f->e[i].k, sizeof f->e[i].k, "%.63s", k); }
    snprintf(f->e[i].v, sizeof f->e[i].v, "%s", v);
}
static inline void gfile_del(struct gfile *f, const char *k) {
    for (int i = 0; i < f->n; i++) if (!strcmp(f->e[i].k, k)) { memmove(&f->e[i], &f->e[i + 1], (--f->n - i) * sizeof f->e[0]); return; }
}
static inline void gfile_load(struct gfile *f, const char *path) {      // lines of the form  key = "value"
    char line[512], k[64], v[256]; FILE *in = fopen(path, "r"); f->n = 0; f->bad = !in && access(path, F_OK) == 0;
    while (in && fgets(line, sizeof line, in)) if (sscanf(line, " %63[^ =] = \"%255[^\"]\"", k, v) == 2) gfile_set(f, !strcmp(k, "fps") ? "twist_fps" : k, v);   // "fps" = the old name
    if (in) { if (ferror(in)) f->bad = 1; fclose(in); }
}
static inline int gfile_save(const struct gfile *f, const char *path) { // 1 = written
    char t[1200]; if (f->bad) return 0;
    snprintf(t, sizeof t, "%s.tmp", path); FILE *o = fopen(t, "w"); if (!o) return 0;
    for (int i = 0; i < f->n; i++) fprintf(o, "%s = \"%s\"\n", f->e[i].k, f->e[i].v);
    int ok = fflush(o) == 0 && !ferror(o) && fsync(fileno(o)) == 0; if (fclose(o)) ok = 0;
    if (!ok || rename(t, path)) { unlink(t); return 0; }
    return 1;
}
static inline void gopt_game_name(const char *path, char *o, size_t n) { // the file name of a game without folder and ending
    const char *g = strrchr(path, '/'); g = g ? g + 1 : path; const char *dot = strrchr(g, '.');
    snprintf(o, n, "%.*s", dot ? (int)(dot - g) : (int)strlen(g), g);
}
// The value in force. A list for all games passes game = NULL; base = the options file of the launch, may be NULL.
static inline const char *gopt_value(int i, const struct gfile *game, const struct gfile *global, const struct gfile *base) {
    const char *v = game ? gfile_get(game, gopts[i].key) : NULL;
    if (!v && !(gopts[i].flags & GOPT_GAME_ONLY)) v = gfile_get(global, gopts[i].key);
    if (!v && base) v = gfile_get(base, gopts[i].key);
    return v ? v : gopts[i].def;
}
// What the list says about half drawing for one game ("skip pictures", "half pictures"): less than the game's own settings, more than those for all games.
// Its options file must not speak for the other games then: no base for the word on all games.
static inline const char *gopt_listed(int i, const char *half) { return half && *half && !strcmp(gopts[i].key, "armsx2_half_drawing") ? half : NULL; }
static inline int gopt_index(int i, const char *v) {                    // place of v among the values, -1 = not one of them
    for (int k = 0; k < GOPT_VALUES && gopts[i].val[k]; k++) if (!strcmp(v, gopts[i].val[k])) return k;
    return -1;
}
static inline double gopt_screen_off(const struct gfile *global) {       // seconds, 0 = never: what holds outside of a game
    for (int i = 0; i < GOPTS; i++) if (!strcmp(gopts[i].key, "twist_screenoff")) return atoi(gopt_value(i, NULL, global, NULL)) * 60.;
    return 0;
}
// Match the core's sorted .bin list without a hard-coded limit or stale pointers.
static inline const char *bios_next(const char *system,const char *current,int by) {
    static char pick[256];
    char path[800]; pick[0]=0;
    snprintf(path,sizeof path,"%s/pcsx2/bios",system);
    DIR *dir=opendir(path);
    if (!dir) return current;
    struct dirent *e;
    while ((e=readdir(dir))) {
        const char *f=e->d_name, *ext=strrchr(f,'.');
        if (!ext || strcasecmp(ext,".bin") || strpbrk(f,"\r\n\"") || strlen(f)>=sizeof pick) continue;
        struct stat st;
        if (fstatat(dirfd(dir),f,&st,0) || !S_ISREG(st.st_mode)) continue;
        if (strcmp(current,"auto") && (by>0?strcmp(f,current)<=0:strcmp(f,current)>=0)) continue;
        if (!*pick || (by>0?strcmp(f,pick)<0:strcmp(f,pick)>0)) snprintf(pick,sizeof pick,"%s",f);
    }
    closedir(dir);
    return *pick?pick:"auto";
}
static inline const char *gopt_next(int i, const char *v, int by) {
    int n = 0, at = gopt_index(i, v); while (n < GOPT_VALUES && gopts[i].val[n]) n++;
    if (at < 0) at = 0;
    return gopts[i].val[(at + n + by) % n];
}
#endif
