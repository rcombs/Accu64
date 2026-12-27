/* Staged with rdram.c. Only the new diagnostic selectors use this path. */
#define BDL_IMEM ((volatile struct accu_ipl3_divider *)ACCU_IPL3_DIVIDER_IMEM)
#define BDL_SAVED ((volatile struct accu_ipl3_divider *)ACCU_IPL3_REFRESH_ADDRESS)
#define BDL_CURRENT_IMEM ((volatile struct accu_ipl3_divider_current_trial *)ACCU_IPL3_DIVIDER_CURRENT_IMEM)
#define BDL_MANUAL_IMEM ((volatile struct accu_ipl3_manual_staging *)ACCU_IPL3_DIVIDER_MANUAL_IMEM)
extern const uint32_t bdl_reset_image[], bdl_enable_image[], bdl_copy_image[];
extern const uint32_t bdl_marker_image[], bdl_marker_end[];

/* The upcoming BANK sampler owns these words after calibration. Finish
   each chip's summary after its close stamp, before reusing the workspace. */
static inline __attribute__((always_inline)) void boot_divider_finish_manual(unsigned slot, unsigned count)
{
    volatile struct accu_ipl3_manual_staging *const saved = &BDL_MANUAL_IMEM[slot];
    const volatile struct accu_ipl3_manual_workspace *const work = (const void *)BDL_IMEM->markers;
    unsigned zero = ACCU_IPL3_CURRENT_MISSING, nonzero = ACCU_IPL3_CURRENT_MISSING;
    for (unsigned code = 0; code < count; ++code) {
        if (work->code[code].hits == 0) {
            if (zero == ACCU_IPL3_CURRENT_MISSING)
                zero = code;
        } else if (nonzero == ACCU_IPL3_CURRENT_MISSING) {
            nonzero = code;
        }
    }
    saved->first_zero = zero;
    saved->first_nonzero = nonzero;
    if (zero != ACCU_IPL3_CURRENT_MISSING)
        saved->cut[ACCU_IPL3_MANUAL_ZERO] = work->code[zero].cut;
    if (nonzero != ACCU_IPL3_CURRENT_MISSING)
        saved->cut[ACCU_IPL3_MANUAL_NONZERO] = work->code[nonzero].cut;
    saved->cut[ACCU_IPL3_MANUAL_TERMINAL] = work->code[count - 1].cut;
    for (unsigned block = 0; block < ACCU_IPL3_MANUAL_BLOCKS && ACCU_IPL3_MANUAL_FIRST + block < count; ++block)
        saved->hits[block] = (int)work->code[ACCU_IPL3_MANUAL_FIRST + block].hits;
}

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_calibration(unsigned slot, const volatile struct accu_ipl3_current_trial *trial)
{
    if (trial) {
        BDL_IMEM->chip[slot].after = C0_COUNT();
        const uint32_t automatic = trial->target ? 0x100u | (trial->automatic >> 24) : 0;
        BDL_IMEM->chip[slot].counts = (trial->manual & 0xff000000u) | automatic;
        if (!accu_ipl3_budget_profile(BDL_IMEM->profile))
            boot_divider_finish_manual(slot, trial->manual >> 24);
    } else {
        BDL_IMEM->chip[slot].before = C0_COUNT();
    }
}

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_publish_manual(void)
{
    volatile struct accu_ipl3_divider_manual *const saved = (void *)ACCU_IPL3_DIVIDER_MANUAL_ADDRESS;
    for (unsigned slot = 0; slot < ACCU_IPL3_CURRENT_SLOTS; ++slot) {
        volatile struct accu_ipl3_manual_slot *const output = &saved->slot[slot];
        const volatile struct accu_ipl3_manual_staging *const path = &BDL_MANUAL_IMEM[slot];
        const unsigned count = BDL_IMEM->chip[slot].counts >> 24;
        output->first_zero = count ? path->first_zero : ACCU_IPL3_CURRENT_MISSING;
        output->first_nonzero = count ? path->first_nonzero : ACCU_IPL3_CURRENT_MISSING;
        for (unsigned block = 0; block < ACCU_IPL3_MANUAL_BLOCKS; ++block) {
            const bool exists = (block == ACCU_IPL3_MANUAL_ZERO ? output->first_zero :
                                 block == ACCU_IPL3_MANUAL_NONZERO ? output->first_nonzero :
                                 count ? count - 1 : ACCU_IPL3_CURRENT_MISSING) != ACCU_IPL3_CURRENT_MISSING;
            output->cut[block] = exists ? path->cut[block] : (struct accu_ipl3_manual_cut){0};
            const bool attempted = ACCU_IPL3_MANUAL_FIRST + block < count;
            output->hits[block] = attempted ? path->hits[block] : ACCU_IPL3_CURRENT_MISSING;
            for (unsigned i = 0; i < ACCU_IPL3_MANUAL_SAMPLES; ++i)
                output->bytes[block][i] = attempted ? path->bytes[block][i] : 0;
        }
        asm volatile ("sync" ::: "memory");
        output->present = count != 0;
    }
}

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_publish_current(void)
{
    volatile struct accu_ipl3_divider_current *const saved = (void *)ACCU_IPL3_DIVIDER_CURRENT_ADDRESS;
    saved->magic = 0;
    saved->profile = BDL_IMEM->profile;
    for (unsigned slot = 0; slot < ACCU_IPL3_CURRENT_SLOTS; ++slot) {
        const unsigned count = BDL_IMEM->chip[slot].counts & 0xffu;
        const volatile struct accu_ipl3_divider_current_trial *const path = &BDL_CURRENT_IMEM[slot];
        saved->automatic_begin[slot] = count ? path->automatic_begin : 0;
        for (unsigned i = 0; i < ACCU_IPL3_AUTO_TAIL_COUNT; ++i)
            saved->readback[slot][i] = ACCU_IPL3_AUTO_TAIL_FIRST + i < count ?
                path->readback[i] : ACCU_IPL3_CURRENT_MISSING;
    }
    asm volatile ("sync" ::: "memory");
    saved->magic = ACCU_IPL3_DIVIDER_CURRENT_MAGIC;
}

__attribute__((noinline, far, section(".accu_boot_refresh")))
static void boot_divider_enable(uint32_t enable, unsigned memory_size)
{
    volatile struct accu_ipl3_divider *const p = BDL_IMEM;
    const volatile uint32_t *const vi = (void *)0xa4400000u;
    const volatile uint32_t *const dp = (void *)0xa4100000u;
    p->calibration_exit = C0_COUNT();
    p->vi[0] = vi[0];
    p->vi[1] = vi[7];
    p->vi[2] = vi[6];
    p->sp[0] = *SP_STATUS;
    p->sp[1] = *SP_DMA_FULL;
    p->sp[2] = *SP_DMA_BUSY;
    p->ri_select = *RI_SELECT;
    p->dpc_before = dp[2];
    p->enable = enable;
    if (memory_size < 0x400000 || (p->vi[0] & 3) || !(p->sp[0] & 1) || p->sp[1] || p->sp[2] || (dp[3] & 0x740u)) {
        *RI_REFRESH = enable;
        (void)*RI_REFRESH;
        p->flags = ACCU_IPL3_DIVIDER_SETUP;
    } else {
        void (*const start)(volatile uint32_t *, uint32_t) =
            (void *)(ACCU_IPL3_DIVIDER_RESET + (bdl_enable_image - bdl_reset_image) * sizeof(uint32_t));
        start(&p->enable_store, enable);

        /* Only now that the bank mapping and AUTO are live, stage the
           warm leaf from IMEM. Its fixed page is cleared by startup. */
        const uint32_t size = (bdl_marker_end - bdl_marker_image) * sizeof(uint32_t);
        p->install_before = C0_COUNT();
        p->pi[0] = *PI_STATUS;
        const uint32_t busy = PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY;
        if (!(p->pi[0] & busy) && size && size <= 0x800 && !(size & 31)) {
            void (*const copy)(void *, const void *, uint32_t) =
                (void *)(ACCU_IPL3_DIVIDER_RESET + (bdl_copy_image - bdl_reset_image) * sizeof(uint32_t));
            copy((void *)(ACCU_IPL3_DIVIDER_CODE | 0x20000000u), bdl_marker_image, size);
            p->pi[1] = *PI_STATUS;
            if (!(p->pi[1] & busy)) {
                for (uint32_t i = 0; i < size; i += 32)
                    asm volatile ("cache 0x14,0(%0)" :: "r"(ACCU_IPL3_DIVIDER_CODE + i) : "memory");
                p->code = ACCU_IPL3_DIVIDER_CODE;
            }
        }
        p->install_after = C0_COUNT();
        if (p->code) {
            unsigned (*const sample)(volatile struct accu_ipl3_divider_marker *, volatile uint32_t *) =
                (void *)ACCU_IPL3_DIVIDER_CODE;
            p->count = sample(p->markers, p->anchor);
        } else {
            p->flags |= ACCU_IPL3_DIVIDER_PI;
        }
    }
    p->dpc_after = dp[2];
    if (memory_size >= 0x400000) {
        volatile uint32_t *const dest = (void *)BDL_SAVED;
        volatile const uint32_t *const source = (const void *)BDL_IMEM;
        unsigned words = (sizeof *p - sizeof p->markers) / 4 + p->count * ACCU_IPL3_DIVIDER_STRIDE / 4;
        dest[0] = 0;
        for (unsigned i = 1; i < words; ++i)
            dest[i] = source[i];
        asm volatile ("sync" ::: "memory");
        BDL_SAVED->magic = ACCU_IPL3_DIVIDER_MAGIC;
        boot_divider_publish_current();
        boot_divider_publish_manual();
    }
}
