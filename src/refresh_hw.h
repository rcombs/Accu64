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

#endif
