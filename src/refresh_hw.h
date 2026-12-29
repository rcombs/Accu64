#ifndef ACCU64_REFRESH_HW_H
#define ACCU64_REFRESH_HW_H

#include <rdk.h>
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

enum {
    REFRESH_NTSC_TOTAL = 3093, REFRESH_PAL_NTSC_PERIOD_TOTAL = 3155,
    REFRESH_NTSC_PAL_PERIOD_TOTAL = 3032,
};

static inline unsigned refresh_vi_ntsc_total(void)
{
    return get_tv_type() == TV_PAL ? REFRESH_PAL_NTSC_PERIOD_TOTAL : REFRESH_NTSC_TOTAL;
}

/* With scanout stopped, horizontal timing still affects RDRAM refresh. */
static inline void refresh_vi_match_ntsc(struct refresh_vi_horizontal *saved, unsigned override)
{
    unsigned total = override;
    if (!total)
        total = refresh_vi_ntsc_total();
    saved->h_sync = refresh_read(0xa440001c);
    saved->leap = refresh_read(0xa4400020);
    refresh_write(0xa440001c, total);
    refresh_write(0xa4400020, total << 16 | total);
}

static inline void refresh_vi_restore_horizontal(const struct refresh_vi_horizontal *saved)
{
    refresh_write(0xa440001c, saved->h_sync);
    refresh_write(0xa4400020, saved->leap);
}

#endif
