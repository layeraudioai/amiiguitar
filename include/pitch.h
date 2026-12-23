#pragma once
#include <stdint.h>
#include <stdbool.h>
#define HOP 480
#define POSITIONS 132
#define SHAPES 4
#define ROWS (POSITIONS+SHAPES)
static const int open_notes[6]={40,45,50,55,59,64};
static const int chords[SHAPES][5]={{59,64},{55,59,64},{50,55,59,64},{40,48,50,55,59}};
typedef struct {
    int cents[5],weight[5],level,quality,mask;
} Signature;
typedef struct {
    bool ready;
    Signature row[ROWS];
} VoiceTable;

typedef struct {
    int open_db,close_db,cut_ms,pulse_ms,channel,poly;
    unsigned char color[46];
    int response;
    const VoiceTable *table;
} PitchConfig;
typedef struct {
    float history[480],dc;
    int filled,quiet,settle,unstable,stable,pulse,cooldown,level;
    uint64_t held,candidate;
    float prior;
    float peak_hz,root_hz;
    int matched;
    unsigned mapped;
    bool gate;
} Pitch;
typedef struct {unsigned mask;bool strum;int match;} Notes;
PitchConfig pitch_defaults(void);
void pitch_prepare(void);
uint64_t pitch_detect(const Pitch *p,int poly,int response);
Notes pitch_step(Pitch *p,const PitchConfig *c,const int16_t *samples,int channels);

int pitch_cents(const Pitch *p,int midi);
void fingerprint(const Pitch *p,int row,Signature *s);
uint64_t row_notes(int row);
int match_voice(const Pitch *p,const VoiceTable *table,uint64_t notes);
