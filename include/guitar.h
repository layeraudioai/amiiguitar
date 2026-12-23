#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint8_t buttons[3];
    int x,y,rx,ry;
} GuitarFrame;

void guitar_init(void);
void guitar_tick(bool target_connected);
void guitar_stop(void);
bool guitar_read(GuitarFrame *out);
const char *guitar_status(void);
int guitar_status_index(void);
void guitar_find(void);
GuitarFrame guitar_audio(unsigned mask,bool strum);
