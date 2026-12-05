#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define AMIIBO_MAX 4096
typedef struct {
    char id[17], name[128], series[96];
    unsigned type;
    char custom_base[512];
    uint64_t games[4];
    unsigned last_used;
    bool favorite;
} AmiiboEntry;
#define AMIIBO_GAME_MAX 256
extern char amiibo_games[AMIIBO_GAME_MAX][160];
extern unsigned amiibo_game_count;
void amiibo_library_games(const char *path);
bool amiibo_library_supports(unsigned index,int game);
extern AmiiboEntry amiibo_entries[AMIIBO_MAX];
extern unsigned amiibo_count;
bool amiibo_library_open(const char *root);
unsigned amiibo_library_scan(const char *directory);
bool amiibo_library_load(unsigned index);
void amiibo_library_remove(void);
int amiibo_library_active(void);
const char *amiibo_library_error(void);
bool amiibo_library_path(unsigned index, const char *extension, char *out, size_t size);
void amiibo_library_load_favorites(const char *path);
void amiibo_library_save_favorites(const char *path);
bool amiibo_library_toggle_favorite(unsigned index);
unsigned amiibo_library_game_count_for(int game);
