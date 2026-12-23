#pragma once
#include "pitch.h"
enum {CAL_IDLE,CAL_WAIT,CAL_QUIET,CAL_TUNE,CAL_SINGLE,CAL_CHORD,CAL_SAVED,
      CAL_SILENT,CAL_NOISY,CAL_CLIP,CAL_FILE,CAL_CANCEL,CAL_DEVICE,CAL_COUNT};
enum {GUIDE_LISTEN,GUIDE_HOLD,GUIDE_DAMP,GUIDE_WRONG,GUIDE_DETUNED,GUIDE_USED,GUIDE_HOT,GUIDE_RETRY};
typedef struct {
    int channel,gain,threshold,hyst,cut,poly,response;
    unsigned char bands[12];
    VoiceTable table;
} AuxProfile;
typedef struct {
    int index,heard,cents,hint,poly;
    int peak_hz,hz,snr;
    char layout[13];
} CalView;
typedef struct {
    int step,frame,progress,channel,stable,quiet,sum,last,weak,noise[2];
    CalView view;
    VoiceTable learned;
    Signature sum_features;
    Pitch probe[2];
    unsigned hist[2][101];
    int misses;
    int anchor[5],hits[5],exact[3][4],score[3];
} Calibration;
int cal_skip_chords(Calibration *c,AuxProfile *out,int poly);
void cal_start(Calibration *c);
int cal_feed(Calibration *c,const int16_t *pcm,int channels,AuxProfile *out);
bool cal_load(AuxProfile *out);
bool cal_save(AuxProfile profile);
