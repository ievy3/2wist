// Save selection belongs to the library. Only explicit confirmation requests a load.
#include "menu_i.h"
#include "slots.h"
#include "cover.h"
#include "guide.h"
#include <stdlib.h>
#include <math.h>

struct entry {
    int slot, checked;
    time_t stamp;
    char path[1080], date[48], short_date[32];
    uint32_t *thumb;
};
static struct entry entry[10];
static int count, current, first, normal, big_index=-1;
static double move_start;
static float from;
static uint32_t *big;

void resume_clear(void) {
    for(int i=0;i<count;i++) free(entry[i].thumb);
    free(big); big=NULL; big_index=-1;
    count=current=first=normal=0; move_start=-1;
}
int resume_begin(const char *name) {
    resume_clear();
    struct slot_info s=slot_info_read(home,name);
    char dir[512];
    snprintf(dir,sizeof dir,"%s/save",home);
    for(int i=0;i<10;i++) if(s.filled&(1u<<i)) {
        int j=count++;
        while(j && entry[j-1].stamp<s.dates[i]) { entry[j]=entry[j-1]; --j; }
        struct entry *e=&entry[j];
        *e=(struct entry){.slot=i+1,.stamp=s.dates[i]};
        slot_path(e->path,sizeof e->path,dir,name,i+1);
        struct tm tm;
        if(localtime_r(&e->stamp,&tm)){
            strftime(e->date,sizeof e->date,language==KOREAN?"%Y년 %m월 %d일  %H:%M":"%Y-%m-%d  %H:%M",&tm);
            strftime(e->short_date,sizeof e->short_date,"%m.%d  %H:%M",&tm);
        }
    }
    return count;
}
int resume_slot(void) { return normal || !count?0:entry[current].slot; }
int resume_preview(void) { return count && !normal; }
// Keep requesting a redraw until the exact final outline has been painted.
static const double move_duration=.16;
int resume_moving(void) { return move_start>=0; }
static float position(void) {
    if(!resume_moving() || now_s-move_start>=move_duration) return current-first;
    float t=(now_s-move_start)/move_duration;
    return from+(current-first-from)*t*t*(3-2*t);
}
void resume_move(int by) {
    if(!count) return;
    normal=0;
    int old=first;
    from=position();
    current=(current+count+by)%count;
    if(current<first) first=current;
    if(current>first+2) first=current-2;
    move_start=first==old && fabsf(from-(current-first))<1.1f?now_s:-1;
}
void resume_mode(int standard) { normal=standard; }
// Keep the card row, animated outline and touch targets on the same grid.
static int card_left(void) { return count==1 ? 225 : count==2 ? 125 : 24; }
enum key resume_touch(float x,float y,float dx) {
    x/=1.6f; y/=1.6f;
    if(y>=72 && y<282) {
        if(fabsf(dx)>64) return dx<0?K_RIGHT:K_LEFT;
        float local=x-card_left();
        int i=(int)(local/201);
        if(local>=0 && local-i*201<190 && i<3 && first+i<count) resume_move(first+i-current);
    } else if(x>=24 && x<=616 && ((y>=292 && y<346)||(y>=357 && y<411))) {
        normal=y>=357; return K_A;
    } else if(y>428) {
        if(x>472) return K_B;
        if(x<212) return x<65?K_LEFT:K_RIGHT;
        if(x<440) return normal?K_UP:K_DOWN;
    }
    return K_KEYS;
}
#define TX(s,x,y,z,f,a,m,col) guide_caption(c,s,f,z,x,y,a,m,col)
#define BOX(x,y,w,h,r,col) round_rect(c,(x)*1.6f,(y)*1.6f,(w)*1.6f,(h)*1.6f,(r)*1.6f,col)
#define LINE(x,y,w,h,r,t,col) round_box(c,(x)*1.6f,(y)*1.6f,(w)*1.6f,(h)*1.6f,(r)*1.6f,(t)*1.6f,col)
#define DOT(x,y,r,col) disc(c,(x)*1.6f,(y)*1.6f,(r)*1.6f,col)
static void image_at(canvas *c,const uint32_t *pixels,int x,int y,int w,int h,int r) {
    if(!pixels) {
        BOX(x,y,w,h,r,T->bg);
        TX(ui_text("미리보기 없음"),x+w/2,y+h/2,w>200?20:14,F_LIST,CENTER,w-12,T->muted);
        return;
    }
    float scale=c->s*1.6f;
    int x0=lroundf(c->ox+x*scale),y0=lroundf(c->oy+y*scale);
    int dw=lroundf(w*scale),dh=lroundf(h*scale);
    if(x0<0||y0<0||x0+dw>c->w||y0+dh>c->h) return;
    for(int j=0;j<dh;j++){
        float radius=r*scale,d=radius-fminf(j+.5f,dh-j-.5f);
        int edge=d>0?lroundf(radius-sqrtf(radius*radius-d*d)):0;
        uint32_t *dst=c->px+(y0+j)*c->w+x0;
        const uint32_t *src=pixels+(j*h/dh)*w;
        if(dw==w) memcpy(dst+edge,src+edge,4*(w-2*edge));
        else for(int k=edge;k<dw-edge;k++) dst[k]=src[k*w/dw];
    }
}
static int fresh(struct entry *e) {
    struct stat st;
    return e->path[0] && !stat(e->path,&st) && S_ISREG(st.st_mode) && st.st_mtime==e->stamp;
}
static void key_arrow(canvas *c,int x,int dir) {
    float a[3][3];
    for(int k=0;k<3;k++){
        float dx=k==1?3:-3,dy=(k-1)*5.6f;
        a[k][0]=(x+(abs(dir)==1?dx*dir:dy))*1.6f;
        a[k][1]=(454+(abs(dir)==1?dy:dx*dir/2))*1.6f; a[k][2]=3.8f;
    }
    stroke(c,a,3,0,T->text);
}
void resume_top(canvas *c) {
    struct entry *e=&entry[current];
    if(big_index!=current) {
        free(big); big_index=current;
        big=fresh(e)?save_picture(e->path,540,378):NULL;
    }
    image_at(c,big,50,48,540,378,9);
    LINE(50,48,540,378,9,1,T->l_row);
    char num[80];
    snprintf(num,sizeof num,ui_text("슬롯 %d"),e->slot);
    const char *label=ui_text("저장 장면");
    role_size(F_LIST,16);
    float dot=28+fminf(132,text_width(c,F_LIST,label)/1.6f)+16;
    role_size(F_LIST,0);
    TX(label,28,459,16,F_LIST,LEFT,132,T->text);
    DOT(dot,459,2,T->muted);
    TX(num,dot+16,459,17,F_TITLE,LEFT,110,T->accent);
    TX(e->date,611,459,16,F_LIST,RIGHT,310,T->muted);
}
void resume_bottom(canvas *c,int playing) {
    char b[160];
    TX(chosen()->title,24,32,24,F_TITLE,LEFT,413,T->text);
    snprintf(b,sizeof b,ui_text("저장 %d개"),count);
    TX(b,615,32,16,F_LIST,RIGHT,160,T->muted);
    hline(c,36,988,99,1.6f,T->l_row);
    for(int i=0;i<3 && first+i<count;i++){
        int x=card_left()+i*201;
        struct entry *e=&entry[first+i];
        if(!e->checked) {
            e->checked=1;
            if(fresh(e)) e->thumb=save_picture(e->path,176,123);
        }
        BOX(x,81,190,192,12,theme==0?(first+i==current?0x442552:0x352052):T->sel);
        image_at(c,e->thumb,x+7,88,176,123,7);
        snprintf(b,sizeof b,ui_text("슬롯 %d"),e->slot);
        TX(b,x+12,232,18,F_TITLE,LEFT,92,theme==0?T->text:T->sel_text);
        if(first+i==0) {
            BOX(x+109,219,69,24,6,T->bg);
            TX(ui_text("최신"),x+143,231,14,F_TITLE,CENTER,63,T->accent);
        }
        TX(e->short_date,x+12,254,15,F_INFO,LEFT,166,theme==0?T->text:T->sel_text);
    }
    if(resume_moving() && now_s-move_start>=move_duration) move_start=-1;
    LINE(card_left()+201*position(),81,190,192,12,3.2,normal?T->l_row:T->accent);
    for(int i=0;i<2;i++){
        int y=292+i*65, active=i==normal;
        uint32_t fg=active?T->sel_text:T->text;
        if(active) {
            BOX(24,y,592,54,10,T->sel);
            if(theme==2) BOX(24,y+8,5,38,2,T->accent);
        } else if(theme==0) BOX(24,y,592,54,10,0x352052);
        else LINE(24,y,592,54,10,1,T->l_row);
        if(active && playing){
            for(int j=0;j<10;j++){
                double a=j*.62832+now_s*5;
                DOT(52+cos(a)*10,y+27+sin(a)*10,1.2+.19*j,fg);
            }
        } else if(active) {
            float tri[3][2]={{74,(y+19)*1.6f},{74,(y+35)*1.6f},{94,(y+27)*1.6f}};
            polygon(c,tri,3,fg);
            ring(c,936,(y+27)*1.6f,18,2.8f,fg);
            TX("A",585,y+27,16,F_TITLE,CENTER,20,fg);
        }
        if(i) snprintf(b,sizeof b,"%s",playing && active?ui_text("실행 중"):ui_text("일반 실행"));
        else snprintf(b,sizeof b,ui_text(playing && active?"%d번 슬롯 불러오는 중":"%d번 슬롯에서 이어하기"),entry[current].slot);
        TX(b,320,y+27,20,F_TITLE,CENTER,480,fg);
    }
    hline(c,36,988,685,1.6,T->l_row);
    if(playing) return;
    key_arrow(c,49,-1); key_arrow(c,77,1);
    TX(ui_text("슬롯 이동"),102,454,16,F_LIST,LEFT,135,T->text);
    key_arrow(c,265,-2); key_arrow(c,293,2);
    TX(ui_text("실행 방식"),318,454,16,F_LIST,LEFT,155,T->text);
    ring(c,840,726.4f,16.8f,2.4f,T->text);
    TX("B",525,454,15,F_TITLE,CENTER,20,T->text);
    TX(say(W_CANCEL),551,454,16,F_LIST,LEFT,80,T->text);
}
