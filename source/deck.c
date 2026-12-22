#include "deck.h"
#include <stdio.h>
static unsigned char base[720][1280*4],labels[21][60][360*4];
static bool load(const char *path,void *dst,size_t size){
    FILE *f=fopen(path,"rb");
    if(!f)return false;
    bool ok=fread(dst,1,size,f)==size;
    fclose(f);
    return ok;
}
bool deck_load(const char *path,const char *states){
    return load(path,base,sizeof base)&&load(states,labels,sizeof labels);
}
static void knob(unsigned char *dst,unsigned stride,int x,int y){
    for(int j=-48;j<=48;j++)for(int i=-48;i<=48;i++){
        int r=i*i+j*j;
        if(r>48*48)continue;
        unsigned char *p=dst+(y+j)*stride+(x+i)*4;
        int v=(48-j)/4;
        if(r>45*45){p[0]=92;p[1]=216;p[2]=197;}
        else if(r<9*9){p[0]=98;p[1]=240;p[2]=209;}
        else{p[0]=28+v;p[1]=48+v;p[2]=71+v;}
    }
}
void deck_draw(unsigned char *dst,unsigned stride,Surface view,int link,int guitar){
    if(!dst||stride<5120)return;
    for(int y=0;y<720;y++)memcpy(dst+y*stride,base[y],5120);
    if(guitar<0||guitar>=16)guitar=0;
    if(link<0||link>3)link=0;
    for(int y=0;y<60;y++){
        memcpy(dst+(y+11)*stride+460*4,labels[link][y],1440);
        memcpy(dst+(y+292)*stride+460*4,labels[guitar+5][y],1440);
    }
    unsigned active=bits(view.pad)|view.local;
    for(int i=0;i<button_count;i++){
        Button b=layout[i];
        if(!(active&(1u<<b.key)))continue;
        for(int y=-b.h/2+5;y<b.h/2-4;y++)for(int x=-b.w/2+4;x<b.w/2-3;x++){
            if(b.key<4 && x*x+y*y>45*45)continue;
            unsigned char *p=dst+(y+b.y)*stride+(x+b.x)*4;
            p[0]=(p[0]+75)/2;p[1]=(p[1]+250)/2;p[2]=(p[2]+210)/2;
        }
    }
    GuitarFrame a=view.pad;
    knob(dst,stride,182+a.x*55/32768,337-a.y*55/32768);
    knob(dst,stride,902+a.rx*55/32768,524-a.ry*55/32768);
}
