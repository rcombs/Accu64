#ifndef ACCU64_POSTED_DOUBLE_REFILL_LAYOUT_H
#define ACCU64_POSTED_DOUBLE_REFILL_LAYOUT_H

#define PDF_CODE        0x801a6000
#define PDF_LIMIT       0x800
#define PDF_FIRST       0x801a0400
#define PDF_FINAL       0x80220800
#define PDF_LIVE        0x801b1c00
#define PDF_DEMAND      0x801a2980
#define PDF_VICTIM      0x80222980
#define PDF_SINK        0x803ba480
#define PDF_PRIME_FIRST 0xa01a1900
#define PDF_PRIME_FINAL 0xa0221900
#define PDF_PRIME_POST  0xa03ba580
#define PDF_STORED      0x78c26435
#define PDF_DIRTY       0xbd35984a
#define PDF_TURN_FAR    0x803bc800
#define PDF_TURN_FAR_PRIME 0xa03bd900
#define PDF_TURN_ROW_PRIME 0xa0222900
#define PDF_TURN_WORD   0x17c99b25

#define PDF_PAIR_MASK   3
#define PDF_FINAL_COLD  4
#define PDF_VICTIM_DIRTY 8
#define PDF_VICTIM_CLEAN 16
#define PDF_TURN_REMOTE 32
#define PDF_TURN_VICTIM_ROW 64
#define PDF_TURN_WRITE  128
#define PDF_GAP_MAX     32
#define PDF_DISTANCE_MAX 66

#define PDF_ORIGIN       0
#define PDF_COUNTS       4
#define PDF_SLOT         28
#define PDF_EDGE         32
#define PDF_GATE         40
#define PDF_RI_CLOSE     44
#define PDF_PRE_TAGS     48
#define PDF_POST_TAGS    64
#define PDF_PRIMES       80
#define PDF_MARKER       92
#define PDF_BACKING      96
#define PDF_DONE        104
#define PDF_LIVE_BYTES  108
#define PDF_ENTRY_COUNT PDF_LIVE_BYTES

#endif
