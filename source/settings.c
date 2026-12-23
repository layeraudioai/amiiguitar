#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#ifndef SETTINGS_DIR
#define SETTINGS_DIR "sdmc:/switch/riitarrd/"
#endif
const char *const menu_pages[PAGES]={"Pitch mapping","Input devices","Gate and notes","AUX profile",
    "Guitar frets","Other bindings","Strum and whammy","Colors  E - A","Colors  A# - D#",
    "AUX colors","Trained positions","Radio and routing"};
static const char *const tips[PAGES]={
    "Adaptive AI uses phase tracking and your saved AUX examples.",
    "Tap a device name to type. Clear it to select automatically.",
    "A saved AUX profile overrides these defaults when enabled.",
    "Run Calibrate to create a profile. Changes here affect AUX only.",
    "Each physical fret and its audio color share one controller button.",
    "Up and Down bindings apply in D-pad mode. LY uses the left stick.",
    "One input report is normally 15 ms. Rest and Full must differ.",
    "These colors repeat every octave for untrained notes.",
    "AUX colors override these defaults for calibrated input.",
    "Keep all five colors. Trained rows have their own outputs.",
    "Select a position or chord. Only its output is editable.",
    "Radio speed takes effect on restart. Keep 115200 if unsure."
};
const char menu_chars[]="1234567890ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.-_ /:+()[]#@,=!?&";
static const char *const keys[]={"Y","X","B","A",NULL,NULL,"R","ZR","MINUS","PLUS","RS","LS",NULL,NULL,NULL,NULL,"DOWN","UP","RIGHT","LEFT",NULL,NULL,"L","ZL","OFF"};
static const char *const actions[]={"GREEN","RED","YELLOW","BLUE","ORANGE","UP","DOWN","PLUS","MINUS","WHAMMY"};
static const char *const axes[]={"RX","-RX","RY","-RY","OFF"};
static const char *const note[]={"E","F","F#","G","G#","A","A#","B","C","C#","D","D#"};
static const char *const colors[]={"Green","Red","Yellow","Blue","Orange"};
static const char *const devices[]={"JACK_NAME","LINE_NAME","USB_NAME"};
static const char *const onoff[]={"Off","On"};
static const char *const channels[]={"Auto","Left","Right"};
static const char *const modes[]={"Off","AUX mic","Line-in","USB mic"};
static const char *const response[]={"Strict","Balanced","Sensitive"};
static int change(int v,int d,int lo,int hi){
    int r=v+d;
    return r<lo?hi:r>hi?lo:r;
}
static void menu(Editor *e,int at,int dir){
    Preferences *p=&e->draft;
    PitchConfig *a=&p->audio;
    GuitarMap *g=&p->guitar;
    AuxProfile *q=&p->aux;
    MenuView *v=&e->view;
    snprintf(v->help,sizeof v->help,"%s",tips[v->page]);
    for(int i=0;i<LINES;i++){
        int d=i==at?dir:0;
        char *label=v->label[i],*value=v->value[i];
        *label=*value=0;
#define NAME(t) snprintf(label,sizeof v->label[0],"%s",t)
#define SHOW(...) snprintf(value,sizeof v->value[0],__VA_ARGS__)
#define NUM(t,f,lo,hi,suffix) do{NAME(t); f=change(f,d,lo,hi); SHOW("%d%s",f,suffix);}while(0)
#define OPT(t,f,lo,hi,list) do{NAME(t); f=change(f,d,lo,hi); SHOW("%s",list[(f)-(lo)]);}while(0)
        switch(v->page){
        case 0:
            if(i==0){static const char *const alg[]={"Standard","Adaptive AI"};OPT("Pitch engine",a->ai,0,1,alg);}
            if(i==1)NUM("Phase blend",a->blend,0,100," %");
            if(i==2)NUM("Note boundary lock",a->margin,0,25," cents");
            if(i==3)NUM("Minimum AI vote",a->confidence,50,99," %");
            if(i==4)OPT("Use saved AUX profile",p->enabled,0,1,onoff);
            if(i==5)NUM("High E sensitivity",a->high_db,0,12," dB");
            break;
        case 1:
            if(i==0)OPT("Current input",p->mode,0,3,modes);
            if(i==1)OPT("Channel",a->channel,0,2,channels);
            if(i==2)OPT("Retry silent AUX",p->retry,0,1,onoff);
            if(i>=3){
                NAME(modes[i-2]);SHOW("%.21s",*p->device[i-2]?p->device[i-2]:"Automatic");
                if(d){v->editing=i-2;strcpy(e->input,p->device[i-2]);}
            }
            break;
        case 2:
            if(i==0)NUM("Sensitivity offset",p->gain,0,36," dB");
            if(i==1)NUM("Open threshold",a->open_db,-60,-6," dB");
            if(i==2)NUM("Closing margin",p->hyst,1,20," dB");
            if(i==3)NUM("Release",a->cut_ms,10,150," ms");
            if(i==4)NUM("Maximum voices",a->poly,1,5,"");
            if(i==5)OPT("Chord response",a->response,-1,1,response);
            break;
        case 3:
            if(!p->calibrated)break;
            if(i==0)NUM("AUX sensitivity",q->gain,0,36," dB");
            if(i==1)NUM("AUX threshold",q->threshold,-60,-6," dB");
            if(i==2)NUM("AUX closing margin",q->hyst,1,20," dB");
            if(i==3)NUM("AUX release",q->cut,10,100," ms");
            if(i==4&&q->poly)NUM("AUX maximum voices",q->poly,1,5,"");
            if(i==5&&q->poly)OPT("AUX chord response",q->response,-1,1,response);
            break;
        case 4:case 5:{
            static const int order[]={GREEN,RED,YELLOW,BLUE,ORANGE,PLUS,MINUS,STRUM_UP,STRUM_DOWN,WHAMMY};
            int k=(v->page-4)*6+i;
            if(k<10){
                int idx=order[k],key=g->key[idx];
                if(d)do{key=change(key,d,0,G_OFF);}while(!keys[key]);
                g->key[idx]=key;NAME(actions[idx]);SHOW("%s",keys[key]);
            }else if(k==10){
                NAME("Strum output");if(d)g->strum_stick=!g->strum_stick;
                SHOW("%s",g->strum_stick?"Left Y":"D-pad");
            }else{
                int axis=0;
                while(axis<4&&strcmp(g->axis,axes[axis]))axis++;
                OPT("Whammy axis",axis,0,4,axes);strcpy(g->axis,axes[axis]);
            }
            break;}
        case 6:
            if(i==0)NUM("Fret lead",p->lead,0,3," reports");
            if(i==1)NUM("Minimum hold",p->hold,2,6," reports");
            if(i==2)NUM("Late fret window",p->late,0,40," ms");
            if(i==3)NUM("Stroke expiry",p->expiry,150,400," ms");
            if(i==4)NUM("Whammy rest",g->rest,0,31,"");
            if(i==5)NUM("Whammy full",g->full,0,31,"");
            break;
        case 7:case 8:{
            int k=6*(v->page-7)+i;
            OPT(note[k],a->color[k],0,4,colors);
            for(int j=k+12;j<46;j+=12)a->color[j]=a->color[k];
            break;}
        case 9:
            if(!q->poly)break;
            if(!i)OPT("Pitch class",e->auxband,0,11,note);
            if(i==1)OPT("Fallback color",q->bands[e->auxband],0,4,colors);
            if(i==2){NAME("E through D#");for(int j=0;j<12;j++)value[j]="GRYBO"[q->bands[j]];value[12]=0;}
            break;
        case 10:{
            if(!q->table.ready)break;
            if(!i){
                NAME("Position");e->row=change(e->row,d,0,ROWS-1);
                if(e->row<POSITIONS)SHOW("String %d   Fret %d",6-e->row/22,e->row%22);
                else SHOW("Chord %d strings",e->row-POSITIONS+2);
            }
            Signature *r=&q->table.row[e->row];
            if(i==1){
                NAME("Fret output");
                int n=e->row<POSITIONS?1:e->row-POSITIONS+2;
                if(d)do{r->mask=change(r->mask,d,1,31);}while(__builtin_popcount((unsigned)r->mask)!=n);
                int l=0;
                for(int j=0;j<5;j++)if(r->mask&(1<<j))value[l++]="GRYBO"[j];
                value[l]=0;
            }
            if(i==2){NAME("Match quality");SHOW("%d %%",r->quality);}
            if(i==3){NAME("Recorded level");SHOW("%d dB",r->level);}
            if(i==4){NAME("Offsets in cents");SHOW("%d %d %d %d %d",r->cents[0],r->cents[1],r->cents[2],r->cents[3],r->cents[4]);}
            if(i==5){NAME("Relative amplitudes");SHOW("%d %d %d %d %d",r->weight[0],r->weight[1],r->weight[2],r->weight[3],r->weight[4]);}
            break;}
        case 11:
            if(i==0)NUM("Audio strum pulse",a->pulse_ms,20,120," ms");
            if(i==1&&p->calibrated){static const char *const side[]={"Left","Right"};OPT("Calibrated channel",q->channel,1,2,side);}
            if(i==3)OPT("Input at launch",p->startup,0,3,modes);
            if(i==4){static const char *const pair[]={"1 + 2 (guest)","Red SYNC"};OPT("Wii pairing",p->sync_mode,0,1,pair);}
            if(i==2){static const char *const speed[]={"115200","3000000"};OPT("UART baud",p->baud,0,1,speed);}
            break;
        }
    }
    if(!*v->label[0])strcpy(v->help,"No saved data for this page. Run Calibrate on the main screen.");
}
static const char *const paths[]={SETTINGS_DIR "audio.txt",SETTINGS_DIR "guitar.txt",SETTINGS_DIR "uart-baud.txt"};
static bool write_file(int index,const Preferences *p,const char *path){
    FILE *f=fopen(path,"w");
    if(!f)return false;
    if(index==0){
        const PitchConfig *a=&p->audio;
        fprintf(f,"START_INPUT %d\nBANDS ",p->startup);
        for(int i=0;i<12;i++)fputc("GRYBO"[a->color[i]],f);
        fprintf(f,"\nOPEN_DB %d\nHYST_DB %d\nCUT_MS %d\nSTRUM_MS %d\nPOLY %d\nCHANNEL %d\nGAIN_DB %d\nAUX_RETRY %d\n",
                a->open_db,p->hyst,a->cut_ms,a->pulse_ms,a->poly,a->channel,p->gain,p->retry);
        for(int i=0;i<p->map.count;i++){
            const FretRule *r=&p->map.rule[i];
            fprintf(f,"FRET_MAP");
            for(int j=0;j<6;j++)fprintf(f," %u",r->shape.fret[j]);
            fprintf(f," %u\n",r->mask);
        }
        fprintf(f,"HIGH_E_DB %d\n",a->high_db);
        fprintf(f,"PITCH_AI %d\nPHASE_BLEND %d\nLOCK_CENTS %d\nAI_CONFIDENCE %d\nUSE_PROFILE %d\nRESPONSE %d\n",
                a->ai,a->blend,a->margin,a->confidence,p->enabled,a->response);
        for(int i=1;i<=3;i++)if(*p->device[i])fprintf(f,"%s %s\n",devices[i-1],p->device[i]);
    }else if(index==1){
        const GuitarMap *g=&p->guitar;
        for(int i=0;i<ACTIONS;i++)fprintf(f,"%s %s\n",actions[i],keys[g->key[i]]);
        fprintf(f,"STRUM %s\nAXIS %s\nREST %d\nFULL %d\n",g->strum_stick?"LY":"DPAD",g->axis,g->rest,g->full);
        fprintf(f,"WII_PAIR %s\n",p->sync_mode?"SYNC":"GUEST");
        fprintf(f,"LEAD_REPORTS %d\nHOLD_REPORTS %d\nLATE_MS %d\nEXPIRY_MS %d\n",p->lead,p->hold,p->late,p->expiry);
    }else fprintf(f,"%s\n",p->baud?"3000000":"115200");
    bool ok=!ferror(f);
    return fclose(f)==0&&ok;
}
bool settings_save(Editor *e){
    Preferences *p=&e->draft,*b=&e->base;
    if(p->guitar.rest==p->guitar.full){
        strcpy(e->view.help,"Whammy rest and full must be different.");return false;
    }
    if(p->calibrated&&p->aux.threshold-p->aux.gain< -84){
        strcpy(e->view.help,"Raise AUX threshold or lower gain. Effective minimum is -84 dB.");return false;
    }
    if(p->aux.poly){
        int seen=0;
        for(int i=0;i<12;i++)seen|=1<<p->aux.bands[i];
        if(seen!=31){strcpy(e->view.help,"The AUX layout needs all five colors.");return false;}
    }
    char tmp[3][256],bak[3][256];
    bool installed[3]={0},moved[3]={0};
    bool change_file[]={true,memcmp(&p->guitar,&b->guitar,sizeof p->guitar)||p->lead!=b->lead||
        p->hold!=b->hold||p->late!=b->late||p->expiry!=b->expiry||p->sync_mode!=b->sync_mode,p->baud!=b->baud};
    for(int i=0;i<3;i++){
        snprintf(tmp[i],256,"%s.new",paths[i]);
        snprintf(bak[i],256,"%s.previous",paths[i]);
    }
    for(int i=0;i<3;i++)if(change_file[i]&&!write_file(i,p,tmp[i]))goto rollback;
    for(int i=0;i<3;i++)if(change_file[i]){
        FILE *old=fopen(paths[i],"r");
        if(old){
            fclose(old);remove(bak[i]);
            if(rename(paths[i],bak[i]))goto rollback;
            moved[i]=true;
        }
        if(rename(tmp[i],paths[i]))goto rollback;
        installed[i]=true;
    }
    if(p->calibrated){
        AuxProfile saved;
        if(!cal_load(&saved))goto rollback;
        if(memcmp(&saved,&p->aux,sizeof saved)&&!cal_save(p->aux))goto rollback;
    }
    return true;
rollback:
    for(int i=0;i<3;i++)if(change_file[i]){
        if(installed[i])remove(paths[i]);
        if(moved[i])rename(bak[i],paths[i]);
        remove(tmp[i]);
    }
    strcpy(e->view.help,"Save failed. Check SD space and access, then retry.");return false;
}
void settings_begin(Editor *e){
    memset(e,0,sizeof *e);
    e->view.open=true;e->down=true;
    pickup_export(&e->base);
    guitar_export(&e->base);
    FILE *f=fopen(paths[2],"r");
    if(f){
        char baud[16];
        if(fscanf(f,"%15s",baud)==1)e->base.baud=!strcmp(baud,"3000000");
        fclose(f);
    }
    e->draft=e->base;
    menu(e,-1,0);
}
static void keyboard(Editor *e,int x,int y){
    int n=strlen(e->input);
    if(y>=166&&y<566&&x>=140&&x<1140){
        int i=(y-166)/50*10+(x-140)/100;
        if(i<(int)strlen(menu_chars)&&n<255){
            e->input[n]=menu_chars[i];e->input[n+1]=0;
        }
    }else if(y>=590&&y<660&&x>=140&&x<1140){
        int k=(x-140)/250;
        if(k==1)e->input[0]=0;
        if(k==2&&n)e->input[n-1]=0;
        if(k==0||k==3){
            if(k==3)strcpy(e->draft.device[e->view.editing],e->input);
            e->view.editing=0;menu(e,-1,0);
        }
    }
}
const uint8_t palette[31]={
    1,2,4,8,16, 3,5,9,17,6,10,18,12,20,24,
    7,11,19,13,21,25,14,22,26,28, 15,23,27,29,30,31
};
static void board_refresh(Editor *e){
    MenuView *v=&e->view;
    Preferences *p=&e->draft;
    bool tuned=p->enabled&&p->calibrated;
    bool trained=tuned&&p->aux.table.ready;
    v->voices=tuned&&p->aux.poly?p->aux.poly:p->audio.poly;
    uint64_t bits=shape_notes(v->shape);
    int count=__builtin_popcountll(bits);
    v->total=p->map.count;
    v->current=map_find(&p->map,bits);
    for(int i=0;i<132;i++){
        int k=open_notes[i/22]+i%22-40;
        int n=map_find(&p->map,1ULL<<k);
        int color=tuned&&p->aux.poly?p->aux.bands[k%12]:p->audio.color[k];
        v->cells[i]=n>=0?p->map.rule[n].mask:trained?p->aux.table.row[i].mask:1<<color;
    }
    v->output=v->current>=0?p->map.rule[v->current].mask:0;
    if(!bits)strcpy(v->help,v->chord?"Tap one position per string. Tap it again to mute that string.":"Tap a note, then choose its output below. Fret 0 is open.");
    else if(count>5)strcpy(v->help,"Select up to five distinct pitches. Tap a selected fret to mute it.");
    else if(count>v->voices)snprintf(v->help,sizeof v->help,"Needs %d voices. Raise maximum voices in %s before playing.",count,
        tuned&&p->aux.poly?"AUX profile":"Gate and notes");
    else if(v->current>=0)strcpy(v->help,"Mapped by pitch. Tap another output to replace it or Reset to remove it.");
    else strcpy(v->help,"Choose an output. All fingerings with these same pitches share this rule.");
}
static void board_touch(Editor *e,int x,int y){
    MenuView *v=&e->view;
    FretMap *m=&e->draft.map;
    if(y>=14&&y<74){
        if(x>=20&&x<186){v->board=false;menu(e,-1,0);return;}
        if(x>=202&&x<510){
            bool chord=x>=356;
            if(!chord&&v->chord)v->shape=(Fingering){0};
            v->chord=chord;
        }
        if(x>=526&&x<690)v->shape=(Fingering){0};
        if(m->count&&((x>=720&&x<814)||(x>=994&&x<1088))){
            int i=v->current;
            if(i<0)i=x<814?m->count-1:0;
            else i=(i+m->count+(x<814?-1:1))%m->count;
            v->shape=m->rule[i].shape;
            v->chord=__builtin_popcountll(m->rule[i].notes)>1;
        }
        if(x>=1104&&x<1260)map_set(m,v->shape,0);
    }else if(x>=84&&x<1228&&y>=154&&y<454){
        int s=5-(y-154)/50,f=(x-84)/52+1;
        if(!v->chord)v->shape=(Fingering){0};
        v->shape.fret[s]=v->shape.fret[s]==f?0:f;
    }else if(x>=24&&x<1256&&y>=522&&y<650){
        int col=(x-24)/77;
        if(y<586&&col==15)return;
        int i=col+(y>=586?15:0);
        uint64_t notes=shape_notes(v->shape);
        if(notes&&__builtin_popcountll(notes)<=5&&!map_set(m,v->shape,palette[i])){
            strcpy(v->help,"All 256 mappings are in use. Reset one before adding another.");
            return;
        }
    }
    board_refresh(e);
}
int settings_touch(Editor *e,int x,int y,bool down,uint32_t now){
    bool tap=down&&!e->down;
    e->down=down;
    if(!down)return MENU_WAIT;
    if(tap)e->repeat=now+425;
    int page=e->view.page;
    if(e->view.board){
        if(tap)board_touch(e,x,y);
        return MENU_WAIT;
    }
    if(e->view.editing){
        if(tap)keyboard(e,x,y);
    }else if(tap&&(page==0||page==10)&&x>=1010&&x<1246&&y>=24&&y<90){
        e->view.board=true;board_refresh(e);
    }else if(tap&&x>=28&&x<302&&y>=94&&y<94+PAGES*49){
        e->view.page=(y-94)/49;menu(e,-1,0);
    }else if(tap&&y>=608&&y<682&&x>=346&&x<1246){
        if(x<565)return MENU_CANCEL;
        if(x>=996){if(settings_save(e))return MENU_SAVED;}
        else if(x>=610&&x<930){e->draft=e->base;menu(e,-1,0);}
    }else if(y>=114&&y<534&&x>=726&&x<1246){
        int i=(y-114)/70;
        bool text=page==1&&i>=3;
        int d=x<806?-1:x>=1166?1:text?1:0;
        if(d&&(tap||(!text&&(int32_t)(now-e->repeat)>=0))){
            menu(e,i,d);e->repeat=now+(tap?425:65);
        }
    }
    if(e->view.editing){
        size_t n=strlen(e->input);
        snprintf(e->view.entry,sizeof e->view.entry,"%.48s",e->input+(n>48?n-48:0));
    }
    return MENU_WAIT;
}
