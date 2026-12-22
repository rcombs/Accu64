#include "ram.h"
#include "rdram_fixtures.h"

#include <rdk.h>

/* A base-memory console has no expansion regions to compare. On an 8 MiB console
 * use uncached accesses and complementary address patterns so every bit is
 * checked in both states. */
static void expansion_regions(struct accu_result *r)
{
    const unsigned size = get_memory_size();
    if (size == ACCU_BASE_RAM_BYTES) {
        accu_observe(r, 0);
        return;
    }
    if (size != 8 * 1024 * 1024) {
        accu_exact(r, size, 8 * 1024 * 1024);
        return;
    }

    volatile const uint32_t *const sp_status = (void *)0xa4040010u;
    if (*sp_status & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) {
        accu_skip(r, 1);
        return;
    }

    const size_t bytes = ACCU_EXPANSION_FIXTURE_END - ACCU_EXPANSION_BASE;
    void *const work = accu_expansion_workspace(ACCU_EXPANSION_BASE, bytes);
    if (!work) {
        accu_exact(r, 0x52414e47, 0); /* RANG: the fixed range is unavailable. */
        return;
    }

    data_cache_hit_writeback_invalidate(work, bytes);
    volatile uint32_t *const ram = UncachedAddr(work);
    /* Write every region before checking any, so aliased regions cannot pass. */
    for (unsigned pass = 0; pass < 2; ++pass) {
        const uint32_t key = pass ? ~0x65c31a87u : 0x65c31a87u;
        for (unsigned i = 0; i < bytes / sizeof *ram; ++i)
            ram[i] = key ^ (ACCU_EXPANSION_BASE + i * sizeof *ram);
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < bytes / sizeof *ram; ++i) {
            const uint32_t expected = key ^ (ACCU_EXPANSION_BASE + i * sizeof *ram);
            const uint32_t actual = ram[i];
            if (actual != expected) {
                accu_exact(r, actual, expected);
                return;
            }
        }
    }

    const unsigned first = ACCU_EXPANSION_BASE >> 20;
    const unsigned last = (ACCU_EXPANSION_FIXTURE_END - 1) >> 20;
    accu_observe(r, ((1u << (last - first + 1)) - 1) << first);
}

ACCU_TEST_TABLE(accu_ram_tests) = {
    ACCU_OBSERVATION(1130, "ram.expansion-regions", expansion_regions, .flags = ACCU_TEST_SLOW),
    {0},
};
