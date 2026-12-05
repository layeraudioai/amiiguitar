/* Tiny mailbox only: no graphics, storage, IPC, or Bluetooth under this lock. */
#include "input_bus.h"
#include <stdatomic.h>
static atomic_flag lock=ATOMIC_FLAG_INIT;
static atomic_bool menu;
static atomic_uint pulse;
static UiInput pending;
static bool last_published_touch;
static void acquire(void){while(atomic_flag_test_and_set_explicit(&lock,memory_order_acquire)){} }
static void release(void){atomic_flag_clear_explicit(&lock,memory_order_release);}
void input_bus_publish(UiInput input) {
    acquire();
    bool prev_down = pending.touch_down;
    bool prev_up = pending.touch_up;
    int prev_dx = pending.down_x, prev_dy = pending.down_y;
    int prev_ux = pending.up_x, prev_uy = pending.up_y;
    input.down |= pending.down;
    bool edge_down = input.touched && !last_published_touch;
    bool edge_up = !input.touched && last_published_touch;
    last_published_touch = input.touched;
    pending = input;
    pending.touch_down = prev_down || edge_down;
    if (edge_down) { pending.down_x = input.tx; pending.down_y = input.ty; }
    else if (prev_down) { pending.down_x = prev_dx; pending.down_y = prev_dy; }
    pending.touch_up = prev_up || edge_up;
    if (edge_up) { pending.up_x = input.tx; pending.up_y = input.ty; }
    else if (prev_up) { pending.up_x = prev_ux; pending.up_y = prev_uy; }
    release();
}
UiInput input_bus_take(void) {
    acquire();
    UiInput result = pending;
    pending.down = 0;
    pending.touch_down = false;
    pending.touch_up = false;
    release();
    return result;
}
bool input_bus_menu(void){return atomic_load(&menu);}
void input_bus_set_menu(bool value){atomic_store(&menu,value);}
void input_bus_toggle_menu(void){bool old=atomic_load(&menu);while(!atomic_compare_exchange_weak(&menu,&old,!old)){} }
void input_bus_pulse(uint8_t value){atomic_fetch_or(&pulse,value);}
uint8_t input_bus_take_pulse(void){return atomic_exchange(&pulse,0);}
