#include "calibrate.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifndef PROFILE_PATH
#define PROFILE_PATH "sdmc:/switch/riitarrd/aux-calibration.txt"
#endif
static int clamp(int x,int lo,int hi){return x<lo?lo:x>hi?hi:x;}
static int percentile(const unsigned *h,unsigned percent){
    unsigned sum=0,seen=0;
    for(int i=0;i<=100;i++)sum+=h[i];
    for(int i=0;i<=100;i++){
        seen+=h[i];
        if(seen*100>=sum*percent)return i-100;
    }
    return 0;
}
enum { CHORD_WINDOWS=24, RELIABLE=12, MAX_GAP=7 };
static bool valid_table(const VoiceTable *t){
    for(int i=0;i<ROWS;i++){
        const Signature *s=&t->row[i];
        int count=i<POSITIONS?1:i-POSITIONS+2;
        if(s->level< -100||s->level>0||s->quality<0||s->quality>100||
           s->mask<1||s->mask>31||__builtin_popcount((unsigned)s->mask)!=count)return false;
        int total=0;
        for(int j=0;j<5;j++){
            if(s->cents[j]< -50||s->cents[j]>50||s->weight[j]<0||s->weight[j]>1000)return false;
            if(j>=count&&(s->cents[j]||(count>1&&s->weight[j])))return false;
            total+=s->weight[j];
        }
        // Skipped chord rows have no measurements and cannot match.
        if(i>=POSITIONS&&!s->quality&&!total)continue;
        if(total<990||total>1010)return false;
    }
    return true;
}
static void row_id(int i,char id[32]){
    if(i<POSITIONS)snprintf(id,32,"S%dF%02d",6-i/22,i%22);
    else{
        static const char *shape[]={"xxxx00","xxx000","xx0000","03000x"};
        snprintf(id,32,"C%s",shape[i-POSITIONS]);
    }
}
static bool read_table(FILE *f,VoiceTable *t){
    for(int i=0;i<ROWS;i++){
        char id[32],expected[32];
        row_id(i,expected);
        Signature *s=&t->row[i];
        if(fscanf(f,"%31s %d %d %d",id,&s->mask,&s->level,&s->quality)!=4||
           strcmp(id,expected))return false;
        for(int j=0;j<5;j++)if(fscanf(f,"%d",&s->cents[j])!=1)return false;
        for(int j=0;j<5;j++)if(fscanf(f,"%d",&s->weight[j])!=1)return false;
    }
    char extra;
    t->ready=fscanf(f," %c",&extra)==EOF&&!ferror(f);
    return t->ready;
}
static bool write_table(FILE *f,const VoiceTable *t){
    for(int i=0;i<ROWS;i++){
        char id[32];
        row_id(i,id);
        const Signature *s=&t->row[i];
        if(fprintf(f,"%s %d %d %d",id,s->mask,s->level,s->quality)<0)return false;
        for(int j=0;j<5;j++)if(fprintf(f," %d",s->cents[j])<0)return false;
        for(int j=0;j<5;j++)if(fprintf(f," %d",s->weight[j])<0)return false;
        if(fputc('\n',f)==EOF)return false;
    }
    return true;
}
static bool valid(const AuxProfile *profile){
    if(profile->table.ready&&(!profile->poly||!valid_table(&profile->table)))return false;

    unsigned colors=0;
    for(int i=0;i<12;i++){
        if(profile->bands[i]>4)return false;
        colors|=1u<<profile->bands[i];
    }
    if(profile->poly && (profile->poly<1||profile->poly>5||profile->response< -1||profile->response>1||colors!=31))return false;
    return profile->channel>=1&&profile->channel<=2&&profile->gain>=0&&profile->gain<=36&&
        profile->threshold>=-60&&profile->threshold<=-6&&profile->hyst>=1&&profile->hyst<=20&&
        profile->cut>=10&&profile->cut<=100&&profile->threshold-profile->gain>=-84;
}
static bool read_profile(const char *path,AuxProfile *out){
    FILE *f=fopen(path,"r");
    if(!f)return false;
    AuxProfile p={0};
    int version;
    int n=fscanf(f,"AUX%d %d %d %d %d %d",&version,&p.channel,&p.gain,&p.threshold,&p.hyst,&p.cut);
    bool ok=n==6&&version==1;
    if(n==6&&(version==2||version==3)){
        char b[14]={0};
        ok=fscanf(f,"%d %d %13s",&p.poly,&p.response,b)==3&&p.poly&&strlen(b)==12;
        for(int i=0;i<12&&ok;i++)p.bands[i]=b[i]-'0';
    }
    if(ok&&version==3)ok=read_table(f,&p.table);
    fclose(f);
    if(!ok||!valid(&p))return false;
    *out=p;
    return true;
}
bool cal_load(AuxProfile *out){
    return read_profile(PROFILE_PATH,out)||read_profile(PROFILE_PATH ".bak",out);
}
bool cal_save(AuxProfile p){
    if(!valid(&p))return false;
    const char *tmp=PROFILE_PATH ".tmp",*bak=PROFILE_PATH ".bak";
    FILE *f=fopen(tmp,"w");
    if(!f)return false;
    char b[13]={0};
    for(int i=0;i<12;i++)b[i]='0'+p.bands[i];
    int n=p.poly?fprintf(f,"AUX%d %d %d %d %d %d %d %d %s\n",p.table.ready?3:2,p.channel,p.gain,p.threshold,p.hyst,p.cut,p.poly,p.response,b):
        fprintf(f,"AUX1 %d %d %d %d %d\n",p.channel,p.gain,p.threshold,p.hyst,p.cut);
    if(p.table.ready&&!write_table(f,&p.table))n=-1;
    bool closed=fclose(f)==0;
    AuxProfile check;
    if(!closed||n<1||!read_profile(tmp,&check)){remove(tmp);return false;}
    bool had=read_profile(PROFILE_PATH,&check);
    if(had){
        remove(bak);
        if(rename(PROFILE_PATH,bak)){remove(tmp);return false;}
    }else remove(PROFILE_PATH);
    if(rename(tmp,PROFILE_PATH)){
        if(had)rename(bak,PROFILE_PATH);
        remove(tmp);
        return false;
    }
    remove(bak);
    return true;
}
void cal_start(Calibration *c){
    memset(c,0,sizeof *c);
    c->step=CAL_QUIET;
}
static int pc(int midi){return (midi-40)%12;}
static int distance(int x,int y){int d=abs(x-y);return d>6?12-d:d;}
// Lock the five chosen notes. Resolve unassigned notes by pitch distance,
// charging extra for collapsing two voices in a practiced chord.
static void layout(Calibration *c,AuxProfile *p){
    for(int i=0;i<12;i++)p->bands[i]=5;
    for(int i=0;i<5;i++)p->bands[c->anchor[i]]=i;
    for(int pass=0;pass<2;pass++)for(int i=0;i<12;i++){
        if(!pass && p->bands[i]!=5)continue;
        int best=10000;
        for(int k=0;k<5;k++){
            int cost=distance(i,c->anchor[k]);
            if(!cost){p->bands[i]=k;break;}
            for(int h=0;h<4;h++)if(c->learned.row[POSITIONS+h].quality)for(int j=0;j<h+2;j++)if(pc(chords[h][j])==i)
                for(int r=0;r<h+2;r++)if(j!=r&&p->bands[pc(chords[h][r])]==k)
                    cost+=h+2<=p->poly?6:1;
            if(cost<best){best=cost;p->bands[i]=k;}
        }
        c->view.layout[i]="GRYBO"[p->bands[i]];
    }
}
static void sample_take(Calibration *c,const Pitch *p,int row){
    Signature moment;
    fingerprint(p,row,&moment);
    Signature *sum=&c->sum_features;
    sum->level+=moment.level;
    for(int i=0;i<5;i++){
        sum->cents[i]+=moment.cents[i];
        sum->weight[i]+=moment.weight[i];
    }
}
static void commit_take(Calibration *c,int row){
    Signature *dst=&c->learned.row[row],*sum=&c->sum_features;
    dst->level=(int)lrintf((float)sum->level/c->stable);
    dst->quality=100;
    for(int j=0;j<5;j++){
        dst->cents[j]=(int)lrintf((float)sum->cents[j]/c->stable);
        dst->weight[j]=(int)lrintf((float)sum->weight[j]/c->stable);
    }
}
static void assign_rows(Calibration *c,AuxProfile *p){
    p->table=c->learned;
    for(int i=0;i<ROWS;i++){
        Signature *r=&p->table.row[i];
        uint64_t notes=row_notes(i);
        int count=__builtin_popcountll(notes);
        for(int j=0;j<46;j++)if(notes&(1ULL<<j))r->mask|=1<<p->bands[j%12];
        if(i<POSITIONS)continue;
        int h=i-POSITIONS;
        r->quality=100*c->exact[p->response+1][h]/CHORD_WINDOWS;
        // Keep all mapped colors and fill collisions with unused colors
        // nearest to the chord in the player's five-note assignment.
        while(__builtin_popcount((unsigned)r->mask)<count){
            int best=100,color=0;
            for(int k=0;k<5;k++)if(!(r->mask&(1<<k))){
                for(int j=0;j<count;j++){
                    int cost=distance(c->anchor[k],pc(chords[h][j]));
                    if(cost<best){best=cost;color=k;}
                }
            }
            r->mask|=1<<color;
        }
    }
    p->table.ready=true;
}
static void finish(Calibration *c,AuxProfile *p,int skip_poly){
    int best=-100000;
    for(int i=0;i<3;i++){
        int poly=1;
        for(int h=0;h<4&&c->exact[i][h]>=RELIABLE;h++)poly++;
        int rank=poly*500+c->score[i]-(i!=1);
        if(rank>best){best=rank;p->poly=poly;p->response=i-1;}
    }
    if(skip_poly)p->poly=clamp(skip_poly,1,5);
    else if(p->poly<2)p->poly=2;
    c->view.poly=p->poly;
    layout(c,p);
    assign_rows(c,p);
    int noise=c->noise[c->channel-1],margin=c->weak-noise;
    int open=clamp(c->weak-8,noise+6,-6);
    p->channel=c->channel;
    p->gain=clamp(-30-open,0,36);
    p->threshold=open+p->gain;
    p->hyst=clamp(open-noise-3,3,14);
    p->cut=margin<18?40:margin<28?30:20;
    c->step=CAL_SAVED;
}
static void reset_take(Calibration *c,int hint){
    c->misses=0;
    c->stable=c->sum=c->progress=c->quiet=0;
    c->view.hint=hint;
    c->sum_features=(Signature){0};
    memset(c->hits,0,sizeof c->hits);
    if(c->step==CAL_CHORD)for(int i=0;i<3;i++)c->exact[i][c->view.index]=0;
}
int cal_skip_chords(Calibration *c,AuxProfile *out,int poly){
    if(c->step!=CAL_CHORD||!out)return c->step;
    // Drop the incomplete trial only. Keep earlier accepted measurements.
    reset_take(c,GUIDE_LISTEN);
    finish(c,out,poly);
    return c->step;
}
static void chord_gap(Calibration *c,int hint){
    if(c->stable&&++c->misses<=MAX_GAP)return;
    reset_take(c,hint);
}
static void advance(Calibration *c,AuxProfile *out){
    int count=c->step==CAL_TUNE?5:c->step==CAL_SINGLE?132:4;
    if(++c->view.index==count){
        c->view.index=0;
        if(c->step==CAL_CHORD){finish(c,out,0);return;}
        c->step++;
    }
    reset_take(c,GUIDE_DAMP);
}
static void trial(Calibration *c,Pitch *p,AuxProfile *out){
    int h=c->view.index,n=h+2;
    uint64_t target=0;
    for(int i=0;i<n;i++)target|=1ULL<<(chords[h][i]-40);
    uint64_t found=p->candidate;
    if(__builtin_popcountll(found&target)<2){
        chord_gap(c,GUIDE_WRONG);return;
    }
    c->misses=0;
    for(int j=0;j<n;j++)if(found&(1ULL<<(chords[h][j]-40)))c->hits[j]++;
    for(int i=0;i<3;i++){
        uint64_t mask=i==2?found:pitch_detect(p,5,i-1);
        if(mask==target)c->exact[i][h]++;
    }
    c->view.hint=GUIDE_HOLD;
    sample_take(c,p,POSITIONS+h);
    c->progress=100*++c->stable/CHORD_WINDOWS;
    if(c->stable<CHORD_WINDOWS)return;
    // Each requested voice must be audible, even if the full chord
    // is too inconsistent to enable that many voices during play.
    bool ok=true;
    for(int j=0;j<n;j++)if(c->hits[j]<3)ok=false;
    if(!ok){reset_take(c,GUIDE_RETRY);return;}
    for(int i=0;i<3;i++)c->score[i]+=c->exact[i][h];
    commit_take(c,POSITIONS+h);
    advance(c,out);
}
int cal_feed(Calibration *c,const int16_t *pcm,int channels,AuxProfile *out){
    if(c->step<CAL_QUIET||c->step>CAL_CHORD)return c->step;
    if(!pcm||!out||(channels!=1&&channels!=2)||c->channel>channels)return c->step=CAL_DEVICE;
    int active=-1,quality=-1000;
    for(int k=0;k<channels;k++){
        if(c->channel&&c->channel!=k+1)continue;
        PitchConfig cfg=pitch_defaults();
        cfg.high_db=0; // Use the measured room noise during training.
        cfg.channel=k+1;
        cfg.poly=c->step==CAL_CHORD?5:1;
        cfg.response=1;
        cfg.open_db=c->step==CAL_QUIET?1:c->noise[k]+7;
        cfg.close_db=cfg.open_db-3;
        Pitch *p=&c->probe[k];
        pitch_step(p,&cfg,pcm,channels);
        if(c->step==CAL_QUIET&&c->frame>=70)c->hist[k][100+clamp(p->level,-100,0)]++;
        int q=p->level-c->noise[k]+(p->candidate?100:0);
        if(q>quality){active=k;quality=q;}
    }
    if(c->step==CAL_QUIET){
        c->progress=++c->frame*100/300;
        if(c->frame==300){
            int min=0;
            for(int k=0;k<channels;k++){
                c->noise[k]=clamp(percentile(c->hist[k],95),-88,0);
                if(c->noise[k]<min)min=c->noise[k];
            }
            c->step=min> -18?CAL_NOISY:CAL_TUNE;
            c->progress=0;
        }
        return c->step;
    }
    Pitch *p=&c->probe[active];
    CalView *v=&c->view;
    int snr=p->level-c->noise[active];
    v->snr=snr;
    v->peak_hz=p->filled>=300?(int)lrintf(p->peak_hz):0;
    v->hz=0;
    if(v->hint==GUIDE_DAMP||v->hint==GUIDE_RETRY||v->hint==GUIDE_HOT){
        if(snr<7)c->quiet++;else c->quiet=0;
        if(c->quiet>=7){*p=(Pitch){0};v->heard=0;reset_take(c,GUIDE_LISTEN);}
        return c->step;
    }
    for(int i=0;i<HOP;i++)if(abs((int)pcm[i*channels+active])>=32760){
        *p=(Pitch){0};reset_take(c,GUIDE_HOT);return c->step;
    }
    if(c->step==CAL_CHORD){
        if(snr<8||p->filled<480||!p->candidate||p->quiet||p->settle)
            chord_gap(c,GUIDE_LISTEN);
        else trial(c,p,out);
        return c->step;
    }
    // The last 22 prompts already enforce the exact target and tuning.
    int required_snr=c->step==CAL_SINGLE && v->index>=5*22 ? 7 : 10;
    if(snr<required_snr||p->filled<480||!p->candidate||p->quiet||p->settle){
        v->heard=0;reset_take(c,GUIDE_LISTEN);return c->step;
    }

    int midi=40+__builtin_ctzll(p->candidate);
    v->heard=midi;v->cents=pitch_cents(p,midi);
    v->hz=(int)lrintf(440*exp2f((100*(midi-69)+v->cents)/1200.f));
    if(c->step==CAL_SINGLE&&midi!=open_notes[v->index/22]+v->index%22){
        reset_take(c,GUIDE_WRONG);return c->step;
    }
    if(c->step==CAL_TUNE)for(int i=0;i<v->index;i++)if(pc(midi)==c->anchor[i]){
        reset_take(c,GUIDE_USED);return c->step;
    }
    if(abs(v->cents)>(c->step==CAL_TUNE?20:35)){
        reset_take(c,GUIDE_DETUNED);return c->step;
    }
    int tag=midi*2+active;
    if(tag!=c->last)reset_take(c,GUIDE_HOLD);
    c->last=tag;v->hint=GUIDE_HOLD;
    int duration=c->step==CAL_TUNE?25:15;
    if(c->step==CAL_SINGLE)sample_take(c,p,v->index);
    c->sum+=p->level;
    c->progress=100*++c->stable/duration;
    if(c->stable>=duration){
        c->channel=active+1;
        if(c->step==CAL_TUNE)c->anchor[v->index]=pc(midi);
        else{
            commit_take(c,v->index);
            if(c->sum/duration<c->weak)c->weak=c->sum/duration;
        }
        advance(c,out);
    }
    return c->step;
}
