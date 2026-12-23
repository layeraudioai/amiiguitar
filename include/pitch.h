#pragma once
#include <stdint.h>
#include <stdbool.h>
#define HOP 480
typedef struct {
    int open_db,close_db,cut_ms,pulse_ms,channel,poly;
    unsigned char color[46];
} PitchConfig;
typedef struct {
    float history[480],dc;
    int filled,quiet,settle,unstable,stable,pulse,cooldown,level;
    uint64_t held,candidate;
    float prior;
    bool gate;
} Pitch;
typedef struct {unsigned mask;bool strum;} Notes;
PitchConfig pitch_defaults(void);
void pitch_prepare(void);
Notes pitch_step(Pitch *p,const PitchConfig *c,const int16_t *samples,int channels);
