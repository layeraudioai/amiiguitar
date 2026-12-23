#include <assert.h>
#include <math.h>
#include "../source/pickup.c"
// Run the capture loop synchronously, simulating 10 ms input completions.
static AudioInBuffer *queue[4];
static unsigned head,tail,tick,starts,stops;
static u64 now;
static bool reject,with_line;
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
    assert(reject && pickup_read().mode==MIC_USB_FAIL && !pickup_read().notes.mask);
    wanted=0;
}
Result audinGetReleasedAudioInBuffer(AudioInBuffer **b,u32 *n){
    if(tick>=10)assert(pickup_read().notes.mask==2);
    if(tick==20){
        now+=120000000;
        assert(!pickup_read().notes.mask);
        wanted=0;return 1;
    }
    assert(tail-head==4);
    *b=queue[head++%4];*n=1;
    int channels=(*b)->data_size/(HOP*2);
    int16_t *d=(*b)->buffer;
    for(int i=0;i<HOP;i++)for(int j=0;j<channels;j++)
        d[i*channels+j]=6000*sin(6.28318530718*110*(tick*HOP+i)/48000);
    tick++;now+=10000000;return 0;
}
int main(void){
    pitch_prepare();pickup_start();
    assert(pickup_read().mode==MIC_OFF);
    pickup_controls(true,2);assert(wanted==MIC_JACK && threshold==-30);
    capture(MIC_JACK);
    wanted=MIC_LINE;capture(MIC_LINE);
    with_line=true;wanted=MIC_LINE;capture(MIC_LINE);
    wanted=MIC_USB;capture(MIC_USB);
    assert(starts==4&&stops==4);
    reject=true;wanted=MIC_USB;capture(MIC_USB);
    assert(!pickup_read().notes.mask);
    pickup_stop();puts("PASS: simulated jack, line, shared jack and USB capture, queue reuse, stall, open failure");
}
