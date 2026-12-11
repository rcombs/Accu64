#ifndef ACCU64_SCRATCH_CODE_H
#define ACCU64_SCRATCH_CODE_H

#include <libdragon.h>

/* Install an instruction image at its cached, word-aligned scratch entry.
 * The image owns the full destination span and must be safe to run there. */
static inline __attribute__((always_inline)) void
accu_install_code(void *entry, const uint32_t *image, size_t bytes)
{
    volatile uint32_t *const ram = UncachedAddr(entry);
    data_cache_hit_writeback_invalidate(entry, bytes);
    for (size_t i = 0; i < bytes / sizeof *ram; ++i)
        ram[i] = image[i];
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(entry, bytes);
}

#endif
