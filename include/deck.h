#pragma once
#include "relay.h"
bool deck_load(const char *base,const char *labels);
void deck_draw(unsigned char *dst,unsigned stride,Surface view,int link,int guitar);
