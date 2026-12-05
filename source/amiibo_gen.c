/* Blank amiibo generation. Tag layout and crypto follow amiitool (MIT, socram8888/amiitool) and the
 * blank NTAG215 template from pixl.js (solosky/pixl.js). */
#include "amiibo_gen.h"
#include <string.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>

#define HMAC_POS_DATA 0x008
#define HMAC_POS_TAG 0x1B4

typedef struct {
    uint8_t aes_key[16];
    uint8_t aes_iv[16];
    uint8_t hmac_key[16];
} DerivedKeys;

static const uint8_t static_lock[8] = {0x65, 0x48, 0x0F, 0xE0, 0xF1, 0x10, 0xFF, 0xEE};
static const uint8_t lock_tail[20] = {0x01, 0x00, 0x0F, 0xBD, 0x00, 0x00, 0x00, 0x04, 0x5F, 0x00};

static void hmac_sha256(const uint8_t key[16], const uint8_t *parts[], const size_t sizes[], int count, uint8_t out[32]) {
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
    mbedtls_md_hmac_starts(&ctx, key, 16);
    for (int i = 0; i < count; i++) mbedtls_md_hmac_update(&ctx, parts[i], sizes[i]);
    mbedtls_md_hmac_finish(&ctx, out);
    mbedtls_md_free(&ctx);
}

static void derive_keys(const uint8_t master[80], const uint8_t *plain, DerivedKeys *out) {
    const uint8_t *type_string = master + 16, *magic = master + 32, *xor_pad = master + 48;
    uint8_t magic_size = master[31];
    uint8_t seed[64] = {0};
    memcpy(seed + 0x00, plain + 0x029, 2);
    memcpy(seed + 0x10, plain + 0x1D4, 8);
    memcpy(seed + 0x18, plain + 0x1D4, 8);
    memcpy(seed + 0x20, plain + 0x1E8, 32);

    uint8_t buffer[2 + 14 + 16 + 16 + 32];
    size_t size = 2;
    size_t type_size = strnlen((const char *)type_string, 14);
    memcpy(buffer + size, type_string, type_size);
    size += type_size;
    if (type_size < 14) buffer[size++] = 0;

    memcpy(buffer + size, seed, 16 - magic_size);
    size += 16 - magic_size;
    memcpy(buffer + size, magic, magic_size);
    size += magic_size;
    memcpy(buffer + size, seed + 0x10, 16);
    size += 16;
    for (int i = 0; i < 32; i++) buffer[size + i] = seed[0x20 + i] ^ xor_pad[i];
    size += 32;

    uint8_t stream[64];
    for (uint16_t step = 0; step < 2; step++) {
        buffer[0] = (uint8_t)(step >> 8);
        buffer[1] = (uint8_t)step;
        const uint8_t *parts[1] = {buffer};
        const size_t sizes[1] = {size};
        hmac_sha256(master, parts, sizes, 1, stream + step * 32);
    }

    memcpy(out, stream, sizeof(*out));
}

static void cipher_payload(const DerivedKeys *keys, const uint8_t *in, uint8_t *out) {
    mbedtls_aes_context aes;
    uint8_t counter[16], stream[16];
    size_t offset = 0;
    memcpy(counter, keys->aes_iv, sizeof(counter));
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, keys->aes_key, 128);
    mbedtls_aes_crypt_ctr(&aes, 0x188, &offset, counter, stream, in + 0x02C, out + 0x02C);
    mbedtls_aes_free(&aes);

    memcpy(out + 0x000, in + 0x000, 0x008);
    memcpy(out + 0x028, in + 0x028, 0x004);
    memcpy(out + 0x1D4, in + 0x1D4, 0x034);
}

static void internal_to_tag(const uint8_t *internal, uint8_t *tag) {
    memcpy(tag + 0x008, internal + 0x000, 0x008);
    memcpy(tag + 0x080, internal + 0x008, 0x020);
    memcpy(tag + 0x010, internal + 0x028, 0x024);
    memcpy(tag + 0x0A0, internal + 0x04C, 0x168);
    memcpy(tag + 0x034, internal + 0x1B4, 0x020);
    memcpy(tag + 0x000, internal + 0x1D4, 0x008);
    memcpy(tag + 0x054, internal + 0x1DC, 0x02C);
}

static void tag_to_internal(const uint8_t *tag, uint8_t *internal) {
    memcpy(internal + 0x000, tag + 0x008, 0x008);
    memcpy(internal + 0x008, tag + 0x080, 0x020);
    memcpy(internal + 0x028, tag + 0x010, 0x024);
    memcpy(internal + 0x04C, tag + 0x0A0, 0x168);
    memcpy(internal + 0x1B4, tag + 0x034, 0x020);
    memcpy(internal + 0x1D4, tag + 0x000, 0x008);
    memcpy(internal + 0x1DC, tag + 0x054, 0x02C);
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

static bool parse_id(const char *id_hex, uint8_t id[8]) {
    if (!id_hex || strlen(id_hex) != 16) return false;

    for (int i = 0; i < 8; i++) {
        int hi = hex_value(id_hex[2 * i]), lo = hex_value(id_hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;

        id[i] = (uint8_t)(hi << 4 | lo);
    }

    return true;
}

static void fill_blank(const uint8_t id[8], const uint8_t uid[7], const uint8_t salt[32], uint8_t *plain) {
    memset(plain, 0, AMIIBO_TAG_SIZE);
    memcpy(plain, static_lock, sizeof(static_lock));
    plain[0] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6];
    memcpy(plain + 0x028, (const uint8_t[]){0xA5, 0x00, 0x00, 0x00}, 4);
    memcpy(plain + 0x054, id, 8);

    plain[0x1D4] = uid[0];
    plain[0x1D5] = uid[1];
    plain[0x1D6] = uid[2];
    plain[0x1D7] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
    memcpy(plain + 0x1D8, uid + 3, 4);
    memcpy(plain + 0x1DC, id, 8);
    memcpy(plain + 0x1E8, salt, 32);
}

static void pack(const uint8_t keys[AMIIBO_KEYS_SIZE], const uint8_t *plain, uint8_t tag[AMIIBO_TAG_SIZE]) {
    uint8_t cipher[AMIIBO_TAG_SIZE] = {0};
    DerivedKeys data_keys, tag_keys;
    derive_keys(keys + 80, plain, &tag_keys);
    derive_keys(keys, plain, &data_keys);

    const uint8_t *tag_parts[1] = {plain + 0x1D4};
    const size_t tag_sizes[1] = {0x34};
    hmac_sha256(tag_keys.hmac_key, tag_parts, tag_sizes, 1, cipher + HMAC_POS_TAG);

    const uint8_t *data_parts[3] = {plain + 0x029, cipher + HMAC_POS_TAG, plain + 0x1D4};
    const size_t data_sizes[3] = {0x18B, 0x20, 0x34};
    hmac_sha256(data_keys.hmac_key, data_parts, data_sizes, 3, cipher + HMAC_POS_DATA);

    cipher_payload(&data_keys, plain, cipher);
    memset(tag, 0, AMIIBO_TAG_SIZE);
    internal_to_tag(cipher, tag);
    memcpy(tag + 520, lock_tail, sizeof(lock_tail));
}

bool amiibo_gen_create(const uint8_t keys[AMIIBO_KEYS_SIZE], const char *id_hex, const uint8_t uid[7],
                       const uint8_t salt[32], uint8_t tag[AMIIBO_TAG_SIZE]) {
    uint8_t id[8], plain[AMIIBO_TAG_SIZE];
    if (!parse_id(id_hex, id) || !amiibo_keys_verify(keys)) return false;

    fill_blank(id, uid, salt, plain);
    pack(keys, plain, tag);

    return true;
}

bool amiibo_gen_unpack(const uint8_t keys[AMIIBO_KEYS_SIZE], const uint8_t tag[AMIIBO_TAG_SIZE], uint8_t plain[AMIIBO_TAG_SIZE]) {
    uint8_t internal[AMIIBO_TAG_SIZE] = {0}, data_hmac[32], tag_hmac[32];
    DerivedKeys data_keys, tag_keys;
    tag_to_internal(tag, internal);
    derive_keys(keys, internal, &data_keys);
    derive_keys(keys + 80, internal, &tag_keys);
    memset(plain, 0, AMIIBO_TAG_SIZE);
    cipher_payload(&data_keys, internal, plain);

    const uint8_t *tag_parts[1] = {plain + 0x1D4};
    const size_t tag_sizes[1] = {0x34};
    hmac_sha256(tag_keys.hmac_key, tag_parts, tag_sizes, 1, tag_hmac);

    const uint8_t *data_parts[3] = {plain + 0x029, tag_hmac, plain + 0x1D4};
    const size_t data_sizes[3] = {0x18B, 0x20, 0x34};
    hmac_sha256(data_keys.hmac_key, data_parts, data_sizes, 3, data_hmac);

    return memcmp(tag_hmac, internal + HMAC_POS_TAG, 32) == 0 && memcmp(data_hmac, internal + HMAC_POS_DATA, 32) == 0;
}

#ifdef __SWITCH__
#include <switch.h>

bool amiibo_gen_random(const char *id_hex, uint8_t tag[AMIIBO_TAG_SIZE]) {
    uint8_t keys[AMIIBO_KEYS_SIZE], uid[7], salt[32];
    if (!amiibo_keys_get(keys)) return false;

    randomGet(uid, sizeof(uid));
    randomGet(salt, sizeof(salt));
    uid[0] = 0x04;
    if (uid[3] == 0x88) uid[3] = 0x89;

    return amiibo_gen_create(keys, id_hex, uid, salt, tag);
}
#else
bool amiibo_gen_random(const char *id_hex, uint8_t tag[AMIIBO_TAG_SIZE]) {
    uint8_t keys[AMIIBO_KEYS_SIZE], uid[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66}, salt[32] = {0};
    if (!amiibo_keys_get(keys)) return false;

    return amiibo_gen_create(keys, id_hex, uid, salt, tag);
}
#endif
