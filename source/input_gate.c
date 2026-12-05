#include "input_gate.h"
#include <stdlib.h>
bool input_gate_block(InputGate *gate,bool browsing,uint64_t buttons,int lx,int ly,int rx,int ry) {
    if(browsing){gate->waiting_for_release=true;return true;}
    if(!gate->waiting_for_release)return false;
    /* A small center tolerance absorbs physical stick noise. */
    if(!buttons && abs(lx)<5000 && abs(ly)<5000 && abs(rx)<5000 && abs(ry)<5000)
        gate->waiting_for_release=false;
    return true; /* Resume only on the next sample after neutral input. */
}
