#ifndef ACCU64_PI_SLOW_TUPLE_LAYOUT_H
#define ACCU64_PI_SLOW_TUPLE_LAYOUT_H

#include "rdram_fixtures.h"
#include "rdp/rdp_cache_pressure_layout.h"

#define PST_CODE (ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET)
#define PST_BODY_OFFSET 0x300
#define PST_BODY_BYTES 32
#define PST_IMEM 0xa4001800
#define PST_LEAD 384
#define PST_SEED 0x2d7e
#define PST_SALT 0x41a5
#define PST_POST_SLOT 4
#define PST_LOAD_SLOT 8

#define PST_OPEN 0
#define PST_CLOSE 12
#define PST_EDGE 24
#define PST_BANK 32
#define PST_INNER 44
#define PST_WORD 52
#define PST_USED 56

#endif
