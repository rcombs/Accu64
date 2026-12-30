/* Staged next to RDK's ipl3.c for the opt-in loader. */
#include "scope_mailbox.h"
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "boot_cart_word.h"
#endif

__attribute__((noinline, far, section(".accu_boot_refresh")))
static uint32_t boot_diagnostic_profile(uint32_t ri_in)
{
    /* The scoped record is the last 16 bytes of the fixed 8 MiB ROM
       payload, which follows the 4 KiB cartridge header. */
    const volatile uint32_t *const config =
        (void *)(0xb0001000u + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES);
    if (ri_in || ipl2_romType || ipl2_tvType != 1 || ipl2_resetType ||
        (*MI_VERSION & 0xf0) == 0xb0)
        return 0;
    const uint32_t start = C0_COUNT();
    while (*PI_STATUS & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY)) {
        if (C0_COUNT() - start >= 65536)
            return 0;
    }
    if (config[0] != ACCU_SCOPE_CONFIG_MAGIC || config[1] != ACCU_SCOPE_CONFIG_VERSION)
        return 0;

    const uint32_t id = config[2];
#ifdef ACCU64_BOOT_EPOCH
    if (id != 559)
        return 0;
    const uint32_t requested = config[3];
    return accu_ipl3_epoch_profile(requested) ? requested : 0;
#else
    if (id != 1355)
        return 0;
    const uint32_t profile = config[3];
#ifdef ACCU64_BOOT_CACHE_DRAIN
    /* Share the exact Stage 1 and Stage 2 budget dispatch for selector
       24. The ROM timer helper reads the requested aperture separately. */
    if (accu_ipl3_budget_continuous(profile) || boot_reset_transfer_profile(profile))
        return ACCU_IPL3_CACHE_DRAIN_NOW;
    if (boot_cart_word_profile(profile))
        return profile;
#endif
#ifdef ACCU64_BOOT_IMEM
    if (boot_imem_profile(profile) || boot_sp_data_turns_profile(profile))
        return profile;
#endif
    if ((profile < ACCU_IPL3_REFRESH_IMMEDIATE || profile > ACCU_IPL3_DIVIDER_DELAYED) &&
        !accu_ipl3_auto_profile(profile) && !accu_ipl3_budget_profile(profile))
        return 0;
    return profile;
#endif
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
