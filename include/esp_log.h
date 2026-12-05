#pragma once
#include "nx_bt.h"
#include <inttypes.h>
#define ESP_LOG_INFO 1
#define ESP_LOG_DEBUG 2
#define ESP_LOGI(tag, fmt, ...) do { if (0) app_log("%s: " fmt, tag, ##__VA_ARGS__); } while (0)
#define ESP_LOGW(tag, fmt, ...) app_log("%s: " fmt, tag, ##__VA_ARGS__)
#define ESP_LOGE ESP_LOGW
#define ESP_LOGD(tag, ...) ((void)(tag))
#define ESP_LOGV(tag, ...) ((void)(tag))
// Never forward raw buffers: pairing subcommands can contain authentication data.
#define ESP_LOG_BUFFER_HEX_LEVEL(...) ((void)0)
