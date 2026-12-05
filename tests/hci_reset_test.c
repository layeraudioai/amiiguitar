#include <assert.h>
#include <stdio.h>
#include "../source/hci_reset.h"

static int feed(HciResetParser *p, const uint8_t *bytes, size_t count) {
    int result = 0;
    for (size_t i = 0; i < count && result == 0; i++)
        result = hciResetFeed(p, bytes[i]);
    return result;
}

int main(void) {
    const uint8_t ok[] = {4, 0x0e, 4, 1, 3, 0x0c, 0};
    for (size_t split = 0; split < sizeof(ok); split++) {
        HciResetParser p = {0};
        assert(feed(&p, ok, split) == 0);
        assert(feed(&p, ok + split, sizeof(ok) - split) == 1);
    }
    HciResetParser p = {0};
    const uint8_t unrelated[] = {4, 0xff, 7, 4, 0x0e, 4, 1, 3, 0x0c, 0};
    assert(feed(&p, unrelated, sizeof(unrelated)) == 0);
    assert(feed(&p, ok, sizeof(ok)) == 1);
    const uint8_t wrong_opcode[] = {4, 0x0e, 4, 1, 1, 0x10, 0};
    assert(feed(&p, wrong_opcode, sizeof(wrong_opcode)) == 0);
    const uint8_t failed[] = {4, 0x0e, 4, 1, 3, 0x0c, 0x0c};
    assert(feed(&p, failed, sizeof(failed)) == -1);
    const uint8_t pending[] = {4, 0x0f, 4, 0, 1, 3, 0x0c};
    assert(feed(&p, pending, sizeof(pending)) == 0);
    const uint8_t rejected[] = {4, 0x0f, 4, 0x0c, 1, 3, 0x0c};
    assert(feed(&p, rejected, sizeof(rejected)) == -1);
    const uint8_t truncated[] = {4, 0x0e, 3, 1, 3, 0x0c};
    assert(feed(&p, truncated, sizeof(truncated)) == 0);
    const uint8_t oversized[] = {4, 0x0e, 5, 1, 3, 0x0c, 0, 0};
    assert(feed(&p, oversized, sizeof(oversized)) == 0);
    uint8_t largest[258] = {4, 0xff, 255};
    assert(feed(&p, largest, sizeof(largest)) == 0);
    assert(feed(&p, ok, sizeof(ok)) == 1);
    assert(hciResetFeed(&p, 2) == -1);
    puts("HCI reset parser: all tests passed");
    return 0;
}
