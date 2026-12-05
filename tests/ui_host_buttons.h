#pragma once
/* Host-only input values for testing the same UI without a Switch or Bluetooth. */
enum {
    HidNpadButton_A=1, HidNpadButton_B=2, HidNpadButton_X=4,
    HidNpadButton_Y=8, HidNpadButton_L=64, HidNpadButton_R=128,
    HidNpadButton_ZL=256, HidNpadButton_ZR=512,
    HidNpadButton_Plus=1024, HidNpadButton_Minus=2048,
    HidNpadButton_Left=4096, HidNpadButton_Up=8192, HidNpadButton_Right=16384, HidNpadButton_Down=32768
};
