#ifndef ACCU64_CART_ROM_H
#define ACCU64_CART_ROM_H

#include <stdbool.h>
#include <stdint.h>

enum {
    /* n64tool file offsets start after the first 4 KiB of cartridge ROM. */
    ACCU_CART_PAYLOAD_BASE = 0x10001000,
    ACCU_CART_HEADER_BYTES = 64,
    ACCU_CART_CRC1_OFFSET = 0x10, ACCU_CART_CRC2_OFFSET = 0x14,
    ACCU_CART_TITLE_OFFSET = 0x20, ACCU_CART_TITLE_BYTES = 20,
    ACCU_CART_CODE_OFFSET = 0x3B, ACCU_CART_CODE_BYTES = 4,
    ACCU_CART_REGION_OFFSET = 0x3E,
    ACCU_CART_REVISION_OFFSET = 0x3F,
};

enum {
    ACCU_CART_TITLE_FIRST = 601, ACCU_CART_TITLE_LAST = 605,
    ACCU_CART_CODE_ID, ACCU_CART_REGION_ID, ACCU_CART_REVISION_ID,
    ACCU_CART_CRC1_ID, ACCU_CART_CRC2_ID,
    ACCU_CART_HEADER_ROWS = ACCU_CART_CRC2_ID - ACCU_CART_TITLE_FIRST + 1,
};

/* Destination and size must be aligned to 16-byte cache lines. */
bool accu_read_rom(void *destination, uint32_t source, uint32_t size);
/* The destination must be aligned to 16 bytes. */
bool accu_read_cart_header(uint8_t header[ACCU_CART_HEADER_BYTES]);

#endif
