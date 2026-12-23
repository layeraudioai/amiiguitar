#include "pitch.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void){
    pitch_prepare();
    double err[2]={0};
    int n=0;
    for(int mode=0;mode<2;mode++){
        PitchConfig cfg=pitch_defaults();
        cfg.ai=mode;
        for(int i=40;i<=85;i++)for(int cents=-27;cents<=27;cents+=9){
            double f=440*exp2((i-69+cents*.01)/12.);
            Pitch p={0};
            int16_t data[HOP];
            for(int t=0;t<16;t++){
                for(int j=0;j<HOP;j++){
                    double phase=6.28318530718*f*(t*HOP+j)/48000.;
                    data[j]=8000*sin(phase);
                }
                Notes out=pitch_step(&p,&cfg,data,1);
                if(t<9)continue;
                assert(p.held==(1ULL<<(i-40)));
                if(mode)assert(out.hz>0&&isfinite(out.delta));
                err[mode]+=fabs(1200*log2(p.root_hz/f));
                if(!mode)n++;
            }
        }
    }
    printf("Pure tones, 46 notes x 7 offsets, mean absolute error %.4f cents standard / %.4f adaptive\n",err[0]/n,err[1]/n);
    assert(err[1]<err[0]&&err[1]/n<1);
    return 0;
}
