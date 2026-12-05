#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NFC_DUMP_IDLE = 0,
    NFC_DUMP_READING,
    NFC_DUMP_DONE,
    NFC_DUMP_ERROR,
} NfcDumpState;

typedef enum {
    NFC_DUMP_ERROR_NONE = 0,
    NFC_DUMP_ERROR_READ,
    NFC_DUMP_ERROR_NOT_AMIIBO,
    NFC_DUMP_ERROR_BLANK,
} NfcDumpError;

typedef struct {
    NfcDumpState state;
    int progress;           /* 0..100 while reading */
    NfcDumpError error;
    uint8_t data[540];      /* raw 540-byte NTAG215 dump when NFC_DUMP_DONE */
    uint8_t uid[10];
    uint8_t uid_len;
    char id[17];            /* 16 lowercase hex chars from data[84..91] */
    bool available;         /* true if NFC reader service initialized */
} NfcDumpStatus;

void nfc_dumper_start(void);
void nfc_dumper_stop(void);

/* The reader starts polling once the caller enables it (after Bluetooth is ready). */
void nfc_dumper_set_enabled(bool enabled);

/* Non-blocking snapshot of current state. When state is DONE or ERROR,
 * calling nfc_dumper_poll() consumes that event and resets internal state to IDLE. */
void nfc_dumper_poll(NfcDumpStatus *out);

/* Save a 540-byte NTAG215 dump to `dir` using a sanitized filename derived from `name_hint` (or `id`).
 * If a file with identical 7-byte UID + 8-byte amiibo ID already exists in `dir`, sets *already_existed = true
 * and returns its path without duplicating. */
bool nfc_dumper_save(const char *dir, const uint8_t data[540], const char *id,
                     const char *name_hint, char *saved_path, size_t path_size,
                     bool *already_existed);
