/* Switch Lite port of JereDev-Source/esp32-switch-controller (GPL-3.0).
 * https://github.com/JereDev-Source/esp32-switch-controller/blob/1c196e4785eebdfa5f795d5c2d283dc6424bf7d4/main/controller_state.c
 * Original license: ../esp32-switch-controller/LICENSE
 * Protocol logic retained unchanged; ESP logging/types provided by local shims.
 */
/**
 * @file controller_state.c
 * @brief Implementación del estado del controlador.
 */
#include "controller_state.h"
#include <string.h>

/* Estado global del controlador */
static controller_state_t s_ctrl_state;

void controller_state_init(controller_state_t *state)
{
    memset(state, 0, sizeof(*state));
    /* Centro del stick: 0x800 (2048 de 4095) */
    state->left_stick_x  = 0x800;
    state->left_stick_y  = 0x800;
    state->right_stick_x = 0x800;
    state->right_stick_y = 0x800;
}

controller_state_t *controller_state_get(void)
{
    return &s_ctrl_state;
}
