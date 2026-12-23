#include "deck.h"
#include <assert.h>
#include <stdio.h>
static unsigned char pixels[720][1280*4];
int main(int argc,char **argv){
    Contact skip={1,838,249};
    assert(skip_touch(&skip,1)&&!skip_touch(NULL,0));
    Gesture state={0};
    Surface touch=touchscreen(&state,&skip,1);
    assert(!bits(touch.pad)&&!touch.local);
    Contact c[]={{0,182,240},{2,1000,524},{3,1192,342},{7,118,135},{8,440,450}};
    Surface v=touchscreen(&state,c,5);
    assert(v.pad.y==32767&&v.pad.rx==32767);
    assert(bits(v.pad)==((1u<<G_A)|(1u<<G_ZL)|(1u<<G_UP)|(1u<<G_RIGHT)));
    Contact swapped[]={{2,182,337},{0,1092,242}};
    v=touchscreen(&state,swapped,2);
    assert(v.pad.rx<0&&v.pad.x>0&&bits(v.pad)==0);
    v=touchscreen(&state,NULL,0);
    assert(!bits(v.pad)&&!v.pad.x&&!v.pad.rx&&!state.held[0]&&!state.held[1]);
    for(int j=0;j<button_count;j++){
        Button b=layout[j];
        Contact t={3,b.x,b.y};
        v=touchscreen(&state,&t,1);
        assert((bits(v.pad)|v.local)==(1u<<b.key));
    }
    GuitarFrame hand={.buttons={8,0,2},.x=5432},g={.buttons={4,2,1},.y=30000};
    GuitarFrame a=combine(hand,g,(GuitarFrame){.buttons={64,0,0},.x=-27890});
    assert(a.x==-27890&&a.y==30000&&a.buttons[0]==76&&a.buttons[1]==2&&!a.buttons[2]);
    assert(deck_load("romfs/deck.bin","romfs/states.bin"));
    for(int i=0;i<16;i++)deck_draw(pixels[0],5120,(Surface){.pad=a},2,i);
    deck_draw(pixels[0],5120,(Surface){0},1,1);
    if(argc>1){FILE *f=fopen(argv[1],"wb");assert(f);fwrite(pixels,1,sizeof pixels,f);fclose(f);}
    for(int i=1;i<CAL_COUNT;i++){
        Surface stage={.audio={.mode=MIC_JACK,.cal=i,.progress=62,.level=-23,
                        .guide={.index=0,.heard=40,.hz=82,.cents=0,.hint=GUIDE_HOLD},.threshold=-32,.channel=1,.left=-28,.right=-30}};
        if(i==CAL_CHORD)stage.audio.guide=(CalView){.index=3,.hint=GUIDE_HOLD};
        deck_draw(pixels[0],5120,stage,2,0);
        if(argc>4&&i==CAL_CHORD){
            FILE *f=fopen(argv[4],"wb");assert(f);fwrite(pixels,1,sizeof pixels,f);fclose(f);
        }
        if(argc>2 && i==CAL_SINGLE){
            FILE *f=fopen(argv[2],"wb");assert(f);fwrite(pixels,1,sizeof pixels,f);fclose(f);
        }
    }
    for(int m=-1;m<=ROWS;m++){
        Surface live={.audio={.mode=MIC_JACK,.notes={.mask=2,.match=m},.channel=2,
                           .level=-18,.threshold=-30,.left=-100,.right=-27}};
        deck_draw(pixels[0],5120,live,2,0);
        if(argc>3&&m==6){
            FILE *f=fopen(argv[3],"wb");assert(f);fwrite(pixels,1,sizeof pixels,f);fclose(f);
        }
    }
    Surface failure={.pairing="Opening control  0x66"};
    deck_draw(pixels[0],5120,failure,2,13);
    if(argc>5){FILE *f=fopen(argv[5],"wb");assert(f);fwrite(pixels,1,sizeof pixels,f);fclose(f);}
    deck_draw(pixels[0],5120,(Surface){.pairing="Press red SYNC"},2,1);
    puts("PASS: 24 controls, five fingers, stick tracking, release, D-pad, merging, rendering");
}
