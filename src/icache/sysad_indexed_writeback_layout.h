#ifndef ACCU64_SYSAD_INDEXED_WRITEBACK_LAYOUT_H
#define ACCU64_SYSAD_INDEXED_WRITEBACK_LAYOUT_H

#include "sysad_read_write_layout.h"

#define IVW_CODE       SRV_CODE
#define IVW_OPEN_OFF   SRV_OPEN_OFF
#define IVW_CODE_BYTES 0x700
#define IVW_ISSUE_SLOT SRQ_DEMAND
#define IVW_LAST_GAP   48
#define IVW_SEED       0x34a37b8c
#define IVW_DIRTY_WORD 0x6248ade0
#define IVW_MARKER     0x7941b283

#define IVW_ORIGIN     0
#define IVW_PHASE      4
#define IVW_PRIME      8
#define IVW_DIRTY      12
#define IVW_BANK       16
#define IVW_STAMP      32
#define IVW_TAGS       56
#define IVW_RESULT     64
#define IVW_PRIMED     68
#define IVW_I_ERRORS   72

#endif
