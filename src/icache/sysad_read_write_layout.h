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

/* Extend the prelude downwards, preserving all SRW1 measurement PCs. */
#define SRV_CODE        (SRW_CODE - 0x100)
#define SRV_CODE_BYTES  0x600
#define SRV_OPEN_OFF    (SRW_OPEN_OFF + 0x100)
#define SRV_AGE         (SRW_AGE - 24)
#define SRV_VICTIM      0x80404a40
#define SRV_VICTIM_BUS  (SRV_VICTIM | 0x20000000)
#define SRV_VICTIM_PEER 0xa0405050
#define SRV_VICTIM_OWN  (SRV_VICTIM_BUS + 16)
#define SRV_MI_INTR     0xa4300008
#define SRV_MI_MASK     0xa430000c
#define SRV_RI_REFRESH  0xa4700010
#define SRV_MARKER      0x7051ad29
#define SRV_DIRTY       2
#define SRV_HIT         3
#define SRV_BACKING     156
#define SRV_CACHED      160
#define SRV_PRIMED      164

#define SRX_LINE_ALT    (SRF_LINE + 16)
#define SRX_SAVED_FPR   168
#define SRP_AUDIT      (SRV_CODE - 0x40)
#define SRP_BACKING    SRX_SAVED_FPR
#define SRP_CACHED     (SRP_BACKING + 4)

#define SRD_PAD         73
#define SRD_LATER       4
#define SRD_DRAIN       (SRD_LATER + 2)

#define SRQ_DEMAND      (SRW_STORE_SLOT + 24)
#define SRQ_CLOSE       (SRQ_DEMAND + 4 + SRW_QUIET_GAP)
#define SRQ_EXTRA_TAGS  ((SRQ_CLOSE + 14) / 8 - SRW_TAG_LINES)
#define SRQ_TAGS        176

/* Grow the preparation below the victim sampler while preserving
   the opening and demand PCs. The I target shares an existing
   primer's bank and row, with disjoint instruction-cache indexes. */
#define SRI_CODE        (SRV_CODE - 0x100)
#define SRI_OPEN_OFF    (SRV_OPEN_OFF + 0x100)
#define SRI_AUDIT       (SRI_CODE - 0x40)
#define SRI_CODE_BYTES  0x800
#define SRI_I_LINE      0x80201b00
#define SRI_I_ENTRY     (SRI_I_LINE + 24)
#define SRI_I_BYTES     64
#define SRI_COLD        (SRQ_TAGS + 4 * SRQ_EXTRA_TAGS)
#define SRI_I_BEFORE    (SRI_COLD + 4)
#define SRI_I_AFTER     (SRI_I_BEFORE + 8)
#define SRI_REDIRECT_TAP (SRI_I_AFTER + 8)

#define MRR_FIRST_SLOT  (SRW_STORE_SLOT - 1)
#define MRR_TRAIN_SLOTS 13
#define MRR_TAIL        ((SRI_REDIRECT_TAP + 11) & -8)

#define SRC_LAUNCH      SRQ_TAGS
#define SRC_ORDERED    (SRC_LAUNCH + 12)
#define SRC_RUNWAY     48
#define SRC_RSP_PREFIX 104
#define SRC_RSP_TAIL   112
#define SRC_RSP_WORD   0xef0
#define SRC_RSP_SAVE   0xef4

#endif
