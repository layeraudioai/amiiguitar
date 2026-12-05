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

typedef struct {
    NfcDumpState state;
    int progress;           /* 0..100 while reading */
    char error[96];         /* short message when NFC_DUMP_ERROR */
    uint8_t data[540];      /* raw 540-byte NTAG215 dump when NFC_DUMP_DONE */
    uint8_t uid[10];
    uint8_t uid_len;
    char id[17];            /* 16 lowercase hex chars from data[84..91] */
    bool available;         /* true if NFC reader service initialized */
} NfcDumpStatus;

void nfc_dumper_start(void);
void nfc_dumper_stop(void);

/* Polling switches the right stick NFC MCU into 60 Hz report mode and degrades the IMU,
 * so the reader runs only while the caller enables it. */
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
