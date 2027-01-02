#ifndef ACCU64_RI_BANK_TRAIN_H
#define ACCU64_RI_BANK_TRAIN_H

#include <stdbool.h>
#include <stdint.h>

/* For each epoch, all L[i] <= epoch + slot[i]*period <= U[i]
 * must hold for one period. Comparing every lower and upper line
 * eliminates the epoch without rounding the feasible period. */
struct fraction { int32_t n, d; };
struct period_fit { struct fraction lo, hi; };
struct observation { int32_t slot, lo, hi; };

static inline bool less(struct fraction a, struct fraction b)
{
    return (int64_t)a.n * b.d < (int64_t)b.n * a.d;
}

static inline bool fit(struct period_fit *p, const struct observation *o, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (o[i].lo > o[i].hi)
            return false;
        for (unsigned j = i + 1; j < count; ++j) {
            const int32_t slots = o[j].slot - o[i].slot;
            if (slots <= 0)
                return false;
            const struct fraction lo = {o[j].lo - o[i].hi, slots};
            const struct fraction hi = {o[j].hi - o[i].lo, slots};
            if (less(p->lo, lo))
                p->lo = lo;
            if (less(hi, p->hi))
                p->hi = hi;
        }
    }
    return !less(p->hi, p->lo);
}

#endif
