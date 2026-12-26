#ifndef ACCU64_SI_RD64_STEERED_LAYOUT_H
#define ACCU64_SI_RD64_STEERED_LAYOUT_H

#include "si_rd64_first_data_layout.h"
#include "si_pif_write_crossover_layout.h"

#define RDS_SCOPE 0x104
#define RDS_APERTURE_SCOPE 0x108
#define RDC_SCOPE 0x10c
#define RDC_SCOPE_LAST 0x134
#define RDS_POSTED_SCOPE 0x14c
#define RDS_SUCCESSOR_SCOPE 0x154
#define RDS_POSTED_WORDS 14
#define RDS_POSTED_LONG_GAP 24
#define RDS_CODE PUC_CODE
#define RDS_CODE_BYTES 0x800
#define RDS_PHASE 72
#define RDS_FIRST_LOAD 9400
#define RDS_LAST_LOAD 12000
#define RDS_TERMINAL 12800
#define RDS_LIMIT 12000
#define RDS_PAUSE_LIMIT 24000
#define RDS_HISTORY_TAPS 32
#define RDS_RECOVERY_TAPS 5

#define RDS_TARGET 0
#define RDS_OTHER 4
#define RDS_ADDRESS 8
#define RDS_SENTINEL 12
#define RDS_PAYLOAD 16
#define RDS_GUARD 20
#define RDS_OPEN 24
#define RDS_REFERENCE 36
#define RDS_OFFER 48
#define RDS_STEPS 60
#define RDS_MASK 64
#define RDS_RI_BEFORE 68
#define RDS_RI_PAUSED 72
#define RDS_RI_AFTER 76
#define RDS_PAUSE_START 80
#define RDS_PAUSE_END 84
#define RDS_EDGES 88
#define RDS_ACK 120
#define RDS_FIRST_POLL 136
#define RDS_DRAM 140
#define RDS_NEG 144
#define RDS_POS 152
#define RDS_LOAD_VALUE 160
#define RDS_LOAD_FLAGS 164
#define RDS_LAST_LOAD_CLOSE 168
#define RDS_HISTORY 172
#define RDS_RECOVERY 300
#define RDS_RESUME_BANK 364
#define RDS_TRACE_SIZE 368
#define RDS_SAVED_FRAME RDC_LIVE_SIZE
#define RDS_LEGACY_LIVE_BYTES (RDS_SAVED_FRAME + 80)
#define RSS_DESTINATION RDS_LEGACY_LIVE_BYTES
#define RSS_GATE (RSS_DESTINATION + 4)
#define RSS_OPERATION (RSS_GATE + 4)
#define RSS_FIRST_RETURN (RSS_OPERATION + 4)
#define RSS_OFFER (RSS_FIRST_RETURN + 12)
#define RSS_RETURN (RSS_OFFER + 12)
#define RSS_VALUE (RSS_RETURN + 12)
#define RSS_FIRST_POLL (RSS_VALUE + 4)
#define RSS_EDGES (RSS_FIRST_POLL + 4)
#define RSS_ACK (RSS_EDGES + 32)
#define RSS_DRAM (RSS_ACK + 16)
#define RSS_RECOVERY (RSS_DRAM + 4)
#define RSS_RECOVERY_TAPS 3
#define RSS_LIVE_BYTES ((RSS_RECOVERY + 12 * RSS_RECOVERY_TAPS + 15) & ~15)
#define RSS_LIMIT 8192
#define RDS_RESUME_TIMEOUT 9375 /* 200 us, as in the shared BANK guard. */
#define RDS_RESUME_EDGES 512    /* Match the shared recovery sweep. */
#define RDS_RESUME_LIMIT 656250 /* 14 ms at NTSC Count. */
#define RDS_RESUME_SETTLE 94    /* A two-microsecond refresh drain. */

#define RDC_LOAD_OPEN RDS_NEG
#define RDC_LOAD_CLOSE (RDS_NEG + 12)
#define RDC_LOAD_VALUE RDS_LAST_LOAD_CLOSE
#define RDC_LOAD_AT 364
#define RDC_TAP_TO_LW 7
#define RDC_BANK_ORIGIN RDS_TRACE_SIZE
#define RDC_BANK_PERIOD (RDC_BANK_ORIGIN + 4)
#define RDC_LIVE_SIZE (RDS_TRACE_SIZE + 16)
#define RDC_BANK_SHIFT 16
#define RDC_BANK_NOMINAL 986
#ifdef RDC_COLLISION
#define RDC_BANK_FIRST 170
#define RDC_BANK_LAST 846
#define RDC_FIRST_PAUSE 88
#else
/* Leave 94 Count to the earliest +468 offer, even when the gate
   crosses BANK. The final RI read and disable follow the gate. */
#define RDC_BANK_FIRST 158
#define RDC_BANK_LAST 854
#define RDC_FIRST_PAUSE 62
#endif
#define RDS_BANK_FIRST 164
#define RDS_BANK_LAST 868
#define RDS_FIRST_PAUSE 70
#define RDC_PAUSE_MIN 40

#endif
