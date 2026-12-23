#include "deck.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static Editor e;
static unsigned char screen[720*5120];
static int tap(int x,int y){
    settings_touch(&e,0,0,false,0);
    return settings_touch(&e,x,y,true,100);
}
void pickup_export(Preferences *p){
    p->audio=pitch_defaults();p->gain=12;p->hyst=9;p->retry=1;p->enabled=1;
    p->calibrated=true;p->aux=(AuxProfile){.channel=1,.threshold=-30,.gain=12,.cut=20,.poly=5,.hyst=8};
    memcpy(p->aux.bands,p->audio.color,12);
    p->aux.table.ready=true;
    for(int i=0;i<ROWS;i++){
        Signature *s=&p->aux.table.row[i];s->weight[0]=1000;s->level=-30;s->quality=100;
        s->mask=i<POSITIONS?1<<p->audio.color[open_notes[i/22]-40+i%22]:(1<<(i-POSITIONS+2))-1;
    }
}
void guitar_export(Preferences *p){
    p->guitar=(GuitarMap)DEFAULT_MAP;
    p->lead=1;p->hold=2;p->late=15;p->expiry=150;
}
static void render(const char *path){
    deck_draw(screen,5120,(Surface){.menu=e.view},2,0);
    if(path){
        FILE *f=fopen(path,"wb");assert(f);
        assert(fwrite(screen,1,sizeof screen,f)==sizeof screen);fclose(f);
    }
}
static void page(int p){tap(120,116+49*p);assert(e.view.page==p);}
static void plus(int row){tap(1200,146+70*row);}
static void contains(const char *path,const char *key){
    FILE *f=fopen(path,"r");assert(f);
    char b[2048]={0};fread(b,1,sizeof b-1,f);fclose(f);assert(strstr(b,key));
}
int main(int argc,char **argv){
    assert(argc>=3&&deck_load(argv[1],argv[2]));
    AuxProfile initial={0};Preferences tmp={0};pickup_export(&tmp);initial=tmp.aux;assert(cal_save(initial));
    settings_begin(&e);
    for(int i=0;i<PAGES;i++){page(i);render(NULL);}
    page(0);plus(0);assert(e.draft.audio.ai);plus(5);assert(e.draft.audio.high_db==7);
    render(argc>3?argv[3]:NULL);
    tap(1110,48);assert(e.view.board);
    for(int s=0;s<6;s++)for(int f=0;f<22;f++){
        tap(110+52*f,179+50*(5-s));
        assert(e.view.shape.fret[s]==f+1);
        assert(shape_notes(e.view.shape)==row_notes(22*s+f));
    }
    tap(110,179);
    unsigned seen=0;
    for(int i=0;i<31;i++){
        tap(62+(i<15?i:i-15)*77,i<15?553:617);
        assert(e.view.output==palette[i]&&e.draft.map.count==1);
        seen|=1u<<e.view.output;
    }
    assert(seen==0xfffffffeu&&e.view.cells[110]==31&&e.view.cells[93]==31);
    tap(1180,48);assert(!e.draft.map.count);
    tap(110,429);tap(62,553);
    tap(430,46);tap(608,46);
    tap(110,379);tap(214,329);tap(162,229);
    tap(62+5*77,617);
    assert(e.draft.map.count==2&&e.view.output==25);
    tap(770,48);assert(e.view.output==1);
    tap(1020,48);assert(e.view.output==25);
    render(argc>5?argv[5]:NULL);
    tap(80,46);assert(!e.view.board);
    page(1);plus(3);assert(e.view.editing);
    tap(185,240);assert(!strcmp(e.input,"A"));render(argc>4?argv[4]:NULL);
    tap(1040,620);assert(!strcmp(e.draft.device[1],"A"));
    page(2);plus(0);assert(e.draft.gain==13);
    page(3);plus(1);assert(e.draft.aux.threshold==-29);
    page(4);plus(0);assert(e.draft.guitar.key[0]==G_ZL);
    page(5);plus(4);assert(!e.draft.guitar.strum_stick);
    page(6);plus(0);assert(e.draft.lead==2);
    page(7);plus(0);assert(e.draft.audio.color[12]==1);
    page(8);plus(1);assert(e.draft.audio.color[7]==3);
    page(9);plus(1);assert(e.draft.aux.bands[0]==1);
    page(10);plus(0);plus(1);assert(e.draft.aux.table.row[1].mask==2);
    page(11);plus(2);plus(3);plus(4);assert(e.draft.sync_mode);
    e.draft.guitar.rest=e.draft.guitar.full;assert(!settings_save(&e));
    e.draft.guitar.rest=15;
    assert(tap(1090,650)==MENU_SAVED);
    contains("audio.txt","FRET_MAP 0 1 3 0 2 0 25");
    contains("audio.txt","HIGH_E_DB 7");
    contains("audio.txt","START_INPUT 1");contains("audio.txt","PITCH_AI 1");contains("audio.txt","JACK_NAME A");
    contains("guitar.txt","STRUM DPAD");contains("guitar.txt","LEAD_REPORTS 2");
    contains("uart-baud.txt","3000000");contains("guitar.txt","WII_PAIR SYNC");
    AuxProfile profile;assert(cal_load(&profile)&&profile.table.row[1].mask==2);
    settings_begin(&e);plus(0);tap(720,640);assert(!e.draft.audio.ai);
    assert(tap(410,640)==MENU_CANCEL);
    puts("PASS: 132 cells, 31 outputs, browse/reset, 12 settings pages, device keyboard, validation, save, restore and cancel");
}
