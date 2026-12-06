#include "rdram_fixtures.h"

#include <errno.h>
#include <libdragon.h>
#include <stdbool.h>
#include <stdlib.h>

_Static_assert((ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_SCRATCH_BYTES < ACCU_EXPANSION_FIXTURE_BASE,
               "Leave heap space between the base arena and the expansion fixtures");

static uint32_t physical(const void *address)
{
    return (uintptr_t)address & 0x1fffffffu;
}

void *__real_sbrk(ptrdiff_t increment);

void *__wrap_sbrk(ptrdiff_t increment)
{
    /* The SDK normally gives malloc everything below the stack. Keep
     * the fixed DMA ranges outside that heap when the Expansion Pak is in use. */
    if (!increment || get_memory_size() <= ACCU_BASE_RAM_BYTES)
        return __real_sbrk(increment);

    disable_interrupts();
    const uint32_t top = physical(__real_sbrk(0));
    uint32_t start = top;
    if (increment > 0 && top <= ACCU_EXPANSION_CPU_PAGE &&
        (size_t)increment > ACCU_EXPANSION_CPU_PAGE - top)
        start = ACCU_EXPANSION_CPU_PAGE_END;

    /* Newlib can start a new heap extent after the fixed CPU-read page.
     * Its trim request may shrink the current extent up to that page. */
    const bool fits = increment > 0 ? start <= ACCU_EXPANSION_FIXTURE_BASE &&
                                     (size_t)increment <= ACCU_EXPANSION_FIXTURE_BASE - start :
                      top <= ACCU_EXPANSION_CPU_PAGE ||
                      (top >= ACCU_EXPANSION_CPU_PAGE_END &&
                       increment >= -(ptrdiff_t)(top - ACCU_EXPANSION_CPU_PAGE_END));
    if (!fits) {
        enable_interrupts();
        errno = ENOMEM;
        return (void *)-1;
    }
    const ptrdiff_t padding = start - top;
    void *result = __real_sbrk(increment + padding);
    enable_interrupts();
    return result == (void *)-1 ? result : (uint8_t *)result + padding;
}

void *accu_expansion_workspace(uint32_t first, size_t bytes)
{
    const bool cpu_page = first >= ACCU_EXPANSION_CPU_PAGE &&
                          first < ACCU_EXPANSION_CPU_PAGE_END &&
                          bytes <= ACCU_EXPANSION_CPU_PAGE_END - first;
    const bool expansion_range = first >= ACCU_EXPANSION_FIXTURE_BASE &&
                                 first < ACCU_EXPANSION_FIXTURE_END &&
                                 bytes <= ACCU_EXPANSION_FIXTURE_END - first;
    if (get_memory_size() < 0x800000u || (!cpu_page && !expansion_range))
        return NULL;
    return (void *)(uintptr_t)(0x80000000u | first);
}

void *accu_rdram_reserve(uint32_t first, uint32_t end)
{
    if (first >= end || end > get_memory_size())
        return NULL;

    /* Grow the allocation until it covers the requested physical interval. */
    size_t padding = 0;
    for (;;) {
        void *allocation = malloc(end - first + padding);
        if (!allocation)
            return NULL;
        const uint32_t base = physical(allocation);
        if (base <= first && first - base <= padding)
            return allocation;
        free(allocation);
        if (base > first)
            return NULL;
        padding = first - base;
    }
}
