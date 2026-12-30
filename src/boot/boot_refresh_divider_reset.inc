/* Staged on the diagnostic Stage 1 path before RDRAM is mapped. */
extern const uint32_t bdl_reset_image[], bdl_reset_end[], bdl_reset_write[], bdl_count_opcode[];
extern __attribute__((far)) void boot_auto_prepare(uint32_t profile, uint32_t pre_reset, uint32_t reset);
#define BDL_IMEM ((volatile struct accu_ipl3_divider *)ACCU_IPL3_DIVIDER_IMEM)
#define BDL_SAVED ((volatile struct accu_ipl3_divider *)ACCU_IPL3_REFRESH_ADDRESS)

#ifdef ACCU64_BOOT_CACHE_DRAIN
typedef void boot_prepare_fn(uint32_t profile, uint32_t first, uint32_t header_bytes, uint32_t image_bytes);
extern boot_prepare_fn boot_prepare_taps, boot_prepare_sham;
#include "boot_compare_horizontal_ipl3.inc"
extern const uint32_t brt_pad[], brt_pad_end[];

_Static_assert(__builtin_offsetof(struct accu_ipl3_divider, profile) == 4 &&
               __builtin_offsetof(struct accu_ipl3_divider, first) == 16,
               "The two prepare images use the original divider header offsets");
#endif

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_prepare(uint32_t profile, uint32_t first)
{
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (profile == ACCU_IPL3_CACHE_DRAIN_NOW) {
        const volatile uint32_t *const selection =
            (void *)(0xb0001000u + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES);
        const uint32_t selector = selection[3];
        volatile struct accu_ipl3_prepare *const trace = (void *)ACCU_IPL3_PREPARE_IMEM;
        trace->selector = 0;
        if (accu_ipl3_prepare_profile(selector)) {
            const uintptr_t taps = (uintptr_t)boot_prepare_taps;
            const uintptr_t sham = (uintptr_t)boot_prepare_sham;
            const uintptr_t mask = -(uintptr_t)(selector - ACCU_IPL3_PREPARE_TAPS);
            boot_prepare_fn *body = (void *)(taps ^ ((taps ^ sham) & mask));
            const uint32_t header_bytes = __builtin_offsetof(struct accu_ipl3_divider, markers);
            const uint32_t image_bytes = (bdl_reset_end - bdl_reset_image) * sizeof(uint32_t);
            /* Share the call site and keep the selection ahead of the opening tap. */
            asm volatile ("" : "+r"(body));
            body(profile, first, header_bytes, image_bytes);
            trace->entry = (uintptr_t)body;
            trace->header_words = header_bytes / sizeof(uint32_t);
            trace->image_words = image_bytes / sizeof(uint32_t);
            trace->selector = selector;
            return;
        }
    }
#endif
    volatile uint32_t *const header = (void *)BDL_IMEM;
    for (unsigned i = 0; i < sizeof *BDL_IMEM / 4 - ACCU_IPL3_DIVIDER_ROWS * ACCU_IPL3_DIVIDER_STRIDE / 4; ++i)
        header[i] = 0;
    BDL_IMEM->profile = profile;
    BDL_IMEM->first = first;
    if (accu_ipl3_budget_profile(profile)) {
        const volatile uint32_t *const vi = (void *)0xa4400000;
        volatile uint32_t *const saved = (void *)ACCU_IPL3_BUDGET_VI_IMEM;
        saved[0] = vi[0];
        saved[1] = vi[6];
        saved[2] = vi[7];
        saved[3] = vi[8];
    }
    volatile uint32_t *const code = (void *)ACCU_IPL3_DIVIDER_RESET;
    for (unsigned i = 0; i < (unsigned)(bdl_reset_end - bdl_reset_image); ++i)
        code[i] = bdl_reset_image[i];
    asm volatile ("sync" ::: "memory");
}

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_timer_cut(volatile uint32_t stamp[4], uint32_t opcode)
{
    void (*const cut)(volatile uint32_t *) = (void *)ACCU_IPL3_DIVIDER_RESET;
    volatile uint32_t *const code = (void *)ACCU_IPL3_DIVIDER_RESET;
    const unsigned slot = bdl_reset_write - bdl_reset_image;
    code[slot] = opcode;
    asm volatile ("sync" ::: "memory");
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (code[slot] != opcode) {
        BDL_IMEM->flags |= ACCU_IPL3_DIVIDER_SETUP;
        return;
    }
#endif
    cut(stamp);
}

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_reset(volatile struct accu_ipl3_count *count)
{
    uint32_t opcode = *bdl_count_opcode;
#ifdef ACCU64_BOOT_CACHE_DRAIN
    /* Read the scope parameter before the Compare controls. A Count
       write sets a new epoch, while Compare leaves Count advancing
       (VR4300 User's Manual, sections 6.3.3 and 6.3.4). Keep the same
       budget profile and replace only the Count write with a NOP. */
    const volatile uint32_t *const selection =
        (void *)(0xb0001000u + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES);
    const unsigned selector = count->magic == ACCU_IPL3_CACHE_DRAIN_NOW ? selection[3] : 0;
    const uint32_t keep = -(uint32_t)accu_ipl3_budget_continuous(selector);
    opcode &= ~keep;
    const bool transfer = boot_reset_transfer_profile(selector);
    volatile struct brt_timer *const block = (void *)ACCU_IPL3_PREPARE_IMEM;
    void (*const pad)(volatile uint32_t *, unsigned) = (void *)CCH_WORK;
    if (transfer) {
        if (selector & BRT_OBSERVE_BEFORE)
            boot_pretrain_cold(selector);
        if (!(selector & BRT_ENABLE_PAIR))
            cch_install(CCH_WORK, brt_pad, brt_pad_end);
        block->profile = selector;
        block->opcode = opcode;
        block->before_trips = BRT_SHORT_TRIPS + (BRT_LONG_TRIPS - BRT_SHORT_TRIPS) * (selector & BRT_WORK_BEFORE);
        block->after_trips = BRT_LONG_TRIPS + BRT_SHORT_TRIPS - block->before_trips;
    }
#endif
    BDL_IMEM->wait = count->stage2_offer;
    boot_divider_timer_cut(BDL_IMEM->compare_first, *bdl_reset_write);
    boot_divider_timer_cut(BDL_IMEM->compare, *bdl_reset_write);
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (transfer && !(selector & BRT_ENABLE_PAIR))
        pad(block->before, block->before_trips);
#endif
    boot_divider_timer_cut(BDL_IMEM->reset, opcode);
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (transfer && !(selector & BRT_ENABLE_PAIR))
        pad(block->after, block->after_trips);
#endif
    count->before_reset = BDL_IMEM->reset[1];
    count->after_reset = BDL_IMEM->reset[2];
    if (accu_ipl3_budget_profile(count->magic))
        boot_divider_timer_cut((void *)(ACCU_IPL3_BUDGET_VI_IMEM + 16), *bdl_reset_write);
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (boot_compare_horizontal_profile(selector))
        boot_compare_horizontal_scan(selector);
    else if (boot_thermal_profile(selector))
        boot_thermal_cold(selector);
    else if (boot_pretrain_profile(selector) && !(transfer && (selector & BRT_OBSERVE_BEFORE)))
        boot_pretrain_cold(selector);
#endif
    if (accu_ipl3_auto_profile(count->magic) || accu_ipl3_budget_profile(count->magic))
        boot_auto_prepare(count->magic, count->before_reset, count->after_reset);
}
