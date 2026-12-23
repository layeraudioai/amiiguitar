#include "deck.h"
#include <stdio.h>
static unsigned char base[720][1280*4],labels[21][60][360*4];
static unsigned char levels[94][32][124*4];
static unsigned char mode_label[9][48][244*4],db_label[55][44][80*4];
static unsigned char guide[CAL_COUNT][110][372*4],cancel[42][158*4];
static unsigned char card[176][588*4],font[95][897];
static bool load(const char *path,void *dst,size_t size){
    FILE *f=fopen(path,"rb");
    if(!f)return false;
    bool ok=fread(dst,1,size,f)==size;
    fclose(f);
    return ok;
}
bool deck_load(const char *path,const char *states){
    FILE *f=fopen(strncmp(path,"romfs:",6)==0?"romfs:/audio.bin":"romfs/audio.bin","rb");
    if(!f)return false;
    bool ok=fread(mode_label,1,sizeof mode_label,f)==sizeof mode_label &&
            fread(db_label,1,sizeof db_label,f)==sizeof db_label;
    fclose(f);
    const char *meters=strncmp(path,"romfs:",6)==0?"romfs:/levels.bin":"romfs/levels.bin";
    f=fopen(strncmp(path,"romfs:",6)==0?"romfs:/calibration.bin":"romfs/calibration.bin","rb");
    if(!f)return false;
    bool guide_ok=fread(guide,1,sizeof guide,f)==sizeof guide &&
                  fread(cancel,1,sizeof cancel,f)==sizeof cancel &&
                  fread(card,1,sizeof card,f)==sizeof card && fread(font,1,sizeof font,f)==sizeof font;
    fclose(f);
    return guide_ok && ok && load(meters,levels,sizeof levels) && load(path,base,sizeof base)&&load(states,labels,sizeof labels);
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
static void line(unsigned char *dst,unsigned stride,int y,const char *s,unsigned rgb){
    int width=0;
    for(const char *t=s;*t;t++)if(*t>=32&&*t<=126)width+=font[*t-32][0];
    int x=638-width/2;
    for(;*s&&x>=347&&x<905;s++){
        if(*s<32||*s>126)continue;
        const unsigned char *g=font[*s-32];
        for(int j=0;j<32;j++)for(int i=0;i<28;i++){
            unsigned char *p=dst+stride*(y+j)+4*(x+i);
            int a=g[1+j*28+i];
            for(int k=0;k<3;k++)p[k]=(p[k]*(255-a)+((rgb>>(16-8*k))&255)*a)/255;
        }
        x+=g[0];
    }
}
static void note(char *s,int midi){
    static const char *names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    snprintf(s,12,"%s%d",names[midi%12],midi/12-1);
}
static void wizard(unsigned char *dst,unsigned stride,Pickup audio){
    CalView v=audio.guide;
    static const char *names[]={"GREEN","RED","YELLOW","BLUE","ORANGE"};
    static const unsigned ink[]={0x52eb98,0xff665c,0xffd65e,0x589fff,0xff994a};
    static const char *shapes[]={"x x x x 0 0","x x x 0 0 0","x x 0 0 0 0","0 3 0 0 0 x"};
    static const char *hint[]={"Listening","Hold steady","Mute all strings before the next test",
        "Check the requested notes","Adjust tuning","Already assigned. Pick another note name",
        "Clipping. Move the mic back","Mute and retry. Let all requested notes ring"};
    int i=v.index;
    unsigned accent=0x61efd1;
    char title[80],prompt[80],detail[80],status[96],n[12];
    for(int y=0;y<176;y++)memcpy(dst+(y+214)*stride+346*4,card[y],588*4);
    if(audio.cal==CAL_SAVED){
        line(dst,stride,242,"AUX calibration saved",accent);
        snprintf(prompt,sizeof prompt,"Maximum voices  %d     /     Gate  %d dB",v.poly,audio.threshold);
        line(dst,stride,282,prompt,0xedf4ff);
        snprintf(detail,sizeof detail,"E through D#     %.12s",v.layout);
        line(dst,stride,320,detail,0x94acc8);
        return;
    }
    if(audio.cal==CAL_TUNE){
        i%=5;accent=ink[i];
        snprintf(title,sizeof title,"2 / 4     Tune and assign     %d / 5",i+1);
        snprintf(prompt,sizeof prompt,"%s    /    Play your chosen note",names[i]);
        snprintf(detail,sizeof detail,"Choose a different note name within +/-20 cents");
    }else if(audio.cal==CAL_SINGLE){
        i%=132;
        note(n,open_notes[i/22]+i%22);
        snprintf(title,sizeof title,"3 / 4     Fretboard     %d / 132",i+1);
        snprintf(prompt,sizeof prompt,"String %d     /     Fret %d     /     %s",6-i/22,i%22,n);
        snprintf(detail,sizeof detail,"Play one clear note within +/-35 cents");
    }else{
        i%=4;
        snprintf(title,sizeof title,"4 / 4     Chords     %d / 4",i+1);
        snprintf(prompt,sizeof prompt,"Low E      %s      High E",shapes[i]);
        snprintf(detail,sizeof detail,"Strum %d strings.  0 = open, x = muted",i+2);
    }
    if(audio.cal!=CAL_CHORD&&v.hint==GUIDE_LISTEN){
        if(v.snr<10)snprintf(detail,sizeof detail,"Quiet input    /    Need 10 dB above room noise");
        else if(v.peak_hz)snprintf(detail,sizeof detail,"Peak %d Hz    /    Waiting for a clear pitch",v.peak_hz);
        else snprintf(detail,sizeof detail,"Input detected    /    Let one string ring");
    }
    const char *help=hint[v.hint];
    if(v.heard&&v.hint!=GUIDE_DAMP&&v.hint!=GUIDE_USED&&v.hint!=GUIDE_HOT){
        note(n,v.heard);
        snprintf(status,sizeof status,"%s   %d Hz   %+d cents   /   %s",n,v.hz,v.cents,help);
    }else snprintf(status,sizeof status,"%s",help);
    line(dst,stride,222,title,0x94acc8);
    line(dst,stride,257,prompt,accent);
    line(dst,stride,291,detail,0xedf4ff);
    line(dst,stride,325,status,v.hint>GUIDE_HOLD?0xffba75:0x61efd1);
    for(int j=363;j<369;j++)for(int x=0;x<516&&x<516*audio.progress/100;x++)
        memcpy(dst+j*stride+(382+x)*4,"\x61\xef\xd1",3);
}
void deck_draw(unsigned char *dst,unsigned stride,Surface view,int link,int guitar){
    if(!dst||stride<5120)return;
    for(int y=0;y<720;y++)memcpy(dst+y*stride,base[y],5120);
    if(guitar<0||guitar>=16)guitar=0;
    if(link<0||link>3)link=0;
    for(int y=0;y<60;y++){
        memcpy(dst+(y+11)*stride+547*4,labels[link][y]+45*4,270*4);
        memcpy(dst+(y+292)*stride+460*4,labels[guitar+5][y],1440);
    }
    int phase=view.audio.cal;
    if(phase>CAL_IDLE && phase<CAL_COUNT){
        for(int y=0;y<110;y++)memcpy(dst+(y+250)*stride+454*4,guide[phase][y],372*4);
        if(phase<=CAL_CHORD){
            for(int y=0;y<42;y++)memcpy(dst+(y+20)*stride+366*4,cancel[y],158*4);
            int fill=view.audio.progress;
            if(fill>100)fill=100;
            for(int y=341;y<347;y++)for(int x=0;x<336*fill/100;x++){
                unsigned char *q=dst+stride*y+(472+x)*4;
                q[0]=97;q[1]=239;q[2]=209;
            }
        }
    }
    if(phase>=CAL_TUNE&&phase<=CAL_SAVED)wizard(dst,stride,view.audio);
    if(phase==CAL_IDLE&&view.audio.notes.match){
        int row=view.audio.notes.match-1;
        char label[64]="AUX   /   Pitch fallback";
        if(row>=0&&row<POSITIONS)
            snprintf(label,sizeof label,"AUX   /   String %d   /   Fret %d",6-row/22,row%22);
        else if(row>=POSITIONS&&row<ROWS){
            static const char *shape[]={"xxxx00","xxx000","xx0000","03000x"};
            snprintf(label,sizeof label,"AUX   /   Chord %s",shape[row-POSITIONS]);
        }
        line(dst,stride,203,label,row<0?0xffba75:0x61efd1);
    }
    int mode=view.audio.mode,gate=view.audio.threshold;
    if(mode<0||mode>MIC_NO_LINE)mode=0;
    if(gate< -60||gate> -6)gate=-32;
    for(int y=0;y<48;y++)memcpy(dst+(y+17)*stride+844*4,mode_label[mode][y],244*4);
    for(int y=0;y<44;y++)memcpy(dst+(y+137)*stride+600*4,db_label[60+gate][y],80*4);
    static const unsigned char colors[5][3]={{82,235,152},{255,102,92},{255,214,94},{88,159,255},{255,153,74}};
    for(int k=0;k<5;k++)if(view.audio.notes.mask&(1u<<k))
        for(int y=512;y<=520;y++)for(int x=540;x<565;x++)
            memcpy(dst+y*stride+(x+44*k)*4,colors[k],3);
    for(int x=0;x<360;x++)for(int y=680;y<=692;y++){
        unsigned char *at=dst+y*stride+(x+460)*4;
        if((mode>=MIC_JACK&&mode<=MIC_USB)&&x<6*(60+view.audio.level)){
            at[0]=x>=342?255:78;at[1]=x>=342?85:218;at[2]=159;
        }
        int offset=x-6*(60+gate);
        if(offset>=0&&offset<3)memset(at,255,3);
    }
    for(int k=0;k<2;k++){
        int db=k?view.audio.right:view.audio.left;
        int center=k?1015:265;
        int label=mode==MIC_OFF?90:mode>MIC_USB||!view.audio.channel?93:
                  k&&view.audio.mono?92:db<=-100?91:db< -89?0:db>0?89:db+89;
        for(int y=0;y<32;y++)memcpy(dst+(y+639)*stride+(k?1030:110)*4,levels[label][y],124*4);
        if(label<90)for(int x=0;x<(label+1)*300/90;x++)for(int y=678;y<689;y++){
            unsigned char *p=dst+y*stride+(center-150+x)*4;
            p[0]=x>=290?255:88;p[1]=x>=290?110:195;
            p[2]=view.audio.channel==k+1?170:255;
        }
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
