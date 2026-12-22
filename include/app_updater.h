#pragma once
#include <stdbool.h>

typedef enum {
    UPDATER_IDLE = 0,
    UPDATER_CHECKING,
    UPDATER_AVAILABLE,    /* New amiiguitar.nro release available */
    UPDATER_DOWNLOADING,  /* Downloading new amiiguitar.nro */
    UPDATER_READY_RESTART,/* New amiiguitar.nro downloaded; replaces the running file on exit */
    UPDATER_ERROR
} UpdaterState;

void app_updater_start(void);
void app_updater_stop(void);
void app_updater_check_now(void);
void app_updater_install_nro(void);
void app_updater_prioritize_art(const char *amiibo_id);
void app_updater_prioritize_cover(int game);
bool app_updater_cover_path(int game, char *out, unsigned size);
UpdaterState app_updater_state(void);
int app_updater_progress(void);
const char *app_updater_latest_version(void);
bool app_updater_take_games_updated(void);
bool app_updater_take_checked_ok(void);
bool app_updater_take_offline_error(void);
bool app_updater_take_art_ready(void);
bool app_updater_take_installed(void);
bool app_updater_take_install_failed(void);
void app_updater_request_relaunch(void);
void app_updater_finish(void);
