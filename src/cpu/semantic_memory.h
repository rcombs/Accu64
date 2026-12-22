#ifndef ACCU64_SEMANTIC_MEMORY_H
#define ACCU64_SEMANTIC_MEMORY_H
#include "semantic.h"

static inline uint64_t semantic_read_be(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i)
        v = (v << 8) | p[i];
    return v;
}

/* Byte placement oracle, independent of the guest opcodes. RE reverses
 * address lanes within the doubleword; it does not byte-swap the payload. */
static inline uint64_t semantic_merge_load(const uint8_t *p, unsigned address, unsigned n,
                                           bool right, uint64_t old, bool re)
{
    unsigned a = address ^ (re ? 7 : 0), offset = a & (n - 1), base = a & ~(n - 1);
    unsigned first = right ? 0 : offset, last = right ? offset : n - 1;
    for (unsigned i = first; i <= last; ++i) {
        unsigned shift = (right ? offset - i : n - 1 - i + offset) * 8;
        old = (old & ~(UINT64_C(255) << shift)) | ((uint64_t)p[base + i] << shift);
    }
    if (n == 4 && (!right || offset == 3))
        old = (int64_t)(int32_t)old;
    return old;
}

static inline void semantic_merge_store(uint8_t *p, unsigned address, unsigned n, bool right,
                                        uint64_t value, bool re)
{
    unsigned a = address ^ (re ? 7 : 0), offset = a & (n - 1), base = a & ~(n - 1);
    unsigned first = right ? 0 : offset, last = right ? offset : n - 1;
    for (unsigned i = first; i <= last; ++i) {
        unsigned shift = (right ? offset - i : n - 1 - i + offset) * 8;
        p[base + i] = value >> shift;
    }
}
#endif
