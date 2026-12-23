#pragma once
#include "pitch.h"
enum { MIC_OFF, MIC_JACK, MIC_LINE, MIC_USB, MIC_JACK_FAIL, MIC_LINE_FAIL, MIC_USB_FAIL, MIC_OPENING };
typedef struct {int mode,level,threshold; Notes notes;} Pickup;
void pickup_start(void);
void pickup_stop(void);
void pickup_controls(bool cycle,int delta);
Pickup pickup_read(void);
