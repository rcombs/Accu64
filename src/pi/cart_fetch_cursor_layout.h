#ifndef ACCU64_CART_FETCH_CURSOR_LAYOUT_H
#define ACCU64_CART_FETCH_CURSOR_LAYOUT_H

#define PFC_ENTRY          0
#define PFC_PHASE          4
#define PFC_SOURCE         8
#define PFC_RI             12
#define PFC_BEFORE         24
#define PFC_OPEN           36
#define PFC_SAMPLE         48
#define PFC_FINAL          60
#define PFC_COMPLETE       76
#define PFC_TAP            80
#define PFC_CLOSE          84
#define PFC_WORK_BYTES     96

#define PFC_CODE_BYTES     0x300
#define PFC_CACHED_OFFSET  0x400
#define PFC_EARLY_PC       24
#define PFC_BRANCH_PC      40
#define PFC_BRANCH_DELAY   44
#define PFC_BEFORE_JR_PC   52
#define PFC_DELAY_PC       60
#define PFC_COOKIE         0x51c3
#define PFC_SENTINEL       0x6e47

#endif
