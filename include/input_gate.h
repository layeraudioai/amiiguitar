#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct { bool waiting_for_release; } InputGate;
/* UI selection and its held inputs must never leak into the remote game. */
bool input_gate_block(InputGate *gate,bool browsing,uint64_t buttons,int lx,int ly,int rx,int ry);
