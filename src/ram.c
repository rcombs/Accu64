#include "ram.h"
#include <libdragon.h>

/* Allocate private storage rather than overwriting arbitrary installed RAM,
 * which can contain the stack, SDK buffers or the running program itself. */
static void *blocks[8];
static size_t block_bytes[8];
static unsigned block_count;

static void release_blocks(void)
{
    while (block_count)
        free_uncached(blocks[--block_count]);
}

static void expansion_regions(struct accu_result *r)
{
    unsigned size = get_memory_size();
    if (size == 4 * 1024 * 1024) {
        accu_observe(r, 0); /* Expansion Pak absent: no upper region exercised. */
        return;
    }
    if (size != 8 * 1024 * 1024) {
        accu_exact(r, size, 8 * 1024 * 1024);
        return;
    }
    block_count = 0;
    accu_on_cleanup(release_blocks);
    unsigned covered = 0;
    while (covered != 0xf0 && block_count < 8) {
        size_t bytes = 1024 * 1024;
        void *allocation = NULL;
        while (!allocation && bytes >= 16384) {
            allocation = malloc_uncached(bytes);
            if (!allocation)
                bytes /= 2;
        }
        if (!allocation) {
            accu_exact(r, 0x414c4c4f, 0); /* ALLO: allocation failed. */
            return;
        }
        blocks[block_count] = allocation;
        block_bytes[block_count++] = bytes;
        uintptr_t lo = (uintptr_t)allocation & 0x1fffffffu;
        uintptr_t hi = lo + bytes;
        if (lo < 0x400000)
            lo = 0x400000;
        if (lo >= hi)
            continue;
        for (unsigned region = lo >> 20; region <= (hi-1) >> 20; ++region)
            covered |= 1u << region;
    }
    if (covered == 0xf0) {
        /* Fill every owned upper range before verifying any of them, so
         * address aliasing between ranges cannot pass as independent RAM. */
        for (unsigned pass = 0; pass < 2; ++pass) {
            for (unsigned verify = 0; verify < 2; ++verify) {
                for (unsigned block = 0; block < block_count; ++block) {
                    uintptr_t lo = (uintptr_t)blocks[block] & 0x1fffffffu;
                    uintptr_t hi = lo + block_bytes[block];
                    if (lo < 0x400000) lo = 0x400000;
                    if (lo >= hi) continue;
                    volatile uint32_t *first = (void *)(0xa0000000u | lo);
                    for (unsigned i = 0; i < (hi-lo)/4; ++i) {
                        uint32_t tag = 0x65c31a87u ^ (lo + 4*i);
                        uint32_t expected = pass ? ~tag : tag;
                        if (!verify) first[i] = expected;
                        else {
                            uint32_t actual = first[i];
                            if (actual != expected) {
                                accu_exact(r, actual, expected);
                                return;
                            }
                        }
                    }
                }
                __asm__ volatile("sync" ::: "memory");
            }
        }
    }
    if (covered != 0xf0)
        accu_exact(r, covered, 0xf0);
    else
        accu_observe(r, covered);
}

const struct accu_test accu_ram_tests[] = {
    ACCU_OBSERVATION(1130, "ram.expansion-regions", expansion_regions),
    {0},
};
