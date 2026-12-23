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
static void centered(unsigned char *dst,unsigned stride,int center,int y,const char *s,unsigned rgb){
    int width=0;
    for(const char *t=s;*t;t++)if(*t>=32&&*t<=126)width+=font[*t-32][0];
    int x=center-2-width/2;
    for(;*s&&x>=0&&x<=1252;s++){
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
static void line(unsigned char *dst,unsigned stride,int y,const char *s,unsigned rgb){
    centered(dst,stride,640,y,s,rgb);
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
    if(audio.cal==CAL_CHORD){
        for(int y=0;y<SKIP_H;y++)for(int x=0;x<SKIP_W;x++){
            int dx=x<10?10-x:x>=SKIP_W-10?x-SKIP_W+11:0;
            int dy=y<10?10-y:y>=SKIP_H-10?y-SKIP_H+11:0;
            if(dx*dx+dy*dy<=100)
                memcpy(dst+(SKIP_Y+y)*stride+(SKIP_X+x)*4,"\x18\x49\x52",3);
        }
        centered(dst,stride,SKIP_X+SKIP_W/2,SKIP_Y+11,"Skip chords",0x61efd1);
        centered(dst,stride,550,221,title,0x94acc8);
        centered(dst,stride,550,254,prompt,accent);
    }else{
        line(dst,stride,222,title,0x94acc8);
        line(dst,stride,257,prompt,accent);
    }
    line(dst,stride,291,detail,0xedf4ff);
    line(dst,stride,325,status,v.hint>GUIDE_HOLD?0xffba75:0x61efd1);
    for(int j=363;j<369;j++)for(int x=0;x<516&&x<516*audio.progress/100;x++)
        memcpy(dst+j*stride+(382+x)*4,"\x61\xef\xd1",3);
}
static void tile(unsigned char *dst,unsigned stride,int x,int y,int w,int h,unsigned rgb){
    for(int j=0;j<h;j++){
        unsigned char *p=dst+(y+j)*stride+4*x;
        for(int i=0;i<w;i++,p+=4){
            p[0]=rgb>>16;p[1]=rgb>>8;p[2]=rgb;p[3]=255;
        }
    }
}
static void button(unsigned char *dst,unsigned stride,int x,int y,int w,int h,const char *s,unsigned bg,unsigned ink){
    tile(dst,stride,x+3,y,w-6,h,bg);
    tile(dst,stride,x,y+3,w,h-6,bg);
    centered(dst,stride,x+w/2,y+h/2-16,s,ink);
}
static const unsigned fret_rgb[]={0x52eb98,0xff665c,0xffd65e,0x589fff,0xff994a};
static void marks(unsigned char *dst,unsigned stride,int cx,int y,int mask,int step,int h){
    for(int i=0;i<5;i++)
        tile(dst,stride,cx+(i-2)*step-step/2,y,step-2,h,mask&(1<<i)?fret_rgb[i]:0x314159);
}
static void draw_board(unsigned char *dst,unsigned stride,const MenuView *v){
    const unsigned ink=0xe6efff,mint=0x61efd1,dark=0x0b1524,muted=0x9ab0cd,key=0x20344c;
    char buf[96];
    button(dst,stride,20,14,166,60,"< Settings",key,ink);
    button(dst,stride,202,14,150,60,"Note",v->chord?key:mint,v->chord?ink:dark);
    button(dst,stride,356,14,154,60,"Chord",v->chord?mint:key,v->chord?dark:ink);
    button(dst,stride,526,14,164,60,"Clear",key,ink);
    button(dst,stride,720,14,94,60,"<",key,mint);
    button(dst,stride,994,14,94,60,">",key,mint);
    if(v->current<0)snprintf(buf,sizeof buf,"%d rules",v->total);
    else snprintf(buf,sizeof buf,"%d / %d",v->current+1,v->total);
    centered(dst,stride,904,28,buf,ink);
    button(dst,stride,1104,14,156,60,"Reset rule",key,v->output?0xffac8f:muted);
    char names[64]={0};
    for(int s=0;s<6;s++)if(v->shape.fret[s]){
        char n[12];note(n,open_notes[s]+v->shape.fret[s]-1);
        if(*names)strcat(names,"   ");
        strcat(names,n);
    }
    if(*names)snprintf(buf,sizeof buf,"Selected    %s",names);
    else strcpy(buf,"FRETBOARD     /     Choose a position");
    line(dst,stride,83,buf,mint);
    for(int f=0;f<22;f++){
        int x=84+f*52;
        snprintf(buf,sizeof buf,"%d",f);
        bool dot=f==3||f==5||f==7||f==9||f==12||f==15||f==17||f==19||f==21;
        centered(dst,stride,x+26,119,buf,dot?mint:muted);
        for(int s=0;s<6;s++){
            int y=154+(5-s)*50;
            if(!f){note(buf,open_notes[s]);centered(dst,stride,45,y+8,buf,ink);}
            int mask=v->cells[s*22+f];
            bool selected=v->shape.fret[s]==f+1;
            unsigned bg=selected?0xe7f3ff:!f?0x253953:dot?0x182d42:0x122136;
            tile(dst,stride,x+1,y+1,50,48,bg);
            char n[12];note(n,open_notes[s]+f);n[strlen(n)-1]=0;
            unsigned fg=selected?dark:mask&&!(mask&(mask-1))?fret_rgb[__builtin_ctz(mask)]:ink;
            centered(dst,stride,x+26,y+3,n,fg);
            marks(dst,stride,x+27,y+36,mask,9,7);
        }
    }
    tile(dst,stride,135,154,3,300,muted);
    snprintf(buf,sizeof buf,"OUTPUT     /     %s",v->output?"Custom":"Automatic");
    centered(dst,stride,185,472,buf,ink);
    const char *labels[]={"Green","Red","Yellow","Blue","Orange"};
    for(int i=0;i<5;i++)centered(dst,stride,470+i*128,472,labels[i],fret_rgb[i]);
    snprintf(buf,sizeof buf,"%d voice%s",v->voices,v->voices==1?"":"s");
    centered(dst,stride,1152,472,buf,muted);
    for(int i=0;i<31;i++){
        int x=24+(i<15?i:i-15)*77,y=i<15?522:586;
        bool active=v->output==palette[i];
        tile(dst,stride,x+2,y+2,73,58,active?mint:key);
        if(active)tile(dst,stride,x+5,y+5,67,52,dark);
        marks(dst,stride,x+39,y+14,palette[i],12,34);
    }
    line(dst,stride,668,v->help,muted);
}
static void draw_settings(unsigned char *dst,unsigned stride,const MenuView *v){
    const unsigned light=0xe6efff,mint=0x61efd1,dark=0x0b1524,muted=0x9ab0cd,key=0x20344c;
    tile(dst,stride,0,0,1280,720,dark);
    if(v->board){draw_board(dst,stride,v);return;}
    if(v->editing){
        line(dst,stride,24,"Input device name",mint);
        button(dst,stride,140,80,1000,58,*v->entry?v->entry:"Automatic",key,light);
        for(int i=0;menu_chars[i];i++){
            char s[]={menu_chars[i],0};
            button(dst,stride,142+i%10*100,168+i/10*50,96,46,*s==' '?"Space":s,0x182b43,light);
        }
        const char *actions[]={"Cancel","Clear","Backspace","Done"};
        for(int i=0;i<4;i++)button(dst,stride,142+i*250,592,246,66,actions[i],i==3?mint:key,i==3?dark:light);
        return;
    }
    tile(dst,stride,0,0,328,720,0x101e30);
    centered(dst,stride,164,30,"RIITARRD   /   SETTINGS",mint);
    for(int i=0;i<PAGES;i++){
        bool active=v->page==i;
        button(dst,stride,28,94+i*49,274,45,menu_pages[i],active?0x184651:0x101e30,active?mint:muted);
        if(active)tile(dst,stride,28,102+i*49,4,28,mint);
    }
    char title[64];
    snprintf(title,sizeof title,"%02d     /     %s",v->page+1,menu_pages[v->page]);
    centered(dst,stride,736,41,title,light);
    if(v->page==0||v->page==10)button(dst,stride,1010,24,236,66,"Fretboard >",key,mint);
    for(int i=0;i<LINES;i++){
        if(!*v->label[i])continue;
        int y=114+i*70;
        bool locked=(v->page==9&&i==2)||(v->page==10&&i>1);
        bool edit=v->page==1&&i>=3;
        tile(dst,stride,346,y,900,63,0x122237);
        centered(dst,stride,536,y+16,v->label[i],light);
        if(!locked&&!edit){
            button(dst,stride,726,y+4,80,55,"-",key,mint);
            button(dst,stride,1166,y+4,80,55,"+",key,mint);
        }
        if(edit)button(dst,stride,726,y+4,520,55,v->value[i],key,mint);
        else centered(dst,stride,986,y+16,v->value[i],locked?muted:mint);
    }
    centered(dst,stride,796,550,v->help,muted);
    button(dst,stride,346,608,219,74,"Cancel",key,light);
    button(dst,stride,610,608,320,74,"Undo all edits",key,light);
    button(dst,stride,996,608,250,74,"Save and apply",mint,dark);
}
void deck_draw(unsigned char *dst,unsigned stride,Surface view,int link,int guitar){
    if(!dst||stride<5120)return;
    if(view.menu.open){draw_settings(dst,stride,&view.menu);return;}
    for(int y=0;y<720;y++)memcpy(dst+y*stride,base[y],5120);
    if(guitar<0||guitar>=16)guitar=0;
    if(link<0||link>3)link=0;
    for(int y=0;y<60;y++){
        memcpy(dst+(y+11)*stride+547*4,labels[link][y]+45*4,270*4);
        memcpy(dst+(y+292)*stride+460*4,labels[guitar+5][y],1440);
    }
    if(*view.pairing){
        bool sync=!strcmp(view.pairing,"Press red SYNC");
        int y=sync||guitar==13?302:253;
        tile(dst,stride,459,y,362,36,0x0c1524);
        line(dst,stride,y+2,view.pairing,sync?0x61efd1:0xffba75);
    }
    int phase=view.audio.cal;
    if(phase==CAL_IDLE||phase>CAL_CHORD)
        button(dst,stride,224,13,128,56,"Settings",0x184651,0x61efd1);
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
    if(phase==CAL_IDLE&&(view.audio.notes.match||view.audio.notes.hz>0)){
        int row=view.audio.notes.match-1;
        char label[96]="AI   /   Phase tracking";
        if(row==-3)strcpy(label,"AUX   /   Shared mapping");
        if(row==-2)strcpy(label,"AUX   /   Pitch fallback");
        if(row>=0&&row<POSITIONS)
            snprintf(label,sizeof label,"AUX   /   String %d   /   Fret %d",6-row/22,row%22);
        else if(row>=POSITIONS&&row<ROWS){
            static const char *shape[]={"xxxx00","xxx000","xx0000","03000x"};
            snprintf(label,sizeof label,"AUX   /   Chord %s",shape[row-POSITIONS]);
        }
        if(view.audio.notes.hz>0){
            size_t n=strlen(label);
            snprintf(label+n,sizeof label-n,"   %.2f Hz   %+.2f",view.audio.notes.hz,view.audio.notes.delta);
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
