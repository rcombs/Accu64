#ifndef ACCU64_SI_PXS_HISTORY_H
#define ACCU64_SI_PXS_HISTORY_H

#define SI_PXS_HISTORY_75 {0x0850201, 0x0950215}
#define SI_PXS_HISTORY_76 {0x10a0402, 0x12a042a}
#define SI_PXS_HISTORY_77 {0x2140804, 0x2540854}
#define SI_PXS_HISTORY_78 {0x4281008, 0x4a810a8}

#include "si_direct_lw_history_layout.h"

enum { SI_PXS_SLOT_ZERO = 79 };

/* The local continuation after the I/O return used by DLH1. */
static inline int si_pxs_next(int pos)
{
    const uint32_t blocked = 3u | (1u << 5) | (1u << 8) | (1u << 12) |
                             (1u << 21) | (1u << 24) | (1u << 26);
    while (pos >= 0 && pos < 32 && (blocked & (1u << pos)))
        ++pos;
    return pos;
}

struct dlh_guard {
    uint32_t close[3], data;
};

static inline bool si_pxs_taps(const uint32_t t[3])
{
    return t[1] - t[0] - 1 <= 1 && t[2] - t[0] == 3;
}

static inline const uint32_t *si_pxs_reference(const struct dlh_guard ring[DLH_GUARDS],
                                              unsigned steps, uint32_t payload,
                                              uint32_t signature, const uint32_t accepted[2])
{
    if (steps < DLH_GUARDS - 1 || (signature != accepted[0] && signature != accepted[1]))
        return NULL;
    uint32_t history = 0;
    const struct dlh_guard *previous = &ring[(steps + 1) % DLH_GUARDS];
    if (!si_pxs_taps(previous->close) || previous->data != payload)
        return NULL;
    for (unsigned i = 2; i <= DLH_GUARDS; ++i) {
        const struct dlh_guard *const g = &ring[(steps + i) % DLH_GUARDS];
        const uint32_t ticks = g->close[0] - previous->close[0];
        const unsigned periods = (ticks + DLH_PERIOD / 4) / (DLH_PERIOD / 2);
        if (!si_pxs_taps(g->close) || g->data != payload || periods < 31 || periods > 33 ||
            ticks - periods * (DLH_PERIOD / 2) + 2 > 4)
            return NULL;
        history = (history << (periods - 30)) | ((1u << (periods - 31)) - 1);
        previous = g;
    }
    return (history & 0x0fffffff) == signature ? previous->close : NULL;
}

#endif
