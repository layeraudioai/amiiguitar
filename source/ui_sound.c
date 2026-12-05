/* Procedural Nintendo 2010s (Wii U / 3DS) UI synthesizer over SDL2 Audio.
 * Zero external audio assets required; polyphonic, soft-envelope glass/marimba tones.
 */
#include "ui_sound.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define AUDIO_RATE 44100
#define MAX_VOICES 12
#define TWO_PI 6.28318530718f

typedef struct {
    bool active;
    float freq0;
    float freq1;
    float phase;
    float phase2;
    float amp;
    float time;
    float delay;
    float duration;
    float attack;
    float harmonic; /* 2nd/3rd overtone warmth (marimba/glass) */
    float noise;    /* airy swoosh component */
} Voice;

static SDL_AudioDeviceID audio_dev;
static Voice voices[MAX_VOICES];
static bool muted;
static uint32_t move_step;
static uint32_t rng_state = 0x12345678u;

static float fast_noise(void) {
    rng_state = rng_state * 1664525u + 1013904223u;
    return ((int32_t)(rng_state >> 9) / 4194304.0f) - 1.0f;
}

static void audio_callback(void *userdata, Uint8 *stream, int len) {
    (void)userdata;
    int16_t *out = (int16_t *)stream;
    int samples = len / (int)sizeof(int16_t);
    const float dt = 1.0f / (float)AUDIO_RATE;

    for (int i = 0; i < samples; i++) {
        float mix = 0.0f;
        for (int v = 0; v < MAX_VOICES; v++) {
            Voice *vc = &voices[v];
            if (!vc->active) continue;
            if (vc->delay > 0.0f) {
                vc->delay -= dt;
                continue;
            }
            float t = vc->time;
            if (t >= vc->duration) {
                vc->active = false;
                continue;
            }
            float u = t / vc->duration;
            /* Smooth exponential decay with soft attack */
            float env = (t < vc->attack) ? (t / vc->attack) : expf(-4.6f * (t - vc->attack) / (vc->duration - vc->attack + 0.001f));
            env *= (1.0f - u * u * u); /* clean tail to zero */

            float freq = vc->freq0 + (vc->freq1 - vc->freq0) * u;
            vc->phase += TWO_PI * freq * dt;
            if (vc->phase > TWO_PI) vc->phase -= TWO_PI;
            vc->phase2 += TWO_PI * freq * 2.0f * dt;
            if (vc->phase2 > TWO_PI) vc->phase2 -= TWO_PI;

            float tone = sinf(vc->phase) + vc->harmonic * sinf(vc->phase2) * expf(-7.0f * u);
            if (vc->noise > 0.0f) {
                /* Band-shaped airy breath */
                tone = tone * (1.0f - vc->noise) + fast_noise() * vc->noise * sinf(3.14159265f * u);
            }
            mix += tone * env * vc->amp;
            vc->time += dt;
        }
        /* Soft tanh limiter so chords never clip */
        if (mix > 1.0f || mix < -1.0f) mix = tanhf(mix);
        out[i] = (int16_t)(mix * 24000.0f);
    }
}

static void spawn_voice(float freq0, float freq1, float amp, float delay, float duration, float attack, float harmonic, float noise) {
    for (int i = 0; i < MAX_VOICES; i++) {
        if (!voices[i].active) {
            voices[i] = (Voice){
                .active = true,
                .freq0 = freq0,
                .freq1 = freq1,
                .phase = 0.0f,
                .phase2 = 0.0f,
                .amp = amp,
                .time = 0.0f,
                .delay = delay,
                .duration = duration,
                .attack = attack,
                .harmonic = harmonic,
                .noise = noise
            };
            return;
        }
    }
}

void ui_sound_init(void) {
#ifdef UI_PREVIEW
    /* Avoid opening host audio device during headless screenshot tests */
    return;
#endif
    if (audio_dev) return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) return;
    SDL_AudioSpec want = {0}, have = {0};
    want.freq = AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (audio_dev) SDL_PauseAudioDevice(audio_dev, 0);
}

void ui_sound_exit(void) {
    if (audio_dev) {
        SDL_CloseAudioDevice(audio_dev);
        audio_dev = 0;
    }
    memset(voices, 0, sizeof(voices));
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void ui_sound_set_muted(bool value) {
    muted = value;
}

bool ui_sound_is_muted(void) {
    return muted;
}

void ui_sound_play(UiSoundEffect sfx) {
    if (muted || !audio_dev) return;
    SDL_LockAudioDevice(audio_dev);
    switch (sfx) {
        case UI_SFX_MOVE: {
            /* Nintendo 3DS/Wii U subtle pitch-stepped ceramic marimba click */
            static const float pitches[4] = { 659.25f, 698.46f, 739.99f, 698.46f };
            float f = pitches[move_step++ & 3u];
            spawn_voice(f * 0.92f, f * 1.06f, 0.22f, 0.0f, 0.055f, 0.003f, 0.25f, 0.05f);
            break;
        }
        case UI_SFX_SELECT:
            /* Bright Wii U two-note aqua chime (C6 -> G6) */
            spawn_voice(1046.5f, 1046.5f, 0.26f, 0.00f, 0.13f, 0.004f, 0.30f, 0.0f);
            spawn_voice(1567.98f, 1567.98f, 0.24f, 0.045f, 0.19f, 0.005f, 0.25f, 0.0f);
            break;
        case UI_SFX_BACK:
            /* Soft rounded descending pop (G5 -> D5) */
            spawn_voice(783.99f, 587.33f, 0.24f, 0.0f, 0.11f, 0.004f, 0.15f, 0.0f);
            break;
        case UI_SFX_MODE:
            /* Airy glass swoosh + gentle bell */
            spawn_voice(320.0f, 920.0f, 0.14f, 0.0f, 0.16f, 0.02f, 0.10f, 0.45f);
            spawn_voice(880.0f, 1174.66f, 0.18f, 0.03f, 0.16f, 0.006f, 0.25f, 0.0f);
            break;
        case UI_SFX_FAVORITE:
            /* Playful 3DS star sparkle (E6 -> B6) */
            spawn_voice(1318.51f, 1318.51f, 0.22f, 0.00f, 0.14f, 0.003f, 0.35f, 0.0f);
            spawn_voice(1975.53f, 1975.53f, 0.20f, 0.055f, 0.22f, 0.004f, 0.30f, 0.0f);
            break;
        case UI_SFX_APPLY:
            /* NFC resonance shimmer: rising glass chord (C5 -> E5 -> G5 -> C6) */
            spawn_voice(523.25f, 523.25f, 0.22f, 0.00f, 0.28f, 0.008f, 0.30f, 0.0f);
            spawn_voice(659.25f, 659.25f, 0.20f, 0.05f, 0.28f, 0.008f, 0.30f, 0.0f);
            spawn_voice(783.99f, 783.99f, 0.20f, 0.10f, 0.32f, 0.008f, 0.35f, 0.0f);
            spawn_voice(1046.5f, 1060.0f, 0.24f, 0.16f, 0.42f, 0.010f, 0.40f, 0.08f);
            break;
        case UI_SFX_TRANSFERRED:
            /* Triumphant Nintendo delivery sparkle (G5 -> B5 -> D6 -> G6!) */
            spawn_voice(783.99f, 783.99f, 0.24f, 0.00f, 0.24f, 0.004f, 0.30f, 0.0f);
            spawn_voice(987.77f, 987.77f, 0.24f, 0.055f, 0.26f, 0.004f, 0.30f, 0.0f);
            spawn_voice(1174.66f, 1174.66f, 0.26f, 0.11f, 0.34f, 0.004f, 0.35f, 0.0f);
            spawn_voice(1567.98f, 1567.98f, 0.30f, 0.17f, 0.55f, 0.005f, 0.40f, 0.0f);
            spawn_voice(2093.00f, 2093.00f, 0.14f, 0.21f, 0.45f, 0.008f, 0.20f, 0.0f);
            break;
        case UI_SFX_ERROR:
            spawn_voice(311.13f, 277.18f, 0.24f, 0.00f, 0.10f, 0.004f, 0.15f, 0.0f);
            spawn_voice(277.18f, 246.94f, 0.22f, 0.09f, 0.13f, 0.004f, 0.15f, 0.0f);
            break;
    }
    SDL_UnlockAudioDevice(audio_dev);
}
