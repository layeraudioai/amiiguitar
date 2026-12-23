#include <assert.h>
#include <stdio.h>
#include <math.h>
#include "pitch.h"
static int16_t data[HOP*2];
static void tone(int tick,int a,int b,int c,float amp,float harmonic){
    for(int i=0;i<HOP;i++){
        double t=(tick*HOP+i)*6.283185307179586/48000;
        double f=440*exp2((a-69)/12.);
        double v=sin(f*t)+harmonic*sin(2*f*t);
        if(b)v+=.88*sin(440*exp2((b-69)/12.)*t+.44);
        if(c)v+=.78*sin(440*exp2((c-69)/12.)*t+.89);
        data[i]=amp*v;
    }
}
static int errors;
static void check(PitchConfig cfg,int a,int b,int c){
    Pitch p={0}; int strums=0,first=0;bool prev=false;
    unsigned want=1u<<cfg.color[a-40];
    if(b)want|=1u<<cfg.color[b-40];
    if(c)want|=1u<<cfg.color[c-40];
    int bad=0;
    for(int i=0;i<60;i++){
        tone(i,a,b,c,i<20?8500:640,0.0);
        Notes n=pitch_step(&p,&cfg,data,1);
        if(n.strum&&!prev){strums++;if(!first)first=i+1;}
        prev=n.strum;
        if((n.mask||i>=10)&&n.mask!=want)bad++;
    }
    if(bad||strums!=1||first>10){
        printf("FAIL %d/%d/%d wanted %u wrong frames %d strums %d first %d\n",a,b,c,want,bad,strums,first);errors++;
    }
    for(int i=0;i<4;i++){
        tone(i,a,0,0,0,0);
        Notes n=pitch_step(&p,&cfg,data,1);
        if(i>=2)assert(!n.mask&&!n.strum);
    }
}
int main(void){
    pitch_prepare();PitchConfig cfg=pitch_defaults();
    assert(cfg.color[1]==0 && cfg.color[5]==1);
    for(int i=40;i<=85;i++)check(cfg,i,0,0);
    check(cfg,41,45,0);check(cfg,45,52,60);check(cfg,52,59,66);
    for(int i=0;i<34;i++)assert(cfg.color[i]==cfg.color[i+12]);
    Pitch p={0};
    for(int i=0;i<200;i++){
        tone(i,41,0,0,200,0);
        Notes n=pitch_step(&p,&cfg,data,1);
        assert(!n.mask&&!n.strum);
    }
    int pulses=0;
    bool previous=false;
    for(int i=0;i<90;i++){
        int tick=i%30;
        tone(i,41,0,0,tick<25?9000:0,.45);
        Notes n=pitch_step(&p,&cfg,data,1);
        if(n.strum&&!previous)pulses++;
        previous=n.strum;
        if(tick>=8&&tick<25)assert(n.mask==1);
        if(tick>=27)assert(!n.mask&&!n.strum);
    }
    assert(pulses==3);
    // A 28% amplitude second string used to fall below the power cutoff.
    Pitch weak={0};
    for(int t=0;t<40;t++){
        tone(t,59,0,0,8000,0);
        for(int j=0;j<HOP;j++)
            data[j]+=2240*sin(6.28318530718*329.62756*(t*HOP+j)/48000);
        pitch_step(&weak,&cfg,data,1);
        if(t>10)assert(weak.held==((1ULL<<19)|(1ULL<<24)));
    }
    cfg.channel=2;
    for(int i=0;i<25;i++){
        tone(i,45,0,0,4500,0);
        for(int j=HOP-1;j>=0;j--){data[2*j+1]=data[j];data[2*j]=0;}
        Notes n=pitch_step(&p,&cfg,data,2);
        if(i>=8)assert(n.mask==2);
    }
    FretMap map={0};
    cfg.map=&map;
    for(int ai=0;ai<=1;ai++)for(int mask=1;mask<=31;mask++){
        cfg.ai=ai;
        assert(map_set(&map,(Fingering){{0,1,3,0,2,0}},mask));
        assert(map_set(&map,(Fingering){{0,0,0,0,0,1}},mask));
        for(int single=0;single<=1;single++){
            Pitch live={0};
            int attacks=0;
            bool last=false;
            for(int t=0;t<24;t++){
                if(single)tone(t,64,0,0,8500,0);
                else tone(t,45,52,60,8500,0);
                Notes out=pitch_step(&live,&cfg,data,1);
                if(out.strum&&!last)attacks++;
                last=out.strum;
                if(t>=10||out.strum)assert(out.mask==(unsigned)mask);
            }
            assert(attacks==1);
        }
    }
    assert(map.count==2);
    assert(map_set(&map,(Fingering){{0,1,3,0,2,0}},0));
    assert(map_set(&map,(Fingering){{0,1,0,0,0,0}},24));
    Pitch inherited={0};
    for(int t=0;t<24;t++){
        tone(t,45,52,60,8500,0);
        Notes out=pitch_step(&inherited,&cfg,data,1);
        if(t>=10)assert(out.mask==(24u|(1u<<cfg.color[12])|(1u<<cfg.color[20])));
    }
    if(errors)return 1;
    puts("PASS: E2-C#6, 46 pitches, three chords, hold, single strum, mute");
}
