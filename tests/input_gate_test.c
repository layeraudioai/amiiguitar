#include "input_gate.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    InputGate gate={0};
    assert(!input_gate_block(&gate,false,1,10000,0,0,0));
    assert(input_gate_block(&gate,true,1,10000,0,0,0));
    assert(input_gate_block(&gate,false,1,0,0,0,0)); /* A still held after touch exit */
    assert(input_gate_block(&gate,false,0,10000,0,0,0)); /* stick held */
    assert(input_gate_block(&gate,false,0,0,0,0,0)); /* neutral transition sample */
    assert(!input_gate_block(&gate,false,1,0,0,0,0)); /* fresh press reaches game */
    assert(input_gate_block(&gate,true,0,0,0,0,0));
    assert(input_gate_block(&gate,false,0,50,-50,20,-20));
    assert(!input_gate_block(&gate,false,0,0,0,0,0));
    puts("PASS: UI isolation, held buttons, held sticks, neutral release, fresh game input");
}
