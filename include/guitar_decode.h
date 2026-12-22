#pragma once
#include "guitar.h"
#include <string.h>

// Switch Pro report bit offsets, in wire order.
enum { G_Y, G_X, G_B, G_A, G_R=6, G_ZR, G_MINUS, G_PLUS, G_RS, G_LS,
       G_DOWN=16, G_UP, G_RIGHT, G_LEFT, G_L=22, G_ZL, G_OFF };
enum { GREEN, RED, YELLOW, BLUE, ORANGE, STRUM_UP, STRUM_DOWN, PLUS, MINUS, WHAMMY, ACTIONS };
typedef struct {
    unsigned char key[ACTIONS];
    int rest, full;
    char axis[5];
    bool strum_stick;
} GuitarMap;
#define DEFAULT_MAP {{G_L,G_R,G_ZL,G_ZR,G_B,G_UP,G_DOWN,G_PLUS,G_X,G_OFF},15,26,"RX",true}

static inline int guitar_axis(unsigned v){
    int n=(int)(v&63)-32;
    if(n>=-3 && n<=3) return 0;
    return n<0 ? n*1024 : n*32767/31;
}
static inline bool guitar_decode(GuitarFrame *out,const uint8_t *d,const GuitarMap *m){
    *out=(GuitarFrame){0};
    if(!memcmp(d,"\xff\xff\xff\xff\xff\xff",6)||!memcmp(d,"\0\0\0\0\0\0",6)) return false;
    int w=((int)(d[3]&31)-m->rest)*32767/(m->full-m->rest);
    if(w<0) w=0;
    if(w>32767) w=32767;
    const bool keys[]={!(d[5]&16),!(d[5]&64),!(d[5]&8),!(d[5]&32),!(d[5]&128),
                       !(d[5]&1),!(d[4]&64),!(d[4]&4),!(d[4]&16),w>8192};
    for(int i=0;i<ACTIONS;i++){
        if(m->strum_stick && (i==STRUM_UP||i==STRUM_DOWN)) continue;
        unsigned k=m->key[i];
        if(keys[i] && k<G_OFF) out->buttons[k/8]|=1u<<(k%8);
    }
    out->x=guitar_axis(d[0]); out->y=m->strum_stick ? (keys[STRUM_UP]-keys[STRUM_DOWN])*32767 : guitar_axis(d[1]);
    const char *axis=m->axis;
    if(*axis=='-'){ axis++; w=-w; }
    if(!strcmp(axis,"RY")) out->ry=w;
    if(!strcmp(axis,"RX")) out->rx=w;
    return true;
}
