/* Included in the diagnostic loader after calibration helpers. */
#ifdef ACCU64_BOOT_CACHE_DRAIN
#include "scope_mailbox.h"
#include "boot_thermal.h"
#endif
#define BOOT_BUDGET ((volatile struct accu_ipl3_budget *)ACCU_IPL3_BUDGET_ADDRESS)

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_budget_manual(unsigned slot, unsigned code, unsigned population)
{
    /* memory_test shifts each byte until zero. Recount the exact path
       length from the ten original bytes after the read/shift burst. */
    const volatile uint32_t *const samples = (void *)ACCU_IPL3_BUDGET_SAMPLES_IMEM;
    unsigned shifts = 0;
    for (unsigned i = 0; i < ACCU_IPL3_MANUAL_SAMPLES; ++i)
        for (unsigned byte = samples[i]; byte; byte >>= 1)
            ++shifts;
    volatile uint32_t *const packed = (void *)ACCU_IPL3_BUDGET_MANUAL_IMEM;
    const unsigned index = (slot * ACCU_IPL3_AUTO_CODES + code) / 2;
    const unsigned entry = (population << 8) | shifts;
    packed[index] = code & 1 ? packed[index] | entry : entry << 16;
}

extern const uint32_t boot_budget_wait_image[], boot_budget_wait_end[];
extern const uint32_t boot_preclear_wait_image[], boot_preclear_wait_end[];
extern const uint32_t boot_preclear_image[], boot_preclear_end[];

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_budget_preclear(void)
{
    volatile struct accu_ipl3_preclear *const saved = (void *)ACCU_IPL3_PRECLEAR_ADDRESS;
    volatile struct accu_ipl3_preclear *const raw = (void *)ACCU_IPL3_DIVIDER_IMEM;
    const volatile uint32_t *const vi = (void *)0xa4400000;
    saved->magic = ACCU_IPL3_PRECLEAR_MAGIC;
    saved->span = ACCU_IPL3_DIVIDER_SPAN;
    saved->count = 0;
    if (BOOT_BUDGET->vi_enable[0] & 3 || !(*SP_STATUS & 1) || *SP_DMA_FULL || *SP_DMA_BUSY ||
        (*PI_STATUS & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY))) {
        BOOT_BUDGET->flags |= ACCU_IPL3_DIVIDER_SETUP;
        return;
    }
    saved->vi[0][0] = vi[0];
    saved->vi[0][1] = vi[6];
    saved->vi[0][2] = vi[7];
    saved->vi[0][3] = vi[8];
    saved->vi[0][4] = vi[9];
    saved->vi[0][5] = vi[10];
    saved->compare[0] = accu_ipl3_read_compare();
    saved->ri[0] = *RI_REFRESH;

    void (*const copy)(void *, const void *, uint32_t) =
        (void *)(ACCU_IPL3_DIVIDER_RESET + (bdl_copy_image - bdl_reset_image) * sizeof(uint32_t));
    const unsigned bytes = (boot_preclear_end - boot_preclear_image) * sizeof(uint32_t);
    copy((void *)(ACCU_IPL3_PRECLEAR_CODE | 0x20000000u), boot_preclear_image, bytes);
    for (unsigned offset = 0; offset < bytes; offset += 32)
        asm volatile ("cache 0x14,0(%0)" :: "r"(ACCU_IPL3_PRECLEAR_CODE + offset) : "memory");

    /* Calibration is already published. The sampler owns the dead
       IMEM ledger, outside the live DMEM stack and the IMEM copy leaf.
       It polls a fresh rising BANK edge only after warming the image.
       No reads of RI are added to the loader offers or the drain. */
    unsigned (*const sample)(volatile struct accu_ipl3_divider_marker *, volatile uint32_t *) =
        (void *)ACCU_IPL3_PRECLEAR_CODE;
    saved->enter = C0_COUNT();
    const unsigned count = sample(raw->markers, raw->anchor);
    saved->exit = C0_COUNT();
    saved->compare[1] = accu_ipl3_read_compare();
    saved->ri[1] = *RI_REFRESH;
    if (count != ACCU_IPL3_PRECLEAR_ROWS) {
        BOOT_BUDGET->flags |= ACCU_IPL3_DIVIDER_SETUP;
        return;
    }
    for (unsigned i = 0; i < 3; ++i)
        saved->anchor[i] = raw->anchor[i];
    saved->marker_end = raw->marker_end;
    for (unsigned i = 0; i < count; ++i) {
        const volatile uint32_t *const from = (void *)&raw->markers[i];
        volatile uint32_t *const to = (void *)&saved->markers[i];
        for (unsigned word = 0; word < ACCU_IPL3_DIVIDER_STRIDE / sizeof *to; ++word)
            to[word] = from[word];
    }
    saved->count = count;
    asm volatile ("sync" ::: "memory");
    /* The standard rsp_bzero_init replaces every IMEM word from the
       absent-RDRAM zero source before the first clear reads it back. */
}

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_budget_enable(uint32_t enable, unsigned memory_size,
                               const volatile struct accu_ipl3_current_trial *trials)
{
    if (memory_size < 0x400000) {
        *RI_REFRESH = enable;
        (void)*RI_REFRESH;
        return;
    }

    volatile struct accu_ipl3_divider *const p = BDL_IMEM;
    p->calibration_exit = C0_COUNT();
    p->enable = enable;
    void (*const start)(volatile uint32_t *, uint32_t) =
        (void *)(ACCU_IPL3_DIVIDER_RESET + (bdl_enable_image - bdl_reset_image) * sizeof(uint32_t));
#ifdef ACCU64_BOOT_CACHE_DRAIN
    volatile struct brt_timer *const block = (void *)ACCU_IPL3_PREPARE_IMEM;
    const bool enable_pair = p->profile == ACCU_IPL3_CACHE_DRAIN_NOW &&
                             boot_reset_transfer_profile(block->profile) && (block->profile & BRT_ENABLE_PAIR);
    void (*const pad)(volatile uint32_t *, unsigned) = (void *)ACCU_IPL3_DIVIDER_RESET;
    if (enable_pair) {
        /* Only the timer leaf is retired here. Keep the original enable
           and cartridge-copy leaves above it at their qualified PCs. */
        extern const uint32_t brt_pad[], brt_pad_end[];
        volatile uint32_t *const local = (void *)ACCU_IPL3_DIVIDER_RESET;
        for (unsigned i = 0; i < (unsigned)(brt_pad_end - brt_pad); ++i)
            local[i] = brt_pad[i];
        asm volatile ("sync" ::: "memory");
        pad(block->before, block->before_trips);
    }
#endif
    start(&p->enable_store, enable);
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (enable_pair)
        pad(block->after, block->after_trips);
#endif

    volatile uint32_t *const words = (void *)BOOT_BUDGET;
    for (unsigned i = 0; i < sizeof *BOOT_BUDGET / sizeof *words; ++i)
        words[i] = 0;
    BOOT_BUDGET->profile = p->profile;
    boot_auto_publish(trials, memory_size >> 21, enable);

    const volatile uint32_t *const early_vi = (void *)ACCU_IPL3_BUDGET_VI_IMEM;
    const volatile uint32_t *const vi = (void *)0xa4400000;
    for (unsigned i = 0; i < 4; ++i) {
        BOOT_BUDGET->vi_before[i] = early_vi[i];
        BOOT_BUDGET->compare_after_reset[i] = early_vi[i + 4];
    }
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (p->profile == ACCU_IPL3_CACHE_DRAIN_NOW) {
        const volatile struct accu_ipl3_prepare *const trace = (void *)ACCU_IPL3_PREPARE_IMEM;
        if (accu_ipl3_prepare_profile(trace->selector) || boot_reset_transfer_profile(trace->selector)) {
            /* SP IMEM only serves word accesses. Publish before its clear. */
            volatile uint32_t *const saved = (void *)ACCU_IPL3_PREPARE_ADDRESS;
            const volatile uint32_t *const live = (const void *)trace;
            for (unsigned i = 0; i < sizeof *trace / sizeof *live; ++i)
                saved[i] = live[i];
        }
    }
#endif
    BOOT_BUDGET->vi_enable[0] = vi[0];
    BOOT_BUDGET->vi_enable[1] = vi[6];
    BOOT_BUDGET->vi_enable[2] = vi[7];
    BOOT_BUDGET->vi_enable[3] = vi[8];
    p->vi[0] = BOOT_BUDGET->vi_enable[0];
    p->vi[1] = BOOT_BUDGET->vi_enable[2];
    p->vi[2] = BOOT_BUDGET->vi_enable[1];

    const volatile uint32_t *const manual = (const void *)ACCU_IPL3_BUDGET_MANUAL_IMEM;
    for (unsigned slot = 0; slot < (memory_size >> 21); ++slot) {
        const unsigned count = trials[slot].manual >> 24;
        for (unsigned code = 0; code < count; ++code) {
            const uint32_t pair = manual[(slot * ACCU_IPL3_AUTO_CODES + code) / 2];
            BOOT_BUDGET->manual[slot][code] = code & 1 ? pair : pair >> 16;
        }
    }

    void (*const copy)(void *, const void *, uint32_t) =
        (void *)(ACCU_IPL3_DIVIDER_RESET + (bdl_copy_image - bdl_reset_image) * sizeof(uint32_t));
    p->install_before = C0_COUNT();
    p->pi[0] = *PI_STATUS;
    if (p->pi[0] & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY)) {
        p->flags |= ACCU_IPL3_DIVIDER_PI;
    } else {
        copy((void *)(ACCU_IPL3_BUDGET_CODE | 0x20000000u), bdl_marker_image,
             (bdl_marker_end - bdl_marker_image) * sizeof(uint32_t));
        const bool preclear = accu_ipl3_preclear_profile(p->profile);
        const uint32_t *const wait_image = preclear ? boot_preclear_wait_image : boot_budget_wait_image;
        const uint32_t *const wait_end = preclear ? boot_preclear_wait_end : boot_budget_wait_end;
        copy((void *)(ACCU_IPL3_BUDGET_WAIT_CODE | 0x20000000u), wait_image,
             (wait_end - wait_image) * sizeof(uint32_t));
        p->code = ACCU_IPL3_BUDGET_CODE;
        p->pi[1] = *PI_STATUS;
    }
    p->install_after = C0_COUNT();

    volatile uint32_t *const dest = (void *)BDL_SAVED;
    const volatile uint32_t *const source = (const void *)p;
    for (unsigned i = 0; i < (sizeof *p - sizeof p->markers) / sizeof *dest; ++i)
        dest[i] = source[i];
    BDL_SAVED->magic = ACCU_IPL3_DIVIDER_MAGIC;
    asm volatile ("sync" ::: "memory");
    BOOT_BUDGET->magic = ACCU_IPL3_BUDGET_MAGIC;
#ifdef ACCU64_BOOT_CACHE_DRAIN
    if (p->profile == ACCU_IPL3_CACHE_DRAIN_NOW && !BDL_SAVED->flags) {
        const volatile uint32_t *const selection =
            (void *)(0xb0001000u + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES);
        const unsigned selector = selection[3];
        if (boot_local_horizontal_profile(selector))
            boot_local_horizontal_on_stack(selector, 0);
        const bool thermal = boot_thermal_profile(selector) || boot_pretrain_profile(selector);
        if (boot_compare_horizontal_profile(selector) || thermal) {
            /* The existing preclear sampler reuses the IMEM ledger. */
            volatile uint32_t *const saved = (void *)(thermal ? BTF_SAVED : CCH_SAVED);
            const volatile uint32_t *const live = (void *)CCH_TRACE;
            for (unsigned i = 0; i < sizeof(struct cch_report) / 4; ++i)
                saved[i] = live[i];
        }
        if (thermal)
            boot_local_horizontal_on_stack(selector, 0);
    }
#endif
    if (accu_ipl3_preclear_profile(BOOT_BUDGET->profile) && !BDL_SAVED->flags)
        boot_budget_preclear();
}
