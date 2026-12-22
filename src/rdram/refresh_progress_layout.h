#ifndef ACCU64_REFRESH_PROGRESS_LAYOUT_H
#define ACCU64_REFRESH_PROGRESS_LAYOUT_H

#define RP_START         0
#define RP_INITIAL       4
#define RP_LAST          8
#define RP_ELAPSED      12
#define RP_COUNT        16
#define RP_STOP         20
#define RP_LAST_EDGE    24
#define RP_LAST_LO      28
#define RP_EDGES        32
#define RP_MAX_EDGES    512
#define RP_EDGE_BYTES   12
#define RP_CODE_BYTES   0x200

#ifndef __ASSEMBLER__
#include <stdint.h>

struct count_bracket { uint32_t lo, hi; };
struct edge { struct count_bracket count; uint32_t ri; };
struct observer {
    uint32_t start, initial, last, elapsed, count, stop, last_edge, last_lo;
    struct edge edges[RP_MAX_EDGES];
};
#endif

#endif
