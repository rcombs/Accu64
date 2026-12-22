#ifndef ACCU_PI_POSTED_STORE_LAYOUT_H
#define ACCU_PI_POSTED_STORE_LAYOUT_H

#include "pi_address_return_layout.h"
#include "dcache/cross_dirty_store_layout.h"

#define PAS_RAM          XDS_WALK0
#define PAS_SEED         0x2467cad1
#define PAS_WRITTEN      0x3db57a68
#define PAS_OPEN_PC      0x304
#define PAS_LATE_AGE     24
#define PAS_RI_LIMIT 48000

#define PAS_PHASE        0
#define PAS_PORT         4
#define PAS_COMMAND      8
#define PAS_PROBE       12
#define PAS_STAMPS      16
#define PAS_OBSERVER    32
#define PAS_RI          52
#define PAS_WORK_BYTES  64

#endif
