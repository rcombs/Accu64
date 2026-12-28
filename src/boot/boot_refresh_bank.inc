/* Staged next to RDK's rdram.c for the opt-in loader. */
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "boot_cart_word.h"
#endif
#ifdef ACCU64_BOOT_IMEM
#include "boot_sp_data_turns_bank.inc"
#include "boot_sp_absent_read_bank.inc"
#endif
enum { REFRESH_SAMPLE_GAP = 197 };
extern __attribute__((far)) void boot_debug_publish(void);

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_refresh_enable(uint32_t enable, unsigned memory_size,
                                const volatile struct accu_ipl3_current_trial *trials)
{
    const volatile struct accu_ipl3_count *const count = (void *)ACCU_IPL3_COUNT_ADDRESS;
    const uint32_t profile = count->magic;
#ifdef ACCU64_BOOT_IMEM
    if (car_profile(profile)) {
        boot_sp_absent_read_enable(profile, memory_size, enable);
        return;
    }
    if (boot_sp_data_turns_profile(profile)) {
        boot_sp_data_turns_enable(profile, memory_size, enable);
        return;
    }
#endif
    if (accu_ipl3_budget_profile(profile)) {
        boot_budget_enable(enable, memory_size, trials);
        return;
    }
    if (accu_ipl3_divider_profile(profile)) {
        boot_divider_enable(enable, memory_size);
        return;
    }
    if (accu_ipl3_auto_profile(profile)) {
        *RI_REFRESH = enable;
        (void)*RI_REFRESH;
        if (memory_size >= 0x400000)
            boot_auto_publish(trials, memory_size >> 21, enable);
        return;
    }
    if (!profile || profile >= ACCU_IPL3_TRANSPORT_PRINT || memory_size < 0x400000) {
        *RI_REFRESH = enable;
        (void)*RI_REFRESH;
        if (profile >= ACCU_IPL3_TRANSPORT_PRINT && memory_size >= 0x400000
#ifdef ACCU64_BOOT_CACHE_DRAIN
            && !boot_cart_word_profile(profile)
#endif
        )
            boot_debug_publish();
        return;
    }

    const volatile uint32_t *const vi = (void *)0xa4400000;
    const uint32_t vi_control = vi[0], vi_h_sync = vi[7], vi_v_sync = vi[6];
    const uint32_t sp_status = *SP_STATUS, sp_full = *SP_DMA_FULL, sp_busy = *SP_DMA_BUSY;
    uint32_t enable_before, before, value, after;
    asm volatile (
        ".set push\n"
        ".set noreorder\n"
        "mfc0 %[enable_before],$9\n"
        "sw %[enable],0(%[ri])\n"
        "mfc0 %[before],$9\n"
        "lw %[value],0(%[ri])\n"
        "or %[value],%[value],$zero\n"
        "mfc0 %[after],$9\n"
        ".set pop"
        : [enable_before] "=&r"(enable_before), [before] "=&r"(before),
          [value] "=&r"(value), [after] "=&r"(after)
        : [enable] "r"(enable), [ri] "r"(RI_REFRESH) : "memory");

    const uint32_t first_before = before, first_value = value, first_after = after;
    volatile struct accu_ipl3_refresh_read *const raw = (void *)0xa4001000;
    unsigned nreads = 1;

    /* Stage 1 has deferred its RDRAM clears. Only use IMEM while SP is
       halted and both DMA slots are idle. Keep RDRAM off the sample loop. */
    if (!(vi_control & 3) && (sp_status & 1) && !sp_full && !sp_busy) {
        nreads = ACCU_IPL3_REFRESH_READS;
        for (unsigned i = 1; i < ACCU_IPL3_REFRESH_READS; ++i) {
            const uint32_t next = after + REFRESH_SAMPLE_GAP;
            asm volatile (
                ".set push\n"
                ".set noreorder\n"
                "1: mfc0 %[before],$9\n"
                "subu %[before],%[before],%[next]\n"
                "bltz %[before],1b\n"
                " nop\n"
                "mfc0 %[before],$9\n"
                "lw %[value],0(%[ri])\n"
                "or %[value],%[value],$zero\n"
                "mfc0 %[after],$9\n"
                ".set pop"
                : [before] "=&r"(before), [value] "=&r"(value), [after] "=&r"(after)
                : [next] "r"(next), [ri] "r"(RI_REFRESH) : "memory");
            raw[i].before = before;
            raw[i].value = value;
            raw[i].after = after;
        }
    }
    volatile struct accu_ipl3_refresh *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    saved->magic = 0;
    saved->profile = profile;
    saved->first = count->first;
    saved->before_wait = count->stage2_offer;
    saved->before_reset = count->before_reset;
    saved->after_reset = count->after_reset;
    saved->vi_control = vi_control;
    saved->vi_h_sync = vi_h_sync;
    saved->vi_v_sync = vi_v_sync;
    saved->sp_status = sp_status;
    saved->sp_dma_full = sp_full;
    saved->sp_dma_busy = sp_busy;
    saved->enable_before = enable_before;
    saved->enable_value = enable;
    saved->nreads = nreads;
    saved->reads[0].before = first_before;
    saved->reads[0].value = first_value;
    saved->reads[0].after = first_after;
    for (unsigned i = 1; i < nreads; ++i) {
        saved->reads[i].before = raw[i].before;
        saved->reads[i].value = raw[i].value;
        saved->reads[i].after = raw[i].after;
    }
    asm volatile ("sync" ::: "memory");
    saved->magic = ACCU_IPL3_REFRESH_MAGIC;
}
