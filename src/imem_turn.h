#ifndef ACCU64_IMEM_TURN_H
#define ACCU64_IMEM_TURN_H

#define IT_QUIET 0
#define IT_CAUSE 1
#define IT_DRAM 2
#define IT_HANDOFF 12000

#ifndef __ASSEMBLER__
#include <stdint.h>
struct imem_turn_clock {
    uint32_t observer, target;
    uint32_t edge_lo, edge_hi, beam, refresh, release, released;
    uint32_t lo, hi, value, handoff;
};
#endif
#endif
