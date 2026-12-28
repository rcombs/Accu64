#ifndef ACCU64_BOOT_CART_WORD_H
#define ACCU64_BOOT_CART_WORD_H

#include <stdint.h>

/* The IMEM ledger survives training on these two cold selectors.
   Stage 1 copies it to the existing refresh slot before clearing IMEM. */
#define BCW_LIVE 0xa4001000u
#define BCW_CODE 0xa4001800u
#define BCW_DEST 0xa4001c10u
#define BCW_SAVED 0xa03e6280u
#define BCW_TAG 0x54bc
#define BCW_FIRST 0x39a25504
#define BCW_STEP 0x26f

enum {
    BCW_FORWARD = 0x26, BCW_REVERSE = 0x27, BCW_MAGIC = 0x42435731, /* BCW1 */
    BCW_PAGE = 512, BCW_CROSS = 384, BCW_MAX_WORDS = 192,
    BCW_SHAPES = 5, BCW_ARMS = 4, BCW_ROWS = BCW_SHAPES * BCW_ARMS,
    BCW_ALU = 0, BCW_LOAD = 1, BCW_STORE = 2, BCW_COPY = 3,
    BCW_SETUP = 1, BCW_PI = 2, BCW_CODE_DATA = 4, BCW_PAYLOAD = 8, BCW_TIMELINE = 16,
};

static inline int boot_cart_word_profile(unsigned profile)
{
    return profile == BCW_FORWARD || profile == BCW_REVERSE;
}

/* A matched set keeps the source address even when the LW is absent. */
static inline unsigned boot_cart_word_trips(unsigned shape)
{
    /* Stage 1 reads this table uncached from the cartridge. */
    static const uint32_t trips[BCW_SHAPES] = {4, 16, 64, 64, BCW_MAX_WORDS};
    return trips[shape];
}

struct boot_cart_word_row {
    uint32_t open[2], terminal[2], drain[2], sum;
    uint32_t pi[2], last, flags;
};

struct boot_cart_word_epoch {
    uint32_t enter, leave, complete, flags;
    uint32_t ri_select, ri_refresh, vi_control, sp[2], pi[2];
    uint32_t saved[4], live[4], restored[4];
    struct boot_cart_word_row rows[BCW_ROWS];
};

struct boot_cart_word_packet {
    uint32_t magic, version, profile, first, before_reset, after_reset;
    uint32_t code, dest, source, memory;
    struct boot_cart_word_epoch epoch[2];
};

_Static_assert(sizeof(struct boot_cart_word_row) == 44 && sizeof(struct boot_cart_word_epoch) == 972 &&
               sizeof(struct boot_cart_word_packet) == 1984 &&
               BCW_LIVE + sizeof(struct boot_cart_word_packet) <= BCW_CODE &&
               BCW_DEST - 4 > BCW_CODE + 0x100 && BCW_DEST + BCW_MAX_WORDS * 4 + 4 <= 0xa4002000u,
               "BCW1 packet, fixed SCS1 instruction site and guarded IMEM payload");

#endif
