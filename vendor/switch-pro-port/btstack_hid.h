/* Switch Lite port of JereDev-Source/esp32-switch-controller (GPL-3.0).
 * https://github.com/JereDev-Source/esp32-switch-controller/blob/1c196e4785eebdfa5f795d5c2d283dc6424bf7d4/main/btstack_hid.h
 * Original license: ../esp32-switch-controller/LICENSE
 * Protocol logic retained unchanged; ESP logging/types provided by local shims.
 */
#pragma once

#include "esp_err.h"
#include <stdint.h>

extern uint8_t g_esp32_mac[6];

esp_err_t btstack_hid_init(void);
void btstack_hid_send_input_report(const uint8_t *data, uint16_t len);
