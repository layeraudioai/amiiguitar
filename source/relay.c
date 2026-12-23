#include "relay.h"
#include <math.h>
#include <stdlib.h>
// 1280x720. Coordinates are shared with the UI generator.
const Button layout[]={
 {G_ZL,118,135,164,80},{G_L,304,135,164,80},
 {G_R,976,135,164,80},{G_ZR,1162,135,164,80},
 {G_MINUS,490,160,92,82},{G_PLUS,790,160,92,82},
 {CAP_KEY,568,445,110,86},{HOME_KEY,712,445,110,86},
 {G_LS,145,584,120,84},{G_RS,1135,584,120,84},
 {G_UP,367,438,86,88},{G_DOWN,367,614,86,88},
 {G_LEFT,280,526,88,88},{G_RIGHT,454,526,88,88},
 {G_X,1092,242,98,98},{G_B,1092,442,98,98},
 {G_Y,992,342,98,98},{G_A,1192,342,98,98},
 {CAL_KEY,445,41,174,62},
 {MIC_KEY,966,41,268,64},{SOFT_KEY,568,159,56,66},{HARD_KEY,712,159,56,66},
 {EXIT_KEY,1201,41,126,58},{SCAN_KEY,640,599,220,76}
};
const int button_count=sizeof layout/sizeof *layout;
static int limit(int x){return x>32767?32767:x< -32767?-32767:x;}
Surface touchscreen(Gesture *state,const Contact *points,int count){
    Surface s={0};
    bool used[16]={0};
    if(count>16)count=16;
    for(int j=0;j<2;j++){
        int cx=j?902:182,cy=j?524:337,which=-1;
        if(state->held[j])for(int i=0;i<count;i++)
            if(points[i].id==state->owner[j])which=i;
        if(which<0)for(int i=0;i<count;i++){
            if(used[i] || (!j && state->held[1] && state->owner[1]==points[i].id))continue;
            int dx=points[i].x-cx,dy=points[i].y-cy;
            if(dx*dx+dy*dy<=119*119){which=i;break;}
        }
        state->held[j]=which>=0;
        if(which<0)continue;
        used[which]=true;
        state->owner[j]=points[which].id;
        int x=points[which].x-cx,y=cy-points[which].y;
        float r=sqrtf(x*x+y*y);
        float factor=r<=9?0:(r>=89?32767.f:32767.f*(r-9)/80)/r;
        if(j){s.pad.rx=limit(x*factor);s.pad.ry=limit(y*factor);}
        else{s.pad.x=limit(x*factor);s.pad.y=limit(y*factor);}
    }
    for(int i=0;i<count;i++)if(!used[i]){
        int x=points[i].x,y=points[i].y;
        int dx=x-367,dy=y-526;
        if(abs(dx)<=130&&abs(dy)<=130){
            if(abs(dx)>26 && abs(dx)*2>=abs(dy))s.pad.buttons[2]|=dx<0?8:4;
            if(abs(dy)>26 && abs(dy)*2>=abs(dx))s.pad.buttons[2]|=dy<0?2:1;
            continue;
        }
        for(int k=0;k<button_count;k++){
            Button b=layout[k];
            if(b.key>=G_DOWN&&b.key<=G_LEFT)continue;
            if(abs(x-b.x)*2>b.w||abs(y-b.y)*2>b.h)continue;
            if(b.key>=EXIT_KEY)s.local|=1u<<b.key;
            else s.pad.buttons[b.key/8]|=1u<<(b.key%8);
            break;
        }
    }
    return s;
}
static int strongest(int a,int b,int c){
    if(abs(a)<3500)a=0;
    if(abs(b)>abs(a))a=b;
    if(abs(c)>abs(a))a=c;
    return a;
}
GuitarFrame combine(GuitarFrame a,GuitarFrame b,GuitarFrame c){
    for(int i=0;i<3;i++)a.buttons[i]|=b.buttons[i]|c.buttons[i];
    if((a.buttons[2]&3)==3)a.buttons[2]&=~3;
    if((a.buttons[2]&12)==12)a.buttons[2]&=~12;
    a.x=strongest(a.x,b.x,c.x); a.y=strongest(a.y,b.y,c.y);
    a.rx=strongest(a.rx,b.rx,c.rx); a.ry=strongest(a.ry,b.ry,c.ry);
    return a;
}

bool skip_touch(const Contact *points,int count){
    for(int i=0;i<count;i++){
        int x=points[i].x,y=points[i].y;
        if(x>=SKIP_X&&x<SKIP_X+SKIP_W&&y>=SKIP_Y&&y<SKIP_Y+SKIP_H)return true;
    }
    return false;
}
