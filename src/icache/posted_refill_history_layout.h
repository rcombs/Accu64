#ifndef ACCU64_POSTED_REFILL_HISTORY_LAYOUT_H
#define ACCU64_POSTED_REFILL_HISTORY_LAYOUT_H

#include "posted_double_refill_layout.h"

#define PPH_LINE        0x801b3400
#define PPH_VICTIM      0x80223400
#define PPH_OTHER_PRIME 0xa03bad80
#define PPH_OLD         0xd1a7315f
#define PPH_SETTLE      128

#define PPH_REPLACE     1
#define PPH_CONFLICT    2

#define PPH_ORIGIN      0
#define PPH_COUNTS      4
#define PPH_NEAR        28
#define PPH_LAUNCH      32
#define PPH_SLOT        36
#define PPH_EDGE        40
#define PPH_GATE        48
#define PPH_RI_CLOSE    52
#define PPH_PRE_TAGS    56
#define PPH_POST_TAGS   76
#define PPH_PRIMES      96
#define PPH_BACKING     108
#define PPH_MARKER      124
#define PPH_DONE        128
#define PPH_NEAR_SLOT   132
#define PPH_ADMISSION   136
#define PPH_LIVE_BYTES  140

#endif
