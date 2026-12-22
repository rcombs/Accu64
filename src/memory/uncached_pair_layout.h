#ifndef ACCU_UNCACHED_PAIR_LAYOUT_H
#define ACCU_UNCACHED_PAIR_LAYOUT_H

/* The #781 scratch image, including both prime PCs and the Count loop. */
#define UCP_CODE       0x801a6c00
#define UCP_TARGET     0x801ba400
#define UCP_SAME       0xa01ba408
#define UCP_OTHER      0xa01bb000
#define UCP_VICTIM     0x801bc400
#define UCP_LIVE       0x801b1c00
#define UCP_DIRTY_WORD 0x4f89b6da

#define UCP_COLD       0
#define UCP_HIT        1
#define UCP_DIRTY      2
#define UCP_OBSERVED   4

#define UCP_SECOND     0
#define UCP_PRE_TAG    4
#define UCP_OPEN       8
#define UCP_ORIGIN     UCP_OPEN
#define UCP_STAMPS     20
#define UCP_VALUES     44
#define UCP_POST_TAG   52
#define UCP_CHECKSUM   56
#define UCP_SUM        60
#define UCP_WORD       64
#define UCP_DONE       68
#define UCP_TRACE_SIZE 72

#endif
