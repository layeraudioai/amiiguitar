/* Protocol reference: mart1nro/joycontrol, GPL-3.0, vendor/joycontrol/LICENSE.
 * https://github.com/mart1nro/joycontrol/blob/18a09da1a04306534ff9e1df8a1a69c0192a3244/joycontrol/report.py
 * https://github.com/mart1nro/joycontrol/blob/18a09da1a04306534ff9e1df8a1a69c0192a3244/joycontrol/protocol.py
 * https://github.com/mart1nro/joycontrol/blob/18a09da1a04306534ff9e1df8a1a69c0192a3244/joycontrol/memory.py
 * C implementation for this port: bounded replies and synthetic calibration only.
 * No real controller flash, console saves, or console pairing database is read.
 */
#include <string.h>
#include "pro_protocol.h"
static uint8_t buttons[3], sticks[6] = {0, 8, 128, 0, 8, 128}, timer;
uint8_t pro_mode;
void pro_set_state(const uint8_t b[3], const uint8_t s[6]) { memcpy(buttons,b,3); memcpy(sticks,s,6); }
void pro_input(uint8_t *out, uint8_t id) {
    out[0]=0xa1; out[1]=id; out[2]=timer++; out[3]=0x80; // Pro Controller connection nibble is 0, Joy-Con is 0xE.
    // https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering/blob/master/bluetooth_hid_notes.md
    memcpy(out+4,buttons,3); memcpy(out+7,sticks,6); out[13]=0x80;
}
static uint8_t spi_byte(uint32_t addr) {
    // Factory stick calibration: +/-1792 around 2048, same as joycontrol defaults.
    static const uint8_t calibration[18]={0,7,0x70,0,8,0x80,0,7,0x70,0,8,0x80,0,7,0x70,0,7,0x70};
    if(addr>=0x603d && addr<0x604f) return calibration[addr-0x603d];
    if(addr>=0x6050 && addr<0x6062) return 0x32; // neutral dark body/buttons/grips
    if(addr==0x6012) return 3; // Pro Controller
    return 0xff;
}
bool pro_reply(const uint8_t *d, size_t n, const uint8_t address[6], uint8_t out[51]) {
    // Output report body excludes HID header and report ID: timer, rumble[8], subcmd.
    if(n<10) return false;
    uint8_t cmd=d[9]; const uint8_t *args=d+10; size_t argc=n-10;
    if((cmd==3 || cmd==0x30 || cmd==0x40 || cmd==0x48 || cmd==0x22) && argc<1) return false;
    if(cmd==0x10 && (argc<5 || args[4]>29)) return false;
    memset(out,0,51); pro_input(out,0x21); out[14]=0x80; out[15]=cmd;
    switch(cmd) {
        case 2:
            out[14]=0x82; out[16]=4; out[17]=0; out[18]=3; out[19]=2;
            memcpy(out+20,address,6); out[26]=1; out[27]=1; break;
        case 3:
            if(args[0]!=0x30 && args[0]!=0x3f) {out[14]=0;break;}
            pro_mode=args[0]; break;
        case 4:
            // Pairing handshake expects L/R held for 3s, in units of 10ms.
            out[14]=0x83; out[16]=0x2c; out[17]=1; out[18]=0x2c; out[19]=1; break;
        case 0x10: {
            uint32_t addr=(uint32_t)args[0]|((uint32_t)args[1]<<8)|((uint32_t)args[2]<<16)|((uint32_t)args[3]<<24);
            out[14]=0x90; memcpy(out+16,args,5);
            for(unsigned i=0;i<args[4];++i) out[21+i]=spi_byte(addr+i);
            break;
        }
        case 0x21: {
            // NFC/IR MCU inactive reply from joycontrol; no NFC emulation.
            static const uint8_t mcu[34]={1,0,255,0,8,0,27,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,200};
            out[14]=0xa0; memcpy(out+16,mcu,sizeof(mcu)); break;
        }
        case 1: case 8: case 0x22: case 0x30: case 0x40: case 0x41: case 0x48: break;
        default: out[14]=0; break; // NACK unknown commands, never claim implementation.
    }
    return true;
}

/* Simple reports before 0x03/0x30 negotiation, as in:
 * https://github.com/cajunpanda/bluetooth-nes-advantage/blob/2b7e26fb3ba9ee4f35db579d07ad29f6cb3dcbbf/firmware/main/bt_pro_btstack.cpp
 * send_3f_report / start_stream. Also see the report-0x3F protocol layout:
 * https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering/blob/master/bluetooth_hid_notes.md
 */
void pro_simple_input(uint8_t out[13]) {
    memset(out,0,13);out[0]=0xa1;out[1]=0x3f;
    out[2]=((buttons[0]&4)>>2)|((buttons[0]&8)>>2)|((buttons[0]&1)<<2)|((buttons[0]&2)<<2)
        |((buttons[2]&0x40)>>2)|((buttons[0]&0x40)>>1)|((buttons[2]&0x80)>>1)|(buttons[0]&0x80);
    out[3]=(buttons[1]&0x33)|((buttons[1]&4)<<1)|((buttons[1]&8)>>1);
    static const uint8_t hats[3][3]={{5,4,3},{6,8,2},{7,0,1}};
    int v=1+!!(buttons[2]&2)-!!(buttons[2]&1),h=1+!!(buttons[2]&4)-!!(buttons[2]&8);
    out[4]=hats[v][h];
    for(int i=0;i<2;i++) {
        unsigned x=sticks[i*3]|((sticks[i*3+1]&15)<<8);
        unsigned y=(sticks[i*3+1]>>4)|(sticks[i*3+2]<<4);
        int ax=32768+((int)x-2048)*32767/1792,ay=32768-((int)y-2048)*32767/1792;
        if(ax<0)ax=0;
        if(ax>65535)ax=65535;
        if(ay<0)ay=0;
        if(ay>65535)ay=65535;
        out[5+i*4]=ax;out[6+i*4]=ax>>8;out[7+i*4]=ay;out[8+i*4]=ay>>8;
    }
}
