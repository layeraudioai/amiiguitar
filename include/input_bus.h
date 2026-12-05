#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint64_t down, held;
    int lx, ly, rx, ry;
    int tx, ty;
    bool touched;
    bool touch_down, touch_up;
    int down_x, down_y, up_x, up_y;
    float gx, gy;
} UiInput;
void input_bus_publish(UiInput input);
UiInput input_bus_take(void);
bool input_bus_menu(void);
void input_bus_set_menu(bool menu);
void input_bus_toggle_menu(void);
void input_bus_pulse(uint8_t buttons);
uint8_t input_bus_take_pulse(void);
