/* Non-blocking background updater for Amiipad:
 * 1) Syncs Switch / Switch 2 game compatibility (AmiiboAPI games_info.json -> games.tsv) using ETag (304 = 0 bytes).
 * 2) Checks GitHub Releases (or /switch/amiipad/update-url.txt) for newer amiipad.nro and installs atomically.
 * Offline-safe: short timeouts, zero UI/Bluetooth impact, instant cancellation on app exit.
 */
#include "app_updater.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __SWITCH__
#include <switch.h>
#include <curl/curl.h>
#include <jansson.h>
#include <sys/stat.h>
#include "amiibo_library.h"
#include "nx_bt.h"

#define CURRENT_VERSION APP_VERSION_STR
#define AMIIBO_GAMES_URL "https://raw.githubusercontent.com/N3evin/AmiiboAPI/master/database/games_info.json"
#define AMIIBO_IMG_FMT "https://raw.githubusercontent.com/N3evin/AmiiboAPI/master/images/icon_%.*s-%s.png"
#define ART_CACHE_DIR "sdmc:/switch/amiipad/cache/amiibo"
#define DEFAULT_RELEASE_URL "https://api.github.com/repos/toadharvard/amiipad/releases/latest"
#define ETAG_PATH "sdmc:/switch/amiipad/games_etag.txt"
#define GAMES_TSV_TMP "sdmc:/switch/amiipad/amiibo/games.tsv.tmp"
#define GAMES_TSV_DST "sdmc:/switch/amiipad/amiibo/games.tsv"
#define UPDATE_URL_FILE "sdmc:/switch/amiipad/update-url.txt"
#define NRO_TMP_PATH "sdmc:/switch/amiipad/amiipad.nro.new"
#define NRO_DST_PATH "sdmc:/switch/amiipad/amiipad.nro"

static atomic_int state = UPDATER_IDLE;
static atomic_int dl_progress = 0;
static atomic_bool stop_req = false;
static atomic_bool check_req = false;
static atomic_bool install_req = false;
static atomic_bool games_updated = false;
static atomic_bool checked_ok = false;
static atomic_bool offline_error = false;
static atomic_bool art_ready = false;
static atomic_bool silent_check = false;
static atomic_bool install_after_check = false;
static atomic_bool installed = false;
static atomic_bool install_failed = false;
static atomic_bool relaunch_req = false;
static atomic_flag prio_lock = ATOMIC_FLAG_INIT;
#define PRIO_MAX 16
static char prio_ids[PRIO_MAX][17];
static int prio_count;
static char latest_ver[32];
static char nro_url[512];
static Thread updater_thread;
static bool thread_started;

typedef struct {
    char *data;
    size_t size;
    size_t cap;
    size_t max_bytes;
} MemBuf;

static size_t write_mem(void *ptr, size_t sz, size_t nmemb, void *userdata) {
    if (atomic_load(&stop_req)) return 0;
    size_t n = sz * nmemb;
    MemBuf *b = (MemBuf *)userdata;
    if (b->size + n + 1 > b->max_bytes) return 0;
    if (b->size + n + 1 > b->cap) {
        size_t ncap = b->cap ? b->cap * 2 : 65536;
        while (ncap < b->size + n + 1) ncap *= 2;
        if (ncap > b->max_bytes) ncap = b->max_bytes;
        char *p = realloc(b->data, ncap);
        if (!p) return 0;
        b->data = p;
        b->cap = ncap;
    }
    memcpy(b->data + b->size, ptr, n);
    b->size += n;
    b->data[b->size] = 0;
    return n;
}

static size_t header_etag(char *buf, size_t sz, size_t nmemb, void *userdata) {
    size_t n = sz * nmemb;
    char *out = (char *)userdata;
    if (n > 6 && !strncasecmp(buf, "etag:", 5)) {
        const char *p = buf + 5;
        while (p < buf + n && (*p == ' ' || *p == '\t')) p++;
        size_t len = (size_t)(buf + n - p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == '\n' || p[len - 1] == ' ')) len--;
        if (len > 0 && len < 120) { memcpy(out, p, len); out[len] = 0; }
    }
    return n;
}

static int progress_cb(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    (void)clientp; (void)ultotal; (void)ulnow;
    if (atomic_load(&stop_req)) return 1;
    if (dltotal > 0) {
        int pct = (int)((dlnow * 100) / dltotal);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        atomic_store(&dl_progress, pct);
    }
    return 0;
}

static int parse_semver(const char *s, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    if (!s) return 0;
    if (*s == 'v' || *s == 'V') s++;
    return sscanf(s, "%d.%d.%d", &out[0], &out[1], &out[2]);
}

static bool is_newer_version(const char *remote, const char *local) {
    int r[3], l[3];
    if (parse_semver(remote, r) < 2 || parse_semver(local, l) < 2) return false;
    for (int i = 0; i < 3; i++) {
        if (r[i] != l[i]) return r[i] > l[i];
    }
    return false;
}

static bool has_read_usage(json_t *game) {
    json_t *usage = json_object_get(game, "amiiboUsage");
    if (!json_is_array(usage)) return false;
    size_t i; json_t *u;
    json_array_foreach(usage, i, u) {
        json_t *w = json_object_get(u, "write");
        if (!json_is_true(w)) return true;
    }
    return false;
}

static bool sync_games_database(void) {
    CURL *c = curl_easy_init();
    if (!c) return false;
    char old_etag[128] = {0}, new_etag[128] = {0};
    FILE *ef = fopen(ETAG_PATH, "r");
    if (ef) {
        if (fgets(old_etag, sizeof(old_etag), ef)) old_etag[strcspn(old_etag, "\r\n")] = 0;
        fclose(ef);
    }
    struct curl_slist *hdrs = NULL;
    if (old_etag[0]) {
        char h[160];
        snprintf(h, sizeof(h), "If-None-Match: %s", old_etag);
        hdrs = curl_slist_append(hdrs, h);
    }
    MemBuf buf = { .max_bytes = 6 * 1024 * 1024 };
    curl_easy_setopt(c, CURLOPT_URL, AMIIBO_GAMES_URL);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Amiipad/" CURRENT_VERSION);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 4L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_mem);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, header_etag);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, (void *)new_etag);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress_cb);
    if (hdrs) curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);

    CURLcode res = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    if (hdrs) curl_slist_free_all(hdrs);
    curl_easy_cleanup(c);

    if (res == CURLE_OK && code == 200 && buf.data && !atomic_load(&stop_req)) {
        json_error_t err;
        json_t *root = json_loads(buf.data, 0, &err);
        if (root) {
            json_t *amiibos = json_object_get(root, "amiibos");
            FILE *out = json_is_object(amiibos) ? fopen(GAMES_TSV_TMP, "w") : NULL;
            if (out) {
                const char *id_key; json_t *entry;
                const char *plats[2] = { "gamesSwitch", "gamesSwitch2" };
                json_object_foreach(amiibos, id_key, entry) {
                    const char *id = (id_key[0] == '0' && (id_key[1] == 'x' || id_key[1] == 'X')) ? id_key + 2 : id_key;
                    if (strlen(id) != 16) continue;
                    for (int p = 0; p < 2; p++) {
                        json_t *arr = json_object_get(entry, plats[p]);
                        if (!json_is_array(arr)) continue;
                        size_t i; json_t *g;
                        json_array_foreach(arr, i, g) {
                            if (!has_read_usage(g)) continue;
                            const char *gname = json_string_value(json_object_get(g, "gameName"));
                            if (!gname || !*gname) continue;
                            char clean[160];
                            size_t len = 0;
                            for (const char *q = gname; *q && len < sizeof(clean) - 1; q++) {
                                clean[len++] = (*q == '\t' || *q == '\n' || *q == '\r') ? ' ' : *q;
                            }
                            clean[len] = 0;
                            fprintf(out, "0\t%s\t%s\n", clean, id);
                        }
                    }
                }
                fclose(out);
                remove(GAMES_TSV_DST);
                if (rename(GAMES_TSV_TMP, GAMES_TSV_DST) == 0) {
                    if (new_etag[0]) {
                        FILE *w = fopen(ETAG_PATH, "w");
                        if (w) { fprintf(w, "%s\n", new_etag); fclose(w); }
                    }
                    atomic_store(&games_updated, true);
                    app_log("Updater: games.tsv updated from AmiiboAPI");
                }
            }
            json_decref(root);
        }
    } else if (res == CURLE_OK && code == 304) {
        app_log("Updater: games.tsv already up to date (304)");
    }
    free(buf.data);
    return (res == CURLE_OK && (code == 200 || code == 304));
}

static bool check_nro_release(void) {
    char url[256] = DEFAULT_RELEASE_URL;
    FILE *uf = fopen(UPDATE_URL_FILE, "r");
    if (uf) {
        char line[256] = {0};
        if (fgets(line, sizeof(line), uf)) {
            line[strcspn(line, "\r\n")] = 0;
            if (strncmp(line, "https://", 8) == 0) snprintf(url, sizeof(url), "%s", line);
        }
        fclose(uf);
    }
    CURL *c = curl_easy_init();
    if (!c) return false;
    MemBuf buf = { .max_bytes = 512 * 1024 };
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Amiipad/" CURRENT_VERSION);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 4L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_mem);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress_cb);

    CURLcode res = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);

    if (res == CURLE_OK && code == 200 && buf.data && !atomic_load(&stop_req)) {
        json_error_t err;
        json_t *root = json_loads(buf.data, 0, &err);
        if (root) {
            const char *tag = json_string_value(json_object_get(root, "tag_name"));
            json_t *assets = json_object_get(root, "assets");
            if (tag && is_newer_version(tag, CURRENT_VERSION) && json_is_array(assets)) {
                size_t i; json_t *a;
                json_array_foreach(assets, i, a) {
                    const char *name = json_string_value(json_object_get(a, "name"));
                    const char *dl = json_string_value(json_object_get(a, "browser_download_url"));
                    if (name && dl && !strcasecmp(name, "amiipad.nro")) {
                        snprintf(latest_ver, sizeof(latest_ver), "%s", tag);
                        snprintf(nro_url, sizeof(nro_url), "%s", dl);
                        atomic_store(&state, UPDATER_AVAILABLE);
                        app_log("Updater: new release available %s", latest_ver);
                        break;
                    }
                }
            }
            json_decref(root);
        }
    }
    free(buf.data);
    return (res == CURLE_OK);
}

static size_t write_file_cb(void *ptr, size_t sz, size_t nmemb, void *userdata) {
    if (atomic_load(&stop_req)) return 0;
    return fwrite(ptr, sz, nmemb, (FILE *)userdata);
}

static void download_nro_release(void) {
    if (!nro_url[0]) { atomic_store(&state, UPDATER_ERROR); return; }
    FILE *f = fopen(NRO_TMP_PATH, "wb");
    if (!f) { atomic_store(&state, UPDATER_ERROR); return; }
    atomic_store(&dl_progress, 0);
    atomic_store(&state, UPDATER_DOWNLOADING);

    CURL *c = curl_easy_init();
    if (!c) { fclose(f); remove(NRO_TMP_PATH); atomic_store(&state, UPDATER_ERROR); return; }
    curl_easy_setopt(c, CURLOPT_URL, nro_url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Amiipad/" CURRENT_VERSION);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 6L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 300L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_file_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress_cb);

    CURLcode res = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    fclose(f);

    bool valid = false;
    if (res == CURLE_OK && code == 200 && !atomic_load(&stop_req)) {
        FILE *chk = fopen(NRO_TMP_PATH, "rb");
        if (chk) {
            unsigned char hdr[20] = {0};
            if (fread(hdr, 1, sizeof(hdr), chk) == sizeof(hdr) && memcmp(hdr + 16, "NRO0", 4) == 0) {
                valid = true;
            }
            fclose(chk);
        }
    }
    if (valid) {
        atomic_store(&state, UPDATER_READY_RESTART);
        atomic_store(&installed, true);
        app_log("Updater: downloaded amiipad.nro %s", latest_ver);
        return;
    }
    remove(NRO_TMP_PATH);
    atomic_store(&state, UPDATER_ERROR);
}

static bool art_cached(const char *id) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.png", ART_CACHE_DIR, id);
    struct stat st;
    return stat(path, &st) == 0 && st.st_size > 100;
}

static int fetch_art_png(const char *id) {
    if (!id || strlen(id) != 16) return 0;
    if (art_cached(id)) return 0;
    char url[256], tmp[256], dst[256];
    snprintf(url, sizeof(url), AMIIBO_IMG_FMT, 8, id, id + 8);
    snprintf(tmp, sizeof(tmp), "%s/%s.tmp", ART_CACHE_DIR, id);
    snprintf(dst, sizeof(dst), "%s/%s.png", ART_CACHE_DIR, id);

    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    CURL *c = curl_easy_init();
    if (!c) { fclose(f); remove(tmp); return -1; }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Amiipad/" CURRENT_VERSION);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 3L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_file_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress_cb);
    CURLcode res = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    fclose(f);

    if (res == CURLE_OK && code == 200 && !atomic_load(&stop_req)) {
        if (rename(tmp, dst) == 0) {
            atomic_store(&art_ready, true);
            return 1;
        }
    }
    remove(tmp);
    return (res != CURLE_OK) ? -1 : 0;
}

static bool pop_prio_art(char out[17]) {
    while (atomic_flag_test_and_set_explicit(&prio_lock, memory_order_acquire)) {}
    bool ok = false;
    if (prio_count > 0) {
        memcpy(out, prio_ids[0], 17);
        for (int i = 1; i < prio_count; i++) memcpy(prio_ids[i - 1], prio_ids[i], 17);
        prio_count--;
        ok = true;
    }
    atomic_flag_clear_explicit(&prio_lock, memory_order_release);
    return ok;
}

static void updater_worker(void *arg) {
    (void)arg;
    unsigned bg_cursor = 0;
    int net_fails = 0;
    int cooldown_ticks = 0;

    while (!atomic_load(&stop_req)) {
        if (atomic_exchange(&check_req, false)) {
            net_fails = 0; cooldown_ticks = 0;
            atomic_store(&state, UPDATER_CHECKING);
            bool silent = atomic_exchange(&silent_check, false);
            bool ok1 = sync_games_database();
            bool ok2 = !atomic_load(&stop_req) ? check_nro_release() : true;
            if (!ok1 && !ok2 && !atomic_load(&stop_req)) {
                atomic_store(&state, UPDATER_IDLE);
                if (!silent) atomic_store(&offline_error, true);
            } else if (atomic_load(&state) == UPDATER_CHECKING) {
                atomic_store(&state, UPDATER_IDLE);
                if (!silent && !atomic_load(&games_updated)) atomic_store(&checked_ok, true);
            }

            if (atomic_exchange(&install_after_check, false) && atomic_load(&state) == UPDATER_AVAILABLE) {
                download_nro_release();
                if (atomic_load(&state) == UPDATER_ERROR) atomic_store(&install_failed, true);
            }
            continue;
        }
        if (atomic_exchange(&install_req, false) && atomic_load(&state) == UPDATER_AVAILABLE) {
            download_nro_release();
            if (atomic_load(&state) == UPDATER_ERROR) atomic_store(&install_failed, true);
            continue;
        }

        if (cooldown_ticks > 0) {
            cooldown_ticks--;
            svcSleepThread(100000000ULL);
            continue;
        }
        char id[17];
        if (pop_prio_art(id)) {
            int r = fetch_art_png(id);
            if (r < 0) { if (++net_fails >= 3) { cooldown_ticks = 250; net_fails = 0; } }
            else net_fails = 0;
            continue;
        }

        if (amiibo_count > 0 && bg_cursor < amiibo_count) {
            const char *cid = amiibo_entries[bg_cursor++].id;
            if (!art_cached(cid)) {
                int r = fetch_art_png(cid);
                if (r < 0) {
                    bg_cursor--;
                    if (++net_fails >= 3) { cooldown_ticks = 300; net_fails = 0; }
                } else {
                    net_fails = 0;
                }
            }
            continue;
        }
        svcSleepThread(100000000ULL);
    }
}

void app_updater_prioritize_art(const char *id) {
    if (!id || strlen(id) != 16) return;
    while (atomic_flag_test_and_set_explicit(&prio_lock, memory_order_acquire)) {}
    bool exists = false;
    for (int i = 0; i < prio_count; i++) if (!strcmp(prio_ids[i], id)) { exists = true; break; }
    if (!exists) {
        if (prio_count == PRIO_MAX) {
            for (int i = 1; i < PRIO_MAX; i++) memcpy(prio_ids[i - 1], prio_ids[i], 17);
            prio_count = PRIO_MAX - 1;
        }
        memcpy(prio_ids[prio_count++], id, 17);
    }
    atomic_flag_clear_explicit(&prio_lock, memory_order_release);
}

void app_updater_start(void) {
    if (thread_started) return;
    atomic_store(&stop_req, false);
    atomic_store(&check_req, false);
    atomic_store(&install_req, false);
    atomic_store(&games_updated, false);
    atomic_store(&checked_ok, false);
    atomic_store(&silent_check, true);
    atomic_store(&check_req, true);
    if (R_SUCCEEDED(threadCreate(&updater_thread, updater_worker, NULL, NULL, 128 * 1024, 0x35, 0))) {
        if (R_SUCCEEDED(threadStart(&updater_thread))) thread_started = true;
        else threadClose(&updater_thread);
    }
}

void app_updater_stop(void) {
    if (!thread_started) return;
    atomic_store(&stop_req, true);
    threadWaitForExit(&updater_thread);
    threadClose(&updater_thread);
    thread_started = false;
}

void app_updater_check_now(void) {
    UpdaterState s = (UpdaterState)atomic_load(&state);
    if (s == UPDATER_IDLE || s == UPDATER_ERROR) {
        atomic_store(&install_after_check, true);
        atomic_store(&check_req, true);
    }
}

void app_updater_install_nro(void) {
    if (atomic_load(&state) == UPDATER_AVAILABLE) atomic_store(&install_req, true);
}

UpdaterState app_updater_state(void) { return (UpdaterState)atomic_load(&state); }
int app_updater_progress(void) { return atomic_load(&dl_progress); }
const char *app_updater_latest_version(void) { return latest_ver; }
bool app_updater_take_games_updated(void) { return atomic_exchange(&games_updated, false); }
bool app_updater_take_checked_ok(void) { return atomic_exchange(&checked_ok, false); }
bool app_updater_take_offline_error(void) { return atomic_exchange(&offline_error, false); }
bool app_updater_take_art_ready(void) { return atomic_exchange(&art_ready, false); }
bool app_updater_take_installed(void) { return atomic_exchange(&installed, false); }
bool app_updater_take_install_failed(void) { return atomic_exchange(&install_failed, false); }
void app_updater_request_relaunch(void) { atomic_store(&relaunch_req, true); }

void app_updater_finish(void) {
    if (atomic_load(&state) != UPDATER_READY_RESTART) return;

    remove(NRO_DST_PATH);
    if (rename(NRO_TMP_PATH, NRO_DST_PATH) != 0) {
        app_log("Updater: failed to replace amiipad.nro");
        return;
    }

    app_log("Updater: installed amiipad.nro %s", latest_ver);
    if (atomic_load(&relaunch_req) && envHasNextLoad()) envSetNextLoad(NRO_DST_PATH, NRO_DST_PATH);
}

#else
/* Host / preview stub */
void app_updater_start(void) {}
void app_updater_stop(void) {}
void app_updater_check_now(void) {}
void app_updater_install_nro(void) {}
void app_updater_prioritize_art(const char *id) { (void)id; }
UpdaterState app_updater_state(void) { return UPDATER_IDLE; }
int app_updater_progress(void) { return 0; }
const char *app_updater_latest_version(void) { return ""; }
bool app_updater_take_games_updated(void) { return false; }
bool app_updater_take_checked_ok(void) { return false; }
bool app_updater_take_offline_error(void) { return false; }
bool app_updater_take_art_ready(void) { return false; }
bool app_updater_take_installed(void) { return false; }
bool app_updater_take_install_failed(void) { return false; }
void app_updater_request_relaunch(void) {}
void app_updater_finish(void) {}
#endif
