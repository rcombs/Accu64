#ifndef ACCU64_IFETCH_SP_GUARD_LAYOUT_H
#define ACCU64_IFETCH_SP_GUARD_LAYOUT_H

#define SGR_CODE_OFFSET  0x30000
#define SGR_CODE         0x80290000
#define SGR_CODE_BYTES   0x400
#define SGR_WORD         0
#define SGR_COLD         4
#define SGR_OPEN         8
#define SGR_SW_OPEN      20
#define SGR_SW_CLOSE     24
#define SGR_FIRST_BEFORE 28
#define SGR_FIRST_CLOSE  32
#define SGR_FIRST_WORD   44
#define SGR_SECOND_OPEN  48
#define SGR_SECOND_CLOSE 52
#define SGR_SECOND_WORD  56
#define SGR_EDGE_OPEN    60
#define SGR_EDGE_CLOSE   64
#define SGR_ENABLED      68
#define SGR_POLL_OPEN    72
#define SGR_POLL_LAST    76
#define SGR_TAP_BYTES    80
#define SGR_GAP_MAX      4
#define SGR_TAP_WORDS    9
#define SGR_WRITE_CLOSE_CLOCKS 9
#define SGR_POLL_LIMIT   9375 /* 200 us at NTSC Count rate. */
#define SGR_SETTLE       96
#define SGR_SECOND_AGE   64

#endif
