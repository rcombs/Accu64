#ifndef ACCU64_SYSAD_READ_WRITE_LAYOUT_H
#define ACCU64_SYSAD_READ_WRITE_LAYOUT_H

#define SRW_CODE        0x801a6000
#define SRW_OPEN_OFF    0x280
#define SRW_QUIET_GAP   48
#define SRW_DRAIN_GAP   48
#define SRW_STORE_SLOT  (7 + SRW_QUIET_GAP + 1)
#define SRW_ALU_CLOCKS  (SRW_STORE_SLOT + 1 + SRW_DRAIN_GAP + 2 + 1)
#define SRW_TAG_LINES   15
#define SRW_AGE         496
#define SRW_BANK_WAIT   48000
#define SRW_PATTERN     0x2468acf1

#define SRW_ORIGIN      0
#define SRW_PHASE       4
#define SRW_SINK        8
#define SRW_FIRST       12
#define SRW_PRIME       16
#define SRW_BANK        24
#define SRW_STAMP       40
#define SRW_VALUE       64
#define SRW_SEEDS       72
#define SRW_TAGS        80

/* The handback scope uses an aligned line in the already primed RAM row.
   Its D index is disjoint from the fixed live block. */
#define SRF_LINE        0x801b0a40
#define SRF_SP_STATUS   0xa4040010
#define SRF_PEER_WORD   0xa0201a10
#define SRF_CACHE_HIT   140
#define SRF_D_BEFORE    144
#define SRF_D_AFTER     148
#define SRF_FIRST_HIGH  152

#endif
