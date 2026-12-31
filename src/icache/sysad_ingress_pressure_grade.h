#ifndef ACCU64_SYSAD_INGRESS_PRESSURE_GRADE_H
#define ACCU64_SYSAD_INGRESS_PRESSURE_GRADE_H

#include <stdbool.h>

#include "sysad_ingress_pressure_layout.h"

enum sink { ALU, MI, RAM, STATUS };
enum cut { PREFIX, NEXT, DRAIN, BUSY_OPEN };
enum schedule_id {
    QUIET, SHORT_FIRST, SHORT_LIVE, SHORT_EDGE, SHORT_SETTLED,
    LONG_FIRST, LONG_MIDDLE, LONG_LATE, LONG_EDGE, LONG_SETTLED,
    SPACED_QUIET, SPACED_LIVE,
};

struct sip_score {
    unsigned low, high;
    int busy;
};

struct sip_post_score {
    unsigned required, allowed;
};

/* Each bit names a settled upper word that must retain the seed.
 * An earlier local post can remain unpublished during DMA.
 * The fourth word in the immediate 64-byte arm has two observed
 * publication states. Both preserve all other destination checks. */
static inline struct sip_post_score sip_score_posts(unsigned schedule, unsigned depth)
{
    static const unsigned early[] = {0, 0, 0x004, 0x014, 0x054, 0x154};
    unsigned lost = 0;
    switch (schedule) {
    case LONG_FIRST:
    case LONG_MIDDLE:
        lost = early[depth];
        break;
    case SHORT_FIRST:
    case LONG_LATE:
        lost = early[depth > 3 ? 3 : depth];
        break;
    case SPACED_LIVE:
        lost = early[depth > 4 ? 4 : depth];
        break;
    case SHORT_LIVE:
        lost = early[depth > 2 ? 2 : depth];
        break;
    }
    return (struct sip_post_score){lost, lost | (schedule == SHORT_FIRST && depth >= 4 ? 0x100u : 0u)};
}

/* The 4-entry write buffer and independent external response are
 * distinct in VR4300 UM §§4.9, 12.6.4 and 12.7.2. These exact clocks
 * describe the observed instruction cuts relative to the DPC origin. */
static inline struct sip_score sip_score_visit(enum sink sink, enum schedule_id schedule,
                                                unsigned width, unsigned depth, enum cut cut,
                                                unsigned phase)
{
    const unsigned residue = phase % 3;
    const bool spaced = schedule >= SPACED_QUIET;
    const unsigned stride = spaced ? SIP_GAP : 1;
    if (cut == BUSY_OPEN) {
        const bool active = schedule == SHORT_FIRST || schedule == SHORT_LIVE ||
                            schedule == LONG_FIRST || schedule == LONG_MIDDLE ||
                            schedule == LONG_LATE || schedule == SPACED_LIVE;
        const unsigned clocks = 25 + (residue == 0);
        return (struct sip_score){clocks, clocks, active};
    }
    const unsigned nominal = depth ? 2 + (depth - 1) * stride : 1;
    static const unsigned fifth[2][3] = {{2, 2, 1}, {3, 4, 3}};
    const unsigned prefix = nominal + (depth == 5 && !spaced ? fifth[width == 8][residue] : 0);
    unsigned clocks = 0;
    if (cut == PREFIX)
        clocks = prefix;
    else if (sink == MI || (sink == ALU && cut == DRAIN)) {
        static const unsigned adjacent[][3] = {
            {15, 14, 15}, {24, 25, 24}, {35, 35, 34},
            {45, 46, 45}, {56, 56, 55}, {66, 67, 66},
        };
        static const unsigned first_delta[][3] = {
            {0}, {0}, {0}, {5, 3, 4}, {4, 3, 5}, {5, 3, 4},
        };
        clocks = spaced && depth ? nominal + 22 + (residue == 1) : adjacent[depth][residue];
        if (schedule == LONG_FIRST)
            clocks += first_delta[depth][residue];
        if (schedule == LONG_MIDDLE && depth >= 3 && residue == 2)
            clocks += depth == 4 ? 2 : 1;
        if (schedule == SPACED_LIVE && depth == 2) {
            static const unsigned spaced_delta[] = {2, 0, 1};
            clocks += spaced_delta[residue];
        }
        if (schedule == SPACED_LIVE && depth == 3 && residue == 1)
            clocks += 4;
        if (cut == DRAIN && sink == MI)
            clocks += 15;
        if (sink == ALU && !depth)
            clocks += 3;
    } else if (sink == ALU && cut == NEXT) {
        clocks = prefix + 2;
    } else if (sink == RAM && cut == NEXT) {
        static const unsigned filled[2][2][3] = {
            {{9, 9, 8}, {19, 20, 19}}, {{10, 11, 10}, {21, 21, 20}},
        };
        clocks = depth >= 4 && !spaced ? filled[width == 8][depth - 4][residue] : nominal + 2;
    } else if (sink == RAM && cut == DRAIN) {
        if (schedule == QUIET || schedule == LONG_SETTLED) {
            static const unsigned idle_floor[] = {30, 40, 51, 61, 72, 82};
            return (struct sip_score){idle_floor[depth], idle_floor[depth] + 9, -1};
        }
        if (schedule == LONG_FIRST) {
            if (depth <= 1)
                return (struct sip_score){67, 69, -1};
            if (depth == 3 || depth == 4)
                return (struct sip_score){95, 98, -1};
            if (depth == 5)
                return (struct sip_score){112, 115, -1};
        }
        /* The intervening ages and the depth-two edge have multiple
         * service outcomes. Preserve their raw clocks for diagnosis. */
    }
    return (struct sip_score){clocks, clocks, -1};
}
#endif
