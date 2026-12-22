#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "amiibo_gen.h"

int main(void) {
    const char *prod_keys = getenv("amiiguitar_PROD_KEYS"), *out_path = getenv("amiiguitar_TAG_OUT");
    if (!prod_keys) {
        puts("SKIP: amiiguitar_PROD_KEYS not set");
        return 0;
    }

    uint8_t master_key_00[16], kek[16], keys[AMIIBO_KEYS_SIZE];
    assert(amiibo_keys_master_key_from_prod_keys(prod_keys, master_key_00));
    amiibo_keys_kek_from_master_key(master_key_00, kek);
    assert(amiibo_keys_from_kek(kek, keys));

    uint8_t broken[AMIIBO_KEYS_SIZE];
    memcpy(broken, keys, sizeof(broken));
    broken[0] ^= 1;
    assert(!amiibo_keys_verify(broken));

    const uint8_t uid[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    uint8_t salt[32], tag[AMIIBO_TAG_SIZE], plain[AMIIBO_TAG_SIZE];
    for (int i = 0; i < 32; i++) salt[i] = (uint8_t)(i * 7 + 3);
    assert(!amiibo_gen_create(keys, "00000000003401", uid, salt, tag));
    assert(amiibo_gen_create(keys, "0000000000340102", uid, salt, tag));
    assert(amiibo_gen_unpack(keys, tag, plain));

    const uint8_t id[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x01, 0x02};
    assert(memcmp(tag + 0x54, id, 8) == 0);
    assert(tag[0] == 0x04 && tag[3] == (0x88 ^ 0x04 ^ 0x11 ^ 0x22) && tag[8] == (0x33 ^ 0x44 ^ 0x55 ^ 0x66));
    assert(memcmp(plain + 0x1DC, id, 8) == 0);

    tag[0xA0] ^= 1;
    assert(!amiibo_gen_unpack(keys, tag, plain));
    tag[0xA0] ^= 1;

    if (out_path) {
        FILE *f = fopen(out_path, "wb");
        assert(f && fwrite(tag, 1, sizeof(tag), f) == sizeof(tag));
        fclose(f);
    }

    puts("PASS: amiibo keys derivation, blank tag generation, HMAC round trip");
    return 0;
}
