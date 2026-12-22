/* Non-blocking background updater for amiiguitar:
 * 1) Syncs Switch / Switch 2 game compatibility (AmiiboAPI games_info.json -> games.tsv) using ETag (304 = 0 bytes).
 * 2) Checks GitHub Releases (or /switch/amiiguitar/update-url.txt) for newer amiiguitar.nro and installs atomically.
 * Offline-safe: short timeouts, zero UI/Bluetooth impact, instant cancellation on app exit.
 */
#include "app_updater.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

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
#define ART_CACHE_DIR "sdmc:/switch/amiiguitar/cache/amiibo"
#define COVER_CACHE_DIR "sdmc:/switch/amiiguitar/cache/games"
#define COVER_SEARCH_URL "https://u3b6gr4ua3-dsn.algolia.net/1/indexes/store_game_en_us/query"
#define COVER_SEARCH_APP "X-Algolia-Application-Id: U3B6GR4UA3"
#define COVER_SEARCH_KEY "X-Algolia-API-Key: a29c6927638bfd8cee23993e51e721c9"
#define COVER_IMAGE_FMT "https://res.cloudinary.com/ncom/image/fetch/w_160,h_160,c_fill,r_24,f_webp,q_90/%s"
#define DEFAULT_RELEASE_URL "https://api.github.com/repos/toadharvard/amiiguitar/releases/latest"
#define ETAG_PATH "sdmc:/switch/amiiguitar/games_etag.txt"
#define GAMES_TSV_TMP "sdmc:/switch/amiiguitar/amiibo/games.tsv.tmp"
#define GAMES_TSV_DST "sdmc:/switch/amiiguitar/amiibo/games.tsv"
#define UPDATE_URL_FILE "sdmc:/switch/amiiguitar/update-url.txt"
#define NRO_TMP_PATH "sdmc:/switch/amiiguitar/amiiguitar.nro.new"
#define NRO_DST_PATH "sdmc:/switch/amiiguitar/amiiguitar.nro"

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
static atomic_bool cover_wanted[AMIIBO_GAME_MAX];
static bool cover_tried[AMIIBO_GAME_MAX];
static uint8_t cover_fails[AMIIBO_GAME_MAX];
static CURL *cover_curl;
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
    curl_easy_setopt(c, CURLOPT_USERAGENT, "amiiguitar/" CURRENT_VERSION);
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
    /* This build must never install the upstream binary. */
    return true;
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
    curl_easy_setopt(c, CURLOPT_USERAGENT, "amiiguitar/" CURRENT_VERSION);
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
                    if (name && dl && !strcasecmp(name, "amiiguitar.nro")) {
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
    curl_easy_setopt(c, CURLOPT_USERAGENT, "amiiguitar/" CURRENT_VERSION);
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
        app_log("Updater: downloaded amiiguitar.nro %s", latest_ver);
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

#define ART_SLOTS 6

typedef struct {
    CURL *easy;
    FILE *file;
    char id[17];
    bool busy;
} ArtSlot;

typedef struct {
    bool busy;
    int done;
    int failed;
} ArtStep;

static CURLM *art_multi;
static ArtSlot art_slots[ART_SLOTS];

static void art_paths(const char *id, char tmp[256], char dst[256]) {
    snprintf(tmp, 256, "%s/%s.tmp", ART_CACHE_DIR, id);
    snprintf(dst, 256, "%s/%s.png", ART_CACHE_DIR, id);
}

static bool art_in_flight(const char *id) {
    for (int i = 0; i < ART_SLOTS; i++) {
        if (art_slots[i].busy && !strcmp(art_slots[i].id, id)) return true;
    }

    return false;
}

static CURL *art_easy(void) {
    CURL *c = curl_easy_init();
    if (!c) return NULL;

    curl_easy_setopt(c, CURLOPT_USERAGENT, "amiiguitar/" CURRENT_VERSION);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 4L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_file_cb);

    return c;
}

static bool art_start(ArtSlot *slot, const char *id) {
    char url[256], tmp[256], dst[256];
    snprintf(url, sizeof(url), AMIIBO_IMG_FMT, 8, id, id + 8);
    art_paths(id, tmp, dst);
    if (!slot->easy) slot->easy = art_easy();
    if (!slot->easy) return false;

    slot->file = fopen(tmp, "wb");
    if (!slot->file) return false;

    curl_easy_setopt(slot->easy, CURLOPT_URL, url);
    curl_easy_setopt(slot->easy, CURLOPT_WRITEDATA, slot->file);
    curl_easy_setopt(slot->easy, CURLOPT_PRIVATE, (char *)slot);
    memcpy(slot->id, id, sizeof(slot->id));
    if (curl_multi_add_handle(art_multi, slot->easy) != CURLM_OK) {
        fclose(slot->file);
        slot->file = NULL;
        remove(tmp);
        return false;
    }

    slot->busy = true;

    return true;
}

static int art_finish(ArtSlot *slot, CURLcode res) {
    char tmp[256], dst[256];
    long code = 0;
    curl_easy_getinfo(slot->easy, CURLINFO_RESPONSE_CODE, &code);
    curl_multi_remove_handle(art_multi, slot->easy);
    fclose(slot->file);
    slot->file = NULL;
    slot->busy = false;
    art_paths(slot->id, tmp, dst);
    if (res == CURLE_OK && code == 200 && !atomic_load(&stop_req) && rename(tmp, dst) == 0) {
        atomic_store(&art_ready, true);
        return 1;
    }

    remove(tmp);

    return res != CURLE_OK ? -1 : 0;
}

static void art_shutdown(void) {
    for (int i = 0; i < ART_SLOTS; i++) {
        ArtSlot *slot = &art_slots[i];
        if (slot->busy) art_finish(slot, CURLE_ABORTED_BY_CALLBACK);
        if (slot->easy) curl_easy_cleanup(slot->easy);
        slot->easy = NULL;
    }

    if (art_multi) curl_multi_cleanup(art_multi);
    art_multi = NULL;
}

static bool pop_prio_art(char out[17]) {
    while (atomic_flag_test_and_set_explicit(&prio_lock, memory_order_acquire)) {}
    bool ok = false;
    if (prio_count > 0) {
        prio_count--;
        memcpy(out, prio_ids[prio_count], 17);
        ok = true;
    }
    atomic_flag_clear_explicit(&prio_lock, memory_order_release);
    return ok;
}

static void cover_key(const char *name, char key[17]) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        hash ^= *p;
        hash *= 0x100000001b3ULL;
    }

    snprintf(key, 17, "%016llx", (unsigned long long)hash);
}

static bool cover_file(int game, char *out, size_t size) {
    if (game < 0 || game >= (int)amiibo_game_count) return false;

    char key[17];
    cover_key(amiibo_games[game], key);
    int n = snprintf(out, size, "%s/%s.webp", COVER_CACHE_DIR, key);

    return n > 0 && (size_t)n < size;
}

static bool cover_cached(int game) {
    char path[256];
    struct stat st;

    return cover_file(game, path, sizeof(path)) && stat(path, &st) == 0 && st.st_size > 100;
}

static void normalize_title(const char *in, char *out, size_t size) {
    size_t n = 0;
    bool space = false;
    for (const unsigned char *p = (const unsigned char *)in; *p && n + 1 < size; p++) {
        if (isalnum(*p)) {
            if (space && n > 0) out[n++] = ' ';
            if (n + 1 < size) out[n++] = (char)tolower(*p);
            space = false;
        } else {
            space = true;
        }
    }
    out[n] = 0;
}

static int abort_on_stop(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    (void)clientp; (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;

    return atomic_load(&stop_req) ? 1 : 0;
}

static bool cover_fetch(const char *url, const char *post, MemBuf *buf) {
    buf->size = 0;
    struct curl_slist *headers = NULL;
    curl_easy_reset(cover_curl);
    curl_easy_setopt(cover_curl, CURLOPT_URL, url);
    curl_easy_setopt(cover_curl, CURLOPT_USERAGENT, "amiiguitar/" CURRENT_VERSION);
    curl_easy_setopt(cover_curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(cover_curl, CURLOPT_CONNECTTIMEOUT, 4L);
    curl_easy_setopt(cover_curl, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(cover_curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(cover_curl, CURLOPT_XFERINFOFUNCTION, abort_on_stop);
    curl_easy_setopt(cover_curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(cover_curl, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(cover_curl, CURLOPT_WRITEFUNCTION, write_mem);
    curl_easy_setopt(cover_curl, CURLOPT_WRITEDATA, buf);
    if (post) {
        headers = curl_slist_append(headers, COVER_SEARCH_APP);
        headers = curl_slist_append(headers, COVER_SEARCH_KEY);
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(cover_curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(cover_curl, CURLOPT_POSTFIELDS, post);
    }

    CURLcode res = curl_easy_perform(cover_curl);
    long code = 0;
    curl_easy_getinfo(cover_curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    if (res != CURLE_OK || code != 200) app_log("Covers: fetch failed curl=%d http=%ld", (int)res, code);

    return res == CURLE_OK && code == 200 && buf->data;
}

static const char *square_source(json_t *hit) {
    const char *platform = json_string_value(json_object_get(hit, "platform"));
    const char *square = json_string_value(json_object_get(hit, "productImageSquare"));
    if (!platform || strncmp(platform, "Nintendo Switch", 15) || !square || !square[0]) return NULL;

    const char *inner = strstr(square + 1, "https://");

    return inner ? inner : NULL;
}

static bool title_prefix(const char *a, const char *b) {
    size_t n = strlen(b);

    return n > 0 && !strncmp(a, b, n) && (a[n] == 0 || a[n] == ' ');
}

static const char *pick_cover(json_t *hits, const char *wanted) {
    const char *prefix = NULL, *first = NULL;
    size_t i;
    json_t *hit;
    json_array_foreach(hits, i, hit) {
        const char *source = square_source(hit);
        const char *title = json_string_value(json_object_get(hit, "title"));
        if (!source || !title) continue;

        char normalized[192];
        normalize_title(title, normalized, sizeof(normalized));
        if (!strcmp(normalized, wanted)) return source;
        if (!prefix && (title_prefix(normalized, wanted) || title_prefix(wanted, normalized))) prefix = source;
        if (!first) first = source;
    }

    return prefix ? prefix : first;
}

static int search_cover(const char *name, char *image_url, size_t size) {
    json_t *query = json_pack("{s:s, s:i, s:[s,s,s]}", "query", name, "hitsPerPage", 10,
                              "attributesToRetrieve", "title", "productImageSquare", "platform");
    char *body = query ? json_dumps(query, JSON_COMPACT) : NULL;
    json_decref(query);
    if (!body) return 0;

    MemBuf buf = { .max_bytes = 512 * 1024 };
    bool fetched = cover_fetch(COVER_SEARCH_URL, body, &buf);
    free(body);
    if (!fetched) {
        free(buf.data);
        return -1;
    }

    char wanted[192];
    normalize_title(name, wanted, sizeof(wanted));
    json_t *root = json_loads(buf.data, 0, NULL);
    json_t *hits = json_object_get(root, "hits");
    const char *source = json_is_array(hits) ? pick_cover(hits, wanted) : NULL;
    if (source) snprintf(image_url, size, COVER_IMAGE_FMT, source);

    json_decref(root);
    free(buf.data);

    return source ? 1 : 0;
}

static bool save_file(const MemBuf *data, const char *dst) {
    char tmp[272];
    snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;

    bool ok = fwrite(data->data, 1, data->size, f) == data->size;
    fclose(f);
    ok = ok && rename(tmp, dst) == 0;
    if (!ok) remove(tmp);

    return ok;
}

static int fetch_cover(int game) {
    char dst[256], image_url[768];
    if (!cover_file(game, dst, sizeof(dst))) return 0;

    if (!cover_curl) cover_curl = curl_easy_init();
    if (!cover_curl) return -1;

    const char *name = amiibo_games[game];
    int found = search_cover(name, image_url, sizeof(image_url));
    if (found <= 0) {
        if (found == 0) app_log("Covers: no match for %s", name);
        return found;
    }

    MemBuf image = { .max_bytes = 1024 * 1024 };
    bool ok = cover_fetch(image_url, NULL, &image) && image.size > 100 && save_file(&image, dst);
    free(image.data);
    if (!ok) return -1;

    atomic_store(&art_ready, true);

    return 1;
}

static int next_cover(unsigned *cursor, bool background) {
    for (unsigned g = 0; g < amiibo_game_count; g++) {
        if (atomic_exchange(&cover_wanted[g], false) && !cover_tried[g] && !cover_cached((int)g)) return (int)g;
    }

    while (background && *cursor < amiibo_game_count) {
        unsigned g = (*cursor)++;
        if (!cover_tried[g] && !cover_cached((int)g)) return (int)g;
    }

    return -1;
}

static bool next_art_id(unsigned *bg_cursor, char id[17]) {
    while (pop_prio_art(id)) {
        if (!art_cached(id) && !art_in_flight(id)) return true;
    }

    while (*bg_cursor < amiibo_count) {
        const char *cid = amiibo_entries[(*bg_cursor)++].id;
        if (art_cached(cid) || art_in_flight(cid)) continue;

        memcpy(id, cid, 17);
        return true;
    }

    return false;
}

static ArtStep art_step(unsigned *bg_cursor) {
    ArtStep step = {0};
    if (!art_multi) art_multi = curl_multi_init();
    if (!art_multi) return step;

    for (int i = 0; i < ART_SLOTS; i++) {
        char id[17];
        if (art_slots[i].busy || !next_art_id(bg_cursor, id)) continue;
        if (!art_start(&art_slots[i], id)) step.failed++;
    }

    int running = 0;
    curl_multi_perform(art_multi, &running);

    CURLMsg *msg;
    int left;
    while ((msg = curl_multi_info_read(art_multi, &left))) {
        if (msg->msg != CURLMSG_DONE) continue;

        ArtSlot *slot = NULL;
        curl_easy_getinfo(msg->easy_handle, CURLINFO_PRIVATE, (char **)&slot);
        char id[17];
        memcpy(id, slot->id, sizeof(id));
        int r = art_finish(slot, msg->data.result);
        if (r < 0) {
            step.failed++;
            app_updater_prioritize_art(id);
        } else {
            step.done++;
        }
    }

    for (int i = 0; i < ART_SLOTS; i++) {
        if (art_slots[i].busy) step.busy = true;
    }

    if (step.busy) curl_multi_wait(art_multi, NULL, 0, 100, NULL);

    return step;
}

static void updater_worker(void *arg) {
    (void)arg;
    unsigned bg_cursor = 0, cover_cursor = 0;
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
        ArtStep step = art_step(&bg_cursor);
        if (step.failed > 0) {
            net_fails += step.failed;
            if (net_fails >= 3) { cooldown_ticks = 250; net_fails = 0; }
        } else if (step.done > 0) {
            net_fails = 0;
        }

        int game = next_cover(&cover_cursor, !step.busy);
        if (game >= 0) {
            int r = fetch_cover(game);
            if (r < 0 && ++cover_fails[game] < 2) {
                if (++net_fails >= 3) { cooldown_ticks = 250; net_fails = 0; }
            } else {
                cover_tried[game] = true;
                if (r >= 0) net_fails = 0;
            }
        }

        if (step.busy || game >= 0) continue;

        svcSleepThread(100000000ULL);
    }

    art_shutdown();
    if (cover_curl) curl_easy_cleanup(cover_curl);
    cover_curl = NULL;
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

void app_updater_prioritize_cover(int game) {
    if (game >= 0 && game < AMIIBO_GAME_MAX) atomic_store(&cover_wanted[game], true);
}

bool app_updater_cover_path(int game, char *out, unsigned size) {
    return cover_file(game, out, size);
}

void app_updater_start(void) {
    if (thread_started) return;
    atomic_store(&stop_req, false);
    atomic_store(&check_req, false);
    atomic_store(&install_req, false);
    atomic_store(&games_updated, false);
    atomic_store(&checked_ok, false);
    atomic_store(&silent_check, true);
    atomic_store(&install_after_check, true);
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

    const char *old_path = NRO_DST_PATH ".old";
    remove(old_path);
    if (rename(NRO_DST_PATH, old_path) != 0) {
        app_log("Updater: failed to move the running amiiguitar.nro aside");
        return;
    }

    if (rename(NRO_TMP_PATH, NRO_DST_PATH) != 0) {
        rename(old_path, NRO_DST_PATH);
        app_log("Updater: failed to replace amiiguitar.nro");
        return;
    }

    remove(old_path);

    app_log("Updater: installed amiiguitar.nro %s", latest_ver);
    if (atomic_load(&relaunch_req) && envHasNextLoad()) envSetNextLoad(NRO_DST_PATH, NRO_DST_PATH);
}

#else
/* Host / preview stub */
void app_updater_start(void) {}
void app_updater_stop(void) {}
void app_updater_check_now(void) {}
void app_updater_install_nro(void) {}
void app_updater_prioritize_art(const char *id) { (void)id; }
void app_updater_prioritize_cover(int game) { (void)game; }
bool app_updater_cover_path(int game, char *out, unsigned size) { (void)game; (void)out; (void)size; return false; }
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
