#ifndef ACCU64_RDP_VI_H
#define ACCU64_RDP_VI_H

#include <stdint.h>

enum { RDP_VI_FIRST = 378, RDP_VI_SECOND, RDP_VI_RETRACE, RDP_VI_YIELD, RDP_VI_PREEMPT, RDP_VI_PRODUCER, RDP_VI_CENSUS, RDP_FILL_COST = 386 };
enum { RDP_VI_REPEATS = 4, RDP_VI_OFFERS = 4, RDP_VI_SNAPSHOTS = 3 };

struct rdp_vi_bounds { int32_t lower, upper; };

static inline struct rdp_vi_bounds accu_rdp_vi_bounds(unsigned phase)
{
    /* Four times Count: include original-console cold runs with different
     * physical framebuffer/bank placements, not just one link layout. */
    static const struct rdp_vi_bounds bounds[] = {
        {-51200, -41200}, {-37400, -29400},
    };
    return bounds[phase];
}

struct rdp_vi_bracket {
    uint32_t lo, hi;
};

struct rdp_vi_snapshot {
    uint32_t end, current, status, mi, vi;
};

struct rdp_vi_sample {
    struct rdp_vi_bracket offers[RDP_VI_OFFERS], dp;
    struct rdp_vi_snapshot snapshots[RDP_VI_SNAPSHOTS];
    uint32_t control, h_start, sp, first_pixel, last_pixel, after_ack, failed;
};

struct rdp_vi_trace {
    uint32_t halfline, source, end, count;
    struct rdp_vi_sample trials[RDP_VI_REPEATS][2]; /* H_START zero, then active. */
};

struct text_chunk;
typedef void (*rdp_vi_text_line)(struct text_chunk *, const char *, ...);
void accu_rdp_vi_display_started(void);
void accu_rdp_vi_emit(unsigned id, struct text_chunk *, rdp_vi_text_line);
extern const struct accu_test accu_rdp_vi_tests[];

#endif
