#include <assert.h>
#include "cal_signal.h"
#include <math.h>
#include "../source/pickup.c"
// Run the capture loop synchronously, simulating 10 ms input completions.
static AudioInBuffer *queue[4];
static unsigned head,tail,tick,starts,stops;
static u64 now;
static bool reject,with_line,enabled,deny,ctl;
static int tries,restores;
Result audctlInitialize(void){assert(!ctl);ctl=true;return 0;}
Result audctlSetInputTargetForceEnabled(bool on){
    assert(ctl&&wanted!=MIC_USB);
    if(on){tries++;if(deny)return 1;}
    else{assert(enabled);restores++;}
    enabled=on;return 0;
}
void audctlExit(void){assert(!enabled&&ctl);ctl=false;}
static int pattern,default_count;
u32 audinGetSampleRate(void){default_count++;return 48000;}
u32 audinGetChannelCount(void){return 2;}
PcmFormat audinGetPcmFormat(void){return PcmFormat_Int16;}
u64 armGetSystemTick(void){return now;}
u64 armTicksToNs(u64 v){return v;}
void mutexInit(Mutex *m){(void)m;}
void mutexLock(Mutex *m){(void)m;}
void mutexUnlock(Mutex *m){(void)m;}
void app_log(const char *s,...){(void)s;}
Result threadCreate(Thread *t,void (*f)(void*),void *arg,void *stack,size_t size,int p,int c){
    (void)t;(void)f;(void)arg;(void)stack;(void)size;(void)p;(void)c;return 0;
}
Result threadStart(Thread *t){(void)t;return 0;}
void threadWaitForExit(Thread *t){(void)t;}
void threadClose(Thread *t){(void)t;}
Service *audinGetServiceSession_AudioIn(void){static Service s;return &s;}
void serviceClose(Service *s){assert(s);}
Result audinInitialize(void){head=tail=tick=0;return 0;}
Result audinListAudioIns(char *s,int n,u32 *count){
    assert(n>=3);memcpy(s,"BuiltInHeadset",15);memcpy(s+256,"Uac",4);if(with_line)memcpy(s+512,"LineIn",7);*count=with_line?3:2;return 0;
}
Result audinOpenAudioIn(const char *s,char *out,u32 rate,u32 ch,u32 *r,u32 *c,PcmFormat *f,AudioInState *state){
    assert(!strcmp(s,wanted==MIC_USB?"Uac":wanted==MIC_LINE&&with_line?"LineIn":"BuiltInHeadset"));
    if(reject)return 1;
    strcpy(out,s);*r=rate;*c=wanted==MIC_USB?ch:1;*f=PcmFormat_Int16;*state=AudioInState_Stopped;return 0;
}
Result audinAppendAudioInBuffer(AudioInBuffer *b){
    assert(!((uintptr_t)b->buffer%4096)&&b->buffer_size==4096);
    assert(tail-head<4);queue[tail++%4]=b;return 0;
}
Result audinStartAudioIn(void){assert(tail==4);starts++;return 0;}
Result audinStopAudioIn(void){stops++;return 0;}
void audinExit(void){}
void svcSleepThread(int64_t ns){
    now+=ns;
    assert(!pickup_read().notes.mask);
    if(wanted==MIC_LINE)assert(!with_line && pickup_read().mode==MIC_NO_LINE);
    else assert(reject && pickup_read().mode==MIC_USB_FAIL);
    wanted=0;
}
Result audinGetReleasedAudioInBuffer(AudioInBuffer **b,u32 *n){
    if(pattern>=6){
        if(pattern==7&&pickup_read().cal==CAL_CHORD)pickup_skip_chords();
        assert(!pickup_read().notes.mask && !pickup_read().notes.strum);
        assert(tick<6500);
        if(pickup_read().cal==CAL_SAVED){
            assert(pickup_read().cal==CAL_SAVED);
            assert(have_profile&&profile.channel==2&&aux_gate==profile.threshold);
            wanted=0;return 1;
        }
        *b=queue[head++%4];*n=1;
        int16_t *d=(*b)->buffer;
        signal_block(&run,d,tick,0);
        tick++;now+=10000000;return 0;
    }
    if(tick>=10){
        Pickup s=pickup_read();
        if(pattern==3 || (pattern==5&&!enabled)){assert(!s.notes.mask && s.left==-100 && s.right==-100);}
        else if(pattern==4){assert(!s.notes.mask && s.left< -60 && s.left> -100);}
        else{
            assert(s.notes.mask==2);
            if(pattern==1)assert(s.channel==2 && s.left==-100 && s.right<0);
            if(pattern==2)assert(s.left==s.right && s.channel==1);
        }
    }
    if(tick==((pattern==5||pattern==3)?125u:20u)){
        now+=120000000;
        assert(!pickup_read().notes.mask);
        wanted=0;return 1;
    }
    assert(tail-head==4);
    *b=queue[head++%4];*n=1;
    int channels=(*b)->data_size/(HOP*2);
    int16_t *d=(*b)->buffer;
    for(int i=0;i<HOP;i++)for(int j=0;j<channels;j++)
        d[i*channels+j]=(pattern==1?(j?550:0):pattern==2?(j?-4000:4000):(pattern==3||(pattern==5&&!enabled))?0:pattern==4?8:6000)*sin(6.28318530718*110*(tick*HOP+i)/48000);
    tick++;now+=10000000;return 0;
}
int main(void){
    pitch_prepare();pickup_start();
    assert(pickup_read().mode==MIC_OFF);
    pickup_controls(true,2);assert(wanted==MIC_JACK && aux_gate==-30);
    capture(MIC_JACK);
    wanted=MIC_LINE;capture(MIC_LINE);
    with_line=true;wanted=MIC_LINE;capture(MIC_LINE);
    wanted=MIC_USB;capture(MIC_USB);
    assert(starts==3&&stops==3);
    assert(default_count==1);
    for(pattern=1;pattern<=4;pattern++){wanted=MIC_JACK;capture(MIC_JACK);}
    assert(default_count==6);
    assert(tries==1&&restores==1&&!ctl);
    pattern=5;wanted=MIC_JACK;capture(MIC_JACK);
    assert(tries==2&&restores==2&&!ctl);
    deny=true;wanted=MIC_JACK;capture(MIC_JACK);
    assert(tries==3&&restores==2&&!ctl);
    retry_allowed=false;wanted=MIC_JACK;capture(MIC_JACK);
    assert(tries==3&&restores==2&&!ctl&&starts==stops);
    reject=true;wanted=MIC_USB;capture(MIC_USB);
    assert(!pickup_read().notes.mask);
    pattern=6;reject=false;
    pickup_calibrate();assert(requested&&wanted==MIC_JACK);
    pickup_calibrate();assert(!requested&&pickup_read().cal==CAL_CANCEL);
    pickup_calibrate();capture(MIC_JACK);
    AuxProfile stored;
    assert(cal_load(&stored)&&stored.channel==2&&stored.threshold==aux_gate);
    assert(stored.table.row[132].quality);
    pattern=7;pickup_calibrate();capture(MIC_JACK);
    assert(cal_load(&stored)&&!stored.table.row[132].quality&&stored.table.row[131].quality==100);
    FILE *audio=fopen("sdmc:/switch/riitarrd/audio.txt","w");assert(audio);
    fputs("FRET_MAP 0 1 3 0 2 0 25\nFRET_MAP 0 0 0 0 0 0 31\nHIGH_E_DB 8\nPITCH_AI 1\nSTART_INPUT 2\nLOCK_CENTS 11\nPHASE_BLEND 77\nAI_CONFIDENCE 65\nUSE_PROFILE 0\n",audio);
    fclose(audio);
    pickup_reload(MIC_JACK);
    Preferences loaded={0};pickup_export(&loaded);
    assert(loaded.map.count==1&&loaded.map.rule[0].mask==25&&loaded.map.rule[0].shape.fret[2]==3);
    assert(loaded.audio.high_db==8&&loaded.audio.ai&&loaded.audio.margin==11&&loaded.audio.blend==77&&loaded.audio.confidence==65);
    assert(loaded.mode==MIC_JACK&&loaded.startup==2&&!loaded.enabled);
    pickup_stop();pickup_start();assert(wanted==MIC_LINE);
    pickup_stop();puts("PASS: simulated jack, dedicated line, absent line, AUX retry and cleanup and USB capture, queue reuse, stall, open failure, weak and silent channels, opposite polarity");
}
