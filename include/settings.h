#pragma once
#include "guitar_decode.h"
#include "calibrate.h"
enum { PAGES=12, LINES=6 };
typedef struct {
    FretMap map;
    PitchConfig audio;
    int gain,hyst,retry,enabled,mode,startup;
    char device[4][256];
    GuitarMap guitar;
    int lead,hold,late,expiry,baud,sync_mode;
    bool calibrated;
    AuxProfile aux;
} Preferences;
typedef struct {
    bool board,chord;
    Fingering shape;
    uint8_t cells[132],output;
    int total,current,voices;
    bool open;
    int page,editing;
    char label[LINES][42],value[LINES][48],help[85],entry[52];
} MenuView;
typedef struct {
    Preferences base,draft;
    MenuView view;
    int row,auxband;
    char input[256];
    bool down;
    uint32_t repeat;
} Editor;
extern const uint8_t palette[31];
extern const char *const menu_pages[PAGES];
extern const char menu_chars[];
void settings_begin(Editor *e);
bool settings_save(Editor *e);
enum { MENU_WAIT,MENU_CANCEL,MENU_SAVED };
int settings_touch(Editor *e,int x,int y,bool down,uint32_t now);
void pickup_export(Preferences *p);
void pickup_reload(int mode);
void guitar_export(Preferences *p);
void guitar_reload(void);
