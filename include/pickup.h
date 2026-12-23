#pragma once
#include "pitch.h"
#include "calibrate.h"
enum { MIC_OFF, MIC_JACK, MIC_LINE, MIC_USB, MIC_JACK_FAIL, MIC_LINE_FAIL, MIC_USB_FAIL, MIC_OPENING, MIC_NO_LINE };
typedef struct {int mode,level,threshold; Notes notes; int left,right,channel; bool mono; int cal,progress; CalView guide;} Pickup;
void pickup_skip_chords(void);
void pickup_calibrate(void);
void pickup_start(void);
void pickup_stop(void);
void pickup_controls(bool cycle,int delta);
Pickup pickup_read(void);
