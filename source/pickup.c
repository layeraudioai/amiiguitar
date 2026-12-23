#include <switch.h>
#ifdef __SWITCH__
#include <switch/services/audctl.h>
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <math.h>
#include <malloc.h>
#include "pickup.h"
#include "settings.h"
extern void app_log(const char *,...);
static Thread thread;
static bool started;
static Calibration run;
static AuxProfile profile;
static bool have_profile;
static atomic_bool requested,skip_chords;
static int prior_mode,startup;
static atomic_int cal_status,progress,aux_gate;
static atomic_uint_fast64_t feedback_until;
static void feedback(int status);

static atomic_bool stopping;
static atomic_int wanted,threshold;
static Mutex lock;
static Pickup snapshot;
static uint64_t published;
static PitchConfig cfg;
static FretMap mappings;
static int hysteresis=9,gain=12;
static int raw_l,raw_r,selected_channel;
static bool mono;
static bool retry_allowed=true,use_profile=true;
static int dbpeak(int value){
    return value?(int)lrintf(20*log10f(value/32768.f)):-100;
}
static char names[4][256];
static uint64_t millis(void){return armTicksToNs(armGetSystemTick())/1000000ULL;}
static void feedback(int status){
    feedback_until=millis()+5000;
    progress=0;
    cal_status=status;
}
void pickup_skip_chords(void){
    if(requested&&cal_status==CAL_CHORD)skip_chords=true;
}
void pickup_calibrate(void){
    skip_chords=false;
    if(!started){feedback(CAL_DEVICE);return;}
    if(requested){
        requested=false;
        wanted=prior_mode;
        feedback(CAL_CANCEL);
        return;
    }
    prior_mode=wanted;
    progress=0;cal_status=CAL_WAIT;
    wanted=MIC_JACK;
    requested=true;
}
static void publish(int mode,int level,Notes notes){
    mutexLock(&lock);
    snapshot=(Pickup){mode,level,threshold,notes,dbpeak(raw_l),dbpeak(raw_r),selected_channel,mono,0,0,run.view};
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
    if(age>100 || !request || out.mode!=request){
        out.level=out.left=out.right=-100;
        out.channel=0;
    }
    out.threshold=request==MIC_JACK?aux_gate:threshold;
    out.cal=cal_status;
    out.progress=progress;
    if(requested){
        out.notes=(Notes){0};
        if(out.cal==CAL_IDLE)out.cal=CAL_WAIT;
    }else if(millis()>feedback_until)out.cal=CAL_IDLE;
    return out;
}
static void configure(void){
    cfg=pitch_defaults();
    mappings.count=0;cfg.map=&mappings;
    startup=0;hysteresis=9;gain=12;retry_allowed=use_profile=true;
    memset(names,0,sizeof names);
    FILE *f=fopen("sdmc:/switch/riitarrd/audio.txt","r");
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
        if(!strcmp(key,"FRET_MAP")){
            Fingering shape={0};
            int mask;
            if(sscanf(val,"%hhu %hhu %hhu %hhu %hhu %hhu %d",
                &shape.fret[0],&shape.fret[1],&shape.fret[2],&shape.fret[3],
                &shape.fret[4],&shape.fret[5],&mask)==7)map_set(&mappings,shape,mask);
            continue;
        }
        char *end;
        long n=strtol(val,&end,10);
        if(*end||end==val)continue;
        if(!strcmp(key,"START_INPUT")&&n>=0&&n<=3)startup=n;
        if(!strcmp(key,"HIGH_E_DB")&&n>=0&&n<=12)cfg.high_db=n;
        if(!strcmp(key,"PITCH_AI"))cfg.ai=n==1;
        if(!strcmp(key,"PHASE_BLEND")&&n>=0&&n<=100)cfg.blend=n;
        if(!strcmp(key,"LOCK_CENTS")&&n>=0&&n<=25)cfg.margin=n;
        if(!strcmp(key,"AI_CONFIDENCE")&&n>=50&&n<=99)cfg.confidence=n;
        if(!strcmp(key,"USE_PROFILE"))use_profile=n!=0;
        if(!strcmp(key,"RESPONSE")&&n>=-1&&n<=1)cfg.response=n;
        if(!strcmp(key,"OPEN_DB")&&n>=-60&&n<=-6)cfg.open_db=n;
        if(!strcmp(key,"HYST_DB")&&n>=1&&n<=20)hysteresis=n;
        if(!strcmp(key,"CUT_MS")&&n>=10&&n<=150)cfg.cut_ms=n;
        if(!strcmp(key,"STRUM_MS")&&n>=20&&n<=120)cfg.pulse_ms=n;
        if(!strcmp(key,"POLY")&&n>=1&&n<=5)cfg.poly=n;
        if(!strcmp(key,"AUX_RETRY")&&(n==0||n==1))retry_allowed=n;
        if(!strcmp(key,"GAIN_DB")&&n>=0&&n<=36)gain=n;
        if(!strcmp(key,"CHANNEL")&&n>=0&&n<=2)cfg.channel=n;
    }
    fclose(f);
}
static void capture(int mode){
    bool retried=false,control=false,forced=false,no_line=false;
    unsigned silent=0;
    bool calibrating=false;
    int failure=mode+3;
reopen:
    silent=0;
    calibrating=false;
    if(mode==MIC_JACK && requested){cal_status=CAL_WAIT;progress=0;}
    raw_l=raw_r=selected_channel=0;
    mono=false;
    const char *stage="initialize";
    int16_t (*pcm)[2048]=NULL;
    publish(MIC_OPENING,-100,(Notes){0});
    Result rc=audinInitialize();
    if(R_FAILED(rc)){app_log("Audio: initialize %08x",rc);goto finish;}
    char available[16][256]={{0}},selected[256]={0},actual[256]={0};
    u32 count=0,rate=0,channels=0;
    PcmFormat fmt=PcmFormat_Invalid;
    AudioInState state;
    if(names[mode][0])strcpy(selected,names[mode]);
    rc=audinListAudioIns(available[0],16,&count);
    app_log("Audio: list rc=%08x count=%u",rc,count);
    if(R_SUCCEEDED(rc))for(unsigned i=0;i<count && i<16;i++){
        char *n=available[i];n[255]=0;
        app_log("Audio: input %s",n);
        bool usb=!strncasecmp(n,"Uac",3)||!strncasecmp(n,"USB",3);
        bool line=!strncasecmp(n,"LineIn",6)||!strncasecmp(n,"Line-in",7)||
                  !strncasecmp(n,"Line In",7)||!strcasecmp(n,"AuxLineIn")||
                  !strncasecmp(n,"BuiltInLine",11);
        bool match=mode==MIC_USB?usb:mode==MIC_LINE?line:!strcasecmp(n,"BuiltInHeadset");
        if(!selected[0] && match)strcpy(selected,n);
    }
    if(mode==MIC_LINE && (!selected[0] || !strcasecmp(selected,"BuiltInHeadset"))){
        stage="line selection";
        no_line=R_SUCCEEDED(rc);
        app_log("Audio: dedicated line endpoint unavailable, no headset fallback");
        goto cleanup;
    }
    if(!selected[0])strcpy(selected,mode==MIC_USB?"Uac":"BuiltInHeadset");
    // Keep the default headset and its registered event together. Only
    // construct another session when the user needs a distinct endpoint.
    bool use_default=mode!=MIC_USB && !strcasecmp(selected,"BuiltInHeadset");
    stage="device";
    if(use_default){
        rate=audinGetSampleRate();channels=audinGetChannelCount();fmt=audinGetPcmFormat();
        strcpy(actual,"libnx default");
        rc=0;
    }else{
        serviceClose(audinGetServiceSession_AudioIn());
        rc=audinOpenAudioIn(selected,actual,48000,0x20000,&rate,&channels,&fmt,&state);
    }
    actual[255]=0;
    app_log("Audio: mode=%d route=%s opened=%s rc=%08x rate=%u channels=%x format=%d gain=%d",
            mode,selected,actual,rc,rate,channels,fmt,gain);
    if(channels>65535)channels>>=16;
    if(R_FAILED(rc))goto cleanup;
    stage="format";
    if(rate!=48000||fmt!=PcmFormat_Int16||(channels!=1&&channels!=2))goto cleanup;
    if(mode!=MIC_JACK && !strcasecmp(actual,"BuiltInHeadset")){
        stage="unexpected headset route";no_line=mode==MIC_LINE;goto cleanup;
    }
    mono=channels==1;
    stage="allocation";
    pcm=memalign(4096,4*sizeof *pcm);
    if(!pcm)goto cleanup;
    unsigned frames=0,nonzero=0;
    int peak[2]={0},active=0,meter=-100;
    float smooth[2]={0};
    PitchConfig live=cfg;
    AudioInBuffer buf[4]={0};
    Pitch pitch={0};
    uint64_t last=millis();
    memset(pcm,0,4*sizeof *pcm);
    stage="queue";
    for(int i=0;i<4;i++){
        buf[i].buffer=pcm[i];buf[i].buffer_size=sizeof pcm[i];
        buf[i].data_size=HOP*channels*sizeof(int16_t);
        rc=audinAppendAudioInBuffer(&buf[i]);
        if(R_FAILED(rc))goto cleanup;
    }
    stage="start";
    rc=audinStartAudioIn();
    if(R_FAILED(rc))goto cleanup;
    while(!stopping && wanted==mode){
        AudioInBuffer *b=NULL;
        u32 num=0;
        stage="release";
        rc=audinGetReleasedAudioInBuffer(&b,&num);
        if(R_FAILED(rc))break;
        if(!num){
            if(millis()-last>1000){app_log("Audio: input stalled");break;}
            svcSleepThread(1500000);continue;
        }
        stage="buffer";
        if(b!=buf && b!=buf+1 && b!=buf+2 && b!=buf+3)break;
        last=millis();
        const int16_t *data=b->buffer;
        int pk[2]={0};
        for(int j=0;j<HOP;j++)for(unsigned k=0;k<channels;k++){
            int x=abs((int)data[j*channels+k]);
            if(x>pk[k])pk[k]=x;
        }
        for(int k=0;k<2;k++){
            smooth[k]=.82f*smooth[k]+.18f*pk[k];
            if(pk[k]>peak[k])peak[k]=pk[k];
        }
        if(pk[0]||pk[1]){nonzero++;silent=0;}
        else silent++;
        if(silent==100){
            app_log("Audio: 100 consecutive zero blocks, mode=%d retry=%d",mode,retried);
            if(mode==MIC_JACK && use_default && retry_allowed && !retried &&
               !(calibrating && run.step>=CAL_TUNE)){
                // Release the original session before asking Horizon to
                // activate its input target. Never change output routing.
                retried=true;
                publish(MIC_OPENING,-100,(Notes){0});
                audinStopAudioIn();
                audinExit();
                free(pcm);
                if(stopping||wanted!=mode)return;
                rc=audctlInitialize();
                control=R_SUCCEEDED(rc);
                if(control){
                    rc=audctlSetInputTargetForceEnabled(true);
                    forced=R_SUCCEEDED(rc);
                }
                app_log("Audio: AUX retry control=%d enabled=%d rc=%08x",control,forced,rc);
                if(stopping||wanted!=mode)goto finish;
                goto reopen;
            }
        }
        bool aux=mode==MIC_JACK;
        bool training=aux && requested;
        if(training!=calibrating){
            pitch=(Pitch){0};
            if(training)cal_start(&run);
            calibrating=training;
        }
        bool tuned=aux&&use_profile&&have_profile&&!training;
        int channel=tuned?profile.channel:cfg.channel;
        int sensitivity=tuned?profile.gain:gain;
        // Use a single channel. Averaging can cancel a balanced input.
        if(mono)active=0;
        else if(channel)active=channel-1;
        else if(smooth[1-active]>1.6f*smooth[active])active=1-active;
        selected_channel=active+1;
        raw_l=pk[0]>raw_l*9/10?pk[0]:raw_l*9/10;
        raw_r=pk[1]>raw_r*9/10?pk[1]:raw_r*9/10;
        live.channel=selected_channel;
        live.poly=tuned&&profile.poly?profile.poly:cfg.poly;
        live.response=tuned?profile.response:cfg.response;
        live.table=tuned?&profile.table:NULL;
        for(int i=0;i<46;i++)live.color[i]=tuned&&profile.poly?profile.bands[i%12]:cfg.color[i];
        // Apply sensitivity as a gate offset so loud PCM never clips.
        live.cut_ms=tuned?profile.cut:cfg.cut_ms;
        live.open_db=(aux?aux_gate:threshold)-sensitivity;
        if(live.open_db< -84)live.open_db=-84;
        live.close_db=live.open_db-(tuned?profile.hyst:hysteresis);
        if(live.close_db< -90)live.close_db=-90;
        Notes notes={0};
        if(training){
            static AuxProfile proposed;
            bool skip=atomic_exchange(&skip_chords,false)&&run.step==CAL_CHORD;
            int step=skip?cal_skip_chords(&run,&proposed,cfg.poly):
                          cal_feed(&run,data,channels,&proposed);
            pitch.level=run.probe[active].level;
            if(frames%25==0&&step>=CAL_TUNE&&step<=CAL_SINGLE){
                CalView v=run.view;
                app_log("AUX tuner: phase=%d index=%d channel=%d snr=%d peak_hz=%d pitch_hz=%d midi=%d cents=%d hint=%d",
                    step,v.index,run.channel?run.channel:active+1,v.snr,v.peak_hz,v.hz,
                    v.heard,v.heard?v.cents:0,v.hint);
            }
            if(step>=CAL_SAVED){
                if(atomic_exchange(&requested,false)){
                    if(step==CAL_SAVED){
                        if(cal_save(proposed)){
                            profile=proposed;have_profile=true;
                            aux_gate=use_profile?profile.threshold:cfg.open_db;
                            app_log("AUX calibrated channel=%d gain=%d gate=%d hyst=%d cut=%d",
                                    profile.channel,profile.gain,profile.threshold,profile.hyst,profile.cut);
                        }else step=CAL_FILE;
                    }
                    feedback(step);
                }
                calibrating=false;
                pitch=(Pitch){.level=-100};
            }else if(requested){cal_status=step;progress=run.progress;}
        }else notes=pitch_step(&pitch,&live,data,channels);
        int level=pitch.level<=-96?-100:pitch.level+sensitivity;
        if(level>0)level=0;
        meter=level>meter-2?level:meter-2;
        publish(mode,meter,notes);
        frames++;
        if(frames==1 || (frames<=1000 && frames%200==0) || frames%3000==0){
            app_log("Audio: blocks=%u nonzero=%u peakL=%d peakR=%d using=%d rms=%d gate=%d mask=%u",
                    frames,nonzero,peak[0],peak[1],selected_channel,pitch.level,live.open_db,notes.mask);
            nonzero=0;peak[0]=peak[1]=0;
        }
        stage="requeue";
        rc=audinAppendAudioInBuffer(b);
        if(R_FAILED(rc))break;
    }
    audinStopAudioIn();
cleanup:
    audinExit();
    free(pcm);
finish:
    if(forced){
        Result reset=audctlSetInputTargetForceEnabled(false);
        app_log("Audio: AUX release rc=%08x",reset);
    }
    if(control)audctlExit();
    if(stopping||wanted!=mode)return;
    app_log("Audio: stopped at %s rc=%08x",stage,rc);
    if(mode==MIC_JACK && atomic_exchange(&requested,false))feedback(CAL_DEVICE);
    if(no_line)failure=MIC_NO_LINE;
    publish(failure,-100,(Notes){0});
    while(!stopping && wanted==mode && !(mode==MIC_JACK && requested))svcSleepThread(15000000);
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
static void start_mode(int mode){
    stopping=false;
    mutexInit(&lock);
    configure();threshold=cfg.open_db;wanted=mode<0?startup:mode;
    have_profile=cal_load(&profile);
    aux_gate=have_profile&&use_profile?profile.threshold:cfg.open_db;
    publish(0,-100,(Notes){0});
    Result rc=threadCreate(&thread,worker,NULL,NULL,96*1024,0x30,-2);
    if(R_SUCCEEDED(rc)){
        rc=threadStart(&thread);
        if(R_FAILED(rc))threadClose(&thread);
    }
    started=R_SUCCEEDED(rc);
    if(!started)app_log("Audio: worker error %08x",rc);
}
void pickup_start(void){start_mode(-1);}
void pickup_controls(bool cycle,int delta){
    if(cycle){
        if(atomic_exchange(&requested,false))feedback(CAL_CANCEL);
        int next=(wanted+1)%4;
        wanted=next;
        if(!started)publish(next?next+3:0,-100,(Notes){0});
    }
    if(delta&&!requested){
        atomic_int *gate=wanted==MIC_JACK?&aux_gate:&threshold;
        int t=atomic_load(gate)+delta;
        atomic_store(gate,t< -60?-60:t> -6?-6:t);
    }
}
void pickup_stop(void){
    stopping=true;
    if(started){threadWaitForExit(&thread);threadClose(&thread);started=false;}
}

void pickup_export(Preferences *p){
    p->map=mappings;
    p->audio=cfg;p->audio.map=NULL;p->audio.open_db=threshold;p->gain=gain;p->hyst=hysteresis;
    p->retry=retry_allowed;p->enabled=use_profile;p->mode=wanted;p->startup=startup;
    memcpy(p->device,names,sizeof names);
    p->calibrated=cal_load(&p->aux);
    if(p->calibrated&&use_profile)p->aux.threshold=aux_gate;
    else if(wanted==MIC_JACK)p->audio.open_db=aux_gate;
}
void pickup_reload(int mode){
    pickup_stop();
    requested=false;skip_chords=false;cal_status=CAL_IDLE;
    start_mode(mode);
}
