/* Amiibo master key derivation, same scheme as Lockpick_RCM (spl::DecryptAesKey with the NFC key source,
 * then AES-CTR over the key blob embedded in the nfc sysmodule). The result is checked against the
 * known SHA-256 of key_retail.bin, so a wrong master key never produces tags. */
#include "amiibo_keys.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>

static const uint8_t kek_generation_source[16] = {
    0x4D, 0x87, 0x09, 0x86, 0xC4, 0x5D, 0x20, 0x72, 0x2F, 0xBA, 0x10, 0x53, 0xDA, 0x92, 0xE8, 0xA9};
static const uint8_t key_generation_source[16] = {
    0x89, 0x61, 0x5E, 0xE0, 0x5C, 0x31, 0xB6, 0x80, 0x5F, 0xE5, 0x8F, 0x3D, 0xA2, 0x4F, 0x7A, 0xA8};
static const uint8_t key_decryption_source[16] = {
    0x11, 0x70, 0x24, 0x2B, 0x48, 0x69, 0x11, 0xF1, 0x11, 0xB0, 0x0C, 0x47, 0x7C, 0xC3, 0xEF, 0x7E};
static const uint8_t nfc_key_source[16] = {
    0x83, 0xF6, 0xEF, 0xD8, 0x13, 0x26, 0x49, 0xAB, 0x97, 0x5F, 0xEA, 0xBA, 0x65, 0x71, 0xCA, 0xCA};
static const uint8_t nfc_key_iv[16] = {
    0xB9, 0x1D, 0xC1, 0xCF, 0x33, 0x5F, 0xA6, 0x13, 0x2A, 0xEF, 0x90, 0x99, 0xAA, 0xCA, 0x93, 0xC8};
static const uint8_t encrypted_nfc_keys[0x80] = {
    0x76, 0x50, 0x87, 0x02, 0x40, 0xA6, 0x5A, 0x98, 0xCE, 0x39, 0x2F, 0xC8, 0x83, 0xAF, 0x54, 0x76,
    0x28, 0xFF, 0x50, 0xFC, 0xC1, 0xFB, 0x26, 0x14, 0xA2, 0x4A, 0xA6, 0x74, 0x90, 0xA4, 0x37, 0x06,
    0x03, 0x63, 0xC2, 0xB1, 0xAF, 0x9F, 0xF7, 0x07, 0xFC, 0x8A, 0xB9, 0xCA, 0x28, 0x68, 0x6E, 0xF7,
    0x42, 0xCD, 0x68, 0x13, 0xCD, 0x7B, 0x3A, 0x60, 0x3E, 0x8B, 0xAB, 0x3A, 0xCC, 0xED, 0xE0, 0xDD,
    0x71, 0x1F, 0xA5, 0xDE, 0xB8, 0xB1, 0xF5, 0x1D, 0x14, 0x73, 0xBE, 0x27, 0xCC, 0xA1, 0x9B, 0x23,
    0x06, 0x91, 0x89, 0x05, 0xED, 0xD6, 0x92, 0x76, 0x3F, 0x42, 0xFB, 0xD1, 0x8F, 0x2D, 0x6D, 0x72,
    0xC8, 0x9E, 0x48, 0xE8, 0x03, 0x64, 0xF0, 0x3C, 0x0E, 0x2A, 0xF1, 0x26, 0x83, 0x02, 0x4F, 0xE2,
    0x41, 0xAA, 0xC8, 0x33, 0x68, 0x84, 0x3A, 0xFB, 0x87, 0x18, 0xEA, 0xF7, 0x36, 0xA2, 0x4E, 0xA9};
static const uint8_t key_retail_sha256[32] = {
    0x7F, 0x92, 0x83, 0x65, 0x4E, 0xC1, 0x09, 0x7F, 0xBD, 0xFF, 0x31, 0xDE, 0x94, 0x66, 0x51, 0xAE,
    0x60, 0xC2, 0x85, 0x4A, 0xFB, 0x54, 0x4A, 0xBE, 0x89, 0x63, 0xD3, 0x89, 0x63, 0x9C, 0x71, 0x0E};

static void aes_ecb_decrypt(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_dec(&aes, key, 128);
    mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_DECRYPT, in, out);
    mbedtls_aes_free(&aes);
}

static void aes_ctr(const uint8_t key[16], const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t size) {
    mbedtls_aes_context aes;
    uint8_t counter[16], stream[16];
    size_t offset = 0;
    memcpy(counter, iv, sizeof(counter));
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, key, 128);
    mbedtls_aes_crypt_ctr(&aes, size, &offset, counter, stream, in, out);
    mbedtls_aes_free(&aes);
}

bool amiibo_keys_verify(const uint8_t keys[AMIIBO_KEYS_SIZE]) {
    uint8_t hash[32];
    if (mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), keys, AMIIBO_KEYS_SIZE, hash) != 0) return false;

    return memcmp(hash, key_retail_sha256, sizeof(hash)) == 0;
}

void amiibo_keys_kek_from_master_key(const uint8_t master_key_00[16], uint8_t kek[16]) {
    uint8_t kek_seed[16], access_key[16], aes_key[16];
    aes_ecb_decrypt(master_key_00, kek_generation_source, kek_seed);
    aes_ecb_decrypt(kek_seed, key_decryption_source, access_key);
    aes_ecb_decrypt(access_key, key_generation_source, aes_key);
    aes_ecb_decrypt(aes_key, nfc_key_source, kek);
}

bool amiibo_keys_from_kek(const uint8_t kek[16], uint8_t keys[AMIIBO_KEYS_SIZE]) {
    uint8_t blob[0x80], xor_pad[32] = {0};
    aes_ctr(kek, nfc_key_iv, encrypted_nfc_keys, blob, sizeof(blob));
    const uint8_t *phrase = blob, *seed = blob + 0x0E, *hmac_key = blob + 0x1C;
    const uint8_t *verif_phrase = blob + 0x2C, *verif_seed = blob + 0x3A, *verif_hmac_key = blob + 0x4A;
    const uint8_t *ctr_key = blob + 0x5A, *ctr_iv = blob + 0x6A;
    aes_ctr(ctr_key, ctr_iv, xor_pad, xor_pad, sizeof(xor_pad));

    memset(keys, 0, AMIIBO_KEYS_SIZE);
    uint8_t *data = keys, *tag = keys + 80;
    memcpy(data, hmac_key, 16);
    memcpy(data + 16, phrase, 14);
    data[31] = 14;
    memcpy(data + 32, seed, 14);
    memcpy(data + 48, xor_pad, 32);
    memcpy(tag, verif_hmac_key, 16);
    memcpy(tag + 16, verif_phrase, 14);
    tag[31] = 16;
    memcpy(tag + 32, verif_seed, 16);
    memcpy(tag + 48, xor_pad, 32);

    return amiibo_keys_verify(keys);
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

bool amiibo_keys_master_key_from_prod_keys(const char *path, uint8_t master_key_00[16]) {
    FILE *f = fopen(path, "r");
    if (!f) return false;

    char line[256];
    bool found = false;
    while (!found && fgets(line, sizeof(line), f)) {
        char name[64], value[80];
        if (sscanf(line, " %63[^= ] = %79s", name, value) != 2 || strcmp(name, "master_key_00") != 0) continue;
        if (strlen(value) != 32) break;

        found = true;
        for (int i = 0; i < 16; i++) {
            int hi = hex_value(value[2 * i]), lo = hex_value(value[2 * i + 1]);
            if (hi < 0 || lo < 0) found = false;
            else master_key_00[i] = (uint8_t)(hi << 4 | lo);
        }
    }
    fclose(f);

    return found;
}

bool amiibo_keys_read_file(const char *path, uint8_t keys[AMIIBO_KEYS_SIZE]) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    uint8_t extra;
    bool ok = fread(keys, 1, AMIIBO_KEYS_SIZE, f) == AMIIBO_KEYS_SIZE && fread(&extra, 1, 1, f) == 0;
    fclose(f);

    return ok && amiibo_keys_verify(keys);
}

#ifdef __SWITCH__
#include <switch.h>

#define KEYS_CACHE_PATH "sdmc:/switch/amiiguitar/key_retail.bin"

extern void app_log(const char *fmt, ...);

static bool derive_with_spl(uint8_t keys[AMIIBO_KEYS_SIZE]) {
    if (R_FAILED(splCryptoInitialize())) return false;

    uint8_t kek[16];
    Result rc = splCryptoDecryptAesKey(nfc_key_source, 0, 0, kek);
    splCryptoExit();
    if (R_FAILED(rc)) {
        app_log("Amiibo keys: spl DecryptAesKey failed %08X", rc);
        return false;
    }

    return amiibo_keys_from_kek(kek, keys);
}

static bool derive_with_prod_keys(uint8_t keys[AMIIBO_KEYS_SIZE]) {
    uint8_t master_key_00[16], kek[16];
    if (!amiibo_keys_master_key_from_prod_keys("sdmc:/switch/prod.keys", master_key_00)) return false;

    amiibo_keys_kek_from_master_key(master_key_00, kek);

    return amiibo_keys_from_kek(kek, keys);
}

static void save_cache(const uint8_t keys[AMIIBO_KEYS_SIZE]) {
    FILE *f = fopen(KEYS_CACHE_PATH, "wb");
    if (!f) return;

    fwrite(keys, 1, AMIIBO_KEYS_SIZE, f);
    fclose(f);
}

bool amiibo_keys_get(uint8_t keys[AMIIBO_KEYS_SIZE]) {
    static bool cached;
    static uint8_t cache[AMIIBO_KEYS_SIZE];
    if (cached) {
        memcpy(keys, cache, AMIIBO_KEYS_SIZE);
        return true;
    }

    const char *source = NULL;
    if (amiibo_keys_read_file(KEYS_CACHE_PATH, cache)) source = "cache";
    else if (amiibo_keys_read_file("sdmc:/switch/key_retail.bin", cache)) source = "key_retail.bin";
    else if (derive_with_spl(cache)) source = "spl";
    else if (derive_with_prod_keys(cache)) source = "prod.keys";

    if (!source) {
        app_log("Amiibo keys: unavailable");
        return false;
    }

    if (strcmp(source, "cache") != 0) save_cache(cache);

    app_log("Amiibo keys: ready from %s", source);
    cached = true;
    memcpy(keys, cache, AMIIBO_KEYS_SIZE);

    return true;
}
#else
bool amiibo_keys_get(uint8_t keys[AMIIBO_KEYS_SIZE]) {
    return amiibo_keys_read_file("tests/ui-custom-library/key_retail.bin", keys);
}
#endif
