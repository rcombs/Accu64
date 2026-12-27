#ifndef ACCU64_BOOT_FETCH_SP_RETURN_LAYOUT_H
#define ACCU64_BOOT_FETCH_SP_RETURN_LAYOUT_H

#define BSR_TARGET       0x80432c00
#define BSR_DEST         0x80532c80
#define BSR_SLED_CLOCKS  96
#define BSR_PRIME_LEAD   256
#define BSR_BANK_LEAD    512
#define BSR_GATE_CLOCKS  2
#define BSR_LAUNCH_SW    9
#define BSR_JUMP_ISSUE   8

#define BSR_SLOTS        0
#define BSR_COLD         4
#define BSR_BYTES        8
#define BSR_PHASE        12
#define BSR_ARM          16
#define BSR_FLAGS        20
#define BSR_EDGE         24
#define BSR_RI_BEFORE    32
#define BSR_RI_AFTER     36
#define BSR_TAG_BEFORE   40
#define BSR_TAG_AFTER    44
#define BSR_LAUNCH       48
#define BSR_JUMP         60
#define BSR_LAND         72
#define BSR_FIRST_BUSY   84
#define BSR_CURSOR       96
#define BSR_LAST_BUSY    108
#define BSR_IDLE         116
#define BSR_END_COUNT    124
#define BSR_PRIME        128
#define BSR_ENTRY        136
#define BSR_END_CURSOR   140
#define BSR_NEIGHBOR_BEFORE 144
#define BSR_NEIGHBOR_AFTER  148
#define BSR_STRIDE       164

#endif
