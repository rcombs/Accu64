/* Included in the diagnostic loader after calibration helpers. */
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
    start(&p->enable_store, enable);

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
        copy((void *)(ACCU_IPL3_BUDGET_WAIT_CODE | 0x20000000u), boot_budget_wait_image,
             (boot_budget_wait_end - boot_budget_wait_image) * sizeof(uint32_t));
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
}
