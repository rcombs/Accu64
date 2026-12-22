#ifndef ACCU64_RDP_VI_H
#define ACCU64_RDP_VI_H

#include <stdbool.h>
#include <stdint.h>

enum { RDP_VI_FIRST = 378, RDP_VI_SECOND, RDP_VI_RETRACE, RDP_VI_YIELD, RDP_VI_PREEMPT, RDP_VI_PRODUCER, RDP_VI_CENSUS, RDP_FILL_COST = 386, RDP_VI_YIELD_WRAP = 1145, RDP_VI_RENDERER_TAIL = 1151, RDP_VI_VISIBLE_RESUME = 1158 };
enum { RDP_VI_FILL_END_PACING = 1, RDP_VI_FILL_GEOMETRY = 2, RDP_VI_FILL_PIPE_SYNC = 3, RDP_VI_FILL_MODE_SCISSOR = 4, RDP_VI_RESUME_EDGES = 1 };
enum { RDP_VI_REPEATS = 4, RDP_VI_OFFERS = 4, RDP_VI_SNAPSHOTS = 3 };

struct rdp_vi_bounds { int32_t lower, upper; };

static inline struct rdp_vi_bounds accu_rdp_vi_bounds(unsigned phase)
{
    /* Four times Count, with H_VIDEO switched during vertical blank. */
    static const struct rdp_vi_bounds bounds[] = {
        {172000, 180000}, {121000, 129000},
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
/* Start with a full field outside the vertical fetch window, then set
 * H_VIDEO and V_VIDEO in vertical blank. The caller owns the VI mode. */
bool accu_vi_start_scanout(uint32_t control, uint32_t horizontal, uint32_t vertical);
void accu_vi_stop_scanout(void);
void accu_rdp_vi_emit(unsigned id, struct text_chunk *, rdp_vi_text_line);
extern const struct accu_test accu_rdp_vi_tests[];

#endif
