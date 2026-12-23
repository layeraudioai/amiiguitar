#include "calibrate.h"
#include <math.h>
static const int picks[]={41,45,59,60,50};
static void signal_block(const Calibration *c,int16_t *d,int tick,double override){
    int idx=c->view.index;
    for(int i=0;i<HOP;i++){
        double t=6.28318530718*(tick*HOP+i)/48000,amp=0;
        if(override)amp=5000*sin(440*exp2((override-69)/12)*t);
        else if(c->view.hint!=GUIDE_DAMP&&c->step>=CAL_TUNE){
            int n=c->step==CAL_CHORD?idx+2:1;
            for(int j=0;j<n;j++){
                int m=c->step==CAL_TUNE?picks[idx]:c->step==CAL_SINGLE?
                    open_notes[idx/22]+idx%22:chords[idx][j];
                amp+=3200*sin(440*exp2((m-69)/12.)*t+.7*j);
                if(c->step==CAL_SINGLE&&(idx==0||idx==110)){
                    double a=440*exp2((m-69)/12.)*t;
                    amp=4200*(.16*sin(a)+.32*sin(2*a)+.41*sin(3*a)+sin(4*a));
                }
                if(c->step==CAL_SINGLE&&idx==5)amp+=1450*sin(220*t);
            }
        }
        d[2*i]=0;d[2*i+1]=amp;
    }
}
