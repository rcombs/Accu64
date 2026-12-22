#ifndef ACCU64_CART_FETCH_TURNAROUND_LAYOUT_H
#define ACCU64_CART_FETCH_TURNAROUND_LAYOUT_H

#define FST_SLOTS  8
#define FST_LAST   ((FST_SLOTS - 1) * 8)
#define FST_HIGH   0x71b29d46
#define FST_COOKIE 0x7354
#define FST_ROM_PAGE   0x200
#define FST_ROM_COPY   80
#define FST_ROM_COPIES 32
#define FST_ROM_STRIDE (FST_ROM_COPY * FST_ROM_COPIES)

#define FPR_SINK_ROW   0xa01b0a80
#define FPR_NEAR_ROW   0xa01b1280
#define FPR_OTHER_BANK 0xa0221280
#define FPR_RESET_ROW  0xa01b1a80
#define FPR_RESET_BANK 0xa0221a80
#define FPR_LOAD_GATE  64
#define FPR_CALL_GATE  128
#define FPR_ADDRESS    76
#define FPR_OPEN       80
#define FPR_CLOSE      84
#define FPR_WORD       88
#define FPR_RESET      92
#define FPR_REMOTE     96
#define FPR_FINISH     100

#endif
