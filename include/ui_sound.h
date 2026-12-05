#pragma once
#include <stdbool.h>

typedef enum {
    UI_SFX_MOVE = 0,     /* Soft ceramic 3DS/Wii U cursor tick */
    UI_SFX_SELECT,       /* Crisp aqua two-note confirm chime */
    UI_SFX_BACK,         /* Gentle low rounded pop */
    UI_SFX_MODE,         /* Airy swoosh on mode / screen switch */
    UI_SFX_FAVORITE,     /* Sparkly star ding */
    UI_SFX_APPLY,        /* Ascending NFC charge shimmer */
    UI_SFX_TRANSFERRED,  /* Triumphant Wii U / 3DS delivery arpeggio */
    UI_SFX_ERROR         /* Soft double low woodblock */
} UiSoundEffect;

void ui_sound_init(void);
void ui_sound_exit(void);
void ui_sound_play(UiSoundEffect sfx);
void ui_sound_set_muted(bool muted);
bool ui_sound_is_muted(void);
