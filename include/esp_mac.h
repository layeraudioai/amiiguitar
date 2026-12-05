#pragma once
#include <stdint.h>
#include <string.h>
#define ESP_MAC_BT 0
extern uint8_t port_identity[6];
static inline int esp_read_mac(uint8_t *out,int type) {
    (void)type;memcpy(out,port_identity,6);return 0;
}
