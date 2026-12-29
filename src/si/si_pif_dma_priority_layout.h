#ifndef ACCU64_SI_PIF_DMA_PRIORITY_LAYOUT_H
#define ACCU64_SI_PIF_DMA_PRIORITY_LAYOUT_H

#include "rdram_fixtures.h"
#include "rdp/rdp_cache_pressure_layout.h"

#define PDA_CODE (ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET)
#define PDA_ADDRESS_0 0
#define PDA_VALUE_0 4
#define PDA_ADDRESS_1 8
#define PDA_VALUE_1 12
#define PDA_AGE 16
#define PDA_PHASE 20
#define PDA_INTERLOCK 24
#define PDA_REF 28
#define PDA_GUARD 40
#define PDA_PRECHECK 44
#define PDA_HELD 56
#define PDA_SLOT_0 60
#define PDA_SLOT_1 88
#define PDA_SAVE 128
#define PDA_AFTER_ADDRESS 208
#define PDA_AFTER_AGE 212
#define PDA_SLOT_2 216
#define PDA_GRID_COUNT 244
#define PDA_GRID_HALF 248
#define PDA_GRID_VALID 252
#define PDA_BYTES 256

#define PDA_SLOT_CLOSE 12
#define PDA_SLOT_VALUE 24
#define PDA_FIRST 672
#define PDA_SERIAL_PERIOD 48

#endif
