#ifndef ACCU64_RSP_IMEM_MIXED_BRACKETS_LAYOUT_H
#define ACCU64_RSP_IMEM_MIXED_BRACKETS_LAYOUT_H

#define MBB_SAMPLES       8
#define MBB_CODE_BYTES    0x400
#define MBB_WAIT_START    96000
#define MBB_WAIT_LIMIT    190000
#define MBB_RELEASE_AGE   256
#define MBB_EARLY_SHIFT   6

#define MBB_ADDRESS       0
#define MBB_THRESHOLD     4
#define MBB_END           8
#define MBB_DELAY         12
#define MBB_PHASE         16
#define MBB_ORIGIN        20

#define MBB_BANK_EDGE     0
#define MBB_RI_WORD       8
#define MBB_RELEASE       12
#define MBB_ANCHOR        20
#define MBB_CURSOR        28
#define MBB_PREV_CURSOR   32
#define MBB_OPENING       36
#define MBB_VALUES        48
#define MBB_ENDS          80
#define MBB_COMPLETE     112
#define MBB_TRACE_BYTES  116

#endif
