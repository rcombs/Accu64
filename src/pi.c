#include "accu64.h"

enum {
    PI_DRAM_ADDR = 0, PI_CART_ADDR = 1, PI_WR_LEN = 3, PI_STATUS = 4,
    DMA_BUSY = 1, IO_BUSY = 2, PI_ERROR = 4, PI_INTERRUPT = 8,
    PI_ACK = 2, MI_PI = 0x10, MI_MASK_CLEAR_PI = 0x100, MI_MASK_SET_PI = 0x200,
    CART_ROM = 0x10000000u, COPY_BYTES = 512, POLL_LIMIT = 65536,
};

static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile const uint32_t *const mi_pending = (void *)0xa4300008u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static _Alignas(16) uint32_t scratch[COPY_BYTES / sizeof(uint32_t)];
static uint32_t saved_dram, saved_cart;
static bool saved_mask;

static bool wait_idle(void)
{
    for (unsigned i = 0; i < POLL_LIMIT; ++i)
        if (!(pi[PI_STATUS] & (DMA_BUSY | IO_BUSY)))
            return true;
    return false;
}

static void restore_pi(void)
{
    /* Do not expose a late interrupt or rewrite the cursor on a wedged PI. */
    if (!wait_idle())
        return;
    pi[PI_STATUS] = PI_ACK;
    pi[PI_DRAM_ADDR] = saved_dram;
    pi[PI_CART_ADDR] = saved_cart;
    *mi_mask = saved_mask ? MI_MASK_SET_PI : MI_MASK_CLEAR_PI;
}

static void dram_addr_while_busy(struct accu_result *result)
{
    if ((pi[PI_STATUS] & (DMA_BUSY | IO_BUSY | PI_ERROR | PI_INTERRUPT)) ||
        (*mi_pending & MI_PI)) {
        accu_skip(result, 1);
        return;
    }
    saved_dram = pi[PI_DRAM_ADDR];
    saved_cart = pi[PI_CART_ADDR];
    saved_mask = (*mi_mask & MI_PI) != 0;
    accu_on_cleanup(restore_pi);
    *mi_mask = MI_MASK_CLEAR_PI;

    const uint32_t dram = (uintptr_t)scratch & 0x00ffffffu;
    volatile uint32_t *const dest = (void *)(uintptr_t)(0xa0000000u | dram);
    volatile const uint32_t *const rom = (void *)(0xa0000000u | CART_ROM);
    const uint32_t first = rom[0], last = rom[COPY_BYTES / 4 - 1];
    dest[0] = ~first;
    dest[COPY_BYTES / 4 - 1] = ~last;

    /* Use a KSEG0 address as IPL3 does. Bracket each cursor read with BUSY
       so the completed cursor cannot stand in for an in-flight sample. */
    __asm__ volatile("sync" ::: "memory");
    pi[PI_DRAM_ADDR] = 0x80000000u | dram;
    pi[PI_CART_ADDR] = CART_ROM;
    pi[PI_WR_LEN] = COPY_BYTES - 1;
    bool busy = false;
    uint32_t failed = 0;
    uint32_t status = pi[PI_STATUS];
    for (unsigned i = 0; i < POLL_LIMIT && (status & DMA_BUSY); ++i) {
        uint32_t addr = pi[PI_DRAM_ADDR];
        status = pi[PI_STATUS];
        if (status & DMA_BUSY) {
            busy = true;
            failed |= addr & 0xff000000u;
        }
    }
    if (!wait_idle())
        failed |= 1;
    else if ((pi[PI_STATUS] & PI_ERROR) ||
             dest[0] != first || dest[COPY_BYTES / 4 - 1] != last)
        failed |= 2;

    if (!busy && !failed)
        accu_skip(result, 2);
    else
        accu_exact(result, failed, 0);
}

const struct accu_test accu_pi_tests[] = {
    {600, "pi.dma.dram-addr-while-busy", dram_addr_while_busy},
    {0},
};
