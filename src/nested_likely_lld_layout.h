#ifndef ACCU64_NESTED_LIKELY_LLD_LAYOUT_H
#define ACCU64_NESTED_LIKELY_LLD_LAYOUT_H

#define NLL_SEED      0
#define NLL_PRE       32
#define NLL_POST      64
#define NLL_VALUE     96
#define NLL_BACKING   104
#define NLL_GUARD     112
#define NLL_PATH      120
#define NLL_RETURNED  124
#define NLL_LIVE_SIZE 128

#define NLL_PRIME_BAD 0x1235

#define NLL_EXL     1
#define NLL_ANNUL   2
#define NLL_BYPASS  4
#define NLL_FIRST_TARGET  1
#define NLL_SECOND_TARGET 2
#define NLL_FALLTHROUGH   3
#define NLL_BYPASS_TARGET 4

#endif
