#pragma once
#include <stdbool.h>
#include <stdint.h>

#define AMIIBO_KEYS_SIZE 160

/* Retail amiibo master keys in key_retail.bin layout: data key ("unfixed infos"), then tag key ("locked secret"). */
bool amiibo_keys_verify(const uint8_t keys[AMIIBO_KEYS_SIZE]);
void amiibo_keys_kek_from_master_key(const uint8_t master_key_00[16], uint8_t kek[16]);
bool amiibo_keys_from_kek(const uint8_t kek[16], uint8_t keys[AMIIBO_KEYS_SIZE]);
bool amiibo_keys_master_key_from_prod_keys(const char *path, uint8_t master_key_00[16]);
bool amiibo_keys_read_file(const char *path, uint8_t keys[AMIIBO_KEYS_SIZE]);

/* Loads cached keys or derives them from this console (spl, then prod.keys) and caches the result on SD. */
bool amiibo_keys_get(uint8_t keys[AMIIBO_KEYS_SIZE]);
