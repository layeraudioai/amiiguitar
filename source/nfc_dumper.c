#include "nfc_dumper.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#ifdef __SWITCH__
#include <switch.h>
#include <stdatomic.h>

extern void app_log(const char *fmt, ...);

static Thread dump_thread;
static bool dump_thread_created = false;
static atomic_bool dump_stop = false;
static atomic_bool dump_enabled = false;
static Mutex dump_mutex;
static bool dump_mutex_init = false;
static NfcDumpStatus dump_status;

static void set_state_reading(int pct) {
    mutexLock(&dump_mutex);
    dump_status.state = NFC_DUMP_READING;
    dump_status.progress = pct;
    dump_status.error[0] = 0;
    mutexUnlock(&dump_mutex);
}

static void set_state_error(const char *msg) {
    mutexLock(&dump_mutex);
    dump_status.state = NFC_DUMP_ERROR;
    dump_status.progress = 0;
    snprintf(dump_status.error, sizeof(dump_status.error), "%s", msg ? msg : "Read failed");
    mutexUnlock(&dump_mutex);
}

static void set_state_done(const uint8_t data[540], const NfcTagUid *uid) {
    mutexLock(&dump_mutex);
    memcpy(dump_status.data, data, 540);
    memset(dump_status.uid, 0, sizeof(dump_status.uid));
    dump_status.uid_len = uid->uid_length > 10 ? 10 : uid->uid_length;
    memcpy(dump_status.uid, uid->uid, dump_status.uid_len);
    for (unsigned i = 0; i < 8; i++)
        snprintf(dump_status.id + 2 * i, 3, "%02x", data[84 + i]);
    dump_status.id[16] = 0;
    dump_status.progress = 100;
    dump_status.error[0] = 0;
    dump_status.state = NFC_DUMP_DONE;
    mutexUnlock(&dump_mutex);
}

/* Read all 135 pages (540 bytes) of an NTAG215 tag via nfc:sys passthrough.
 * Uses FAST_READ (0x3A) in 16-page chunks with fallback to standard READ (0x30). */
static bool read_ntag215(const NfcDeviceHandle *handle, uint8_t out[540]) {
    memset(out, 0, 540);
    const u64 timeout_ns = 1500000000ULL; /* 1.5 s per command */
    const unsigned total_pages = 135;    /* 135 * 4 = 540 bytes */
    bool use_fast_read = true;

    nfcKeepPassThroughSession(handle);

    unsigned page = 0;
    while (page < total_pages && !atomic_load(&dump_stop)) {
        if (use_fast_read) {
            unsigned end_page = page + 15;
            if (end_page >= total_pages) end_page = total_pages - 1;
            unsigned expected = (end_page - page + 1) * 4;
            uint8_t cmd[3] = { 0x3A, (uint8_t)page, (uint8_t)end_page };
            uint8_t reply[80] = { 0 };
            u64 out_size = 0;
            Result rc = nfcSendCommandByPassThrough(handle, timeout_ns, cmd, sizeof(cmd),
                                                    reply, sizeof(reply), &out_size);
            if (R_SUCCEEDED(rc) && out_size >= expected) {
                memcpy(out + page * 4, reply, expected);
                page = end_page + 1;
                set_state_reading((int)(page * 100 / total_pages));
                continue;
            }
            /* Fallback to 4-page READ (0x30) if FAST_READ is rejected */
            app_log("NFC: FAST_READ failed at page %u (rc=%08X, sz=%llu), falling back to READ",
                    page, rc, (unsigned long long)out_size);
            use_fast_read = false;
        }

        uint8_t cmd[2] = { 0x30, (uint8_t)page };
        uint8_t reply[24] = { 0 };
        u64 out_size = 0;
        Result rc = nfcSendCommandByPassThrough(handle, timeout_ns, cmd, sizeof(cmd),
                                                reply, sizeof(reply), &out_size);
        if (R_FAILED(rc) || out_size < 16) {
            app_log("NFC: READ failed at page %u (rc=%08X, sz=%llu)",
                    page, rc, (unsigned long long)out_size);
            nfcReleasePassThroughSession(handle);
            return false;
        }
        unsigned pages_left = total_pages - page;
        unsigned copy_pages = pages_left < 4 ? pages_left : 4;
        memcpy(out + page * 4, reply, copy_pages * 4);
        page += copy_pages;
        set_state_reading((int)(page * 100 / total_pages));
    }

    nfcReleasePassThroughSession(handle);
    return !atomic_load(&dump_stop) && page >= total_pages;
}

static bool uid_equals(const NfcTagUid *a, const uint8_t *b, uint8_t b_len) {
    if (!b_len || a->uid_length != b_len) return false;
    return memcmp(a->uid, b, b_len) == 0;
}

static void nfc_dumper_worker(void *arg) {
    (void)arg;
    while (!atomic_load(&dump_stop) && !atomic_load(&dump_enabled)) {
        svcSleepThread(100000000ULL);
    }

    if (atomic_load(&dump_stop)) return;

    Result rc = nfcInitialize(NfcServiceType_System);
    if (R_FAILED(rc)) {
        app_log("NFC dumper: nfcInitialize(System) failed: %08X", rc);
        return;
    }

    bool enabled = false;
    if (R_SUCCEEDED(nfcIsNfcEnabled(&enabled)) && !enabled) {
        app_log("NFC dumper: NFC disabled in system");
    }

    mutexLock(&dump_mutex);
    dump_status.available = true;
    mutexUnlock(&dump_mutex);
    app_log("NFC dumper: ready (nfc:sys)");

    NfcDeviceHandle active_handle = { 0 };
    bool have_device = false;
    bool detecting = false;
    uint8_t last_uid[10] = { 0 };
    uint8_t last_uid_len = 0;

    while (!atomic_load(&dump_stop)) {
        if (!atomic_load(&dump_enabled)) {
            if (detecting) {
                nfcStopDetection(&active_handle);
                detecting = false;
            }

            last_uid_len = 0;
            svcSleepThread(100000000ULL);
            continue;
        }

        if (!have_device) {
            NfcDeviceHandle handles[8];
            s32 count = 0;
            rc = nfcListDevices(&count, handles, 8);
            if (R_SUCCEEDED(rc) && count > 0) {
                active_handle = handles[0];
                have_device = true;
                detecting = false;
                app_log("NFC dumper: found %d NFC device(s)", count);
            } else {
                svcSleepThread(500000000ULL); /* 500 ms */
                continue;
            }
        }

        if (!detecting) {
            rc = nfcStartDetection(&active_handle, NfcProtocol_TypeA);
            if (R_SUCCEEDED(rc)) {
                detecting = true;
            } else {
                /* Device may have been detached */
                have_device = false;
                svcSleepThread(500000000ULL);
                continue;
            }
        }

        NfcDeviceState dev_state = NfcDeviceState_Initialized;
        rc = nfcGetDeviceState(&active_handle, &dev_state);
        if (R_FAILED(rc)) {
            nfcStopDetection(&active_handle);
            have_device = false;
            detecting = false;
            last_uid_len = 0;
            svcSleepThread(400000000ULL);
            continue;
        }

        if (dev_state == NfcDeviceState_TagFound) {
            NfcTagInfo info;
            memset(&info, 0, sizeof(info));
            rc = nfcGetTagInfo(&active_handle, &info);
            if (R_SUCCEEDED(rc) && info.uid.uid_length > 0) {
                if (!uid_equals(&info.uid, last_uid, last_uid_len)) {
                    /* Remember UID so holding the same figurine does not re-trigger */
                    last_uid_len = info.uid.uid_length > 10 ? 10 : info.uid.uid_length;
                    memcpy(last_uid, info.uid.uid, last_uid_len);

                    if (info.tag_type != NfcTagType_Type2) {
                        app_log("NFC dumper: unsupported tag type 0x%X", info.tag_type);
                        set_state_error("Not an amiibo (NTAG215)");
                    } else {
                        set_state_reading(5);
                        uint8_t dump[540];
                        if (read_ntag215(&active_handle, dump)) {
                            /* Basic sanity check: amiibo model ID at 0x54..0x5B must not be all 00/FF */
                            bool all_zero = true, all_ff = true;
                            for (int i = 0; i < 8; i++) {
                                if (dump[84 + i] != 0x00) all_zero = false;
                                if (dump[84 + i] != 0xFF) all_ff = false;
                            }
                            if (all_zero || all_ff) {
                                set_state_error("Blank or invalid NTAG215");
                            } else {
                                app_log("NFC dumper: read 540B OK");
                                set_state_done(dump, &info.uid);
                            }
                        } else {
                            set_state_error("Hold amiibo steady on stick");
                            /* Allow immediate retry without removing if read failed */
                            last_uid_len = 0;
                        }
                    }
                }
            }
            svcSleepThread(120000000ULL); /* 120 ms */
        } else if (dev_state == NfcDeviceState_TagRemoved || dev_state == NfcDeviceState_Initialized) {
            last_uid_len = 0;
            nfcStopDetection(&active_handle);
            detecting = false;
            svcSleepThread(100000000ULL);
        } else {
            /* SearchingForTag */
            last_uid_len = 0;
            svcSleepThread(100000000ULL); /* 100 ms */
        }
    }

    if (have_device && detecting) {
        nfcStopDetection(&active_handle);
    }
    nfcExit();
    app_log("NFC dumper: stopped");
}

void nfc_dumper_start(void) {
    if (!dump_mutex_init) {
        mutexInit(&dump_mutex);
        dump_mutex_init = true;
    }
    memset(&dump_status, 0, sizeof(dump_status));
    atomic_store(&dump_stop, false);
    atomic_store(&dump_enabled, false);
    Result rc = threadCreate(&dump_thread, nfc_dumper_worker, NULL, NULL, 64 * 1024, 0x35, 2);
    if (R_SUCCEEDED(rc)) {
        if (R_SUCCEEDED(threadStart(&dump_thread))) {
            dump_thread_created = true;
        } else {
            threadClose(&dump_thread);
        }
    }
}

void nfc_dumper_stop(void) {
    atomic_store(&dump_stop, true);
    if (dump_thread_created) {
        threadWaitForExit(&dump_thread);
        threadClose(&dump_thread);
        dump_thread_created = false;
    }
}

void nfc_dumper_set_enabled(bool enabled) {
    atomic_store(&dump_enabled, enabled);
}

void nfc_dumper_poll(NfcDumpStatus *out) {
    if (!out) return;
    if (!dump_mutex_init) {
        memset(out, 0, sizeof(*out));
        return;
    }
    mutexLock(&dump_mutex);
    *out = dump_status;
    if (dump_status.state == NFC_DUMP_DONE || dump_status.state == NFC_DUMP_ERROR) {
        dump_status.state = NFC_DUMP_IDLE;
        dump_status.progress = 0;
        dump_status.error[0] = 0;
    }
    mutexUnlock(&dump_mutex);
}

#else
/* Host stubs for unit & UI preview tests */
void nfc_dumper_start(void) {}
void nfc_dumper_stop(void) {}
void nfc_dumper_set_enabled(bool enabled) { (void)enabled; }
void nfc_dumper_poll(NfcDumpStatus *out) {
    if (out) memset(out, 0, sizeof(*out));
}
#endif

static void sanitize_filename(const char *src, char *dst, size_t dst_size) {
    size_t j = 0;
    bool prev_space = false;
    for (size_t i = 0; src && src[i] && j + 1 < dst_size; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            if (!prev_space && j > 0) {
                dst[j++] = ' ';
                prev_space = true;
            }
        } else if (c == ' ') {
            if (!prev_space && j > 0) {
                dst[j++] = ' ';
                prev_space = true;
            }
        } else {
            dst[j++] = (char)c;
            prev_space = false;
        }
    }
    while (j > 0 && (dst[j - 1] == ' ' || dst[j - 1] == '.')) j--;
    dst[j] = 0;
}

bool nfc_dumper_save(const char *dir, const uint8_t data[540], const char *id,
                     const char *name_hint, char *saved_path, size_t path_size,
                     bool *already_existed) {
    if (already_existed) *already_existed = false;
    if (!dir || !data || !id || !*id) return false;

    mkdir(dir, 0777);

    /* Check if an identical tag (same 7-byte UID in pages 0..1 + same 8-byte amiibo ID) already exists */
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d))) {
            if (ent->d_name[0] == '.') continue;
            size_t nlen = strlen(ent->d_name);
            if (nlen < 5 || strcasecmp(ent->d_name + nlen - 4, ".bin") != 0) continue;
            char p[600];
            int n = snprintf(p, sizeof(p), "%s/%s", dir, ent->d_name);
            if (n < 0 || (size_t)n >= sizeof(p)) continue;
            FILE *f = fopen(p, "rb");
            if (!f) continue;
            uint8_t hdr[92];
            bool ok = fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr);
            fclose(f);
            if (!ok) continue;
            /* Compare UID bytes (0..2, 4..7) and amiibo model ID (84..91) */
            if (memcmp(hdr, data, 3) == 0 &&
                memcmp(hdr + 4, data + 4, 4) == 0 &&
                memcmp(hdr + 84, data + 84, 8) == 0) {
                closedir(d);
                if (already_existed) *already_existed = true;
                if (saved_path && path_size > 0) snprintf(saved_path, path_size, "%s", p);
                return true;
            }
        }
        closedir(d);
    }

    char base[128] = { 0 };
    if (name_hint && *name_hint) sanitize_filename(name_hint, base, sizeof(base));
    if (!base[0]) snprintf(base, sizeof(base), "amiibo_%s", id);

    char path[600];
    int n = snprintf(path, sizeof(path), "%s/%s.bin", dir, base);
    if (n < 0 || (size_t)n >= sizeof(path)) return false;

    /* Avoid overwriting a different physical tag with the same character name */
    struct stat st;
    if (stat(path, &st) == 0) {
        n = snprintf(path, sizeof(path), "%s/%s_%02x%02x%02x%02x.bin",
                     dir, base, data[0], data[1], data[2], data[4]);
        if (n < 0 || (size_t)n >= sizeof(path)) return false;
    }

    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool wrote = fwrite(data, 1, 540, f) == 540;
    fclose(f);
    if (!wrote) {
        remove(path);
        return false;
    }
    if (saved_path && path_size > 0) snprintf(saved_path, path_size, "%s", path);
    return true;
}
