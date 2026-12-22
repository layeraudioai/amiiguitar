/* amiiguitar UI — Nintendo 2010s (Wii U / 3DS) + Liquid Glass (Light & Dark themes).
 * Catalog/art: https://github.com/N3evin/AmiiboAPI
 * SDL backend: https://github.com/devkitPro/SDL
 *
 * UX philosophy:
 * - Always opens directly into the live Amiibo Library (no useless static gamepad splash).
 * - By default, physical buttons/sticks control the connected console while the touchscreen
 *   lets you browse, search, filter by game, and tap any amiibo directly into the game
 *   without interrupting gameplay or reconnecting Bluetooth.
 * - Capture (or the top-right controller pill) toggles physical-button navigation for the library.
 * - Moon button physically turns off the LCD backlight (via lbl) for zero distraction; any tap
 *   or Capture wakes it immediately.
 */
#ifdef __SWITCH__
#include <switch.h>
#include "guitar.h"
#define UI_ASSETS "romfs:"
#define UI_CUSTOM "sdmc:/switch/amiiguitar/amiibo"
#define UI_FAVORITES "sdmc:/switch/amiiguitar/favorites.txt"
#define UI_THEME_FILE "sdmc:/switch/amiiguitar/theme.txt"
#define UI_WELCOME_FILE "sdmc:/switch/amiiguitar/welcome_seen"
#else
#include "ui_host_buttons.h"
#define UI_ASSETS "assets"
#define UI_CUSTOM "tests/ui-custom-library"
#define UI_FAVORITES "tests/ui-custom-library/favorites.txt"
#define UI_THEME_FILE "tests/ui-custom-library/theme.txt"
#define UI_WELCOME_FILE "tests/ui-custom-library/welcome_seen"
#endif

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <sys/stat.h>

#include "amiibo_gen.h"
#include "amiibo_library.h"
#include "controller_ui.h"
#include "input_bus.h"
#include "nfc_access.h"
#include "nfc_dumper.h"
#include "nfc_mcu.h"
#include "ui_sound.h"
#include "app_updater.h"

#define SCREEN_W 1280
#define SCREEN_H 720
#define GRID_COLS 3
#define GRID_ROWS 2
#define GRID_PAGE (GRID_COLS * GRID_ROWS)
#define GAME_MODAL_COLS 4
#define GAME_MODAL_ROWS 2
#define GAME_MODAL_PAGE (GAME_MODAL_COLS * GAME_MODAL_ROWS)
#define PIC_CACHE 28
#define COVER_CACHE 24
#define LABEL_CACHE 140
#define PI_F 3.14159265f

typedef struct {
    SDL_Color ink;
    SDL_Color muted;
    SDL_Color aqua;
    SDL_Color aqua_deep;
    SDL_Color mint;
    SDL_Color amber;
    SDL_Color gold;
    SDL_Color coral;
    SDL_Color card_body;
    SDL_Color card_focus;
    SDL_Color card_rim;
    SDL_Color card_shadow;
    SDL_Color card_gloss;
    SDL_Color separator;
    SDL_Color modal_dim;
    SDL_Color row_sel;
    SDL_Color row_cur;
    SDL_Color badge_bg;
    SDL_Color icon_cutout;
} ThemePalette;

static const ThemePalette THEME_LIGHT = {
    .ink         = { 34,  48,  64,  255 },
    .muted       = { 104, 122, 142, 255 },
    .aqua        = { 0,   174, 232, 255 },
    .aqua_deep   = { 0,   136, 200, 255 },
    .mint        = { 36,  194, 128, 255 },
    .amber       = { 240, 166, 40,  255 },
    .gold        = { 246, 182, 34,  255 },
    .coral       = { 232, 82,  98,  255 },
    .card_body   = { 255, 255, 255, 224 },
    .card_focus  = { 244, 251, 255, 246 },
    .card_rim    = { 192, 212, 230, 215 },
    .card_shadow = { 68,  100, 130, 28  },
    .card_gloss  = { 255, 255, 255, 96  },
    .separator   = { 190, 210, 228, 185 },
    .modal_dim   = { 20,  38,  60,  112 },
    .row_sel     = { 214, 242, 255, 255 },
    .row_cur     = { 236, 246, 254, 255 },
    .badge_bg    = { 224, 238, 248, 255 },
    .icon_cutout = { 250, 253, 255, 255 },
};

static const ThemePalette THEME_DARK = {
    .ink         = { 234, 244, 255, 255 },
    .muted       = { 142, 164, 188, 255 },
    .aqua        = { 18,  192, 248, 255 },
    .aqua_deep   = { 86,  218, 255, 255 },
    .mint        = { 52,  216, 148, 255 },
    .amber       = { 248, 184, 62,  255 },
    .gold        = { 252, 198, 60,  255 },
    .coral       = { 246, 102, 118, 255 },
    .card_body   = { 26,  38,  54,  218 },
    .card_focus  = { 32,  50,  72,  240 },
    .card_rim    = { 104, 146, 184, 115 },
    .card_shadow = { 4,   10,  18,  120 },
    .card_gloss  = { 255, 255, 255, 24  },
    .separator   = { 82,  112, 144, 120 },
    .modal_dim   = { 4,   10,  18,  175 },
    .row_sel     = { 24,  74,  106, 240 },
    .row_cur     = { 34,  52,  74,  220 },
    .badge_bg    = { 42,  62,  86,  255 },
    .icon_cutout = { 28,  42,  60,  255 },
};

static const SDL_Color COL_WHITE = { 255, 255, 255, 255 };

static SDL_Window *window;
static SDL_Renderer *renderer;
static TTF_Font *f_tiny, *f_small, *f_normal, *f_large;
static SDL_Texture *bg_light, *bg_dark, *shadow_tex, *glow_tex, *ring_tex, *sheen_tex;
enum {
    IC_SEARCH = 0, IC_RELOAD, IC_SOUND_ON, IC_SOUND_OFF, IC_MOON, IC_SUN,
    IC_SCREEN_OFF, IC_HOME, IC_GAMEPAD, IC_STAR, IC_CHECK, IC_GRID, IC_COUNT
};
static SDL_Texture *icons[IC_COUNT];

static bool dark_mode, english_ui;
static atomic_bool remote_home_held;
static bool remote_video_req;
static bool quit_flag, dirty = true, has_drawn, button_nav, game_picker, screen_off, welcome_open, restart_open;
static bool was_touch, load_used, had_active_anim;
static bool pending_edge_down, pending_edge_up;
static int edge_down_x, edge_down_y, edge_up_x, edge_up_y;
static int press_x, press_y;

static unsigned visible[AMIIBO_MAX], visible_count, selected;
static unsigned game_counts[AMIIBO_GAME_MAX];
static int filtered_games[AMIIBO_GAME_MAX + 1]; /* -1 = All Games, >=0 = game index */
static int filtered_game_count;
static int selected_game = -1, picker_pos = 0;
static unsigned tab_mode;      /* 0 = All A-Z, 1 = Favorites, 2 = Recent */
static char search_query[64];
static char game_search_query[64];

static int nav_x, nav_y;
static uint32_t last_draw, last_nav, home_until, selection_changed_at;

/* Gyro + stick smooth parallax */
static float gyro_tx, gyro_ty, stick_tx, stick_ty;
static float para_x, para_y;

/* WOW transfer beam state */
static bool transfer_active, transfer_absorbed;
static int transfer_index = -1;
static uint32_t transfer_start_at, transfer_done_at;
static unsigned observed_reads;
static bool toast_active;
static uint32_t toast_at;
static char toast_text[160];

static bool nfc_dump_reading;
static int nfc_dump_progress;
static uint32_t nfc_dump_started_at;

/* Caches */
static struct { SDL_Texture *tex; int index; uint32_t used; bool occupied; } pictures[PIC_CACHE];
static struct { SDL_Texture *tex; int game;  uint32_t used; bool occupied; } covers[COVER_CACHE];
static struct { SDL_Texture *tex; TTF_Font *font; char value[256]; int w, h; uint32_t used; } labels[LABEL_CACHE];

static const ThemePalette *T(void) { return dark_mode ? &THEME_DARK : &THEME_LIGHT; }
static const char *L(const char *ru, const char *en) { return english_ui ? en : ru; }

static const char *series_text(const AmiiboEntry *entry) {
    return entry->series[0] ? entry->series : L("Добавленные", "Added");
}

/* --- Helpers --- */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float ease_out_cubic(float t) { t = clampf(t, 0.0f, 1.0f); float inv = 1.0f - t; return 1.0f - inv * inv * inv; }
static float ease_in_cubic(float t) { t = clampf(t, 0.0f, 1.0f); return t * t * t; }
static float ease_out_back(float t) {
    t = clampf(t, 0.0f, 1.0f);
    const float c1 = 1.70158f, c3 = c1 + 1.0f;
    float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

static bool contains_ci(const char *haystack, const char *needle) {
    if (!needle || !*needle) return true;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return true;
    }
    return false;
}

static bool hit(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

/* UTF-8 safe ellipsis truncation so labels never look squished */
static void truncate_utf8(TTF_Font *font, const char *src, int max_w, char *out, size_t out_sz) {
    if (!font || !src || out_sz < 5) { if (out_sz) out[0] = 0; return; }
    int w = 0, h = 0;
    if (max_w <= 0 || TTF_SizeUTF8(font, src, &w, &h) != 0 || w <= max_w) {
        snprintf(out, out_sz, "%s", src);
        return;
    }
    size_t len = strlen(src);
    if (len >= out_sz - 4) len = out_sz - 5;
    memcpy(out, src, len);
    out[len] = 0;
    while (len > 0) {
        /* Step back to a UTF-8 codepoint boundary */
        do { len--; } while (len > 0 && (((unsigned char)out[len] & 0xC0) == 0x80));
        out[len] = 0;
        char candidate[256];
        snprintf(candidate, sizeof(candidate), "%s...", out);
        if (TTF_SizeUTF8(font, candidate, &w, &h) == 0 && w <= max_w) {
            snprintf(out, out_sz, "%s", candidate);
            return;
        }
    }
    snprintf(out, out_sz, "...");
}

/* --- Drawing primitives --- */
static void draw_text_ex(TTF_Font *font, const char *s, int x, int y, SDL_Color color, int align, int max_w, bool vcenter) {
    if (!font || !s || !*s) return;
    char display[256];
    truncate_utf8(font, s, max_w, display, sizeof(display));

    unsigned slot = 0;
    uint32_t oldest = UINT32_MAX;
    for (unsigned i = 0; i < LABEL_CACHE; i++) {
        if (labels[i].tex && labels[i].font == font && !strcmp(labels[i].value, display)) {
            slot = i;
            goto found;
        }
        if (!labels[i].tex) { slot = i; oldest = 0; }
        else if (oldest && labels[i].used < oldest) { oldest = labels[i].used; slot = i; }
    }
    if (labels[slot].tex) { SDL_DestroyTexture(labels[slot].tex); labels[slot].tex = NULL; }
    SDL_Surface *surf = TTF_RenderUTF8_Blended(font, display, COL_WHITE);
    if (!surf) return;
    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surf);
    int sw = surf->w, sh = surf->h;
    SDL_FreeSurface(surf);
    if (!tex) return;
    labels[slot].tex = tex;
    labels[slot].font = font;
    snprintf(labels[slot].value, sizeof(labels[slot].value), "%s", display);
    labels[slot].w = sw;
    labels[slot].h = sh;
found:
    if (!labels[slot].tex) return;
    labels[slot].used = SDL_GetTicks();
    int w = labels[slot].w, h = labels[slot].h;
    if (max_w > 0 && w > max_w) { h = h * max_w / w; w = max_w; }
    int dx = align == 1 ? x - w / 2 : align == 2 ? x - w : x;
    int dy = vcenter ? (y - h / 2) : y;
    SDL_Rect dst = { dx, dy, w, h };
    SDL_SetTextureColorMod(labels[slot].tex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(labels[slot].tex, color.a);
    SDL_RenderCopy(renderer, labels[slot].tex, NULL, &dst);
}

static void draw_text_mid(TTF_Font *font, const char *s, int x, int cy, SDL_Color color, int align, int max_w) {
    draw_text_ex(font, s, x, cy, color, align, max_w, true);
}

static void draw_line(int x0, int y0, int x1, int y1, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_RenderDrawLine(renderer, x0, y0, x1, y1);
}

static void fill_rounded(int x, int y, int w, int h, int r, SDL_Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    if (r <= 0) {
        SDL_Rect rect = { x, y, w, h };
        SDL_RenderFillRect(renderer, &rect);
        return;
    }
    if (h > 2 * r) {
        SDL_Rect mid = { x, y + r, w, h - 2 * r };
        SDL_RenderFillRect(renderer, &mid);
    }
    for (int row = 0; row < r; row++) {
        float dy = (float)r - (float)row - 0.5f;
        int inset = (int)floorf((float)r - sqrtf(fmaxf(0.0f, (float)(r * r) - dy * dy)) + 0.5f);
        int x0 = x + inset, x1 = x + w - inset - 1;
        if (x1 >= x0) {
            SDL_RenderDrawLine(renderer, x0, y + row, x1, y + row);
            SDL_RenderDrawLine(renderer, x0, y + h - 1 - row, x1, y + h - 1 - row);
        }
    }
}

/* Liquid Glass + Wii U ceramic card (clean matte glass; specular sheen reserved exclusively for the 3D acrylic block!) */
static void draw_glass_card(int x, int y, int w, int h, int r, bool focused, bool accent, float sheen_shift) {
    (void)sheen_shift;
    const ThemePalette *p = T();
    SDL_Color sh1 = p->card_shadow;
    if (focused) sh1.a = (uint8_t)(sh1.a + 24 > 255 ? 255 : sh1.a + 24);
    fill_rounded(x, y + 6, w, h, r, sh1);
    SDL_Color sh2 = p->card_shadow;
    sh2.a = (uint8_t)(sh2.a * 2 / 3);
    fill_rounded(x, y + 3, w, h, r, sh2);

    if (focused) {
        float pulse = 0.5f + 0.5f * sinf(SDL_GetTicks() * 0.0065f);
        fill_rounded(x - 4, y - 4, w + 8, h + 8, r + 4,
                     (SDL_Color){ p->aqua.r, p->aqua.g, p->aqua.b, (uint8_t)(82 + 58 * pulse) });
        fill_rounded(x - 2, y - 2, w + 4, h + 4, r + 2, p->aqua);
    } else if (accent) {
        fill_rounded(x - 1, y - 1, w + 2, h + 2, r + 1, p->aqua);
    } else {
        fill_rounded(x - 1, y - 1, w + 2, h + 2, r + 1, p->card_rim);
    }

    SDL_Color body = accent ? p->aqua : focused ? p->card_focus : p->card_body;
    fill_rounded(x, y, w, h, r, body);

    /* Subtle top ceramic gloss band */
    int gloss_h = h * 34 / 100;
    if (gloss_h > 6) {
        SDL_Color gloss = accent ? (SDL_Color){ 255, 255, 255, 38 } : p->card_gloss;
        fill_rounded(x + 2, y + 2, w - 4, gloss_h, r > 2 ? r - 2 : 0, gloss);
    }
}

/* --- Crisp 4x-Supersampled Icon Renderer --- */
static void draw_icon(int id, int cx, int cy, int size, SDL_Color c) {
    if (id < 0 || id >= IC_COUNT || !icons[id]) return;
    SDL_FRect dst = { (float)cx - (float)size * 0.5f, (float)cy - (float)size * 0.5f, (float)size, (float)size };
    SDL_SetTextureColorMod(icons[id], c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(icons[id], c.a);
    SDL_RenderCopyF(renderer, icons[id], NULL, &dst);
}

static void draw_star(int cx, int cy, int r, SDL_Color c) { draw_icon(IC_STAR, cx, cy, r * 2 + 2, c); }

static void draw_chevron(int cx, int cy, int dir, SDL_Color c) {
    if (dir == 2) {
        for (int t = 0; t < 2; t++) {
            draw_line(cx - 5, cy - 2 + t, cx, cy + 3 + t, c);
            draw_line(cx, cy + 3 + t, cx + 5, cy - 2 + t, c);
        }
    } else {
        for (int t = -1; t <= 1; t++) {
            draw_line(cx - dir * 3 + t, cy - 5, cx + dir * 3 + t, cy, c);
            draw_line(cx + dir * 3 + t, cy, cx - dir * 3 + t, cy + 5, c);
        }
    }
}

static void draw_check(int cx, int cy, SDL_Color c) { draw_icon(IC_CHECK, cx, cy, 16, c); }

static void draw_cross(int cx, int cy, int r, SDL_Color c) {
    for (int t = -1; t <= 0; t++) {
        draw_line(cx - r, cy - r + t, cx + r, cy + r + t, c);
        draw_line(cx - r, cy + r + t, cx + r, cy - r + t, c);
    }
}

static void draw_moon(int cx, int cy, SDL_Color c) { draw_icon(IC_SCREEN_OFF, cx, cy, 22, c); }
static void draw_theme_icon(int cx, int cy, bool is_dark, SDL_Color c) { draw_icon(is_dark ? IC_SUN : IC_MOON, cx, cy, 21, c); }
static void draw_speaker(int cx, int cy, bool is_muted, SDL_Color c) { draw_icon(is_muted ? IC_SOUND_OFF : IC_SOUND_ON, cx, cy, 22, c); }
static void draw_search_icon(int cx, int cy, SDL_Color c) { draw_icon(IC_SEARCH, cx, cy, 20, c); }
static void draw_gamepad_icon(int cx, int cy, bool active_nav, SDL_Color c) {
    (void)active_nav;
    draw_icon(IC_GAMEPAD, cx, cy, 26, c);
}
static void draw_all_games_icon(int cx, int cy, SDL_Color c) { draw_icon(IC_GRID, cx, cy, 22, c); }

/* Nintendo-style tactile physical button cap badge: circle for A/B/X/Y, bumper pill for L/R, square+dot for Capture */
static int draw_btn_badge(int x, int cy, const char *key, bool bumper) {
    SDL_Color bg = dark_mode ? (SDL_Color){ 228, 238, 248, 255 } : (SDL_Color){ 54, 68, 84, 255 };
    SDL_Color fg = dark_mode ? (SDL_Color){ 22,  32,  46,  255 } : COL_WHITE;
    if (!key) {
        int s = 20;
        fill_rounded(x, cy - s / 2, s, s, 5, bg);
        fill_rounded(x + 5, cy - 5, 10, 10, 5, fg);
        return s;
    }
    if (bumper) {
        int w = 28, h = 20;
        fill_rounded(x, cy - h / 2, w, h, 7, bg);
        draw_text_mid(f_tiny, key, x + w / 2, cy - 1, fg, 1, w - 4);
        return w;
    } else {
        int d = 22;
        fill_rounded(x, cy - d / 2, d, d, 11, bg);
        draw_text_mid(f_tiny, key, x + d / 2, cy - 1, fg, 1, d - 2);
        return d;
    }
}

typedef struct { const char *btn; bool bumper; const char *label; } HintItem;

static void draw_hint_row(int cx, int cy, const HintItem *items, int count, int align) {
    const ThemePalette *p = T();
    int widths[8];
    int total_w = 0;
    for (int i = 0; i < count && i < 8; i++) {
        int bw = items[i].btn ? (items[i].bumper ? 28 : 22) : 20;
        int tw = 0, th = 0;
        TTF_SizeUTF8(f_tiny, items[i].label, &tw, &th);
        widths[i] = bw + 7 + tw;
        total_w += widths[i];
        if (i + 1 < count) total_w += 22;
    }
    int x = (align == 1) ? (cx - total_w / 2) : (align == 2) ? (cx - total_w) : cx;
    for (int i = 0; i < count && i < 8; i++) {
        int bw = draw_btn_badge(x, cy, items[i].btn, items[i].bumper);
        draw_text_mid(f_tiny, items[i].label, x + bw + 7, cy, p->muted, 0, 680);
        x += widths[i] + 22;
    }
}

/* --- Data, game search & filtering --- */
static void rebuild_filtered_games(void) {
    filtered_game_count = 0;
    if (!game_search_query[0] || contains_ci("Все игры", game_search_query) || contains_ci("All Games", game_search_query)) {
        filtered_games[filtered_game_count++] = -1;
    }
    for (unsigned g = 0; g < amiibo_game_count; g++) {
        if (contains_ci(amiibo_games[g], game_search_query)) {
            filtered_games[filtered_game_count++] = (int)g;
        }
    }
    if (picker_pos >= filtered_game_count) picker_pos = filtered_game_count > 0 ? filtered_game_count - 1 : 0;
    if (picker_pos < 0) picker_pos = 0;
}

static int compare_entries(const void *a, const void *b) {
    const AmiiboEntry *aa = &amiibo_entries[*(const unsigned *)a];
    const AmiiboEntry *bb = &amiibo_entries[*(const unsigned *)b];
    if (tab_mode == 2 && aa->last_used != bb->last_used)
        return aa->last_used > bb->last_used ? -1 : 1;
    if (tab_mode == 1 && aa->favorite != bb->favorite)
        return aa->favorite ? -1 : 1;
    int n = strcasecmp(aa->name, bb->name);
    return n ? n : strcmp(aa->id, bb->id);
}

static void filter_library(void) {
    unsigned prior = visible_count ? visible[selected] : UINT32_MAX;
    visible_count = 0;
    selected = 0;
    for (unsigned i = 0; i < amiibo_count; i++) {
        if (selected_game >= 0 && !amiibo_library_supports(i, selected_game)) continue;
        if (tab_mode == 1 && !amiibo_entries[i].favorite) continue;
        if (search_query[0] &&
            !contains_ci(amiibo_entries[i].name, search_query) &&
            !contains_ci(series_text(&amiibo_entries[i]), search_query)) continue;
        visible[visible_count++] = i;
    }
    if (visible_count > 1) qsort(visible, visible_count, sizeof(*visible), compare_entries);
    for (unsigned i = 0; i < visible_count; i++) {
        if (visible[i] == prior) { selected = i; break; }
    }
    dirty = true;
}

static void save_theme_pref(void) {
    FILE *f = fopen(UI_THEME_FILE, "w");
    if (f) { fprintf(f, "%s\n", dark_mode ? "dark" : "light"); fclose(f); }
}

static void load_theme_pref(void) {
#ifdef __SWITCH__
    if (R_SUCCEEDED(setInitialize())) {
        u64 code = 0;
        SetLanguage lang = SetLanguage_ENUS;
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &lang))) {
            english_ui = (lang != SetLanguage_RU);
        }
        setExit();
    }
#endif
    FILE *f = fopen(UI_THEME_FILE, "r");
    if (f) {
        char buf[16] = {0};
        if (fgets(buf, sizeof(buf), f)) dark_mode = (strncmp(buf, "dark", 4) == 0);
        fclose(f);
        return;
    }
#ifdef __SWITCH__
    if (R_SUCCEEDED(setsysInitialize())) {
        ColorSetId cs = ColorSetId_Light;
        if (R_SUCCEEDED(setsysGetColorSetId(&cs))) dark_mode = (cs == ColorSetId_Dark);
        setsysExit();
    }
#endif
}

static void reload_library(void) {
    amiibo_library_open(UI_ASSETS "/library");
    amiibo_library_scan(UI_CUSTOM);
    amiibo_library_games(UI_ASSETS "/library/games.tsv");
    amiibo_library_games(UI_CUSTOM "/games.tsv");
    amiibo_library_load_favorites(UI_FAVORITES);
    for (unsigned g = 0; g < amiibo_game_count; g++) {
        game_counts[g] = amiibo_library_game_count_for((int)g);
    }
    for (unsigned i = 0; i < PIC_CACHE; i++) {
        if (pictures[i].tex) SDL_DestroyTexture(pictures[i].tex);
        memset(&pictures[i], 0, sizeof(pictures[i]));
    }
    for (unsigned i = 0; i < COVER_CACHE; i++) {
        if (covers[i].tex) SDL_DestroyTexture(covers[i].tex);
        memset(&covers[i], 0, sizeof(covers[i]));
    }
    if (selected_game >= (int)amiibo_game_count) selected_game = -1;
    transfer_active = false;
    transfer_absorbed = false;
    transfer_index = -1;
    visible_count = 0;
    rebuild_filtered_games();
    filter_library();
}

static void move_selection(int delta) {
    if (!visible_count) return;
    int next = ((int)selected + delta) % (int)visible_count;
    if (next < 0) next += (int)visible_count;
    if ((unsigned)next != selected) {
        selected = (unsigned)next;
        selection_changed_at = SDL_GetTicks();
        ui_sound_play(UI_SFX_MOVE);
        dirty = true;
    }
}

static void show_toast(const char *text) {
    snprintf(toast_text, sizeof(toast_text), "%s", text);
    toast_active = true;
    toast_at = SDL_GetTicks();
    dirty = true;
}

static const char *library_error_text(AmiiboError error) {
    static char skipped[96];
    switch (error) {
    case AMIIBO_ERROR_NOT_INSTALLED: return L("Библиотека amiibo не найдена", "Amiibo library not installed");
    case AMIIBO_ERROR_TAG_MISSING: return L("Нет .bin для этой фигурки", "No .bin for this amiibo");
    case AMIIBO_ERROR_TAG_SIZE: return L("Нужен .bin на 540 или 572 байта", "Needs a 540 or 572 byte .bin");
    case AMIIBO_ERROR_TAG_MISMATCH: return L("ID в .bin не совпадает с фигуркой", "Tag ID does not match amiibo");
    case AMIIBO_ERROR_SKIPPED_FILES:
        snprintf(skipped, sizeof(skipped), "%s: %u", L("Пропущено файлов", "Skipped files"), amiibo_library_skipped());
        return skipped;
    default: return "";
    }
}

static const char *dump_error_text(NfcDumpError error) {
    switch (error) {
    case NFC_DUMP_ERROR_NOT_AMIIBO: return L("Это не amiibo (нужен NTAG215)", "Not an amiibo (NTAG215)");
    case NFC_DUMP_ERROR_BLANK: return L("Пустая или повреждённая метка", "Blank or invalid NTAG215");
    case NFC_DUMP_ERROR_READ: return L("Держите amiibo на стике ровно", "Hold amiibo steady on stick");
    default: return L("Ошибка чтения amiibo", "Amiibo read failed");
    }
}

static bool ensure_tag_file(unsigned index) {
    char path[600];
    struct stat st;
    if (amiibo_library_path(index, "bin", path, sizeof(path)) && stat(path, &st) == 0) return true;

    uint8_t tag[AMIIBO_TAG_SIZE];
    if (!amiibo_gen_random(amiibo_entries[index].id, tag)) {
        show_toast(L("Нет ключей amiibo: запустите Lockpick_RCM", "No amiibo keys: run Lockpick_RCM"));
        return false;
    }

    char saved_path[600] = {0};
    bool already_existed = false;
    if (!nfc_dumper_save(UI_CUSTOM, tag, amiibo_entries[index].id, amiibo_entries[index].name,
                         saved_path, sizeof(saved_path), &already_existed)) {
        show_toast(L("Не удалось сохранить .bin", "Failed to save .bin"));
        return false;
    }

    amiibo_library_scan(UI_CUSTOM);

    return true;
}

static void apply_entry(unsigned index) {
    if (index >= amiibo_count) return;
    if (!ensure_tag_file(index)) {
        ui_sound_play(UI_SFX_ERROR);
        dirty = true;
        return;
    }

    if (amiibo_library_load(index)) {
        transfer_active = true;
        transfer_absorbed = false;
        transfer_index = (int)index;
        transfer_start_at = SDL_GetTicks();
        nfc_access_lock();
        observed_reads = nfc_completed_reads();
        nfc_access_unlock();
        ui_sound_play(UI_SFX_APPLY);
        if (tab_mode == 2) filter_library();
    } else {
        ui_sound_play(UI_SFX_ERROR);
    }
    dirty = true;
}

static void cancel_transfer(void) {
    amiibo_library_remove();
    transfer_active = false;
    transfer_absorbed = false;
    transfer_index = -1;
    ui_sound_play(UI_SFX_BACK);
    dirty = true;
}

static void open_keyboard(const char *header, char *target, size_t target_sz, bool is_game) {
#ifdef __SWITCH__
    SwkbdConfig kbd;
    if (R_SUCCEEDED(swkbdCreate(&kbd, 0))) {
        swkbdConfigMakePresetDefault(&kbd);
        swkbdConfigSetHeaderText(&kbd, header);
        swkbdConfigSetInitialText(&kbd, target);
        swkbdConfigSetStringLenMax(&kbd, (u32)(target_sz - 1));
        char buf[64] = {0};
        if (R_SUCCEEDED(swkbdShow(&kbd, buf, sizeof(buf)))) {
            snprintf(target, target_sz, "%s", buf);
            if (is_game) rebuild_filtered_games();
            else filter_library();
            ui_sound_play(UI_SFX_SELECT);
        } else {
            ui_sound_play(UI_SFX_BACK);
        }
        swkbdClose(&kbd);
    }
#else
    (void)header; (void)target_sz;
    if (target[0]) {
        target[0] = 0;
        if (is_game) rebuild_filtered_games();
        else filter_library();
    }
#endif
    dirty = true;
}

/* --- Texture cache & procedural Light/Dark Wii U + Liquid Glass surfaces --- */
static SDL_Texture *picture(unsigned index) {
    unsigned slot = 0;
    uint32_t oldest = UINT32_MAX;
    for (unsigned i = 0; i < PIC_CACHE; i++) {
        if (pictures[i].occupied && pictures[i].index == (int)index) {
            pictures[i].used = SDL_GetTicks();
            return pictures[i].tex;
        }
        if (!pictures[i].occupied) { slot = i; oldest = 0; }
        else if (oldest && pictures[i].used < oldest) { oldest = pictures[i].used; slot = i; }
    }
    if (load_used) { dirty = true; return NULL; }
    load_used = true;
    if (pictures[slot].tex) SDL_DestroyTexture(pictures[slot].tex);
    char path[600];
    pictures[slot].tex = NULL;
    if (amiibo_library_path(index, "png", path, sizeof(path))) {
        pictures[slot].tex = IMG_LoadTexture(renderer, path);
        if (pictures[slot].tex) SDL_SetTextureScaleMode(pictures[slot].tex, SDL_ScaleModeBest);
    }
    if (!pictures[slot].tex && index < amiibo_count) {
        /* Queue visible amiibo artwork for priority background download into SD cache */
        app_updater_prioritize_art(amiibo_entries[index].id);
    }
    pictures[slot].occupied = true;
    pictures[slot].index = (int)index;
    pictures[slot].used = SDL_GetTicks();
    dirty = true;
    return pictures[slot].tex;
}

static SDL_Texture *game_cover(int game_index) {
    if (game_index < 0 || game_index >= (int)amiibo_game_count) return NULL;
    unsigned slot = 0;
    uint32_t oldest = UINT32_MAX;
    for (unsigned i = 0; i < COVER_CACHE; i++) {
        if (covers[i].occupied && covers[i].game == game_index) {
            covers[i].used = SDL_GetTicks();
            return covers[i].tex;
        }
        if (!covers[i].occupied) { slot = i; oldest = 0; }
        else if (oldest && covers[i].used < oldest) { oldest = covers[i].used; slot = i; }
    }
    if (load_used) { dirty = true; return NULL; }
    load_used = true;
    if (covers[slot].tex) SDL_DestroyTexture(covers[slot].tex);
    char path[256];
    covers[slot].tex = app_updater_cover_path(game_index, path, sizeof(path)) ? IMG_LoadTexture(renderer, path) : NULL;
    if (covers[slot].tex) SDL_SetTextureScaleMode(covers[slot].tex, SDL_ScaleModeBest);
    else app_updater_prioritize_cover(game_index);
    covers[slot].occupied = true;
    covers[slot].game = game_index;
    covers[slot].used = SDL_GetTicks();
    dirty = true;
    return covers[slot].tex;
}

static SDL_Texture *make_bg_texture(bool is_dark) {
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_RGBA32);
    if (!s) return NULL;
    for (int y = 0; y < SCREEN_H; y++) {
        float ty = (float)y / (float)SCREEN_H;
        uint32_t *row = (uint32_t *)((char *)s->pixels + y * s->pitch);
        for (int x = 0; x < SCREEN_W; x++) {
            float tx = (float)x / (float)SCREEN_W;
            float r, g, b;
            if (!is_dark) {
                r = 246.0f - 20.0f * ty;
                g = 250.0f - 14.0f * ty;
                b = 255.0f - 6.0f * ty;
                float dx1 = (tx - 0.84f) * 1.6f, dy1 = (ty - 0.16f);
                float blob1 = expf(-(dx1 * dx1 + dy1 * dy1) * 5.0f);
                r -= blob1 * 24.0f; g += blob1 * 4.0f; b += blob1 * 8.0f;
                float dx2 = (tx - 0.18f) * 1.4f, dy2 = (ty - 0.82f);
                float blob2 = expf(-(dx2 * dx2 + dy2 * dy2) * 5.5f);
                r -= blob2 * 10.0f; g += blob2 * 6.0f; b += blob2 * 4.0f;
                if ((x % 22 == 0 || x % 22 == 1) && (y % 22 == 0 || y % 22 == 1)) {
                    r -= 7.0f; g -= 5.0f; b -= 3.0f;
                }
            } else {
                /* Wii U Dark + Liquid Glass deep sapphire-graphite */
                r = 16.0f + 6.0f * (1.0f - ty);
                g = 24.0f + 9.0f * (1.0f - ty);
                b = 36.0f + 12.0f * (1.0f - ty);
                float dx1 = (tx - 0.82f) * 1.5f, dy1 = (ty - 0.14f);
                float blob1 = expf(-(dx1 * dx1 + dy1 * dy1) * 4.5f);
                r += blob1 * 6.0f; g += blob1 * 34.0f; b += blob1 * 56.0f;
                float dx2 = (tx - 0.16f) * 1.4f, dy2 = (ty - 0.80f);
                float blob2 = expf(-(dx2 * dx2 + dy2 * dy2) * 5.0f);
                r += blob2 * 12.0f; g += blob2 * 24.0f; b += blob2 * 42.0f;
                if ((x % 22 == 0 || x % 22 == 1) && (y % 22 == 0 || y % 22 == 1)) {
                    r += 7.0f; g += 10.0f; b += 14.0f;
                }
            }
            row[x] = SDL_MapRGBA(s->format,
                (uint8_t)clampf(r, 0, 255),
                (uint8_t)clampf(g, 0, 255),
                (uint8_t)clampf(b, 0, 255), 255);
        }
    }
    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, s);
    if (tex) SDL_SetTextureScaleMode(tex, SDL_ScaleModeBest);
    SDL_FreeSurface(s);
    return tex;
}

static void create_surfaces(void) {
    bg_light = make_bg_texture(false);
    bg_dark  = make_bg_texture(true);

    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 256, 64, 32, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        for (int y = 0; y < 64; y++) {
            uint32_t *row = (uint32_t *)((char *)s->pixels + y * s->pitch);
            for (int x = 0; x < 256; x++) {
                float dx = (x - 128) / 72.0f, dy = (y - 32) / 14.0f;
                uint8_t a = (uint8_t)(52.0f * expf(-dx * dx - dy * dy));
                row[x] = SDL_MapRGBA(s->format, 24, 44, 66, a);
            }
        }
        shadow_tex = SDL_CreateTextureFromSurface(renderer, s);
        if (shadow_tex) SDL_SetTextureScaleMode(shadow_tex, SDL_ScaleModeBest);
        SDL_FreeSurface(s);
    }

    s = SDL_CreateRGBSurfaceWithFormat(0, 256, 256, 32, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        for (int y = 0; y < 256; y++) {
            uint32_t *row = (uint32_t *)((char *)s->pixels + y * s->pitch);
            for (int x = 0; x < 256; x++) {
                float dx = (x - 127.5f) / 118.0f, dy = (y - 127.5f) / 118.0f;
                float d2 = dx * dx + dy * dy;
                float a = d2 < 1.0f ? powf(1.0f - sqrtf(d2), 1.9f) : 0.0f;
                row[x] = SDL_MapRGBA(s->format, 255, 255, 255, (uint8_t)(a * 255.0f));
            }
        }
        glow_tex = SDL_CreateTextureFromSurface(renderer, s);
        if (glow_tex) {
            SDL_SetTextureBlendMode(glow_tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(glow_tex, SDL_ScaleModeBest);
        }
        SDL_FreeSurface(s);
    }

    s = SDL_CreateRGBSurfaceWithFormat(0, 256, 256, 32, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        for (int y = 0; y < 256; y++) {
            uint32_t *row = (uint32_t *)((char *)s->pixels + y * s->pitch);
            for (int x = 0; x < 256; x++) {
                float dx = x - 127.5f, dy = y - 127.5f;
                float dist = sqrtf(dx * dx + dy * dy);
                float diff = fabsf(dist - 112.0f);
                float a = expf(-(diff * diff) / 26.0f);
                row[x] = SDL_MapRGBA(s->format, 255, 255, 255, (uint8_t)(a * 255.0f));
            }
        }
        ring_tex = SDL_CreateTextureFromSurface(renderer, s);
        if (ring_tex) {
            SDL_SetTextureBlendMode(ring_tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(ring_tex, SDL_ScaleModeBest);
        }
        SDL_FreeSurface(s);
    }

    s = SDL_CreateRGBSurfaceWithFormat(0, 256, 256, 32, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        for (int y = 0; y < 256; y++) {
            uint32_t *row = (uint32_t *)((char *)s->pixels + y * s->pitch);
            for (int x = 0; x < 256; x++) {
                float u = (float)x / 255.0f, v = (float)y / 255.0f;
                float band1 = expf(-powf((u * 0.85f + v * 0.52f) - 0.56f, 2.0f) / 0.012f);
                float band2 = 0.45f * expf(-powf((u * 0.85f + v * 0.52f) - 0.72f, 2.0f) / 0.004f);
                uint8_t a = (uint8_t)(clampf(band1 + band2, 0.0f, 1.0f) * 210.0f);
                row[x] = SDL_MapRGBA(s->format, 255, 255, 255, a);
            }
        }
        sheen_tex = SDL_CreateTextureFromSurface(renderer, s);
        if (sheen_tex) {
            SDL_SetTextureBlendMode(sheen_tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(sheen_tex, SDL_ScaleModeBest);
        }
        SDL_FreeSurface(s);
    }
}

/* --- Public lifecycle --- */
bool controller_ui_init(void) {
    if (SDL_Init(SDL_INIT_VIDEO) < 0) return false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "2");
    if (!(IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG) || TTF_Init() < 0) return false;
    window = SDL_CreateWindow("amiiguitar", 0, 0, SCREEN_W, SCREEN_H, 0);
    if (!window) return false;
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
#ifdef UI_PREVIEW
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
#endif
    if (!renderer) return false;
    SDL_RenderSetLogicalSize(renderer, SCREEN_W, SCREEN_H);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    f_tiny   = TTF_OpenFont(UI_ASSETS "/NotoSans-Regular.ttf", 15);
    f_small  = TTF_OpenFont(UI_ASSETS "/NotoSans-Regular.ttf", 18);
    f_normal = TTF_OpenFont(UI_ASSETS "/NotoSans-Regular.ttf", 22);
    f_large  = TTF_OpenFont(UI_ASSETS "/NotoSans-Regular.ttf", 30);
    if (!f_tiny || !f_small || !f_normal || !f_large) return false;

    load_theme_pref();
    create_surfaces();
    static const char *icon_names[IC_COUNT] = {
        "search", "reload", "sound_on", "sound_off", "moon", "sun",
        "screen_off", "home", "gamepad", "star", "check", "grid"
    };
    for (int i = 0; i < IC_COUNT; i++) {
        char path[256];
        snprintf(path, sizeof(path), UI_ASSETS "/icons/%s.png", icon_names[i]);
        icons[i] = IMG_LoadTexture(renderer, path);
        if (icons[i]) SDL_SetTextureScaleMode(icons[i], SDL_ScaleModeBest);
    }
    /* Default to Menu mode so physical buttons immediately browse amiibo on startup */
    input_bus_set_menu(true);
    button_nav = true;
#ifdef __SWITCH__
    FILE *wf = fopen(UI_WELCOME_FILE, "r");
    if (wf) fclose(wf);
    else welcome_open = true;
#endif
    ui_sound_init();
    reload_library();
    dirty = true;
    has_drawn = false;
    return true;
}

void controller_ui_exit(void) {
    ui_sound_exit();
    for (unsigned i = 0; i < PIC_CACHE; i++) {
        if (pictures[i].tex) SDL_DestroyTexture(pictures[i].tex);
        memset(&pictures[i], 0, sizeof(pictures[i]));
    }
    for (unsigned i = 0; i < COVER_CACHE; i++) {
        if (covers[i].tex) SDL_DestroyTexture(covers[i].tex);
        memset(&covers[i], 0, sizeof(covers[i]));
    }
    for (unsigned i = 0; i < LABEL_CACHE; i++) {
        if (labels[i].tex) SDL_DestroyTexture(labels[i].tex);
        memset(&labels[i], 0, sizeof(labels[i]));
    }
    if (bg_light)   { SDL_DestroyTexture(bg_light);   bg_light = NULL; }
    if (bg_dark)    { SDL_DestroyTexture(bg_dark);    bg_dark = NULL; }
    if (shadow_tex) { SDL_DestroyTexture(shadow_tex); shadow_tex = NULL; }
    if (glow_tex)   { SDL_DestroyTexture(glow_tex);   glow_tex = NULL; }
    if (ring_tex)   { SDL_DestroyTexture(ring_tex);   ring_tex = NULL; }
    if (sheen_tex)  { SDL_DestroyTexture(sheen_tex);  sheen_tex = NULL; }
    for (int i = 0; i < IC_COUNT; i++) {
        if (icons[i]) { SDL_DestroyTexture(icons[i]); icons[i] = NULL; }
    }
    if (f_tiny)     { TTF_CloseFont(f_tiny);     f_tiny = NULL; }
    if (f_small)    { TTF_CloseFont(f_small);    f_small = NULL; }
    if (f_normal)   { TTF_CloseFont(f_normal);   f_normal = NULL; }
    if (f_large)    { TTF_CloseFont(f_large);    f_large = NULL; }
    if (renderer)   { SDL_DestroyRenderer(renderer); renderer = NULL; }
    if (window)     { SDL_DestroyWindow(window);     window = NULL; }
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
}

void controller_ui_axes(int lx, int ly, int rx, int ry) {
    nav_x = lx > 17000 ? 1 : lx < -17000 ? -1 : 0;
    nav_y = ly > 17000 ? -1 : ly < -17000 ? 1 : 0;
    stick_tx = (float)rx / 32768.0f;
    stick_ty = -(float)ry / 32768.0f;
}

void controller_ui_gyro(float gx, float gy) {
    gyro_tx = clampf(gx, -1.0f, 1.0f);
    gyro_ty = clampf(gy, -1.0f, 1.0f);
}

void controller_ui_touch_edges(bool down, int dx, int dy, bool up, int ux, int uy) {
    if (down) { pending_edge_down = true; edge_down_x = dx; edge_down_y = dy; }
    if (up)   { pending_edge_up = true;   edge_up_x = ux;   edge_up_y = uy; }
    if (down && !button_nav && dy >= 648 && dx >= 360 && dx <= 510) atomic_store(&remote_home_held, true);
    if (up || button_nav) atomic_store(&remote_home_held, false);
}

bool controller_ui_screen_off(void) { return screen_off; }

void controller_ui_set_search(const char *query) {
    snprintf(search_query, sizeof(search_query), "%s", query ? query : "");
    filter_library();
}

void controller_ui_set_game_search(const char *query) {
    snprintf(game_search_query, sizeof(game_search_query), "%s", query ? query : "");
    rebuild_filtered_games();
    dirty = true;
}

void controller_ui_set_dark(bool dark) {
    dark_mode = dark;
    dirty = true;
}

void controller_ui_set_english(bool english) {
    english_ui = english;
    dirty = true;
}

void controller_ui_show_welcome(void) {
    welcome_open = true;
    dirty = true;
}

uint8_t controller_ui_buttons(void) {
    uint32_t now = SDL_GetTicks();
    return ((int32_t)(home_until - now) > 0) ? 0x10 : 0;
}

bool controller_ui_quit(void) { return quit_flag; }

bool controller_ui_home_held(void) {
    return atomic_load(&remote_home_held);
}

bool controller_ui_take_video(void) {
    bool requested = remote_video_req;
    remote_video_req = false;

    return requested;
}

static void restart_now(void) {
    app_updater_request_relaunch();
    restart_open = false;
    quit_flag = true;
    ui_sound_play(UI_SFX_SELECT);
}

static void close_restart(void) {
    restart_open = false;
    ui_sound_play(UI_SFX_BACK);
    dirty = true;
}

/* --- Touch dispatch (ALWAYS active in library, even while buttons control the console!) --- */
static void handle_tap(int sx, int sy, int ex, int ey) {
    (void)ey;
    uint32_t now = SDL_GetTicks();

    if (screen_off) {
        screen_off = false;
        ui_sound_play(UI_SFX_MODE);
        dirty = true;
        return;
    }

    if (welcome_open) {
        welcome_open = false;
        FILE *wf = fopen(UI_WELCOME_FILE, "w");
        if (wf) { fputs("1\n", wf); fclose(wf); }
        ui_sound_play(UI_SFX_SELECT);
        dirty = true;
        return;
    }

    if (restart_open) {
        if (hit(sx, sy, 652, 432, 226, 56)) restart_now();
        else close_restart();

        return;
    }

    /* Active transfer overlay: block background clicks; tap button or backdrop cancels cleanly */
    if (transfer_active) {
        if (!transfer_absorbed) cancel_transfer();
        return;
    }

    /* Game Picker Modal (4x2 large cover grid!) */
    if (game_picker) {
        if (hit(sx, sy, 350, 82, 420, 44)) {
            if (game_search_query[0] && sx > 726) {
                game_search_query[0] = 0;
                rebuild_filtered_games();
                ui_sound_play(UI_SFX_BACK);
            } else {
                open_keyboard(L("Поиск игры", "Search games"), game_search_query, sizeof(game_search_query), true);
            }
            dirty = true;
            return;
        }
        int page = picker_pos / GAME_MODAL_PAGE;
        int start = page * GAME_MODAL_PAGE;
        int total_gp = filtered_game_count > 0 ? ((filtered_game_count + GAME_MODAL_PAGE - 1) / GAME_MODAL_PAGE) : 1;
        if (hit(sx, sy, 134, 150, 1012, 424)) {
            int col = (sx - 134) / 256;
            int row = (sy - 150) / 214;
            if (col >= 0 && col < GAME_MODAL_COLS && row >= 0 && row < GAME_MODAL_ROWS) {
                int pos = start + row * GAME_MODAL_COLS + col;
                if (pos >= 0 && pos < filtered_game_count) {
                    selected_game = filtered_games[pos];
                    game_picker = false;
                    filter_library();
                    ui_sound_play(UI_SFX_SELECT);
                    return;
                }
            }
        } else if (page > 0 && hit(sx, sy, 134, 588, 160, 44)) {
            picker_pos = (page - 1) * GAME_MODAL_PAGE;
            ui_sound_play(UI_SFX_MOVE);
        } else if (page + 1 < total_gp && hit(sx, sy, 986, 588, 160, 44)) {
            picker_pos = (page + 1) * GAME_MODAL_PAGE;
            if (picker_pos >= filtered_game_count) picker_pos = filtered_game_count - 1;
            ui_sound_play(UI_SFX_MOVE);
        } else if (!hit(sx, sy, 110, 64, 1060, 586)) {
            /* Only dismiss when tapping outside the modal card */
            game_picker = false;
            ui_sound_play(UI_SFX_BACK);
        }
        dirty = true;
        return;
    }

    /* Top bar: [Update] [Theme] [Sound] [Screen] [Exit] */
    if (sy < 78 || ey < 78) {
        int tx = (sy < 78) ? sx : ex;
        int ty = (sy < 78) ? sy : ey;
        if (hit(tx, ty, 616, 0, 142, 76)) {
            UpdaterState ust = app_updater_state();
            if (ust == UPDATER_READY_RESTART) restart_open = true;
            else if (ust == UPDATER_AVAILABLE) app_updater_install_nro();
            else if (ust == UPDATER_IDLE || ust == UPDATER_ERROR) app_updater_check_now();
            ui_sound_play(UI_SFX_SELECT);
            dirty = true;
            return;
        }
        if (hit(tx, ty, 758, 0, 118, 76)) {
            dark_mode = !dark_mode;
            save_theme_pref();
            ui_sound_play(UI_SFX_SELECT);
            dirty = true;
            return;
        }
        if (hit(tx, ty, 876, 0, 116, 76)) {
            ui_sound_set_muted(!ui_sound_is_muted());
            if (!ui_sound_is_muted()) ui_sound_play(UI_SFX_SELECT);
            dirty = true;
            return;
        }
        if (hit(tx, ty, 992, 0, 122, 76)) {
            screen_off = true;
            if (button_nav) { input_bus_set_menu(false); button_nav = false; }
            ui_sound_play(UI_SFX_MODE);
            dirty = true;
            return;
        }
        if (hit(tx, ty, 1114, 0, 166, 76)) {
            ui_sound_play(UI_SFX_BACK);
            quit_flag = true;
            return;
        }
    }

    /* Bottom dock: single centered clickable Mode Toggle pill ([В игру] / [В меню]) */
    if (sy >= 648 || ey >= 648) {
        int tx = (sy >= 648) ? sx : ex;
        if (!button_nav && tx >= 360 && tx <= 510) {
            ui_sound_play(UI_SFX_SELECT);
            dirty = true;
            return;
        }

        if (!button_nav && tx >= 770 && tx <= 920) {
            remote_video_req = true;
            show_toast(L("Видео: последние 30 секунд", "Video: last 30 seconds"));
            ui_sound_play(UI_SFX_SELECT);
            return;
        }

        if (tx >= 530 && tx <= 750) {
            input_bus_toggle_menu();
            button_nav = input_bus_menu();
            ui_sound_play(UI_SFX_MODE);
            dirty = true;
            return;
        }
    }

    /* Filter / Search bar (3 clean zones: Game + Search + Tabs) */
    if (sy >= 78 && sy <= 136) {
        if (hit(sx, sy, 36, 80, 370, 50)) {
            if (selected_game >= 0 && sx > 362) {
                selected_game = -1;
                filter_library();
                ui_sound_play(UI_SFX_BACK);
                return;
            }
            game_picker = true;
            rebuild_filtered_games();
            picker_pos = 0;
            for (int i = 0; i < filtered_game_count; i++) {
                if (filtered_games[i] == selected_game) { picker_pos = i; break; }
            }
            ui_sound_play(UI_SFX_SELECT);
            dirty = true;
            return;
        }
        if (hit(sx, sy, 420, 80, 334, 50)) {
            if (search_query[0] && sx > 710) {
                search_query[0] = 0;
                filter_library();
                ui_sound_play(UI_SFX_BACK);
            } else {
                open_keyboard(L("Поиск amiibo по названию или серии", "Search amiibo by name or series"),
                              search_query, sizeof(search_query), false);
            }
            return;
        }
        if (hit(sx, sy, 768, 80, 476, 50)) {
            unsigned new_tab = (unsigned)((sx - 768) * 3 / 476);
            if (new_tab > 2) new_tab = 2;
            if (new_tab != tab_mode) {
                tab_mode = new_tab;
                filter_library();
                ui_sound_play(UI_SFX_SELECT);
            }
            return;
        }
    }

    /* Left Gyro Showcase Card (match either press or release point for 100% reliable Play-mode scanning!) */
    if ((hit(sx, sy, 36, 146, 444, 492) || hit(ex, ey, 36, 146, 444, 492)) && visible_count) {
        if (hit(sx, sy, 412, 152, 62, 62)) {
            amiibo_library_toggle_favorite(visible[selected]);
            amiibo_library_save_favorites(UI_FAVORITES);
            ui_sound_play(UI_SFX_FAVORITE);
            if (tab_mode == 1) filter_library();
            dirty = true;
            return;
        }
        apply_entry(visible[selected]);
        return;
    }

    /* Right 2x3 Grid + swipe paging */
    if (hit(sx, sy, 496, 146, 756, 458)) {
        if (abs(ex - sx) > 75) {
            move_selection(ex < sx ? GRID_PAGE : -GRID_PAGE);
            return;
        }
        unsigned page_start = (selected / GRID_PAGE) * GRID_PAGE;
        for (int r = 0; r < GRID_ROWS; r++) {
            for (int c = 0; c < GRID_COLS; c++) {
                int cx = 500 + c * 254;
                int cy = 146 + r * 228;
                if (hit(sx, sy, cx, cy, 236, 212)) {
                    unsigned idx = page_start + (unsigned)(r * GRID_COLS + c);
                    if (idx < visible_count) {
                        if (idx == selected) {
                            apply_entry(visible[selected]);
                        } else {
                            selected = idx;
                            selection_changed_at = now;
                            ui_sound_play(UI_SFX_MOVE);
                            dirty = true;
                        }
                    }
                    return;
                }
            }
        }
    }

    /* Pagination buttons (only active when there is a previous/next page) */
    unsigned cur_page = visible_count ? (selected / GRID_PAGE) : 0;
    unsigned tot_pages = visible_count ? ((visible_count + GRID_PAGE - 1) / GRID_PAGE) : 1;
    if (cur_page > 0 && hit(sx, sy, 500, 606, 130, 38)) { move_selection(-GRID_PAGE); return; }
    if (cur_page + 1 < tot_pages && hit(sx, sy, 1114, 606, 130, 38)) { move_selection(GRID_PAGE); return; }
}

/* --- Main input step --- */
bool controller_ui_input(uint64_t down, int x, int y, bool touched) {
    uint32_t now = SDL_GetTicks();
    bool current = input_bus_menu();
    if (current != button_nav) {
        button_nav = current;
        game_picker = false;
        if (screen_off) screen_off = false;
        ui_sound_play(UI_SFX_MODE);
        dirty = true;
    }

    /* Poll background updater results & newly cached artwork */
    if (app_updater_take_art_ready()) {
        for (unsigned i = 0; i < PIC_CACHE; i++) {
            if (pictures[i].occupied && !pictures[i].tex) pictures[i].occupied = false;
        }
        for (unsigned i = 0; i < COVER_CACHE; i++) {
            if (covers[i].occupied && !covers[i].tex) covers[i].occupied = false;
        }
        dirty = true;
    }
    if (app_updater_take_games_updated()) {
        amiibo_library_games(UI_CUSTOM "/games.tsv");
        for (unsigned g = 0; g < amiibo_game_count; g++) {
            game_counts[g] = amiibo_library_game_count_for((int)g);
        }
        rebuild_filtered_games();
        filter_library();
        snprintf(toast_text, sizeof(toast_text), "%s", L("База игр обновлена", "Game database updated"));
        toast_active = true;
        toast_at = now;
        ui_sound_play(UI_SFX_FAVORITE);
        dirty = true;
    } else if (app_updater_take_checked_ok()) {
        snprintf(toast_text, sizeof(toast_text), "%s", L("Обновлений нет", "Already up to date"));
        toast_active = true;
        toast_at = now;
        ui_sound_play(UI_SFX_SELECT);
        dirty = true;
    } else if (app_updater_take_offline_error()) {
        snprintf(toast_text, sizeof(toast_text), "%s", L("Нужен интернет для обновления", "Internet required to update"));
        toast_active = true;
        toast_at = now;
        ui_sound_play(UI_SFX_ERROR);
        dirty = true;
    }

    if (app_updater_take_installed()) {
        restart_open = true;
        ui_sound_play(UI_SFX_FAVORITE);
        dirty = true;
    } else if (app_updater_take_install_failed()) {
        snprintf(toast_text, sizeof(toast_text), "%s", L("Не удалось скачать обновление", "Update download failed"));
        toast_active = true;
        toast_at = now;
        ui_sound_play(UI_SFX_ERROR);
        dirty = true;
    }

    /* Poll NFC completion from Bluetooth worker under lock */
    if (amiibo_library_active() >= 0) {
        nfc_access_lock();
        unsigned reads = nfc_completed_reads();
        nfc_access_unlock();
        if (reads != observed_reads) {
            observed_reads = reads;
            if (!transfer_absorbed) {
                transfer_absorbed = true;
                transfer_done_at = now;
                ui_sound_play(UI_SFX_TRANSFERRED);
                if (transfer_index >= 0 && (unsigned)transfer_index < amiibo_count) {
                    snprintf(toast_text, sizeof(toast_text), "%s — %s",
                             amiibo_entries[transfer_index].name, L("готово", "scanned"));
                } else {
                    snprintf(toast_text, sizeof(toast_text), "%s", L("Готово", "Scanned"));
                }
                toast_active = true;
                toast_at = now;
            }
            dirty = true;
        }
    }

    if (transfer_absorbed && amiibo_library_active() >= 0 && now - transfer_done_at > 650) {
        amiibo_library_remove();
        transfer_active = false;
        transfer_absorbed = false;
        dirty = true;
    }
    if (toast_active && now - toast_at > 3000) {
        toast_active = false;
        dirty = true;
    }

    /* Poll physical amiibo NFC reader (right stick / Joy-Con rail) */
    {
        NfcDumpStatus dump;
        nfc_dumper_poll(&dump);
        if (dump.state == NFC_DUMP_READING) {
            if (!nfc_dump_reading) {
                nfc_dump_reading = true;
                nfc_dump_started_at = now;
                ui_sound_play(UI_SFX_SELECT);
            }
            nfc_dump_progress = dump.progress;
            dirty = true;
        } else if (dump.state == NFC_DUMP_DONE) {
            nfc_dump_reading = false;
            const char *name_hint = NULL;
            for (unsigned i = 0; i < amiibo_count; i++) {
                if (strcmp(amiibo_entries[i].id, dump.id) == 0) {
                    name_hint = amiibo_entries[i].name;
                    break;
                }
            }
            char saved_path[600] = { 0 };
            bool already_existed = false;
            if (nfc_dumper_save(UI_CUSTOM, dump.data, dump.id, name_hint,
                                saved_path, sizeof(saved_path), &already_existed)) {
                amiibo_library_scan(UI_CUSTOM);
                unsigned found_idx = UINT32_MAX;
                for (unsigned i = 0; i < amiibo_count; i++) {
                    if (strcmp(amiibo_entries[i].id, dump.id) == 0 && amiibo_entries[i].custom_base[0]) {
                        found_idx = i;
                        break;
                    }
                }
                if (found_idx < amiibo_count) {
                    bool in_vis = false;
                    for (unsigned i = 0; i < visible_count; i++) {
                        if (visible[i] == found_idx) { selected = i; in_vis = true; break; }
                    }
                    if (!in_vis) {
                        tab_mode = 0;
                        selected_game = -1;
                        search_query[0] = 0;
                        filter_library();
                        for (unsigned i = 0; i < visible_count; i++) {
                            if (visible[i] == found_idx) { selected = i; break; }
                        }
                    }
                    selection_changed_at = now;
                    app_updater_prioritize_art(dump.id);

                    const char *disp_name = amiibo_entries[found_idx].name;
                    if (!button_nav) {
                        /* Play mode: immediately emulate the scanned amiibo into the game! */
                        apply_entry(found_idx);
                        snprintf(toast_text, sizeof(toast_text), "%s — %s",
                                 disp_name,
                                 already_existed ? L("отправлен", "tapped") : L("сохранён и отправлен", "saved & tapped"));
                    } else {
                        ui_sound_play(UI_SFX_TRANSFERRED);
                        snprintf(toast_text, sizeof(toast_text), "%s — %s",
                                 disp_name,
                                 already_existed ? L("уже в библиотеке", "already in library") : L("сохранён в amiibo/", "saved to amiibo/"));
                    }
                    toast_active = true;
                    toast_at = now;
                }
            } else {
                ui_sound_play(UI_SFX_ERROR);
                snprintf(toast_text, sizeof(toast_text), "%s", L("Не удалось сохранить .bin", "Failed to save .bin"));
                toast_active = true;
                toast_at = now;
            }
            dirty = true;
        } else if (dump.state == NFC_DUMP_ERROR) {
            nfc_dump_reading = false;
            ui_sound_play(UI_SFX_ERROR);
            snprintf(toast_text, sizeof(toast_text), "%s",
                     dump_error_text(dump.error));
            toast_active = true;
            toast_at = now;
            dirty = true;
        } else if (nfc_dump_reading) {
            nfc_dump_reading = false;
            dirty = true;
        }
    }

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) quit_flag = true;
    }

    /* Process latched touch edges first so brief taps are never dropped */
    if (pending_edge_down) {
        press_x = edge_down_x;
        press_y = edge_down_y;
        pending_edge_down = false;
    }
    if (pending_edge_up) {
        handle_tap(press_x, press_y, edge_up_x, edge_up_y);
        pending_edge_up = false;
        was_touch = touched;
    } else {
        if (touched && !was_touch) { press_x = x; press_y = y; }
        if (!touched && was_touch) { handle_tap(press_x, press_y, x, y); }
        was_touch = touched;
    }

    if (touched && !screen_off) {
        stick_tx = clampf((float)(x - 640) / 640.0f, -1.0f, 1.0f);
        stick_ty = clampf((float)(y - 360) / 360.0f, -1.0f, 1.0f);
    }

    /* Dismiss first-run welcome popup with A or B */
    if (welcome_open) {
        if (down & (HidNpadButton_A | HidNpadButton_B)) {
            welcome_open = false;
            FILE *wf = fopen(UI_WELCOME_FILE, "w");
            if (wf) { fputs("1\n", wf); fclose(wf); }
            ui_sound_play(UI_SFX_SELECT);
            dirty = true;
        }
        return button_nav;
    }

    if (restart_open) {
        if (down & HidNpadButton_A) restart_now();
        else if (down & HidNpadButton_B) close_restart();

        return button_nav;
    }

    /* Physical button navigation (only when button_nav == true; otherwise buttons go to console!) */
    if (button_nav) {
        if ((nav_x || nav_y) && now - last_nav > 165) {
            down |= nav_y < 0 ? HidNpadButton_Up : nav_y > 0 ? HidNpadButton_Down
                  : nav_x < 0 ? HidNpadButton_Left : HidNpadButton_Right;
            last_nav = now;
        }
        if (game_picker) {
            int max_p = filtered_game_count > 0 ? filtered_game_count - 1 : 0;
            int prev = picker_pos;
            if (down & HidNpadButton_Left)  picker_pos--;
            if (down & HidNpadButton_Right) picker_pos++;
            if (down & HidNpadButton_Up)    picker_pos -= GAME_MODAL_COLS;
            if (down & HidNpadButton_Down)  picker_pos += GAME_MODAL_COLS;
            if (down & HidNpadButton_L)     picker_pos -= GAME_MODAL_PAGE;
            if (down & HidNpadButton_R)     picker_pos += GAME_MODAL_PAGE;
            if (picker_pos < 0) picker_pos = 0;
            if (picker_pos > max_p) picker_pos = max_p;
            if (picker_pos != prev) ui_sound_play(UI_SFX_MOVE);
            if (down & HidNpadButton_Y) {
                open_keyboard(L("Поиск игры", "Search games"), game_search_query, sizeof(game_search_query), true);
            }
            if (down & HidNpadButton_A) {
                if (filtered_game_count > 0) {
                    selected_game = filtered_games[picker_pos];
                    game_picker = false;
                    filter_library();
                    ui_sound_play(UI_SFX_SELECT);
                }
            }
            if (down & HidNpadButton_B) {
                game_picker = false;
                ui_sound_play(UI_SFX_BACK);
            }
            if (down) dirty = true;
        } else {
            if (down & HidNpadButton_Left)  move_selection(-1);
            if (down & HidNpadButton_Right) move_selection(1);
            if (down & HidNpadButton_Up)    move_selection(-GRID_COLS);
            if (down & HidNpadButton_Down)  move_selection(GRID_COLS);
            if (down & HidNpadButton_L)     move_selection(-GRID_PAGE);
            if (down & HidNpadButton_R)     move_selection(GRID_PAGE);
            if (down & HidNpadButton_A) {
                if (visible_count) apply_entry(visible[selected]);
            }
            if (down & HidNpadButton_B) {
                if (transfer_active && !transfer_absorbed) {
                    cancel_transfer();
                } else {
                    input_bus_set_menu(false);
                    button_nav = false;
                    ui_sound_play(UI_SFX_MODE);
                    dirty = true;
                }
            }
            if (down & HidNpadButton_X) {
                if (transfer_active && !transfer_absorbed) {
                    cancel_transfer();
                } else if (visible_count) {
                    amiibo_library_toggle_favorite(visible[selected]);
                    amiibo_library_save_favorites(UI_FAVORITES);
                    ui_sound_play(UI_SFX_FAVORITE);
                    if (tab_mode == 1) filter_library();
                    dirty = true;
                }
            }
            if (down & HidNpadButton_Y) {
                /* Y = Search everywhere (synchronized with Game Picker!) */
                open_keyboard(L("Поиск amiibo по названию или серии", "Search amiibo by name or series"),
                              search_query, sizeof(search_query), false);
            }
            if (down & HidNpadButton_Minus) {
                /* Minus = Open Game Picker */
                game_picker = true;
                rebuild_filtered_games();
                picker_pos = 0;
                for (int i = 0; i < filtered_game_count; i++) {
                    if (filtered_games[i] == selected_game) { picker_pos = i; break; }
                }
                ui_sound_play(UI_SFX_SELECT);
                dirty = true;
            }
            if (down & HidNpadButton_ZR) {
                tab_mode = (tab_mode + 1) % 3;
                filter_library();
                ui_sound_play(UI_SFX_SELECT);
            }
            if (down & HidNpadButton_ZL) {
                tab_mode = (tab_mode + 2) % 3;
                filter_library();
                ui_sound_play(UI_SFX_SELECT);
            }
            if (down & HidNpadButton_Plus) {
                reload_library();
                ui_sound_play(UI_SFX_SELECT);
            }
        }
    }
    return button_nav;
}

/* --- True 3D Perspective Acrylic Standee Renderer --- */
typedef struct { float x, y; } Pt2;

static Pt2 project_3d(float lx, float ly, float lz, float rot_y, float rot_x, float cx, float cy) {
    /* Rotate around Y (left/right), then X (up/down), then perspective-project */
    float cy_a = cosf(rot_y), sy_a = sinf(rot_y);
    float cx_a = cosf(rot_x), sx_a = sinf(rot_x);
    float x1 = lx * cy_a + lz * sy_a;
    float z1 = -lx * sy_a + lz * cy_a;
    float y2 = ly * cx_a - z1 * sx_a;
    float z2 = ly * sx_a + z1 * cx_a;
    const float focal = 600.0f;
    float scale = focal / (focal + z2);
    return (Pt2){ cx + x1 * scale, cy + y2 * scale };
}

static void draw_quad_col(Pt2 a, Pt2 b, Pt2 c, Pt2 d, SDL_Color col) {
    SDL_Vertex v[4] = {
        { { a.x, a.y }, col, { 0, 0 } },
        { { b.x, b.y }, col, { 1, 0 } },
        { { c.x, c.y }, col, { 0, 1 } },
        { { d.x, d.y }, col, { 1, 1 } }
    };
    int idx[6] = { 0, 1, 2, 1, 3, 2 };
    SDL_RenderGeometry(renderer, NULL, v, 4, idx, 6);
}

static void draw_quad_tex(SDL_Texture *tex, Pt2 a, Pt2 b, Pt2 c, Pt2 d, uint8_t alpha) {
    SDL_Color col = { 255, 255, 255, alpha };
    SDL_Vertex v[4] = {
        { { a.x, a.y }, col, { 0.0f, 0.0f } },
        { { b.x, b.y }, col, { 1.0f, 0.0f } },
        { { c.x, c.y }, col, { 0.0f, 1.0f } },
        { { d.x, d.y }, col, { 1.0f, 1.0f } }
    };
    int idx[6] = { 0, 1, 2, 1, 3, 2 };
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderGeometry(renderer, tex, v, 4, idx, 6);
}

/* Renders an amiibo figurine inside a thick, cartridge-like 3D acrylic block! */
static void draw_acrylic_standee(SDL_Texture *tex, float cx, float cy, float bw, float bh, float tilt_x, float tilt_y, uint8_t alpha) {
    float rot_y = clampf(tilt_x, -1.0f, 1.0f) * 0.45f;
    float rot_x = -clampf(tilt_y, -1.0f, 1.0f) * 0.30f;
    float hw = bw * 0.5f, hh = bh * 0.5f;
    float depth = 22.0f; /* Thick cartridge-like acrylic slab! */

    /* Front (z = -depth) and Back (z = +depth) 3D corners */
    Pt2 fTL = project_3d(-hw, -hh, -depth, rot_y, rot_x, cx, cy);
    Pt2 fTR = project_3d( hw, -hh, -depth, rot_y, rot_x, cx, cy);
    Pt2 fBL = project_3d(-hw,  hh, -depth, rot_y, rot_x, cx, cy);
    Pt2 fBR = project_3d( hw,  hh, -depth, rot_y, rot_x, cx, cy);

    Pt2 bTL = project_3d(-hw, -hh,  depth, rot_y, rot_x, cx, cy);
    Pt2 bTR = project_3d( hw, -hh,  depth, rot_y, rot_x, cx, cy);
    Pt2 bBL = project_3d(-hw,  hh,  depth, rot_y, rot_x, cx, cy);
    Pt2 bBR = project_3d( hw,  hh,  depth, rot_y, rot_x, cx, cy);

    /* 1) Back frosted glass plane */
    SDL_Color back_col = dark_mode ? (SDL_Color){ 58, 92, 128, 72 } : (SDL_Color){ 178, 214, 238, 86 };
    draw_quad_col(bTL, bTR, bBL, bBR, back_col);

    /* 2) Visible extruded acrylic edges with smooth alpha ramp near 0 (zero edge flicker!) */
    float ax_fade = clampf(fabsf(rot_y) / 0.08f, 0.0f, 1.0f);
    float ay_fade = clampf(fabsf(rot_x) / 0.08f, 0.0f, 1.0f);
    SDL_Color edge_col = dark_mode ? (SDL_Color){ 120, 212, 255, (uint8_t)(135.0f * ax_fade) }
                                   : (SDL_Color){ 125, 198, 236, (uint8_t)(160.0f * ax_fade) };
    SDL_Color edge_v   = dark_mode ? (SDL_Color){ 170, 230, 255, (uint8_t)(150.0f * ay_fade) }
                                   : (SDL_Color){ 240, 250, 255, (uint8_t)(195.0f * ay_fade) };
    if (rot_y > 0.001f)       draw_quad_col(bTL, fTL, bBL, fBL, edge_col);
    else if (rot_y < -0.001f) draw_quad_col(fTR, bTR, fBR, bBR, edge_col);
    if (rot_x > 0.001f)       draw_quad_col(bTL, bTR, fTL, fTR, edge_v);
    else if (rot_x < -0.001f) draw_quad_col(fBL, fBR, bBL, bBR, edge_v);

    /* 3) Front translucent acrylic face (clean sub-pixel quad, no jittery 1px integer outline!) */
    SDL_Color front_col = dark_mode ? (SDL_Color){ 210, 238, 255, 28 } : (SDL_Color){ 255, 255, 255, 118 };
    draw_quad_col(fTL, fTR, fBL, fBR, front_col);

    /* 4) Figurine artwork mapped onto the front plane with exact same 3D transform */
    if (tex) {
        int pw = 0, ph = 0;
        if (SDL_QueryTexture(tex, NULL, NULL, &pw, &ph) == 0 && pw > 0 && ph > 0) {
            float pad_w = bw * 0.86f, pad_h = bh * 0.86f;
            float ratio = fminf(pad_w / (float)pw, pad_h / (float)ph);
            float fw = (float)pw * ratio * 0.5f;
            float fh = (float)ph * ratio;
            float fy1 = hh - bh * 0.06f;
            float fy0 = fy1 - fh;
            Pt2 aTL = project_3d(-fw, fy0, -depth - 1.5f, rot_y, rot_x, cx, cy);
            Pt2 aTR = project_3d( fw, fy0, -depth - 1.5f, rot_y, rot_x, cx, cy);
            Pt2 aBL = project_3d(-fw, fy1, -depth - 1.5f, rot_y, rot_x, cx, cy);
            Pt2 aBR = project_3d( fw, fy1, -depth - 1.5f, rot_y, rot_x, cx, cy);
            draw_quad_tex(tex, aTL, aTR, aBL, aBR, alpha);
        }
    }

    /* 5) Specular Liquid Glass sheen gliding across the 3D acrylic face */
    if (sheen_tex) {
        float u_off = clampf(tilt_x * 0.35f + tilt_y * 0.20f, -0.35f, 0.35f);
        SDL_Color sc = { 255, 255, 255, dark_mode ? 54 : 88 };
        SDL_Vertex sv[4] = {
            { { fTL.x, fTL.y }, sc, { clampf(0.15f + u_off, 0.0f, 1.0f), 0.0f } },
            { { fTR.x, fTR.y }, sc, { clampf(0.85f + u_off, 0.0f, 1.0f), 0.0f } },
            { { fBL.x, fBL.y }, sc, { clampf(0.15f + u_off, 0.0f, 1.0f), 1.0f } },
            { { fBR.x, fBR.y }, sc, { clampf(0.85f + u_off, 0.0f, 1.0f), 1.0f } }
        };
        int idx[6] = { 0, 1, 2, 1, 3, 2 };
        SDL_SetTextureColorMod(sheen_tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(sheen_tex, sc.a);
        SDL_RenderGeometry(renderer, sheen_tex, sv, 4, idx, 6);
    }
}

static void draw_figurine_fit(SDL_Texture *tex, SDL_FRect box, uint8_t alpha, float scale_x, float scale_y) {
    if (!tex) return;
    int pw = 0, ph = 0;
    if (SDL_QueryTexture(tex, NULL, NULL, &pw, &ph) != 0 || pw <= 0 || ph <= 0) return;
    float ratio = fminf(box.w / (float)pw, box.h / (float)ph);
    float w = (float)pw * ratio * scale_x;
    float h = (float)ph * ratio * scale_y;
    SDL_FRect dst = { box.x + (box.w - w) * 0.5f, box.y + box.h - h, w, h };
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderCopyF(renderer, tex, NULL, &dst);
}

/* --- WOW Non-Linear Amiibo Transfer Beam Animation --- */
static void draw_transfer_overlay(bool connected, uint32_t now) {
    if (!transfer_active || transfer_index < 0 || (unsigned)transfer_index >= amiibo_count) return;
    const ThemePalette *p = T();
    float elapsed = (float)(now - transfer_start_at) / 1000.0f;
    float launch_t = ease_out_back(elapsed / 0.34f);

    float absorb_t = 0.0f;
    if (transfer_absorbed) {
        absorb_t = clampf((float)(now - transfer_done_at) / 560.0f, 0.0f, 1.0f);
    }

    /* Clean dim backdrop so the beam & figurine command full focus */
    uint8_t dim_a = (uint8_t)(clampf(elapsed / 0.22f, 0.0f, 1.0f) * (1.0f - ease_in_cubic(absorb_t)) * (dark_mode ? 175.0f : 138.0f));
    fill_rounded(0, 0, SCREEN_W, SCREEN_H, 0, (SDL_Color){ 10, 24, 42, dim_a });

    float hover = sinf(elapsed * 4.2f) * 8.0f;
    float warp_y = ease_in_cubic(absorb_t) * 430.0f;
    float cx = 640.0f + para_x * 0.20f * (1.0f - absorb_t);
    float cy = 378.0f - 28.0f * launch_t + hover * (1.0f - absorb_t) - warp_y;

    float portal_open = ease_out_cubic(elapsed / 0.28f) * (1.0f - ease_in_cubic(fmaxf(0.0f, absorb_t - 0.55f) / 0.45f));

    /* Vertical luminous energy tractor-beam rising from figurine straight into the top edge! */
    if (glow_tex && portal_open > 0.02f) {
        float beam_w = (190.0f + 26.0f * sinf(elapsed * 6.0f)) * portal_open * (1.0f + 0.35f * sinf(absorb_t * PI_F));
        SDL_FRect beam = { cx - beam_w * 0.5f, -40.0f, beam_w, cy + 160.0f };
        SDL_SetTextureColorMod(glow_tex, absorb_t > 0.01f ? 140 : 20, 218, 255);
        SDL_SetTextureAlphaMod(glow_tex, (uint8_t)(128.0f * portal_open * (1.0f - absorb_t * 0.6f)));
        SDL_RenderCopyF(renderer, glow_tex, NULL, &beam);

        /* Top-edge receiving portal bloom */
        float pulse = 1.0f + 0.10f * sinf(elapsed * 7.5f) + 0.55f * sinf(absorb_t * PI_F);
        float pw = 560.0f * portal_open * pulse;
        float ph = 170.0f * portal_open * pulse;
        SDL_FRect pg = { 640.0f - pw * 0.5f, -ph * 0.48f, pw, ph };
        SDL_SetTextureColorMod(glow_tex, absorb_t > 0.01f ? 170 : 20, 230, 255);
        SDL_SetTextureAlphaMod(glow_tex, (uint8_t)(225.0f * portal_open));
        SDL_RenderCopyF(renderer, glow_tex, NULL, &pg);
    }

    /* Clean centered portal status pill well below the top bar's right pills */
    if (portal_open > 0.1f) {
        int pill_y = (int)(-52.0f + 72.0f * portal_open);
        draw_glass_card(490, pill_y, 300, 44, 22, true, false, para_x * 14.0f);
        const char *status = transfer_absorbed ? L("Готово!", "Done!")
                           : connected ? L("Готово к чтению", "Ready to scan")
                           : L("Ожидание консоли...", "Waiting...");
        draw_text_mid(f_small, status, 640, pill_y + 22, transfer_absorbed ? p->mint : p->aqua_deep, 1, 276);
    }

    /* 3 staggered expanding NFC energy rings beneath the figurine */
    if (ring_tex && absorb_t < 0.75f) {
        for (int i = 0; i < 3; i++) {
            float phase = fmodf(elapsed * 0.85f + (float)i * 0.333f, 1.0f);
            float ease_r = ease_out_cubic(phase);
            float rw = 120.0f + 370.0f * ease_r;
            float rh = rw * 0.33f;
            uint8_t ra = (uint8_t)((1.0f - phase) * (1.0f - absorb_t) * 215.0f);
            SDL_FRect rd = { cx - rw * 0.5f, cy + 128.0f - rh * 0.5f, rw, rh };
            SDL_SetTextureColorMod(ring_tex, 36, 210, 255);
            SDL_SetTextureAlphaMod(ring_tex, ra);
            SDL_RenderCopyF(renderer, ring_tex, NULL, &rd);
        }
    }

    /* 24 light particles streaming upward into the top console portal */
    if (glow_tex) {
        for (int i = 0; i < 24; i++) {
            float seed = (float)i * 1.6180339f;
            float speed = 0.78f + 0.45f * fmodf(seed, 1.0f);
            float pt = fmodf(elapsed * speed + (float)i / 24.0f, 1.0f);
            float curve = ease_in_cubic(pt);
            float spread = (1.0f - curve * 0.78f) * (105.0f * sinf(seed * 7.3f + elapsed * 1.5f));
            float px = cx + spread;
            float py = (cy + 95.0f) * (1.0f - curve) + (-14.0f) * curve;
            float sz = (10.0f + 16.0f * sinf(pt * PI_F)) * (1.0f + 0.5f * absorb_t);
            uint8_t pa = (uint8_t)(sinf(pt * PI_F) * (1.0f - absorb_t * 0.7f) * 240.0f);
            SDL_FRect pr = { px - sz * 0.5f, py - sz * 0.5f, sz, sz };
            SDL_SetTextureColorMod(glow_tex, (i & 1) ? 200 : 40, 236, 255);
            SDL_SetTextureAlphaMod(glow_tex, pa);
            SDL_RenderCopyF(renderer, glow_tex, NULL, &pr);
        }
    }

    /* Halo behind figurine */
    if (glow_tex) {
        float hs = (360.0f + 36.0f * sinf(elapsed * 5.0f)) * (1.0f - 0.5f * absorb_t);
        SDL_FRect hg = { cx - hs * 0.5f, cy - hs * 0.5f, hs, hs };
        SDL_SetTextureColorMod(glow_tex, 120, 224, 255);
        SDL_SetTextureAlphaMod(glow_tex, (uint8_t)(165.0f * (1.0f - absorb_t)));
        SDL_RenderCopyF(renderer, glow_tex, NULL, &hg);
    }

    /* The figurine itself */
    SDL_Texture *tex = picture((unsigned)transfer_index);
    if (tex) {
        float base_s = 0.86f + 0.30f * launch_t;
        float sx = base_s * (1.0f - 0.52f * ease_in_cubic(absorb_t));
        float sy = base_s * (1.0f + 0.48f * sinf(absorb_t * PI_F));
        uint8_t fa = (uint8_t)(255.0f * (1.0f - ease_in_cubic(absorb_t)));
        SDL_FRect box = { cx - 150.0f, cy - 150.0f, 300.0f, 300.0f };
        draw_figurine_fit(tex, box, fa, sx, sy);
    }

    if (!transfer_absorbed) {
        draw_glass_card(554, 566, 172, 44, 22, false, false, 0.0f);
        if (button_nav) {
            const char *lbl = L("Отмена", "Cancel");
            int tw = 0, th = 0;
            TTF_SizeUTF8(f_small, lbl, &tw, &th);
            int sx0 = 640 - (22 + 8 + tw) / 2;
            draw_btn_badge(sx0, 588, "B", false);
            draw_text_mid(f_small, lbl, sx0 + 30, 588, p->ink, 0, 110);
        } else {
            draw_text_mid(f_small, L("Отмена", "Cancel"), 640, 588, p->ink, 1, 140);
        }
    }
}

static void draw_page_btn(int x, int y, int w, int h, bool is_next, bool show_cap) {
    const ThemePalette *p = T();
    int cy = y + h / 2;
    draw_glass_card(x, y, w, h, h / 2, false, false, 0.0f);
    const char *lbl = is_next ? L("Далее", "Next") : L("Назад", "Prev");
    int tw = 0, th = 0;
    TTF_SizeUTF8(f_tiny, lbl, &tw, &th);
    int cap_w = show_cap ? 28 : 0;
    int gap1 = 8, gap2 = show_cap ? 7 : 0;
    int chev_w = 8;
    int content_w = chev_w + gap1 + cap_w + gap2 + tw;
    int cur = x + (w - content_w) / 2;
    if (!is_next) {
        draw_chevron(cur + 4, cy, -1, p->ink);
        cur += chev_w + gap1;
        if (show_cap) { draw_btn_badge(cur, cy, "L", true); cur += cap_w + gap2; }
        draw_text_mid(f_tiny, lbl, cur, cy, p->ink, 0, tw + 4);
    } else {
        draw_text_mid(f_tiny, lbl, cur, cy, p->ink, 0, tw + 4);
        cur += tw + (show_cap ? gap2 : gap1);
        if (show_cap) { draw_btn_badge(cur, cy, "R", true); cur += cap_w + gap1; }
        draw_chevron(cur + 4, cy, 1, p->ink);
    }
}

/* --- Main Draw --- */
void controller_ui_draw(bool connected, bool ready) {
    uint32_t now = SDL_GetTicks();
    static bool old_connected, old_ready;
#ifdef __SWITCH__
    static const char *previous_guitar;
    const char *gstatus=guitar_status();
    if(previous_guitar!=gstatus){dirty=true;previous_guitar=gstatus;}
#endif
    if (connected != old_connected || ready != old_ready) dirty = true;

    if (screen_off) {
        if (!dirty && has_drawn) return;
        last_draw = now;
        has_drawn = true;
        dirty = false;
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
        return;
    }

    float target_x = clampf(gyro_tx + stick_tx * 0.7f, -1.0f, 1.0f) * 22.0f;
    float target_y = clampf(gyro_ty + stick_ty * 0.7f, -1.0f, 1.0f) * 14.0f;
    bool moving = fabsf(target_x - para_x) > 0.12f || fabsf(target_y - para_y) > 0.12f;
    bool anim_running = transfer_active || toast_active || nfc_dump_reading || (now - selection_changed_at < 260) || ((int32_t)(home_until - now) > 0);

    if (has_drawn && (now - last_draw < 16)) return;
    if (has_drawn && !dirty && !moving && !anim_running && !had_active_anim) return;

    last_draw = now;
    has_drawn = true;
    old_connected = connected;
    old_ready = ready;
    dirty = false;
    load_used = false;
    had_active_anim = anim_running;

    para_x += (target_x - para_x) * 0.18f;
    para_y += (target_y - para_y) * 0.18f;

    const ThemePalette *p = T();

    /* 1) Background */
    SDL_Texture *bg = dark_mode ? bg_dark : bg_light;
    if (bg) SDL_RenderCopy(renderer, bg, NULL, NULL);
    else {
        SDL_SetRenderDrawColor(renderer, dark_mode ? 18 : 240, dark_mode ? 26 : 247, dark_mode ? 38 : 253, 255);
        SDL_RenderClear(renderer);
    }

    /* 2) Minimal Airy Top Bar — baseline-aligned logo + status, bold labeled buttons on right */
    const int top_cy = 37;
    draw_text_mid(f_large, "amiiguitar", 38, top_cy, p->ink, 0, 200);
    int logo_w = 0, logo_h = 0, st_h = 0;
    TTF_SizeUTF8(f_large, "amiiguitar", &logo_w, &logo_h);
    TTF_SizeUTF8(f_small, "Ag", NULL, &st_h);
    /* Align status text baseline exactly with amiiguitar's baseline */
    int logo_base = top_cy - logo_h / 2 + TTF_FontAscent(f_large);
    int st_cy = logo_base - TTF_FontAscent(f_small) + st_h / 2;
    int st_x = 38 + logo_w + 18;
    SDL_Color st_col = connected ? p->mint : ready ? p->amber : p->muted;
    fill_rounded(st_x, st_cy - 5, 10, 10, 5, st_col);
#ifdef __SWITCH__
    char relay[112];
    snprintf(relay,sizeof relay,"S2 %s  |  Guitar %s", connected?"linked":ready?"pairing":"starting",gstatus);
    draw_text_mid(f_small, relay, st_x+18, st_cy, p->muted, 0, 600-st_x-18);
#else
    draw_text_mid(f_small, connected ? L("Подключено", "Connected") : ready ? L("Сопряжение", "Pairing") : L("Запуск...", "Starting..."),
                  st_x + 18, st_cy, p->muted, 0, 180);

#endif
    /* Top-right buttons: [Update] [Theme] [Sound] [Screen] [Exit] */
    UpdaterState ust = app_updater_state();
    draw_glass_card(622, 14, 130, 46, 23, ust == UPDATER_AVAILABLE, false, 0.0f);
    draw_icon(IC_RELOAD, 646, top_cy, 19,
              (ust == UPDATER_AVAILABLE || ust == UPDATER_READY_RESTART) ? p->mint
              : (ust == UPDATER_CHECKING || ust == UPDATER_DOWNLOADING) ? p->aqua_deep : p->ink);
    char ub[40];
    if (ust == UPDATER_CHECKING) snprintf(ub, sizeof(ub), "...");
    else if (ust == UPDATER_AVAILABLE) snprintf(ub, sizeof(ub), "%s", app_updater_latest_version());
    else if (ust == UPDATER_DOWNLOADING) snprintf(ub, sizeof(ub), "%d%%", app_updater_progress());
    else if (ust == UPDATER_READY_RESTART) snprintf(ub, sizeof(ub), "%s", L("Перезапуск", "Restart"));
    else snprintf(ub, sizeof(ub), "%s", L("Обновить", "Update"));
    draw_text_mid(f_tiny, ub, 664, top_cy,
                  (ust == UPDATER_AVAILABLE || ust == UPDATER_READY_RESTART) ? p->mint : p->ink, 0, 80);

    /* Top-right buttons: [Theme] [Sound] [Screen] [Exit] */
    draw_glass_card(762, 14, 110, 46, 23, false, false, 0.0f);
    draw_theme_icon(788, top_cy, dark_mode, dark_mode ? p->gold : p->ink);
    draw_text_mid(f_tiny, L("Тема", "Theme"), 808, top_cy, p->ink, 0, 56);

    draw_glass_card(882, 14, 106, 46, 23, false, false, 0.0f);
    draw_speaker(908, top_cy, ui_sound_is_muted(), ui_sound_is_muted() ? p->muted : p->ink);
    draw_text_mid(f_tiny, L("Звук", "Sound"), 928, top_cy, ui_sound_is_muted() ? p->muted : p->ink, 0, 54);

    draw_glass_card(998, 14, 112, 46, 23, false, false, 0.0f);
    draw_moon(1024, top_cy, p->aqua_deep);
    draw_text_mid(f_tiny, L("Экран", "Screen"), 1044, top_cy, p->ink, 0, 58);

    draw_glass_card(1120, 14, 124, 46, 23, false, false, 0.0f);
    draw_text_mid(f_small, L("Выход", "Exit"), 1182, top_cy, p->coral, 1, 104);

    /* 3) Clean 3-Zone Filter / Search Bar — inline button hints (-, Y, ZR) in Menu mode! */
    const int bar_cy = 105;
    draw_glass_card(36, 82, 370, 46, 23, game_picker || selected_game >= 0, false, 0.0f);
    int gtext_x = 56;
    if (selected_game >= 0) {
        SDL_Texture *gc = game_cover(selected_game);
        if (gc) {
            SDL_Rect cr = { 46, bar_cy - 15, 30, 30 };
            SDL_RenderCopy(renderer, gc, NULL, &cr);
            gtext_x = 84;
        }
    } else if (button_nav) {
        draw_btn_badge(48, bar_cy, "-", false);
        gtext_x = 78;
    } else {
        draw_all_games_icon(58, bar_cy, p->muted);
        gtext_x = 78;
    }
    draw_text_mid(f_small, selected_game < 0 ? L("Все игры", "All Games") : amiibo_games[selected_game],
                  gtext_x, bar_cy, selected_game >= 0 ? p->aqua_deep : p->ink, 0, 36 + 370 - gtext_x - 36);
    if (selected_game >= 0) draw_cross(384, bar_cy, 5, p->coral);
    else draw_chevron(384, bar_cy, 2, p->aqua_deep);

    /* Amiibo Search Pill — inline (Y) badge in Menu mode (synchronized with Game Picker!) */
    bool has_q = search_query[0] != 0;
    draw_glass_card(420, 82, 334, 46, 23, has_q, false, 0.0f);
    int sq_x = 466;
    if (button_nav) {
        draw_btn_badge(432, bar_cy, "Y", false);
        sq_x = 462;
    } else {
        draw_search_icon(444, bar_cy, has_q ? p->aqua_deep : p->muted);
    }
    draw_text_mid(f_small, has_q ? search_query : L("Поиск...", "Search..."), sq_x, bar_cy, has_q ? p->aqua_deep : p->muted, 0, 240);
    if (has_q) draw_cross(734, bar_cy, 5, p->coral);

    /* Segmented Tabs (A-Z / Favorites / Recent) — inline [ZR] badge in Menu mode! */
    draw_glass_card(768, 82, 476, 46, 23, false, false, 0.0f);
    int tab_x0 = button_nav ? 808 : 772;
    int tab_span = button_nav ? 432 : 468;
    int tab_w = tab_span / 3;
    if (button_nav) draw_btn_badge(775, bar_cy, "ZR", true);
    const char *tab_names[3] = { L("А–Я", "A–Z"), L("Избранное", "Favorites"), L("Недавние", "Recent") };
    for (unsigned t = 0; t < 3; t++) {
        int tx = tab_x0 + (int)t * tab_w;
        if (tab_mode == t) fill_rounded(tx, 86, tab_w - 2, 38, 19, p->aqua);
        draw_text_mid(f_small, tab_names[t], tx + tab_w / 2, bar_cy, tab_mode == t ? COL_WHITE : p->muted, 1, tab_w - 14);
    }

    /* 4) Left Gyro Liquid-Glass Showcase Stage (anchored solidly — 3D tilt & sheen, no wobbling!) */
    int sx = 36;
    int sy = 146;
    float tilt_nx = para_x / 22.0f;
    float tilt_ny = para_y / 14.0f;
    draw_glass_card(sx, sy, 444, 492, 26, false, false, para_x * 26.0f);

    if (visible_count) {
        unsigned sel_idx = visible[selected];
        AmiiboEntry *entry = &amiibo_entries[sel_idx];
        bool is_flying = transfer_active && transfer_index == (int)sel_idx;
        float pop = ease_out_back(clampf((float)(now - selection_changed_at) / 230.0f, 0.0f, 1.0f));

        /* Luminous aura (subtle counter-depth shift) */
        if (glow_tex) {
            SDL_FRect g = { (float)(sx + 72) - para_x * 0.28f, (float)(sy + 26) - para_y * 0.25f, 300.0f, 300.0f };
            SDL_SetTextureColorMod(glow_tex, p->aqua.r, p->aqua.g, p->aqua.b);
            SDL_SetTextureAlphaMod(glow_tex, dark_mode ? 62 : 82);
            SDL_RenderCopyF(renderer, glow_tex, NULL, &g);
        }
        /* Floor shadow + NFC pedestal disc */
        if (shadow_tex && !is_flying) {
            SDL_FRect sh = { (float)(sx + 102) + para_x * 0.14f, (float)(sy + 298) + para_y * 0.10f, 240.0f, 48.0f };
            SDL_RenderCopyF(renderer, shadow_tex, NULL, &sh);
        }
        fill_rounded(sx + 142, sy + 308, 160, 12, 6,
                     (SDL_Color){ p->aqua.r, p->aqua.g, p->aqua.b, is_flying ? 120 : 64 });

        /* Wide, thick 3D Acrylic Block cleanly framed inside showcase */
        if (!is_flying) {
            SDL_Texture *sel_tex = picture(sel_idx);
            if (sel_tex) {
                float fscale = 0.90f + 0.10f * pop;
                float block_w = 336.0f * fscale;
                float block_h = 264.0f * fscale;
                draw_acrylic_standee(sel_tex,
                                     (float)(sx + 222),
                                     (float)(sy + 174) + (1.0f - pop) * 14.0f,
                                     block_w, block_h, tilt_nx, tilt_ny, 255);
            } else {
                draw_text_mid(f_normal, entry->name, sx + 222, sy + 174, p->muted, 1, 360);
            }
        }

        /* Favorite Star Button drawn ON TOP of acrylic, with inline (X) hint in Menu mode! */
        if (button_nav) draw_btn_badge(sx + 354, sy + 37, "X", false);
        draw_glass_card(sx + 384, sy + 14, 46, 46, 23, entry->favorite, false, 0.0f);
        draw_star(sx + 407, sy + 37, 11, entry->favorite ? p->gold : p->muted);

        draw_text_mid(f_normal, entry->name, sx + 222, sy + 346, p->ink, 1, 404);
        char sub[180];
        snprintf(sub, sizeof(sub), "%s  ·  %u / %u", series_text(entry), selected + 1, visible_count);
        draw_text_mid(f_tiny, sub, sx + 222, sy + 378, p->muted, 1, 404);

        bool is_active = (amiibo_library_active() == (int)sel_idx);
        draw_glass_card(sx + 72, sy + 412, 300, 56, 28, false, true, 0.0f);
        int cta_cy = sy + 440;
        if (amiibo_library_error() != AMIIBO_ERROR_NONE) {
            draw_text_mid(f_small, library_error_text(amiibo_library_error()), sx + 222, cta_cy, COL_WHITE, 1, 276);
        } else if (is_active) {
            draw_text_mid(f_normal, L("Готово к чтению", "Ready to scan"), sx + 222, cta_cy, COL_WHITE, 1, 276);
        } else if (button_nav) {
            const char *lbl = L("Приложить", "Scan");
            int tw = 0, th = 0;
            TTF_SizeUTF8(f_normal, lbl, &tw, &th);
            int start_x = sx + 222 - (24 + 10 + tw) / 2;
            fill_rounded(start_x, cta_cy - 12, 24, 24, 12, COL_WHITE);
            draw_text_mid(f_tiny, "A", start_x + 12, cta_cy, p->aqua_deep, 1, 20);
            draw_text_mid(f_normal, lbl, start_x + 34, cta_cy, COL_WHITE, 0, 220);
        } else {
            draw_text_mid(f_normal, L("Приложить", "Scan"), sx + 222, cta_cy, COL_WHITE, 1, 276);
        }
    } else {
        if (!search_query[0] && selected_game < 0 && tab_mode == 0) {
            draw_text_mid(f_normal, L("Приложите amiibo к правому стику", "Tap an amiibo on the right stick"), sx + 222, sy + 216, p->ink, 1, 396);
            draw_text_mid(f_small, L("или положите .bin в /switch/amiiguitar/amiibo/", "or put .bin files in /switch/amiiguitar/amiibo/"), sx + 222, sy + 254, p->muted, 1, 396);
        } else {
            draw_text_mid(f_normal, L("Ничего не найдено", "Nothing found"), sx + 222, sy + 220, p->muted, 1, 380);
            draw_text_mid(f_small, L("Попробуйте другой запрос", "Try another search"), sx + 222, sy + 256, p->muted, 1, 380);
        }
    }

    /* 5) Right 2x3 Card Grid */
    unsigned page = visible_count ? (selected / GRID_PAGE) : 0;
    unsigned total_pages = visible_count ? ((visible_count + GRID_PAGE - 1) / GRID_PAGE) : 1;
    unsigned page_start = page * GRID_PAGE;

    for (int r = 0; r < GRID_ROWS; r++) {
        for (int c = 0; c < GRID_COLS; c++) {
            unsigned idx = page_start + (unsigned)(r * GRID_COLS + c);
            if (idx >= visible_count) continue;
            unsigned entry_idx = visible[idx];
            AmiiboEntry *e = &amiibo_entries[entry_idx];
            bool is_sel = (idx == selected);
            int cx = 500 + c * 254;
            int cy = 146 + r * 228 - (is_sel ? 3 : 0);

            draw_glass_card(cx, cy, 236, 212, 20, is_sel, false, is_sel ? para_x * 16.0f : 0.0f);

            SDL_Texture *tex = picture(entry_idx);
            if (tex) {
                SDL_FRect box = { (float)(cx + 44), (float)(cy + 14), 148.0f, 142.0f };
                draw_figurine_fit(tex, box, 255, 1.0f, 1.0f);
            }
            if (e->favorite) draw_star(cx + 214, cy + 20, 8, p->gold);
            draw_text_mid(f_small, e->name, cx + 118, cy + 182, is_sel ? p->aqua_deep : p->ink, 1, 208);
        }
    }

    /* Grid Pagination Footer — mathematically centered with draw_page_btn! */
    const int pg_cy = 623;
    if (page > 0) draw_page_btn(500, 606, button_nav ? 136 : 108, 34, false, button_nav);

    if (total_pages > 1) {
        char pg_buf[32];
        snprintf(pg_buf, sizeof(pg_buf), "%u / %u", page + 1, total_pages);
        draw_text_mid(f_small, pg_buf, 872, pg_cy, p->muted, 1, 160);
    }

    if (page + 1 < total_pages) {
        int pw = button_nav ? 136 : 108;
        draw_page_btn(1244 - pw, 606, pw, 34, true, button_nav);
    }

    /* 6) Bottom Dock — single clean centered Mode Toggle pill ([В игру] / [В меню]) */
    const int dock_cy = 685;
    draw_line(36, 654, 1244, 654, p->separator);

    draw_glass_card(530, 662, 220, 46, 23, !button_nav, false, 0.0f);
    if (button_nav) {
        draw_gamepad_icon(566, dock_cy, button_nav, p->aqua_deep);
        draw_btn_badge(592, dock_cy, "B", false);
        draw_text_mid(f_small, L("В игру", "Play"), 624, dock_cy, p->ink, 0, 110);
    } else {
        /* Pure touch button in Play mode (Capture belongs 1-to-1 to the connected console!) */
        draw_gamepad_icon(586, dock_cy, false, p->mint);
        draw_text_mid(f_small, L("В меню", "Menu"), 612, dock_cy, p->mint, 0, 110);

        draw_glass_card(360, 662, 150, 46, 23, false, false, 0.0f);
        draw_icon(IC_HOME, 392, dock_cy, 20, p->ink);
        draw_text_mid(f_small, "HOME", 412, dock_cy, p->ink, 0, 90);

        draw_glass_card(770, 662, 150, 46, 23, false, false, 0.0f);
        fill_rounded(796, dock_cy - 7, 14, 14, 7, (SDL_Color){ 0xE5, 0x48, 0x4D, 0xFF });
        draw_text_mid(f_small, L("Видео", "Video"), 818, dock_cy, p->ink, 0, 90);
    }

    /* 7) Game Picker Modal — every header item on cy = 104, footer on cy = 611 */
    if (game_picker) {
        const int mh_cy = 104;
        fill_rounded(0, 0, SCREEN_W, SCREEN_H, 0, p->modal_dim);
        draw_glass_card(110, 64, 1060, 586, 26, false, false, para_x * 10.0f);
        draw_text_mid(f_normal, L("Игры", "Games"), 140, mh_cy, p->ink, 0, 180);

        bool has_gq = game_search_query[0] != 0;
        draw_glass_card(350, 82, 420, 44, 22, has_gq, false, 0.0f);
        draw_search_icon(374, mh_cy, has_gq ? p->aqua_deep : p->muted);
        draw_text_mid(f_small, has_gq ? game_search_query : L("Найти игру...", "Find a game..."), 396, mh_cy,
                      has_gq ? p->aqua_deep : p->muted, 0, 326);
        if (has_gq) draw_cross(748, mh_cy, 5, p->coral);

        if (button_nav) {
            const HintItem mh[] = {
                { "Y", false, L("Поиск", "Search") },
                { "A", false, L("Выбрать", "Select") },
                { "B", false, L("Назад", "Back") }
            };
            draw_hint_row(1144, mh_cy, mh, 3, 2);
        }
        draw_line(134, 138, 1146, 138, p->separator);

        int page_g = picker_pos / GAME_MODAL_PAGE;
        int start_g = page_g * GAME_MODAL_PAGE;
        int total_gp = filtered_game_count > 0 ? ((filtered_game_count + GAME_MODAL_PAGE - 1) / GAME_MODAL_PAGE) : 1;

        if (filtered_game_count == 0) {
            draw_text_mid(f_normal, L("Игры не найдены", "No games found"), 640, 360, p->muted, 1, 400);
        } else {
            for (int row = 0; row < GAME_MODAL_ROWS; row++) {
                for (int col = 0; col < GAME_MODAL_COLS; col++) {
                    int pos = start_g + row * GAME_MODAL_COLS + col;
                    if (pos >= filtered_game_count) break;
                    int g_idx = filtered_games[pos];
                    int rx = 136 + col * 256;
                    int ry = 152 + row * 214 - (pos == picker_pos ? 3 : 0);
                    bool is_p = (pos == picker_pos);

                    draw_glass_card(rx, ry, 240, 198, 20, is_p, false, is_p ? para_x * 12.0f : 0.0f);

                    int cx = rx + 58, cy = ry + 14;
                    if (g_idx >= 0) {
                        SDL_Texture *cov = game_cover(g_idx);
                        if (cov) {
                            SDL_Rect cr = { cx, cy, 124, 124 };
                            SDL_RenderCopy(renderer, cov, NULL, &cr);
                        } else {
                            fill_rounded(cx, cy, 124, 124, 22, p->badge_bg);
                            draw_all_games_icon(cx + 62, cy + 62, p->muted);
                        }
                    } else {
                        fill_rounded(cx, cy, 124, 124, 22, p->badge_bg);
                        draw_all_games_icon(cx + 62, cy + 62, p->aqua_deep);
                    }

                    char cb[16];
                    snprintf(cb, sizeof(cb), "%u", g_idx < 0 ? amiibo_count : game_counts[g_idx]);
                    fill_rounded(rx + 184, ry + 10, 44, 26, 13, is_p ? p->aqua : p->card_body);
                    draw_text_mid(f_tiny, cb, rx + 206, ry + 23, is_p ? COL_WHITE : p->ink, 1, 40);

                    draw_text_mid(f_small, g_idx < 0 ? L("Все игры", "All Games") : amiibo_games[g_idx],
                                  rx + 120, ry + 168, is_p ? p->aqua_deep : p->ink, 1, 218);
                }
            }
        }

        const int mf_cy = 611;
        if (page_g > 0) draw_page_btn(136, 592, button_nav ? 148 : 114, 38, false, button_nav);
        if (total_gp > 1) {
            char gpb[32];
            snprintf(gpb, sizeof(gpb), "%d / %d", page_g + 1, total_gp);
            draw_text_mid(f_small, gpb, 640, mf_cy, p->muted, 1, 160);
        }
        if (page_g + 1 < total_gp) {
            int pw = button_nav ? 148 : 114;
            draw_page_btn(1144 - pw, 592, pw, 38, true, button_nav);
        }
    }

    /* 8) WOW Amiibo Transfer Beam Overlay */
    draw_transfer_overlay(connected, now);

    /* 8b) Physical Amiibo NFC Reading Pill */
    if (nfc_dump_reading) {
        float age = (float)(now - nfc_dump_started_at) / 1000.0f;
        float enter = ease_out_back(age / 0.22f);
        int py = (int)(-64.0f + 82.0f * enter);
        int px = 400, pw = 480, ph = 58;
        draw_glass_card(px, py, pw, ph, 24, true, false, 0.0f);
        int rx = px + 32, ry = py + 29;
        float pulse = fmodf(age * 1.8f, 1.0f);
        int rr = (int)(8.0f + pulse * 13.0f);
        uint8_t ring_a = (uint8_t)((1.0f - pulse) * 140.0f);
        fill_rounded(rx - rr, ry - rr, rr * 2, rr * 2, rr, (SDL_Color){ p->aqua.r, p->aqua.g, p->aqua.b, ring_a });
        fill_rounded(rx - 7, ry - 7, 14, 14, 7, p->aqua);
        char rbuf[96];
        snprintf(rbuf, sizeof(rbuf), "%s  %d%%", L("Чтение amiibo…", "Reading amiibo…"), nfc_dump_progress);
        draw_text_mid(f_small, rbuf, px + 60, py + 21, p->ink, 0, 390);
        int bx = px + 60, by = py + 38, bw = pw - 84, bh = 8;
        fill_rounded(bx, by, bw, bh, 4, (SDL_Color){ p->muted.r, p->muted.g, p->muted.b, 55 });
        int fw = (bw * nfc_dump_progress) / 100;
        if (fw < 8) fw = 8;
        if (fw > bw) fw = bw;
        fill_rounded(bx, by, fw, bh, 4, p->aqua);
    }

    /* 9) Clean Floating Liquid Glass Toast (no "Again" button) */
    if (toast_active && !transfer_active && !nfc_dump_reading) {
        float age = (float)(now - toast_at) / 1000.0f;
        float enter = ease_out_back(age / 0.25f);
        float fade = age > 2.6f ? 1.0f - clampf((age - 2.6f) / 0.4f, 0.0f, 1.0f) : 1.0f;
        if (fade > 0.02f) {
            int ty = (int)(-50.0f + 68.0f * enter);
            int t_cy = ty + 23;
            draw_glass_card(420, ty, 440, 46, 23, true, false, 0.0f);
            fill_rounded(438, t_cy - 9, 18, 18, 9, p->mint);
            draw_check(447, t_cy, COL_WHITE);
            draw_text_mid(f_small, toast_text, 650, t_cy, p->ink, 1, 368);
        }
    }

    /* 10) Visual 3-card Nintendo-style onboarding (zero numbered slop lists, zero missing glyphs!) */
    if (welcome_open) {
        fill_rounded(0, 0, SCREEN_W, SCREEN_H, 0, p->modal_dim);
        draw_glass_card(180, 126, 920, 468, 28, false, false, 0.0f);

        draw_text_mid(f_large, "amiiguitar", 640, 178, p->ink, 1, 400);

        /* 3 visual feature tiles side-by-side */
        const char *t_head[3] = {
            L("Сопряжение", "Pair Console"),
            L("Меню и Игра", "Menu & Play"),
            L("Скан amiibo", "Scan amiibo")
        };
        const char *t_line1[3] = {
            L("Откройте «Контроллеры»", "Open Controllers"),
            L("Кнопка «В игру» отдаёт", "Tap Play to send all"),
            L("Тапайте любую фигурку", "Tap any figurine")
        };
        const char *t_line2[3] = {
            L("на второй консоли", "on your other console"),
            L("все кнопки и гироскоп", "buttons & gyro to game"),
            L("прямо во время игры", "right while playing")
        };
        for (int i = 0; i < 3; i++) {
            int cx = 216 + i * 288;
            int cy = 224;
            draw_glass_card(cx, cy, 272, 244, 22, false, false, 0.0f);
            int icx = cx + 136, icy = cy + 68;
            SDL_Color tint = (i == 0) ? p->mint : (i == 1) ? p->aqua : p->gold;
            fill_rounded(icx - 36, icy - 36, 72, 72, 22, (SDL_Color){ tint.r, tint.g, tint.b, 38 });
            if (i == 0) {
                draw_icon(IC_GAMEPAD, icx, icy, 40, tint);
            } else if (i == 1) {
                /* Crisp large Capture button glyph */
                fill_rounded(icx - 18, icy - 18, 36, 36, 9, tint);
                fill_rounded(icx - 9, icy - 9, 18, 18, 9, p->card_body);
            } else {
                draw_icon(IC_STAR, icx, icy, 38, tint);
            }
            draw_text_mid(f_normal, t_head[i], icx, cy + 138, p->ink, 1, 244);
            draw_text_mid(f_tiny, t_line1[i], icx, cy + 178, p->muted, 1, 244);
            draw_text_mid(f_tiny, t_line2[i], icx, cy + 202, p->muted, 1, 244);
        }

        draw_glass_card(500, 508, 280, 52, 26, false, true, 0.0f);
        const char *go = L("Начать", "Start");
        int tw = 0, th = 0;
        TTF_SizeUTF8(f_normal, go, &tw, &th);
        int gx0 = 640 - (24 + 10 + tw) / 2;
        fill_rounded(gx0, 522, 24, 24, 12, COL_WHITE);
        draw_text_mid(f_tiny, "A", gx0 + 12, 533, p->aqua_deep, 1, 20);
        draw_text_mid(f_normal, go, gx0 + 34, 534, COL_WHITE, 0, 160);
    }

    if (restart_open) {
        fill_rounded(0, 0, SCREEN_W, SCREEN_H, 0, p->modal_dim);
        draw_glass_card(380, 230, 520, 280, 28, false, false, 0.0f);
        draw_icon(IC_RELOAD, 640, 286, 34, p->mint);
        draw_text_mid(f_normal, L("Обновление установлено", "Update installed"), 640, 342, p->ink, 1, 460);
        char rsub[96];
        snprintf(rsub, sizeof(rsub), "%s %s", L("Перезапустите amiiguitar, чтобы открыть", "Restart amiiguitar to open"), app_updater_latest_version());
        draw_text_mid(f_small, rsub, 640, 384, p->muted, 1, 460);

        const char *r_label[2] = { L("Позже", "Later"), L("Перезапустить", "Restart") };
        const char *r_key[2] = { "B", "A" };
        for (int i = 0; i < 2; i++) {
            int bx = i == 0 ? 402 : 652;
            draw_glass_card(bx, 432, 226, 56, 28, false, i == 1, 0.0f);
            int tw = 0, th = 0;
            TTF_SizeUTF8(f_small, r_label[i], &tw, &th);
            int kx = bx + 113 - (24 + 10 + tw) / 2;
            fill_rounded(kx, 448, 24, 24, 12, i == 1 ? COL_WHITE : p->muted);
            draw_text_mid(f_tiny, r_key[i], kx + 12, 459, i == 1 ? p->aqua_deep : COL_WHITE, 1, 20);
            draw_text_mid(f_small, r_label[i], kx + 34, 460, i == 1 ? COL_WHITE : p->ink, 0, 170);
        }
    }

#ifdef UI_PREVIEW
    {
        const char *out_path = getenv("UI_PREVIEW_OUT");
        if (!out_path || !*out_path) out_path = "/tmp/native-pro-ui.png";
        SDL_Surface *preview = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_RGBA32);
        if (preview) {
            SDL_RenderReadPixels(renderer, NULL, preview->format->format, preview->pixels, preview->pitch);
            IMG_SavePNG(preview, out_path);
            SDL_FreeSurface(preview);
        }
    }
#endif
    SDL_RenderPresent(renderer);
}
