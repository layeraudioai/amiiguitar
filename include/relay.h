#pragma once
#include "guitar_decode.h"
#include "pickup.h"
#include "settings.h"
typedef struct {unsigned id; int x,y;} Contact;
typedef struct {unsigned owner[2];bool held[2];} Gesture;
enum { HOME_KEY=12, CAP_KEY, EXIT_KEY=24, SCAN_KEY, MIC_KEY, SOFT_KEY, HARD_KEY, CAL_KEY };
typedef struct {int key,x,y,w,h;} Button;
enum { SKIP_X=755, SKIP_Y=222, SKIP_W=167, SKIP_H=54 };
bool skip_touch(const Contact *points,int count);
extern const Button layout[];
extern const int button_count;
typedef struct {GuitarFrame pad; unsigned local; Pickup audio; MenuView menu; char pairing[32];} Surface;
Surface touchscreen(Gesture *state,const Contact *points,int count);
GuitarFrame combine(GuitarFrame hand,GuitarFrame guitar,GuitarFrame touch);
static inline unsigned bits(GuitarFrame g){
    return g.buttons[0]|(g.buttons[1]<<8)|(g.buttons[2]<<16);
}
