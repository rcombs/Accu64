#ifndef ACCU64_MIXED_BYTE_STREAM_LAYOUT_H
#define ACCU64_MIXED_BYTE_STREAM_LAYOUT_H

#define MVB_LINES       4
#define MVB_LINE        16
#define MVB_TARGET      0x80240000
#define MVB_NEAR        (MVB_TARGET + 0x2000)
#define MVB_FAR         0x80642000
#define MVB_PRIME       0xa02407f0
#define MVB_PRIME_WORD  0x27bc8ad1
#define MVB_BANK_AGE    640
#define MVB_SW_PAD      60

#define MVB_VICTIMS     0
#define MVB_VICTIM_SIZE 12
#define MVB_LIMIT       48
#define MVB_ORIGIN      52
#define MVB_PHASE       56
#define MVB_PRE         60
#define MVB_POST        76
#define MVB_EDGE        92
#define MVB_RI          100
#define MVB_PRIMED      108
#define MVB_STAMP       112
#define MVB_SYNC        136
#define MVB_DRAIN       140
#define MVB_TAG_SAVE    148
#define MVB_SAVE        160
#define MVB_VICTIM_BAK  224
#define MVB_LIVE_BYTES  256

#endif
