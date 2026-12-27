#ifndef ACCU64_RI_STROBE_MARKER_H
#define ACCU64_RI_STROBE_MARKER_H

#include <stdint.h>
#include "ri_collision_layout.h"

/* The original ROS1 register image consumes this layout. Each marker
   is a separate visit from the workload whose clock it predicts. */
struct dsr_clock_read { uint32_t lo, ri, hi; };
struct dsr_clock_marker {
    struct dsr_clock_read pre[RCS_PRE_COUNT], post[RCS_POST_COUNT], confirm[2];
    uint32_t stamp[6];
    struct dsr_clock_read prime;
    uint32_t value, tag_before, tag_after, forecast, stage, origin, phase, port, bank;
    int32_t offset;
    uint32_t kind, prime_port, sampler, load, reserved[2], period;
};

extern const uint32_t ros_sampler[], ros_load[];

#endif
