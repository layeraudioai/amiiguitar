#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "cal_signal.h"
static Calibration c;
static AuxProfile profile;
static int tick;
static void feed(double note){
    int16_t d[HOP*2];
    signal_block(&c,d,tick++,note);
    cal_feed(&c,d,2,&profile);
    if(tick>7000){
        fprintf(stderr,"stuck step %d index %d hint %d cents %d heard %d\n",c.step,c.view.index,c.view.hint,c.view.cents,c.view.heard);
        assert(0);
    }
}
static bool adaptive;
static void replay(const AuxProfile *a,int row,int expected,unsigned mask){
    Calibration sim={.step=row<POSITIONS?CAL_SINGLE:CAL_CHORD};
    sim.view.index=row<POSITIONS?row:row-POSITIONS;
    PitchConfig cfg=pitch_defaults();
    cfg.ai=adaptive;cfg.poly=a->poly;cfg.response=a->response;cfg.table=&a->table;cfg.channel=2;
    for(int i=0;i<46;i++)cfg.color[i]=a->bands[i%12];
    Pitch pitch={0};
    int16_t data[HOP*2];
    Notes out={0};
    int strums=0;
    for(int t=0;t<32;t++){
        signal_block(&sim,data,t+83,0);
        bool prev=out.strum;
        out=pitch_step(&pitch,&cfg,data,2);
        if(out.strum&&!prev)strums++;
    }
    if(out.mask!=mask||pitch.matched!=expected+1)
        fprintf(stderr,"row %d matched %d mask %u expected %d %u\n",row,pitch.matched-1,out.mask,expected,mask);
    if(strums!=1)fprintf(stderr,"row %d strums %d\n",row,strums);
    assert(out.mask==mask&&pitch.matched==expected+1&&strums==1);
    memset(data,0,sizeof data);
    for(int t=0;t<6;t++)out=pitch_step(&pitch,&cfg,data,2);
    assert(!out.mask&&!out.strum&&!pitch.matched);
}
static void check_rows(AuxProfile a){
    assert(a.table.ready);
    assert(row_notes(5)==row_notes(22));
    assert(a.table.row[5].weight[1]>200&&a.table.row[22].weight[1]<10);
    a.table.row[5].mask=1;
    a.table.row[22].mask=16;
    a.table.row[132].mask=17;
    assert(cal_save(a));
    AuxProfile stored;
    assert(cal_load(&stored));
    replay(&stored,0,0,stored.table.row[0].mask);
    replay(&stored,110,110,stored.table.row[110].mask);
    replay(&stored,5,5,1);
    replay(&stored,22,22,16);
    for(int i=132;i<136;i++)
        replay(&stored,i,i,stored.table.row[i].mask);
    stored.table.row[5]=stored.table.row[22];
    if(adaptive)replay(&stored,22,-3,16);
    else replay(&stored,22,-1,2);
    stored.table.row[5].mask=1;
    replay(&stored,22,-1,2);
    stored.table.row[5].mask=3;
    assert(!cal_save(stored));
    FILE *f=fopen(PROFILE_PATH,"w");assert(f);
    fputs("AUX3 2 20 -30 8 20 4 0 000111223344\n",f);fclose(f);
    assert(!cal_load(&stored));
    assert(cal_save(a));
}
int main(void){
    pitch_prepare();
    // Same E4, 8 dB above the measured floor, on B fret 5 and high E open.
    for(int row=93;row<=110;row+=17){
        Calibration test={.step=CAL_SINGLE,.channel=2,.noise={-27,-27}};
        test.view.index=row;
        for(int t=0;t<35&&test.view.index==row;t++){
            int16_t data[HOP*2];
            signal_block(&test,data,t,64);
            cal_feed(&test,data,2,&profile);
        }
        assert(test.view.index==row+(row==110));
    }
    cal_start(&c);
    assert(cal_skip_chords(&c,&profile,5)==CAL_QUIET);
    for(int i=0;i<300;i++)feed(0);
    for(int i=0;i<55;i++)feed(45.4);
    assert(c.step==CAL_TUNE&&c.view.index==0&&c.view.hint==GUIDE_DETUNED);
    while(!c.view.index)feed(0);
    for(int i=0;i<40;i++)feed(41);
    assert(c.view.hint==GUIDE_DAMP);
    while(c.view.hint==GUIDE_DAMP)feed(0);
    for(int i=0;i<40;i++)feed(53);
    assert(c.view.hint==GUIDE_USED);
    while(c.step==CAL_TUNE)feed(0);
    while(c.view.hint==GUIDE_DAMP)feed(0);
    for(int i=0;i<40;i++)feed(45);
    assert(c.view.index==0&&c.view.hint==GUIDE_WRONG);
    for(int idx=0;idx<132;idx++){
        assert(c.step==CAL_SINGLE&&c.view.index==idx);
        while(c.step==CAL_SINGLE&&c.view.index==idx)feed(0);
    }
    while(c.view.hint==GUIDE_DAMP)feed(0);
    for(int i=0;i<60;i++)feed(59);
    assert(c.step==CAL_CHORD&&!c.view.index&&!profile.poly);
    Calibration skip=c;
    AuxProfile partial={0};
    assert(cal_skip_chords(&skip,&partial,5)==CAL_SAVED);
    assert(cal_save(partial)&&cal_load(&partial)&&partial.poly==5);
    for(int i=0;i<ROWS;i++)assert(partial.table.row[i].quality==(i<POSITIONS?100:0));
    while(c.view.index==0&&c.stable<6)feed(0);
    int before=c.stable;
    c.probe[c.channel-1].settle=40;
    for(int i=0;i<3;i++)feed(0);
    assert(c.stable==before&&c.misses==3);
    while(c.step==CAL_CHORD&&c.view.index<3)feed(0);
    skip=c;
    for(int i=0;i<20;i++){
        int16_t d[HOP*2];
        signal_block(&skip,d,i,0);
        cal_feed(&skip,d,2,&partial);
    }
    assert(skip.stable>0);
    assert(cal_skip_chords(&skip,&partial,4)==CAL_SAVED);
    assert(cal_save(partial)&&cal_load(&partial)&&partial.poly==4);
    assert(partial.table.row[134].quality>=50&&!partial.table.row[135].quality);
    Calibration alternate=c;
    while(c.step==CAL_CHORD)feed(0);
    AuxProfile limited={0};
    for(int t=0;t<100&&alternate.step==CAL_CHORD;t++){
        int16_t d[HOP*2];
        signal_block(&alternate,d,t,0);
        if(alternate.stable>=8){
            for(int j=0;j<HOP;j++){
                double time=6.28318530718*(t*HOP+j)/48000;
                d[2*j+1]-=3200*sin(440*exp2((59-69)/12.)*time+2.8);
            }
        }
        cal_feed(&alternate,d,2,&limited);
    }
    assert(limited.poly==4);
    assert(c.step==CAL_SAVED&&profile.channel==2&&profile.poly==5);
    for(int i=0;i<5;i++)assert(profile.bands[(picks[i]-40)%12]==i);
    assert(cal_save(profile));
    AuxProfile loaded={0};
    assert(cal_load(&loaded)&&!memcmp(&profile,&loaded,sizeof loaded));
    check_rows(loaded);
    adaptive=true;check_rows(loaded);
    loaded.poly=6;assert(!cal_save(loaded));
    assert(cal_load(&loaded)&&loaded.poly==5);
    FILE *f=fopen(PROFILE_PATH,"w");assert(f);
    fputs("AUX1 2 20 -30 8 20\n",f);fclose(f);
    assert(cal_load(&loaded)&&!loaded.poly);
    f=fopen(PROFILE_PATH,"w");assert(f);
    fputs("AUX2 2 20 -30 8 20 3 1 000000000000\n",f);fclose(f);
    assert(!cal_load(&loaded));
    puts("PASS: tuning, duplicate anchors, damp, 132 positions, brief dropout, skip all or remaining chords, incomplete and full chords, independent fret and chord replay, ambiguous fallback, AUX1/2/3");
}
