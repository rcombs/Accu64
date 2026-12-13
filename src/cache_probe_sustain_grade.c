#include "cache_probe_short.h"
#include "cache_probe_sustain.h"
#include "cache_victim.h"

#include <libdragon.h>

#include "cache_probe_short_shared.inc"
#include "cache_probe_sustain_rows.inc"

enum { SPACING_SEVENTH_NORMAL = 28 };
_Static_assert(VISITS == 2, "Reciprocal spacing visits");

static inline __attribute__((always_inline))
bool relative_overlap(uint32_t a, volatile const struct bracket *a_base,
                      uint32_t b, volatile const struct bracket *b_base)
{
    return a - a_base->hi <= b - b_base->lo && b - b_base->hi <= a - a_base->lo;
}

/* A late spaced seventh load was reproduced on unmodified hardware
 * captures. Only accept the longer interval when the eighth stayed
 * ordinary and the reciprocal visit has an ordinary seventh load
 * at an overlapping beam phase and the same sampled AI length.
 * Preserve both raw timings and the PCM ages. */
__attribute__((section(".text.accu64.after_timing.cache_refill_spacing_grade")))
void accu_cache_check_spacing_reciprocals(volatile struct packet *r, unsigned cells, unsigned phases)
{
    volatile struct spacing_trial *const rows = (volatile void *)r->trials;
    for (unsigned i = 0; i < VISITS * cells; ++i) {
        volatile struct spacing_trial *const arm = &rows[i];
        const uint32_t seventh = arm->penultimate.hi - arm->penultimate.lo;
        if (arm->burst.trial.failed || arm->iterations != SUSTAIN_SPACED_ITERATIONS ||
            seventh <= SPACING_SEVENTH_NORMAL)
            continue;
        const volatile struct trial *const a = &arm->burst.trial;
        const unsigned phase = i % phases;
        const bool aged = phase == phases - 1;
        const unsigned cohort = (i + cells) % (VISITS * cells) - phase;
        bool matched = false;
        if (arm->burst.last_return - arm->burst.last_issue <= SPACING_SEVENTH_NORMAL) {
            /* Use the realized aperture anywhere in the reciprocal phase
             * sweep. Keep the aged visit separate from the recent visits. */
            for (unsigned p = aged ? phase : 0; p < phases - !aged; ++p) {
                volatile const struct spacing_trial *const peer = &rows[cohort + p];
                const volatile struct trial *const b = &peer->burst.trial;
                if (!b->failed && peer->penultimate.hi - peer->penultimate.lo <= SPACING_SEVENTH_NORMAL &&
                    a->before.len == b->before.len &&
                    relative_overlap(arm->penultimate.lo, &a->anchor.count, peer->penultimate.lo, &b->anchor.count)) {
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) {
            accu_timing_at_most(seventh, SPACING_SEVENTH_NORMAL);
            arm->burst.trial.failed |= BAD_TIMING;
            r->failed |= BAD_TIMING;
        }
    }
}
