#ifndef ACCU64_REFRESH_HW_H
#define ACCU64_REFRESH_HW_H

#include <libdragon.h>
#include <stdint.h>

static inline uint32_t refresh_read(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}

static inline void refresh_write(uintptr_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
    __asm__ volatile("sync" ::: "memory");
}

static inline uint32_t refresh_count(void)
{
    return TICKS_READ();
}

struct refresh_vi_horizontal {
    uint32_t h_sync, leap;
};

/* With scanout stopped, horizontal timing still affects RDRAM refresh. */
static inline void refresh_vi_use_ntsc(struct refresh_vi_horizontal *saved)
{
    saved->h_sync = refresh_read(0xa440001c);
    saved->leap = refresh_read(0xa4400020);
    refresh_write(0xa440001c, 0xc15);
    refresh_write(0xa4400020, 0x0c150c15);
}

static inline void refresh_vi_restore_horizontal(const struct refresh_vi_horizontal *saved)
{
    refresh_write(0xa440001c, saved->h_sync);
    refresh_write(0xa4400020, saved->leap);
}

#endif
