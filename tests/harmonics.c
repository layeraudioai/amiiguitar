#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "pitch.h"
static int failures;
static void play(int midi,int cents,float f1,float f2,float f3,float f4){
    double f=440*exp2((midi-69+cents*.01)/12.);
    for(int ai=0;ai<=1;ai++)for(int poly=1;poly<=5;poly+=4){
        Pitch p={0};
        PitchConfig cfg=pitch_defaults();cfg.poly=poly;cfg.ai=ai;
        int16_t x[HOP];
        int errors=0,attacks=0;
        bool prev=false;
        for(int t=0;t<42;t++){
            for(int j=0;j<HOP;j++){
                double a=6.283185307179586*f*(t*HOP+j)/48000.;
                x[j]=6300*(f1*sin(a)+f2*sin(2*a+.3)+f3*sin(3*a+.7)+f4*sin(4*a+.1));
            }
            Notes n=pitch_step(&p,&cfg,x,1);
            if(n.strum&&!prev)attacks++;
            prev=n.strum;
            if(t>=9&&p.held!=(1ULL<<(midi-40)))errors++;
        }
        int got=pitch_cents(&p,midi);
        if(errors||attacks!=1||abs(got-cents)>5){
            printf("FAIL midi=%d poly=%d expected %dc got %dc mask=%llx wrong=%d strums=%d\n",
                midi,poly,cents,got,(unsigned long long)p.held,errors,attacks);
            failures++;
        }
    }
}
int main(void){
    pitch_prepare();
    play(40,0,.18,.38,.31,1);
    play(40,8,0,.36,.45,1);
    play(64,0,1,0,0,0);
    play(64,-9,.2,.3,.4,1);
    play(66,0,1,0,0,0);
    for(int i=67;i<=85;i++){
        play(i,24,1,0,0,0);
        play(i,-22,.25,1,0,0);
    }
    if(failures){printf("%d failures\n",failures);return 1;}
    puts("PASS: E2 fourth harmonic, missing fundamental, true E4, F#4 through C#6, one attack");
}
