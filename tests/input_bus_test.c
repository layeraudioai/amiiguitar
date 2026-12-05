#define _POSIX_C_SOURCE 200809L
#include "input_bus.h"
#include <pthread.h>
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
#include <time.h>
static atomic_bool done;
static atomic_uint progress;
static void *producer(void *unused) {
    (void)unused;
    for(int i=1;i<=200000;i++) {
        input_bus_publish((UiInput){.down=1,.held=i,.lx=i,.ly=-i,.rx=i,.ry=-i,.tx=i,.ty=-i});
        atomic_store(&progress,i);
    }
    atomic_store(&done,true);return NULL;
}
int main(void) {
    input_bus_set_menu(false);input_bus_toggle_menu();assert(input_bus_menu());input_bus_toggle_menu();assert(!input_bus_menu());
    input_bus_pulse(0x10);input_bus_pulse(0x20);assert(input_bus_take_pulse()==0x30);assert(!input_bus_take_pulse());
    pthread_t thread;assert(!pthread_create(&thread,NULL,producer,NULL));
    /* A blocked UI consumer must not stall publication by the input worker. */
    struct timespec delay={.tv_nsec=50000000};nanosleep(&delay,NULL);assert(atomic_load(&progress)>100);
    do {
        UiInput value=input_bus_take();assert((uint64_t)value.lx==value.held && value.ly==-value.lx && value.rx==value.lx && value.ry==value.ly && value.tx==value.lx);
    } while(!atomic_load(&done));
    pthread_join(thread,NULL);puts("PASS: input thread progresses while UI sleeps; atomic snapshots and one-shot pulses");
}
