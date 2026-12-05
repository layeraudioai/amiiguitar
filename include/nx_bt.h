#pragma once
#include <stdbool.h>
#include "hci_transport.h"
void app_log(const char *fmt, ...);
bool nx_bt_acquire(void);
void nx_bt_release(void);
void nx_bt_poll(void);
bool nx_bt_failed(void);
const hci_transport_t *nx_bt_transport(void);
const hci_transport_config_uart_t *nx_bt_config(void);
