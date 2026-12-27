#ifndef ACCU64_PI_SP_BUFFER_LAYOUT_H
#define ACCU64_PI_SP_BUFFER_LAYOUT_H

#include "rdram_fixtures.h"
#include "rdp/rdp_cache_pressure_layout.h"

#define PSB_CODE (ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET)
#define PSB_LENGTH 0
#define PSB_ORIGIN 4
#define PSB_PHASE 8
#define PSB_PRIME 12
#define PSB_SP_AGE 16
#define PSB_TAP_AGE 20
#define PSB_ADDRESS 24
#define PSB_BANK 28
#define PSB_PRIMED 40
#define PSB_PI_OPEN 52
#define PSB_PI_CLOSE 64
#define PSB_SP_OPEN 68
#define PSB_SP_CLOSE 80
#define PSB_TAP_OPEN 84
#define PSB_TAP_CLOSE 96
#define PSB_VALUE 108
#define PSB_IRQ 112
#define PSB_CAUSE 120
#define PSB_SAVE 128
#define PSB_LEAD 384

#endif
