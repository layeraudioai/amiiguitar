#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pro_protocol.h"
int main(void) {
    uint8_t addr[6]={2,1,2,3,4,5},cmd[64]={0},out[51];
    for(size_t n=0;n<10;n++)assert(!pro_reply(cmd,n,addr,out));
    cmd[9]=2;assert(pro_reply(cmd,10,addr,out));assert(out[14]==0x82 && out[18]==3);assert(!memcmp(out+20,addr,6));
    cmd[9]=3;assert(!pro_reply(cmd,10,addr,out));cmd[10]=0x30;assert(pro_reply(cmd,11,addr,out) && pro_mode==0x30);
    cmd[9]=0x10;cmd[10]=0x3d;cmd[11]=0x60;cmd[12]=cmd[13]=0;cmd[14]=18;
    assert(!pro_reply(cmd,14,addr,out));assert(pro_reply(cmd,15,addr,out));assert(out[21]==0 && out[22]==7 && out[23]==0x70);
    cmd[14]=29;assert(pro_reply(cmd,15,addr,out));cmd[14]=30;assert(!pro_reply(cmd,15,addr,out));
    uint8_t simple[13],buttons[3]={0},sticks[6]={0,8,128,0,8,128};
    pro_set_state(buttons,sticks);pro_simple_input(simple);
    assert(simple[0]==0xa1 && simple[1]==0x3f && simple[4]==8);
    for(int i=5;i<13;i+=2)assert(simple[i]==0 && simple[i+1]==0x80);
    buttons[0]=0xc8;buttons[1]=0x0c;buttons[2]=0xc6;
    pro_set_state(buttons,sticks);pro_simple_input(simple);
    assert(simple[2]==0xf2 && simple[3]==0x0c && simple[4]==1);
    uint32_t seed=1;
    for(int t=0;t<100000;t++) {
        for(size_t i=0;i<sizeof(cmd);i++){seed=seed*1664525u+1013904223u;cmd[i]=seed>>24;}
        pro_reply(cmd,t%65,addr,out);
    }
    puts("protocol bounds and replies: OK");return 0;
}
