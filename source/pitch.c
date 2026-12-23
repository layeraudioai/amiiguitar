// 10 ms hops. Project onto guitar pitches, then remove each fitted sinusoid
// before searching for another string. No microphone samples leave this module.
#include "pitch.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#define N 480
#define STEP 60
#define NOTES 46
#define EXTRA 3
#define BANK (NOTES+2*EXTRA)
static float co[BANK][N],si[BANK][N];
PitchConfig pitch_defaults(void){
    PitchConfig c={.high_db=6,.open_db=-32,.close_db=-41,.cut_ms=20,.pulse_ms=40,.poly=5,.blend=80,.margin=8,.confidence=75};
    for(int i=0;i<NOTES;i++){
        int k=i%12;
        c.color[i]=k<3?0:k<6?1:k<8?2:k<10?3:4;
    }
    return c;
}
void pitch_prepare(void){
    for(int i=0;i<BANK;i++){
        double w=6.283185307179586*440*exp2((i-EXTRA+40-69)/12.0)/6000;
        for(int j=0;j<N;j++){co[i][j]=cos(w*j);si[i][j]=sin(w*j);}
    }
}
uint64_t pitch_detect(const Pitch *p,int poly,int response){
    int n=p->filled;
    float r[N],total=0;
    for(int j=0;j<n;j++){r[j]=p->history[N-n+j];total+=r[j]*r[j];}
    if(total<1e-10f)return 0;
    float first=0;
    uint64_t picked=0;
    for(int voice=0;voice<poly;voice++){
        int best=-1;
        float score=0,a=0,b=0;
        for(int i=0;i<BANK;i++){
            float x=0,y=0,xx=0,xy=0;
            for(int j=0;j<n;j++){
                float u=co[i][j],v=si[i][j];
                x+=u*r[j];y+=v*r[j];xx+=u*u;xy+=u*v;
            }
            float yy=n-xx,det=xx*yy-xy*xy;
            float ca=(x*yy-y*xy)/det,sa=(y*xx-x*xy)/det;
            float power=x*ca+y*sa;
            if(power>score){score=power;best=i;a=ca;b=sa;}
        }
        if(voice==0)first=score;
        if(score<total*(.030f-.012f*response) || score<first*(.060f-.028f*response) || (voice==0 && score<total*.135f))break;
        int k=best-EXTRA;
        if(k<0||k>=NOTES)break;
        // Suppress nearby leakage and quieter integer harmonics of a lower string.
        bool overtone=false;
        for(int q=0;q<NOTES;q++)if(picked&(1ULL<<q)){
            int gap=k-q;
            if(abs(gap)<=1 || (score<first*.62f &&
                (gap==12||gap==19||gap==24||gap==28||gap==31||gap==34||gap==36)))
                overtone=true;
        }
        if(!overtone)picked|=1ULL<<k;
        for(int j=0;j<n;j++)r[j]-=a*co[best][j]+b*si[best][j];
    }
    return picked;
}
// Row identity is the physical string/fret or the prompted chord shape.
// A pitch bitset limits comparisons to plausible candidates.
static int voice_midi(int row,int j){
    return row<POSITIONS?open_notes[row/22]+row%22:chords[row-POSITIONS][j];
}
static int voices(int row){return row<POSITIONS?1:row-POSITIONS+2;}
uint64_t row_notes(int row){
    uint64_t bits=0;
    for(int j=0;j<voices(row);j++)bits|=1ULL<<(voice_midi(row,j)-40);
    return bits;
}
static float projection(const float *window,int n,float hz){
    if(hz>=3000)return 0;
    float w=6.2831853f*hz/6000;
    float a=cosf(w),b=sinf(w),x=1,y=0,u=0,v=0;
    for(int j=0;j<n;j++){
        u+=x*window[j];v+=y*window[j];
        float tmp=x*a-y*b;
        y=y*a+x*b;x=tmp;
    }
    return u*u+v*v;
}
static float frequency(int midi,int cents){
    return 440*exp2f((100*(midi-69)+cents)/1200.f);
}
static int windowed(const Pitch *p,float *window){
    int n=p->filled;
    for(int j=0;j<n;j++)window[j]=p->history[N-n+j]*(1-cosf(6.2831853f*j/n));
    return n;
}
static int refine(const float *w,int n,int midi){
    int best=0;
    float max=0;
    for(int t=-50;t<=50;t+=5){
        float power=projection(w,n,frequency(midi,t));
        if(power>max){max=power;best=t;}
    }
    // Resolve sub-grid offsets for nearly identical string pitches.
    if(best>-50&&best<50){
        float left=projection(w,n,frequency(midi,best-5));
        float right=projection(w,n,frequency(midi,best+5));
        float bend=2*max-left-right;
        if(bend>0)best+=(int)lrintf(2.5f*(right-left)/bend);
    }
    return best;
}
int pitch_cents(const Pitch *p,int midi){
    if(p->root_hz>0){
        int delta=(int)lrintf(1200*log2f(p->root_hz/frequency(midi,0)));
        if(abs(delta)<=50)return delta;
    }
    float w[N];
    int n=windowed(p,w);
    return refine(w,n,midi);
}
static float phase_track(const Pitch *p,float root,int blend,int partials);
void fingerprint(const Pitch *p,int row,Signature *s){
    float w[N],amp[5],sum=1e-10f;
    int n=windowed(p,w),count=voices(row);
    *s=(Signature){.level=p->level};
    for(int j=0;j<count;j++){
        int midi=voice_midi(row,j);
        s->cents[j]=count==1?pitch_cents(p,midi):refine(w,n,midi);
        if(count>1&&p->phase_blend){
            float estimate=frequency(midi,s->cents[j]);
            float hz=phase_track(p,estimate,p->phase_blend,1);
            int delta=lrintf(1200*log2f(hz/frequency(midi,0)));
            if(abs(delta)<=50)s->cents[j]=delta;
        }
    }
    // Single strings use the fundamental and four partials. Chords use
    // the relative amplitudes of the individual fundamentals.
    for(int j=0;j<5;j++){
        float hz=count==1?(j+1)*frequency(voice_midi(row,0),s->cents[0]):
                 j<count?frequency(voice_midi(row,j),s->cents[j]):0;
        amp[j]=hz?sqrtf(projection(w,n,hz)):0;
        sum+=amp[j];
    }
    for(int j=0;j<5;j++)s->weight[j]=lrintf(1000*amp[j]/sum);
}
// Measure phase advance between overlapping windows one hop apart.
// Referencing both windows to the same oscillator removes nominal phase.
static float phase_track(const Pitch *p,float root,int blend,int partials){
    int n=p->filled-STEP;
    if(n<240||root<=0||!blend)return root;
    float sum=0,weight=0;
    for(int k=1;k<=partials&&root*k<2900;k++){
        float a=6.28318530718f*root*k/6000;
        float cs=cosf(a),sn=sinf(a),u=1,v=0,x=0,y=0,r=0,s=0;
        const float *h=p->history+N-p->filled;
        for(int j=0;j<n;j++){
            float w=1-cosf(6.28318530718f*j/n);
            x+=w*h[j]*u;y-=w*h[j]*v;
            r+=w*h[j+STEP]*u;s-=w*h[j+STEP]*v;
            float z=u*cs-v*sn;v=u*sn+v*cs;u=z;
        }
        float diff=remainderf(atan2f(s*x-r*y,r*x+s*y)-a*STEP,6.28318530718f);
        float correction=diff*6000/(6.28318530718f*STEP*k);
        if(fabsf(correction)>fminf(9,root*.025f))continue;
        float power=fminf(x*x+y*y,r*r+s*s);
        weight+=power;sum+=power*correction;
    }
    return weight>1e-9f?root+sum/weight*blend*.01f:root;
}
// A local kernel classifier. Each calibration row is a labelled example.
// Neighbours vote by output mask so equivalent fingerings reinforce
// one another. Exact pitch sets constrain both single and chord matches.
static int learned_match(const Pitch *p,const VoiceTable *table,uint64_t notes,bool *shared){
    int count=__builtin_popcountll(notes),row[32]={0};
    float vote[32]={0},peak[32]={0},total=0;
    Signature live={0};
    bool sampled=false;
    for(int i=count==1?0:POSITIONS;i<(count==1?POSITIONS:ROWS);i++){
        const Signature *ref=&table->row[i];
        if(ref->quality<50||row_notes(i)!=notes||ref->mask<1||ref->mask>31)continue;
        if(!sampled){fingerprint(p,i,&live);sampled=true;}
        float level=(live.level-ref->level)/24.f,dist=level*level;
        for(int j=0;j<5;j++){
            float tune=(live.cents[j]-ref->cents[j])/(count==1?12.f:22.f);
            float shape=(live.weight[j]-ref->weight[j])/(count==1?95.f:150.f);
            dist+=tune*tune/count+shape*shape;
        }
        float w=expf(-.5f*dist)*ref->quality*.01f;
        int m=ref->mask;
        vote[m]+=w;total+=w;
        if(w>peak[m]){peak[m]=w;row[m]=i;}
    }
    int best=0;
    for(int i=1;i<32;i++)if(vote[i]>vote[best])best=i;
    if(peak[best]<.015f||100*vote[best]<p->confidence*total)return -1;
    *shared=peak[best]<.70f*vote[best];
    return row[best];
}
int match_voice(const Pitch *p,const VoiceTable *table,uint64_t notes){
    if(!table||!table->ready||!notes)return -1;

    int count=__builtin_popcountll(notes),winner=-1,best=100000,next=100000;
    Signature live={0};
    bool measured=false;
    for(int i=count==1?0:POSITIONS;i<(count==1?POSITIONS:ROWS);i++){
        if(row_notes(i)!=notes)continue;
        const Signature *ref=&table->row[i];
        if(ref->quality<(count==1?60:50))continue;
        if(!measured){fingerprint(p,i,&live);measured=true;}
        int delta=0,shape=0;
        for(int j=0;j<5;j++){
            delta+=abs(live.cents[j]-ref->cents[j]);
            shape+=abs(live.weight[j]-ref->weight[j]);
        }
        // Level is deliberately weak so picking harder won't normally
        // switch string identity. Reject distant and tied matches.
        int cost=delta*6/count+shape/2+abs(live.level-ref->level);
        if(cost<best){next=best;best=cost;winner=i;}
        else if(cost<next)next=cost;
    }
    return best<=(count==1?240:340)&&next-best>=24?winner:-1;
}
// Zero-padded Hann spectrum for isolated guitar strings. Test a lower
// fundamental only when other measured peaks support that period.
#define FFT_N 1024
static int divisor(int x,int y){
    while(y){int r=x%y;x=y;y=r;}
    return x;
}
static float single_root(Pitch *p){
    float re[FFT_N]={0},im[FFT_N]={0};
    int n=p->filled;
    float energy=0;
    for(int i=0,j=0;i<n;i++){
        float x=p->history[N-n+i]*(1-cosf(6.28318530718f*i/n));
        re[j]=x;energy+=x*x;
        int bit=FFT_N/2;
        while(j&bit){j^=bit;bit>>=1;}
        j^=bit;
    }
    for(int len=2;len<=FFT_N;len*=2){
        float angle=-6.28318530718f/len,a=cosf(angle),b=sinf(angle);
        for(int i=0;i<FFT_N;i+=len){
            float x=1,y=0;
            for(int j=i;j<i+len/2;j++){
                int k=j+len/2;
                float u=re[k]*x-im[k]*y,v=im[k]*x+re[k]*y;
                re[k]=re[j]-u;im[k]=im[j]-v;
                re[j]+=u;im[j]+=v;
                float next=x*a-y*b;
                y=y*a+x*b;x=next;
            }
        }
    }
    int peak=12;
    for(int i=0;i<=FFT_N/2;i++){
        re[i]=re[i]*re[i]+im[i]*im[i];
        if(i>=12&&i<FFT_N/2&&re[i]>re[peak])peak=i;
    }
    p->peak_hz=0;
    if(energy<1e-10f||re[peak]<.050f*n*energy)return 0;
    float hz[16],power[16];
    int count=0;
    for(int i=12;i<FFT_N/2;i++){
        if(re[i]<.012f*re[peak]||re[i]<re[i-1]||re[i]<=re[i+1])continue;
        if(count==16)return 0;
        float d=(re[i+1]-re[i-1])/(2*(2*re[i]-re[i-1]-re[i+1]));
        hz[count]=(i+d)*(6000.f/FFT_N);
        power[count++]=re[i]/re[peak];
        if(i==peak)p->peak_hz=hz[count-1];
    }
    if(count==1&&re[peak]<.28f*n*energy)return 0;
    // Prefer the shortest period that explains the observed partials.
    // A pure E4 has no evidence of E2, so it stays E4.
    for(int h=1;h<=8;h++){
        float root=p->peak_hz/h;
        if(root<79.9f||root>1141.4f)continue;
        float total=0,sum=0,unrelated=0;
        int gcd=0,support=0;
        bool fundamental=false;
        for(int i=0;i<count;i++){
            int k=(int)lrintf(hz[i]/root);
            if(k<1||k>12||fabsf(hz[i]-k*root)>2.3f+.009f*hz[i]){
                unrelated+=power[i];continue;
            }
            if(k==1)fundamental=true;
            gcd=divisor(gcd,k);
            support++;
            total+=power[i];sum+=power[i]*hz[i]/k;
        }
        if(gcd!=1||unrelated>.011f||(!fundamental&&support<3))continue;
        // Don't collapse equally strong notes a full octave apart.
        if(count==2&&power[0]>.65f&&power[1]>.65f)return 0;
        if(total>0)return sum/total;
    }
    return 0;
}
static void release(Pitch *p){
    int level=p->level;float dc=p->dc;
    *p=(Pitch){.level=level,.dc=dc};
}
Notes pitch_step(Pitch *p,const PitchConfig *c,const int16_t *samples,int channels){
    Notes result={0};
    if(!samples || (channels!=1 && channels!=2)){release(p);return result;}
    memmove(p->history,p->history+STEP,(N-STEP)*sizeof(float));
    float power=0,raw=0;
    for(int j=0;j<STEP;j++){
        float sum=0;
        for(int i=0;i<8;i++){
            const int16_t *in=samples+(j*8+i)*channels;
            float v=channels==1?in[0]:c->channel==1?in[0]:c->channel==2?in[1]:(in[0]+in[1])*.5f;
            v/=32768.f;raw+=v*v;
            p->dc+=.003f*(v-p->dc);
            sum+=v-p->dc;
        }
        float x=sum/8;
        p->history[N-STEP+j]=x;power+=x*x;
    }
    power/=STEP;
    if(raw<1.e-9f){power=0;p->dc=0;}
    p->level=(int)lrintf(10*log10f(power+1e-10f));
    // Collect a tentative 50 ms window below the ordinary gate. Require
    // a coherent high fundamental, not just a bright overtone or a click.
    float probe_root=0;
    if(!p->gate){
        if(p->level<c->open_db){
            if(!c->high_db || p->level<c->open_db-c->high_db || p->level< -84){
                p->probe_samples=0;
                return result;
            }
            if(p->probe_samples<300)p->probe_samples+=STEP;
            if(p->probe_samples<300)return result;
            p->filled=300;
            probe_root=single_root(p);
            p->filled=0;
            if(probe_root<320.25f || probe_root>1141.4f)return result;
            p->filled=300-STEP;
        }
        p->probe_samples=0;
        p->gate=true;
    }
    const uint64_t high_mask=((1ULL<<46)-1)^((1ULL<<24)-1);
    uint64_t sounding=p->held?p->held:p->candidate;
    bool high=probe_root>0 || (sounding && !(sounding & ~high_mask));
    int boost=high?c->high_db:0;
    // Preserve the usual mute threshold if there is already room
    // for 3 dB of hysteresis below the assisted opening level.
    int close=c->close_db;
    if(boost && close>c->open_db-boost-3)close=c->open_db-boost-3;
    if(p->level<close || p->level< -90){
        p->quiet+=10;
        if(p->quiet>=c->cut_ms){release(p);return result;}
    }else p->quiet=0;
    if(p->pulse>0)p->pulse-=10;
    if(p->cooldown>0)p->cooldown-=10;
    // A fresh pick on an already sounding string can repeat the same note.
    bool attack=p->held && !p->cooldown && p->prior>0 && power>p->prior*6 && p->level>=c->open_db-boost;
    if(p->settle>0)p->settle-=10;
    if(p->held && power<p->prior*.16f){p->settle=80;p->stable=0;}
    p->prior=.65f*p->prior+.35f*power;
    if(attack){p->settle=0;p->filled=0;p->stable=0;p->held=0;p->mapped=0;p->matched=0;p->pulse=0;}
    if(p->filled<N)p->filled+=STEP;
    if(p->filled>=300 && !p->quiet && !p->settle){
        p->root_hz=probe_root>0?probe_root:single_root(p);
        p->confidence=c->ai?c->confidence:0;
        p->phase_blend=c->ai?c->blend:0;
        if(c->ai){
            float tracked=phase_track(p,p->root_hz,c->blend,5);
            p->delta_hz=p->phase_hz>0&&tracked>0?tracked-p->phase_hz:0;
            p->phase_hz=tracked;
            p->root_hz=tracked;
        }
        int note=p->root_hz>0?(int)lrintf(69+12*log2f(p->root_hz/440.f)):0;
        if(c->ai&&note&&p->held&&!attack&&!(p->held&(p->held-1))){
            int old=40+__builtin_ctzll(p->held);
            float cents=1200*log2f(p->root_hz/frequency(old,0));
            if(abs(note-old)==1&&fabsf(cents)<50+c->margin&&
               fabsf(p->delta_hz)<p->root_hz*.025f)note=old;
        }
        uint64_t found=note>=40&&note<=85?1ULL<<(note-40):pitch_detect(p,c->poly,c->response);
        if(found!=p->candidate){p->candidate=found;p->stable=1;}
        else p->stable++;
        if(found)p->unstable=0;
        else if(++p->unstable>=4){release(p);return result;}
        // Give a fading chord tone an extra 30 ms to return. Gate closure
        // and genuinely new notes still take their normal paths.
        bool subset=found&&found!=p->held&&!(found&~p->held);
        bool ready=p->filled==N||__builtin_popcountll(found)<4;
        if(ready && found && found!=p->held && p->stable>=(subset?6:p->held?3:2) && !p->cooldown){
            if(found&~p->held){p->pulse=c->pulse_ms;p->cooldown=c->pulse_ms+30;}
            p->held=found;
            // Latch the map at the attack to prevent fret chatter on decay.
            bool shared=false;
            int row=p->confidence&&c->table&&c->table->ready?
                learned_match(p,c->table,found,&shared):match_voice(p,c->table,found);
            p->matched=shared?-2:row+1;
            p->mapped=row>=0?(unsigned)c->table->row[row].mask:0;
            // Manual rules take priority over a trained or automatic output.
            int custom=map_find(c->map,found);
            if(custom>=0){
                p->mapped=c->map->rule[custom].mask;
                p->matched=0;
            }else if(row<0&&c->map&&c->map->count){
                // An untrained chord inherits manual single-note rules.
                for(int i=0;i<NOTES;i++)if(found&(1ULL<<i)){
                    int single=map_find(c->map,1ULL<<i);
                    p->mapped|=single>=0?c->map->rule[single].mask:1u<<c->color[i];
                }
            }
        }
    }
    for(int i=0;i<NOTES;i++)if(p->held&(1ULL<<i))result.mask|=1u<<c->color[i];
    if(p->mapped&&p->held)result.mask=p->mapped;
    if(result.mask&&c->table&&c->table->ready)result.match=p->matched?p->matched:-1;
    if(c->ai&&result.mask){result.hz=p->phase_hz;result.delta=p->delta_hz;}
    result.strum=result.mask&&p->pulse>0;
    return result;
}
