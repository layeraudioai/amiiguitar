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
    PitchConfig c={.open_db=-32,.close_db=-41,.cut_ms=20,.pulse_ms=40,.poly=5};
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
static uint64_t detect(const Pitch *p,int poly){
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
        if(score<total*.042f || score<first*.105f || (voice==0 && score<total*.135f))break;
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
    if(!p->gate){
        if(p->level<c->open_db)return result;
        p->gate=true;
    }
    if(p->level<c->close_db){
        p->quiet+=10;
        if(p->quiet>=c->cut_ms){release(p);return result;}
    }else p->quiet=0;
    if(p->pulse>0)p->pulse-=10;
    if(p->cooldown>0)p->cooldown-=10;
    // A fresh pick on an already sounding string can repeat the same note.
    bool attack=p->held && !p->cooldown && p->prior>0 && power>p->prior*6 && p->level>=c->open_db;
    if(p->settle>0)p->settle-=10;
    if(p->held && power<p->prior*.16f){p->settle=80;p->stable=0;}
    p->prior=.65f*p->prior+.35f*power;
    if(attack){p->settle=0;p->filled=0;p->stable=0;p->held=0;p->pulse=0;}
    if(p->filled<N)p->filled+=STEP;
    if(p->filled>=300 && !p->quiet && !p->settle){
        uint64_t found=detect(p,c->poly);
        if(found!=p->candidate){p->candidate=found;p->stable=1;}
        else p->stable++;
        if(found)p->unstable=0;
        else if(++p->unstable>=4){release(p);return result;}
        if(found && found!=p->held && p->stable>=(p->held?3:2) && !p->cooldown){
            if(found&~p->held){p->pulse=c->pulse_ms;p->cooldown=c->pulse_ms+30;}
            p->held=found;
        }
    }
    for(int i=0;i<NOTES;i++)if(p->held&(1ULL<<i))result.mask|=1u<<c->color[i];
    result.strum=result.mask&&p->pulse>0;
    return result;
}
