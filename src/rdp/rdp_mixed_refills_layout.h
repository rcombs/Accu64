#ifndef ACCU64_RDP_MIXED_REFILLS_LAYOUT_H
#define ACCU64_RDP_MIXED_REFILLS_LAYOUT_H

#include "rdp_cache_pressure_layout.h"
#include "rdp_isolated_fill_layout.h"

#define MIX_CODE_BYTES PRESS_CODE_BYTES
#define MIX_ITERATIONS 64
#define MIX_WORK_AGE IF_FIRST_AGE
#define MIX_COMPACT_WORK_AGE (MIX_WORK_AGE - 512)
#define MIX_PAD_NOPS 12
#define MIX_SPACING_SHORT 4
#define MIX_SPACING_LONG (MIX_SPACING_SHORT + MIX_PAD_NOPS + 2)

#define MIX_START 0
#define MIX_END 4
#define MIX_I 8
#define MIX_D 12
#define MIX_I_SEED 16
#define MIX_D_SEED 20
#define MIX_DIRTY 24
#define MIX_SPACING 28
#define MIX_EDGE 32
#define MIX_OFFER 48
#define MIX_ACK_BEFORE 56
#define MIX_OPEN 60
#define MIX_CLOSE 64
#define MIX_STEPS 68
#define MIX_SUM 72
#define MIX_BEFORE 76
#define MIX_AFTER 116
#define MIX_SAVED_LO 156
#define MIX_SAVED_HI 160
#define MIX_ACK_MASK 164
#define MIX_AGE 168
#define MIX_TAGS 176
#define MIX_TAG_BYTES 16
#define MIX_LIVE_BYTES (MIX_TAGS + MIX_ITERATIONS * MIX_TAG_BYTES)

#endif
