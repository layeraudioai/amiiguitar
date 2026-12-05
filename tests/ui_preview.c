#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include "controller_ui.h"
#include "amiibo_library.h"
#include "nfc_mcu.h"
#include "ui_host_buttons.h"

static void tap(int x, int y) {
    controller_ui_input(0, x, y, true);
    controller_ui_input(0, x, y, false);
}

int main(void) {
    assert(controller_ui_init());
    controller_ui_gyro(0.35f, -0.20f);
    SDL_Delay(50);
    controller_ui_draw(true, true);

    /* 1) Default mode is Menu (button_nav = true); touch showcase still applies directly */
    assert(controller_ui_input(0, 0, 0, false));
    tap(250, 350); /* tap left showcase figurine */
    assert(amiibo_library_active() >= 0);
    assert(nfc_diagnostics().present);
    SDL_Delay(80);
    controller_ui_draw(true, true);

    /* 2) Cancel active transfer via tap, then test Play mode direct scan & backdrop blocking */
    tap(640, 588); /* cancel active transfer */
    assert(amiibo_library_active() == -1);
    tap(640, 685); /* center pill -> Play mode */
    assert(!controller_ui_input(0, 0, 0, false));
    tap(258, 586); /* tap Scan button in Play mode -> MUST send amiibo! */
    assert(amiibo_library_active() >= 0);
    assert(nfc_diagnostics().present);
    tap(800, 300); /* tap backdrop during active transfer -> cancels transfer, doesn't click grid */
    assert(amiibo_library_active() == -1);
    tap(640, 685); /* center pill -> back to Menu mode */
    assert(controller_ui_input(HidNpadButton_Right, 0, 0, false));
    controller_ui_input(HidNpadButton_A, 0, 0, false);
    int active = amiibo_library_active();
    assert(active >= 0);

    /* 4) Complete virtual NFC read; UI absorbs and removes tag after animation */
    uint8_t reply[34], cfg[] = { 0x21, 0, 4 }, packet[49] = { 0x11 };
    nfc_power(1);
    nfc_config(cfg, 3, reply);
    packet[10] = 2; packet[11] = 6;
    assert(nfc_command(packet, sizeof(packet)));
    nfc_commit(); nfc_commit(); nfc_commit();
    controller_ui_input(0, 0, 0, false);
    SDL_Delay(700);
    controller_ui_input(0, 0, 0, false);
    assert(amiibo_library_active() == -1);
    assert(!nfc_diagnostics().present);

    /* 5) Game picker + game search + compatibility filter */
    tap(160, 105);
    controller_ui_set_game_search("Zelda");
    controller_ui_input(HidNpadButton_A, 0, 0, false);
    controller_ui_input(HidNpadButton_A, 0, 0, false);
    assert(amiibo_library_active() >= 0);

    /* 6) Cancel active transfer, then test amiibo search, dark theme & screen-off wake */
    controller_ui_input(HidNpadButton_B, 0, 0, false);
    controller_ui_set_search("Link");
    controller_ui_set_dark(true);
    controller_ui_draw(true, true);
    tap(1050, 37); /* Screen button -> screen off */
    assert(controller_ui_screen_off());
    controller_ui_draw(true, true);
    tap(640, 360); /* any tap wakes screen */
    assert(!controller_ui_screen_off());

    controller_ui_exit();
    puts("PASS: unified library, direct touch apply, button-nav toggle, NFC absorption, game/amiibo search, dark theme, screen-off");
    return 0;
}
