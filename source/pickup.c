#include <switch.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include "pickup.h"
extern void app_log(const char *,...);
static Thread thread;
static bool started;
static atomic_bool stopping;
static atomic_int wanted,threshold;
static Mutex lock;
static Pickup snapshot;
static uint64_t published;
static PitchConfig cfg;
static int hysteresis=9;
static char names[4][256];
static uint64_t millis(void){return armTicksToNs(armGetSystemTick())/1000000ULL;}
static void publish(int mode,int level,Notes notes){
    mutexLock(&lock);
    snapshot=(Pickup){mode,level,threshold,notes};
    published=millis();
    mutexUnlock(&lock);
}
Pickup pickup_read(void){
    mutexLock(&lock);
    Pickup out=snapshot;
    uint64_t age=millis()-published;
    mutexUnlock(&lock);
    int request=wanted;
    if(age>100 || out.mode!=request || request==MIC_OFF)out.notes=(Notes){0};
    if(!request)out.mode=MIC_OFF;
    out.threshold=threshold;
    return out;
}
static void configure(void){
    cfg=pitch_defaults();
    FILE *f=fopen("sdmc:/switch/amiiguitar/audio.txt","r");
    if(!f)return;
    char line[320],key[32],val[256];
    while(fgets(line,sizeof line,f)){
        if(sscanf(line,"%31s %255[^\r\n]",key,val)!=2 || key[0]=='#')continue;
        if(!strcmp(key,"JACK_NAME"))strcpy(names[MIC_JACK],val);
        if(!strcmp(key,"LINE_NAME"))strcpy(names[MIC_LINE],val);
        if(!strcmp(key,"USB_NAME"))strcpy(names[MIC_USB],val);
        if(!strcmp(key,"BANDS") && strlen(val)==12 && strspn(val,"GRYBO")==12){
            const char *colors="GRYBO";
            for(int i=0;i<46;i++)cfg.color[i]=strchr(colors,val[i%12])-colors;
        }
        char *end;
        long n=strtol(val,&end,10);
        if(*end||end==val)continue;
        if(!strcmp(key,"OPEN_DB")&&n>=-60&&n<=-6)cfg.open_db=n;
        if(!strcmp(key,"HYST_DB")&&n>=1&&n<=20)hysteresis=n;
        if(!strcmp(key,"CUT_MS")&&n>=10&&n<=150)cfg.cut_ms=n;
        if(!strcmp(key,"STRUM_MS")&&n>=20&&n<=120)cfg.pulse_ms=n;
        if(!strcmp(key,"POLY")&&n>=1&&n<=5)cfg.poly=n;
        if(!strcmp(key,"CHANNEL")&&n>=0&&n<=2)cfg.channel=n;
    }
    fclose(f);
}
static void capture(int mode){
    publish(MIC_OPENING,-100,(Notes){0});
    Result rc=audinInitialize();
    if(R_FAILED(rc)){app_log("Audio: initialize %08x",rc);goto failed;}
    char available[16][256]={{0}},selected[256]={0},actual[256]={0};
    u32 count=0,rate=0,channels=0;
    PcmFormat fmt=PcmFormat_Invalid;
    AudioInState state;
    if(names[mode][0])strcpy(selected,names[mode]);
    rc=audinListAudioIns(available[0],16,&count);
    if(R_SUCCEEDED(rc))for(unsigned i=0;i<count && i<16;i++){
        char *n=available[i];n[255]=0;
        app_log("Audio: input %s",n);
        bool usb=!strncasecmp(n,"Uac",3)||!strncasecmp(n,"USB",3);
        bool line=!strncasecmp(n,"LineIn",6)||!strncasecmp(n,"Line-in",7)||
                  !strncasecmp(n,"Line In",7)||!strncasecmp(n,"Aux",3)||
                  !strncasecmp(n,"BuiltInLine",11);
        bool match=mode==MIC_USB?usb:mode==MIC_LINE?line:!strcasecmp(n,"BuiltInHeadset");
        if(!selected[0] && match)strcpy(selected,n);
    }
    if(mode==MIC_LINE && !selected[0])app_log("Audio: line source via headset input");
    if(!selected[0])strcpy(selected,mode==MIC_USB?"Uac":"BuiltInHeadset");
    // libnx opens a default session at initialization. Replace it with the
    // chosen device. Poll the new session, never the default session's event.
    serviceClose(audinGetServiceSession_AudioIn());
    rc=audinOpenAudioIn(selected,actual,48000,0x20000,&rate,&channels,&fmt,&state);
    actual[255]=0;
    app_log("Audio: requested %s opened %s result %08x rate %u channels %x format %d",
            selected,actual,rc,rate,channels,fmt);
    if(channels>65535)channels>>=16;
    if(R_FAILED(rc)||rate!=48000||fmt!=PcmFormat_Int16||(channels!=1&&channels!=2))goto cleanup;
    if(mode==MIC_USB && !strcasecmp(actual,"BuiltInHeadset"))goto cleanup;
    static int16_t pcm[4][2048] __attribute__((aligned(4096)));
    AudioInBuffer buf[4]={0};
    Pitch pitch={0};
    uint64_t last=millis();
    memset(pcm,0,sizeof pcm);
    for(int i=0;i<4;i++){
        buf[i].buffer=pcm[i];buf[i].buffer_size=sizeof pcm[i];
        buf[i].data_size=HOP*channels*sizeof(int16_t);
        rc=audinAppendAudioInBuffer(&buf[i]);
        if(R_FAILED(rc))goto cleanup;
    }
    rc=audinStartAudioIn();
    if(R_FAILED(rc))goto cleanup;
    while(!stopping && wanted==mode){
        AudioInBuffer *b=NULL;
        u32 num=0;
        rc=audinGetReleasedAudioInBuffer(&b,&num);
        if(R_FAILED(rc))break;
        if(!num){
            if(millis()-last>1000){app_log("Audio: input stalled");break;}
            svcSleepThread(1500000);continue;
        }
        if(b!=buf && b!=buf+1 && b!=buf+2 && b!=buf+3)break;
        last=millis();
        cfg.open_db=threshold;
        cfg.close_db=cfg.open_db-hysteresis;
        Notes notes=pitch_step(&pitch,&cfg,b->buffer,channels);
        publish(mode,pitch.level,notes);
        rc=audinAppendAudioInBuffer(b);
        if(R_FAILED(rc))break;
    }
    audinStopAudioIn();
cleanup:
    audinExit();
    if(stopping||wanted!=mode)return;
    app_log("Audio: device stopped %08x",rc);
failed:
    publish(mode+3,-100,(Notes){0});
    while(!stopping && wanted==mode)svcSleepThread(15000000);
}
static void worker(void *arg){
    (void)arg;
    pitch_prepare();
    while(!stopping){
        int mode=wanted;
        if(mode)capture(mode);
        else{publish(0,-100,(Notes){0});svcSleepThread(15000000);}
    }
}
void pickup_start(void){
    mutexInit(&lock);
    configure();threshold=cfg.open_db;
    publish(0,-100,(Notes){0});
    Result rc=threadCreate(&thread,worker,NULL,NULL,96*1024,0x30,-2);
    if(R_SUCCEEDED(rc)){
        rc=threadStart(&thread);
        if(R_FAILED(rc))threadClose(&thread);
    }
    started=R_SUCCEEDED(rc);
    if(!started)app_log("Audio: worker error %08x",rc);
}
void pickup_controls(bool cycle,int delta){
    if(cycle){
        int next=(wanted+1)%4;
        wanted=next;
        if(!started)publish(next?next+3:0,-100,(Notes){0});
    }
    if(delta){int t=threshold+delta;threshold=t< -60?-60:t> -6?-6:t;}
}
void pickup_stop(void){
    stopping=true;
    if(started){threadWaitForExit(&thread);threadClose(&thread);}
}
