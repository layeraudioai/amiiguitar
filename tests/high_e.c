#include "pitch.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static void check(int midi,int ai,int boost,int expected){
    PitchConfig cfg=pitch_defaults();
    cfg.ai=ai;cfg.open_db=-44;cfg.close_db=-53;cfg.high_db=boost;
    Pitch p={0};
    unsigned rng=18;
    int attacks=0;
    Notes out={0};
    int16_t x[HOP];
    for(int t=0;t<35;t++){
        for(int j=0;j<HOP;j++){
            rng=1664525u*rng+1013904223u;
            double noise=(int)(rng>>16)/32768.-1;
            double a=6.28318530718*440*exp2((midi-69)/12.)*(t*HOP+j)/48000.;
            x[j]=midi?190*(sin(a)+.23*sin(2*a+.2)) + 24*noise:570*noise;
        }
        bool prev=out.strum;
        out=pitch_step(&p,&cfg,x,1);
        if(out.strum&&!prev)attacks++;
        if(!expected)assert(!out.mask);
        else if(t>=7)assert(p.held==(1ULL<<(midi-40)));
    }
    assert(attacks==expected);
    memset(x,0,sizeof x);
    for(int i=0;i<2;i++)out=pitch_step(&p,&cfg,x,1);
    assert(!out.mask&&!out.strum&&!p.gate);
}
int main(void){
    pitch_prepare();
    for(int ai=0;ai<=1;ai++){
        for(int m=64;m<=85;m++){
            check(m,ai,0,0);
            check(m,ai,6,1);
        }
        check(0,ai,6,0);
        check(40,ai,6,0);
        check(63,ai,6,0);
    }
    puts("PASS: quiet E4-C#6 with noise, both engines, one attack and clean mute, lower notes and noise rejected");
}
