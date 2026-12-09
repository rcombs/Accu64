#include "cart_rom.h"

#include <libdragon.h>
#include <string.h>

enum { CART_ROM = 0x10000000, PI_BUSY = 3, PI_ERROR = 4, PI_INTERRUPT = 8,
       PI_RESET = 1, PI_ACK = 2 };

static volatile uint32_t *const dom1 = (void *)0xa4600014;

static bool pi_idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(*PI_STATUS & PI_BUSY))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(100));
    return false;
}

static bool read_rom(void *destination, uint32_t source, uint32_t size, bool swapped)
{
    disable_interrupts();
    if (!pi_idle() || (*PI_STATUS & PI_ERROR)) {
        enable_interrupts();
        return false;
    }
    const uint32_t saved_dram = *PI_DRAM_ADDR;
    const uint32_t saved_cart = *PI_CART_ADDR;
    const bool pending = (*PI_STATUS & PI_INTERRUPT) || (*(volatile uint32_t *)0xa4300008 & 0x10);
    uint32_t saved_dom1[4];
    if (swapped) {
        /* The boot cartridge's Domain 1 timing can be too fast for the
         * target ROM. Use conservative timing for the header probe. */
        static const uint32_t slow_dom1[] = {0xff, 0xff, 0, 3};
        for (unsigned i = 0; i < 4; ++i) {
            saved_dom1[i] = dom1[i];
            dom1[i] = slow_dom1[i];
        }
    }

    data_cache_hit_writeback_invalidate(destination, size);
    *PI_DRAM_ADDR = (uintptr_t)destination & 0x1fffffffu;
    *PI_CART_ADDR = source;
    *PI_WR_LEN = size - 1;
    __asm__ volatile("sync" ::: "memory");

    const bool idle = pi_idle();
    const bool success = idle && !(*PI_STATUS & PI_ERROR);
    if (swapped && !success)
        *PI_STATUS = PI_RESET;
    if (idle || swapped) {
        if (!pending)
            *PI_STATUS = PI_ACK;
        *PI_DRAM_ADDR = saved_dram;
        *PI_CART_ADDR = saved_cart;
    }
    if (swapped)
        for (unsigned i = 0; i < 4; ++i)
            dom1[i] = saved_dom1[i];
    __asm__ volatile("sync" ::: "memory");
    enable_interrupts();
    return success;
}

bool accu_read_rom(void *destination, uint32_t source, uint32_t size)
{
    return read_rom(destination, source, size, false);
}

bool accu_read_cart_header(uint8_t header[ACCU_CART_HEADER_BYTES])
{
    static uint8_t second[ACCU_CART_HEADER_BYTES] __attribute__((aligned(16)));
    /* Require a recognizable PI configuration and two matching reads. */
    return read_rom(header, CART_ROM, ACCU_CART_HEADER_BYTES, true) &&
           header[0] == 0x80 &&
           read_rom(second, CART_ROM, sizeof second, true) &&
           memcmp(header, second, sizeof second) == 0;
}
