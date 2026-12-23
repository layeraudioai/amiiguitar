#include <assert.h>
#include <stdio.h>
#include "pitch.h"
int main(void){
    FILE *f=fopen("tests/fret-check.wav","rb");
    assert(f && fseek(f,44+48000,SEEK_SET)==0);
    unsigned masks[]={1,2,4,8,16,1,3,2|1|8};
    int16_t data[HOP];
    Pitch p={0};PitchConfig cfg=pitch_defaults();pitch_prepare();
    for(int i=0;i<8;i++){
        int attacks=0;bool prev=false;
        for(int j=0;j<80;j++){
            assert(fread(data,sizeof data,1,f)==1);
            Notes n=pitch_step(&p,&cfg,data,1);
            if(!prev&&n.strum)attacks++;
            prev=n.strum;
            if(j>=10&&j<60)assert(n.mask==masks[i]);
            if(j>=63)assert(!n.mask&&!n.strum);
        }
        assert(attacks==1);
    }
    fclose(f);puts("PASS: calibration WAV, eight attacks and eight releases");
}
