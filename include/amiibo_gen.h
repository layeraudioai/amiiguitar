#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "amiibo_keys.h"

#define AMIIBO_TAG_SIZE 540

/* Builds a fresh, never-used NTAG215 for an amiibo ID (16 hex chars), signed and encrypted with the console keys. */
bool amiibo_gen_create(const uint8_t keys[AMIIBO_KEYS_SIZE], const char *id_hex, const uint8_t uid[7],
                       const uint8_t salt[32], uint8_t tag[AMIIBO_TAG_SIZE]);

/* Same as amiibo_gen_create with this console's keys, a random NXP UID and a random keygen salt. */
bool amiibo_gen_random(const char *id_hex, uint8_t tag[AMIIBO_TAG_SIZE]);

/* Decrypts a tag and checks both HMACs; used by tests. */
bool amiibo_gen_unpack(const uint8_t keys[AMIIBO_KEYS_SIZE], const uint8_t tag[AMIIBO_TAG_SIZE], uint8_t plain[AMIIBO_TAG_SIZE]);
