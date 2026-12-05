#ifndef BT_PROBE_HCI_RESET_H
#define BT_PROBE_HCI_RESET_H

#include <stddef.h>
#include <stdint.h>

/* H4 event framing. Do not search arbitrary payload bytes for a success pattern. */
typedef struct {
    uint8_t packet[258];
    size_t used;
} HciResetParser;

/* 0: incomplete/unrelated event, 1: reset complete, -1: invalid/rejected. */
static inline int hciResetFeed(HciResetParser *parser, uint8_t byte) {
    if (parser->used == 0 && byte != 0x04) return -1;
    parser->packet[parser->used++] = byte;
    if (parser->used < 3 || parser->used < (size_t)parser->packet[2] + 3)
        return 0;

    const uint8_t *p = parser->packet;
    parser->used = 0;
    /* Command Complete: credits, opcode (little endian), status. */
    if (p[1] == 0x0e && p[2] == 4 && p[4] == 0x03 && p[5] == 0x0c)
        return p[6] == 0 ? 1 : -1;
    /* Command Status is not completion; a failure is terminal. */
    if (p[1] == 0x0f && p[2] == 4 && p[5] == 0x03 && p[6] == 0x0c)
        return p[3] == 0 ? 0 : -1;
    return 0;
}

#endif
