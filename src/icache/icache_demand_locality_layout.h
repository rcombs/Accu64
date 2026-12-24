#ifndef ACCU64_ICACHE_DEMAND_LOCALITY_LAYOUT_H
#define ACCU64_ICACHE_DEMAND_LOCALITY_LAYOUT_H

#include "icache_demand_repeat_layout.h"

#define IDL_AGE IDR_SAMPLE_BYTES
#define IDL_PRIME_ADDR (IDL_AGE + 4)
#define IDL_PRIME_OPEN (IDL_PRIME_ADDR + 4)
#define IDL_PRIME_CLOSE (IDL_PRIME_OPEN + 4)
#define IDL_PRIME_WORD (IDL_PRIME_CLOSE + 4)
#define IDL_SAMPLE_BYTES (IDL_PRIME_WORD + 4)
#define IDL_PRIME_OFFSET 0x100
#define IDL_SHORT_DISTANCE 0x10000

#define ICL_TAG_A IDL_PRIME_WORD
#define ICL_TAG_B (ICL_TAG_A + 4)
#define ICL_SAMPLE_BYTES (ICL_TAG_B + 4)
#define ICL_NEAR_RUNNER_BYTES 0x3e0
#define ICL_NEAR_GATE_LEAD 32
/* Temporary register stamps, copied out before filling the edge record. */
#define ICL_PRE_OPEN ICL_SAMPLE_BYTES
#define ICL_POST_CLOSE (ICL_PRE_OPEN + 4)
#define ICL_PRE_TAG_A (ICL_POST_CLOSE + 4)
#define ICL_PRE_TAG_B (ICL_PRE_TAG_A + 4)
#define ICL_SINGLE_RUNNER_BYTES 0x2a0
/* The runner's low byte and live beam bit retain their IDR meanings. */
#define ICL_DROP_A 0x200
#define ICL_DROP_B 0x400
#define ICL_PRIME_ALIAS_A 0x800
#define ACCU_ICACHE_CLOSED_LINE 2414

#endif
