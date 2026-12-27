/* Staged next to RDK's ipl3.c for the opt-in loader. */
#include "scope_mailbox.h"

__attribute__((noinline, far, section(".accu_boot_refresh")))
static uint32_t boot_refresh_delay(volatile struct accu_ipl3_count *count, uint32_t ri_in)
{
    /* The scoped record is the last 16 bytes of the fixed 8 MiB ROM
       payload, which follows the 4 KiB cartridge header. */
    const volatile uint32_t *const config =
        (void *)(0xb0001000u + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES);
    if (ri_in || ipl2_romType || ipl2_tvType != 1 || ipl2_resetType ||
        (*MI_VERSION & 0xf0) == 0xb0)
        return 0;
    while (*PI_STATUS & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY)) {}
    if (config[0] != ACCU_SCOPE_CONFIG_MAGIC || config[1] != ACCU_SCOPE_CONFIG_VERSION ||
        config[2] != 1355)
        return 0;

    const uint32_t profile = config[3];
    if (profile != ACCU_IPL3_REFRESH_IMMEDIATE && profile != ACCU_IPL3_REFRESH_DELAYED)
        return 0;

    /* These two fields are replaced by the ordinary Stage 2 handoff. */
    count->magic = profile;
    return profile == ACCU_IPL3_REFRESH_DELAYED ? ACCU_IPL3_REFRESH_DELAY : 0;
}

/* Keep the wait and the following Count write on Stage 1's SP DMEM path.
   Uncached cartridge instruction fetches would quantize the wait in
   hundreds of Count ticks. */
static inline __attribute__((always_inline)) void boot_refresh_wait(
    volatile struct accu_ipl3_count *count, uint32_t delay)
{
    uint32_t before, remaining;
    asm volatile (
        ".set push\n"
        ".set noreorder\n"
        "mfc0 %[before],$9\n"
        "beqz %[delay],2f\n"
        " addu %[rem],%[before],%[delay]\n"
        "1: mfc0 $t0,$9\n"
        "subu $t0,$t0,%[rem]\n"
        "bltz $t0,1b\n"
        " nop\n"
        "2:\n"
        ".set pop"
        : [before] "=&r"(before), [rem] "=&r"(remaining)
        : [delay] "r"(delay) : "t0", "memory");
    count->stage2_offer = before;
}
