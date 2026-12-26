#ifndef ACCU64_RDP_PRESSURE_VERTICAL_SCORE_H
#define ACCU64_RDP_PRESSURE_VERTICAL_SCORE_H

#include <stdbool.h>
#include <stdint.h>

struct count_band { int32_t lo, hi; };

static inline struct count_band difference(struct count_band a, struct count_band b)
{
    return (struct count_band){a.lo - b.hi, a.hi - b.lo};
}

static inline struct count_band intersect(struct count_band a, struct count_band b)
{
    return (struct count_band){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

/* A single resident delta must work with each pressure delta after its
   own reference clips it. Project the allowed interaction onto resident. */
static inline struct count_band constrain_resident(struct count_band resident, struct count_band pressure,
                                                   struct count_band interaction)
{
    return intersect(resident, difference(pressure, interaction));
}

static inline bool vpr_irq_width_valid(struct count_band irq, int32_t maximum)
{
    return irq.lo <= irq.hi && (int64_t)irq.hi - irq.lo <= maximum;
}

#endif
