/* Staged next to RDK's ipl3.c for the opt-in loader. */
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "boot_cart_word_ipl3.inc"
#endif
#define BOOT_TRANSPORT_IMEM 0xa4001000u

union boot_transport_ledger {
    struct accu_ipl3_transport fields;
    uint32_t words[sizeof(struct accu_ipl3_transport) / sizeof(uint32_t)];
};

static inline __attribute__((always_inline)) uint32_t boot_debug_count(void)
{
    uint32_t count;
    asm volatile ("mfc0 %0,$9" : "=r"(count) : : "memory");
    return count;
}

__attribute__((noipa, section(".accu_boot_refresh")))
static void boot_debug_sham(int length, const char *message, int arguments, ...)
{
    (void)length;
    (void)message;
    (void)arguments;
}

/* In the opt-in path this wrapper and the two possible print targets run
   from the cartridge. Retain the selector, PI read and Count read costs
   independently. Count is half-rate (VR4300 User's Manual §6.3.3).
   The first print is the sole call site that receives the sham target. */
__attribute__((noipa, far, section(".accu_boot_refresh")))
static unsigned boot_debug_transport(uint32_t ri_in)
{
    const uint32_t select_before = boot_debug_count();
    unsigned profile = boot_diagnostic_profile(ri_in);
    const uint32_t select_after = boot_debug_count();
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (boot_cart_word_profile(profile))
        boot_cart_word_before(profile);
#endif
#ifdef ACCU64_BOOT_IMEM
    if (boot_imem_profile(profile) && !boot_imem_early(profile, select_before))
        profile |= EIT_REJECTED;
#endif
#ifdef ACCU64_BOOT_EPOCH
    if (accu_ipl3_epoch_pair(profile))
        return profile;
#endif
    if (accu_ipl3_calibration_profile(profile) && (*SP_STATUS & 1) && !*SP_DMA_BUSY && !*SP_DMA_FULL)
        return profile;
    const bool transport = profile == ACCU_IPL3_TRANSPORT_PRINT || profile == ACCU_IPL3_TRANSPORT_SHAM;
    const bool imem_idle = transport && (*SP_STATUS & 1) && !*SP_DMA_BUSY && !*SP_DMA_FULL;
    if (!imem_idle) {
        usb_init();
        debugf("Libdragon IPL3");
        return transport || accu_ipl3_calibration_profile(profile) ? 0 : profile;
    }

    /* Keep the ledger off the Stage 1 DMEM stack while RDRAM is unmapped.
       Stage 1 postpones the SP clears. Refresh's IMEM sweep runs only
       under its two other selectors. */
    volatile struct accu_ipl3_transport *const raw = (void *)BOOT_TRANSPORT_IMEM;
    raw->magic = 0;
    raw->profile = profile;
    raw->select_before = select_before;
    raw->select_after = select_after;
    const uint32_t stamp_before = boot_debug_count();
    const uint32_t stamp_after = boot_debug_count();
    raw->stamp_before = stamp_before;
    raw->stamp_after = stamp_after;

    /* PI BSD_DOM1_LAT through BSD_DOM2_RLS in MMIO address order. */
    const volatile uint32_t *const pi = (void *)0xa4600014;
    raw->pi_before = boot_debug_count();
    for (unsigned i = 0; i < ACCU_IPL3_PI_DOMAIN_WORDS; ++i)
        raw->pi[i] = pi[i];
    raw->pi_after = boot_debug_count();

    void (*print)(int, const char *, int, ...) = profile == ACCU_IPL3_TRANSPORT_PRINT
        ? _usb_print : boot_debug_sham;
    /* Force a shared indirect call with the same argument and stamp slots. */
    asm volatile ("" : "+r"(print));
    static const char message[] __attribute__((aligned(4))) = "Libdragon IPL3    ";
    const uint32_t before_init = boot_debug_count();
    const unsigned pipe = usb_init();
    const uint32_t after_init = boot_debug_count();
    const uint32_t before_print = boot_debug_count();
    print(sizeof message - 5, message, 0);
    const uint32_t after_print = boot_debug_count();

    raw->before_init = before_init;
    raw->after_init = after_init;
    raw->before_print = before_print;
    raw->after_print = after_print;
    raw->pipe = pipe;
    raw->init_pc = (uintptr_t)usb_init;
    raw->wrapper_pc = (uintptr_t)boot_debug_transport;
    raw->print_target = (uintptr_t)print;
    raw->sham_target = (uintptr_t)boot_debug_sham;
    raw->finished = boot_debug_count();
    raw->magic = ACCU_IPL3_TRANSPORT_MAGIC;
    return profile;
}

__attribute__((noipa, far, section(".accu_boot_refresh")))
void boot_debug_publish(void)
{
    const volatile union boot_transport_ledger *const raw = (void *)BOOT_TRANSPORT_IMEM;
    volatile union boot_transport_ledger *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    saved->fields.magic = 0;
    for (unsigned i = 1; i < sizeof raw->words / sizeof *raw->words; ++i)
        saved->words[i] = raw->words[i];
    saved->fields.magic = raw->fields.magic;
}
#undef BOOT_TRANSPORT_IMEM
