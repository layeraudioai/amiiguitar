#pragma once
#include <stdbool.h>
#include <stdint.h>
bool controller_ui_init(void);
void controller_ui_exit(void);
void controller_ui_draw(bool connected, bool ready);
/* Return true while the library consumes physical game controls. */
bool controller_ui_input(uint64_t down, int touch_x, int touch_y, bool touched);
void controller_ui_touch_edges(bool down, int dx, int dy, bool up, int ux, int uy);
uint8_t controller_ui_buttons(void);
bool controller_ui_quit(void);
void controller_ui_axes(int lx, int ly, int rx, int ry);
void controller_ui_gyro(float gx, float gy);
bool controller_ui_screen_off(void);
void controller_ui_set_search(const char *query);
void controller_ui_set_game_search(const char *query);
void controller_ui_set_dark(bool dark);
void controller_ui_set_english(bool english);
void controller_ui_show_welcome(void);
/* Touch-only HOME and video capture for the remote console: HOS never hands the physical buttons to the app. */
bool controller_ui_home_held(void);
bool controller_ui_take_video(void);
