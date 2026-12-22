#ifndef ACCU64_RDP_COMPARE_SCANOUT_LAYOUT_H
#define ACCU64_RDP_COMPARE_SCANOUT_LAYOUT_H

#define BLEND_LAUNCH_CODE_OFFSET 0x8000
#define BLEND_LAUNCH_CODE_BYTES 384
#define BLEND_HALF_LINE 192
#define BLEND_OFFER_AGE 224

#define BLEND_FROM 0
#define BLEND_END 4
#define BLEND_PREVIOUS 8
#define BLEND_LINE 12
#define BLEND_EDGE_LO 16
#define BLEND_EDGE_HI 20
#define BLEND_BEAM_LO 24
#define BLEND_BEAM_BEFORE 28
#define BLEND_OFFER_LO 32
#define BLEND_OFFER_HI 36
#define BLEND_BEAM_AFTER 40
#define BLEND_BEAM_HI 44
#define BLEND_LAUNCH_BYTES 48

#ifndef __ASSEMBLER__
#include <stdint.h>

struct blend_launch {
    uint32_t from, end, previous, line, edge_lo, edge_hi;
    uint32_t beam_lo, beam_before, offer_lo, offer_hi, beam_after, beam_hi;
};

extern const uint32_t accu_blend_scanout_launch[];
#endif

#endif
