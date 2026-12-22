#ifndef ACCU64_AI_GRAPHICS_LAYOUT_H
#define ACCU64_AI_GRAPHICS_LAYOUT_H

#define AI_GRAPHICS_CODE_BYTES 512
#define AG_OFFER_OFFSET 384
#define AG_OFFER_ADDRESS 0
#define AG_OFFER_LENGTH 4
#define AG_OFFER_DEADLINE 8
#define AG_OFFER_ISSUE 12
#define AG_OFFER_RETURN 16
#define AG_REG 0
#define AG_MASK 4
#define AG_THRESHOLD 8
#define AG_INVERT 12
#define AG_DEADLINE 16
#define AG_NEGATIVE 20
#define AG_NONZERO 32
#define AG_POSITIVE 44
#define AG_POLLS 56
#define AG_POLL_BYTES 60

#ifndef __ASSEMBLER__
#include <stdint.h>

struct graphics_poll_sample { uint32_t lo, hi, value; };
struct graphics_poll {
    uint32_t reg, mask, threshold, invert, deadline;
    struct graphics_poll_sample negative, nonzero, positive;
    uint32_t polls;
};
struct graphics_offer_gate { uint32_t address, length, deadline, lo, hi; };
extern const uint32_t accu_ai_graphics_poll[], accu_ai_graphics_offer[];
#endif
#endif
