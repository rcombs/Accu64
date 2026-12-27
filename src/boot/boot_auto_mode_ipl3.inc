/* Staged with RDK's rdram.c. The timed leaves run in halted IMEM. */
#define AUTO_STAGE ((volatile struct accu_ipl3_auto_stage *)ACCU_IPL3_AUTO_IMEM)
#define AUTO_LEAF __attribute__((noinline, noipa, far, section(".accu_auto_mode")))
#define AUTO_ROM __attribute__((noinline, far, section(".accu_boot_refresh")))
extern const uint32_t accu_auto_load[], accu_auto_start[], accu_auto_end[];

static inline __attribute__((always_inline)) void boot_auto_store_cut(
    volatile struct accu_ipl3_auto_cut *dest, struct accu_ipl3_auto_cut cut)
{
    dest->entry = cut.entry;
    dest->issue = cut.issue;
    dest->spin_begin = cut.spin_begin;
    dest->spin_end = cut.spin_end;
    dest->readback = cut.readback;
}

static inline __attribute__((always_inline)) struct accu_ipl3_auto_cut boot_auto_trip(
    unsigned chip_id, unsigned code, int *readback)
{
    struct accu_ipl3_auto_cut cut;
    cut.entry = manual_stamp();
    const uint32_t command = byteswap32(rdram_mode_command(true, code));
    volatile uint32_t *const mode = &RDRAM_REGS[(chip_id << rdram_reg_stride_shift) + RDRAM_REG_MODE];
    /* The original MODE store sits between the taps, with the command
       encoding and register address already available. */
    asm volatile (".set push; .set noreorder; mfc0 %0,$9; sw %2,0(%3); mfc0 %1,$9; .set pop"
                  : "=&r"(cut.issue), "=&r"(cut.spin_begin)
                  : "r"(command), "r"(mode) : "memory");
    wait(0x100);
    cut.spin_end = manual_stamp();
    rdram_reg_r_mode(chip_id, NULL);
    int response;
    rdram_reg_r_mode(chip_id, &response);
    /* Make the closing Count read depend on the original MODE response. */
    asm volatile (".set push; .set noreorder; or %1,%1,$zero; mfc0 %0,$9; .set pop"
                  : "=r"(cut.readback), "+r"(response) : : "memory");
    *readback = response;
    return cut;
}

AUTO_LEAF
static int boot_auto_search(unsigned slot, volatile struct accu_ipl3_current_trial *trial,
                            int target, unsigned flags)
{
    slot &= 3;
    volatile struct accu_ipl3_auto_stage_slot *const path = &AUTO_STAGE->slot[slot];
    const unsigned interior = AUTO_STAGE->header.interior_code;
    unsigned winner = 0, prior = ACCU_IPL3_CURRENT_MISSING, code = 0;
    int best = 0, response;
    path->launch = manual_stamp();
    for (;; ++code) {
        const struct accu_ipl3_auto_cut cut = boot_auto_trip(slot * 2, code, &response);
        const int error = abs(response - target);
        if (code == 0 || error < best) {
            best = error;
            winner = code;
        }
        const bool stop = response > target || code == ACCU_IPL3_AUTO_CODES - 1;
        /* Mark the actual comparison before retaining data or changing code. */
        if (stop)
            path->stop_decision = manual_stamp();
        path->readback[code] = response;
        if (code == interior)
            boot_auto_store_cut(&path->interior, cut);
        if (code == interior + 1)
            path->next = cut.entry;
        if (stop) {
            path->stop_read = cut.readback;
            break;
        }
        prior = response;
    }
    if (response > target)
        flags |= ACCU_IPL3_AUTO_CROSSED;
    trial->automatic = ((code + 1) << 24) | (prior << 16) | ((unsigned)response << 8) | winner;
    trial->result = flags;
    return winner;
}

AUTO_LEAF
static int boot_auto_restore(unsigned slot, unsigned code)
{
    slot &= 3;
    volatile struct accu_ipl3_auto_stage_slot *const path = &AUTO_STAGE->slot[slot];
    int response;
    const struct accu_ipl3_auto_cut cut = boot_auto_trip(slot * 2, code, &response);
    boot_auto_store_cut(&path->restore, cut);
    path->restored = response;
    return response;
}

AUTO_ROM
void boot_auto_prepare(uint32_t profile, uint32_t pre_reset, uint32_t reset)
{
    volatile uint32_t *const stage = (void *)AUTO_STAGE;
    for (unsigned i = 0; i < sizeof *AUTO_STAGE / 4; ++i)
        stage[i] = 0;
    AUTO_STAGE->header.profile = profile;
    AUTO_STAGE->header.interior_code = profile == ACCU_IPL3_AUTO_EARLY ? 8 : 24;
    AUTO_STAGE->header.code = (uintptr_t)accu_auto_start;
    AUTO_STAGE->header.pre_reset = pre_reset;
    AUTO_STAGE->header.reset = reset;
    volatile uint32_t *const code = (void *)ACCU_IPL3_AUTO_CODE;
    for (unsigned i = 0; i < (unsigned)(accu_auto_end - accu_auto_start); ++i)
        code[i] = accu_auto_load[i];
    asm volatile ("sync" ::: "memory");
}

AUTO_ROM
static void boot_auto_identity(unsigned chip_id, rdram_reg_manufacturer_t m, rdram_reg_devicetype_t t)
{
    volatile struct accu_ipl3_auto_stage_slot *const slot = &AUTO_STAGE->slot[chip_id >> 1];
    slot->chip_id = chip_id;
    slot->manufacturer = (m.manu << 16) | m.code;
    slot->device_type = (t.version << 4) | t.type;
}

AUTO_ROM
static void boot_auto_publish(const volatile struct accu_ipl3_current_trial *trials, unsigned slots, uint32_t enable)
{
    volatile struct accu_ipl3_budget *const budget = (void *)ACCU_IPL3_BUDGET_ADDRESS;
    volatile struct accu_ipl3_auto *const saved = accu_ipl3_budget_profile(AUTO_STAGE->header.profile)
        ? &budget->auto_path : (void *)ACCU_IPL3_REFRESH_ADDRESS;
    AUTO_STAGE->header.enable = enable;
    const volatile uint32_t *const header = (const void *)&AUTO_STAGE->header;
    volatile uint32_t *const out = (void *)&saved->header;
    for (unsigned i = 0; i < sizeof saved->header / 4; ++i)
        out[i] = header[i];
    for (unsigned i = 0; i < ACCU_IPL3_CURRENT_SLOTS; ++i) {
        const volatile struct accu_ipl3_auto_stage_slot *const from = &AUTO_STAGE->slot[i];
        volatile struct accu_ipl3_auto_slot *const to = &saved->slot[i];
        const bool mapped = i < slots;
        const unsigned count = mapped ? trials[i].automatic >> 24 : 0;
        const volatile uint32_t *const interior = (const void *)&from->interior;
        const volatile uint32_t *const restore = (const void *)&from->restore;
        volatile uint32_t *const saved_interior = (void *)&to->interior;
        volatile uint32_t *const saved_restore = (void *)&to->restore;
        for (unsigned word = 0; word < sizeof to->interior / 4; ++word) {
            saved_interior[word] = mapped ? interior[word] : 0;
            saved_restore[word] = mapped ? restore[word] : 0;
        }
        to->chip_id = mapped ? from->chip_id : 0;
        to->manufacturer = mapped ? from->manufacturer : 0;
        to->device_type = mapped ? from->device_type : 0;
        to->launch = mapped ? from->launch : 0;
        to->next = mapped ? from->next : 0;
        to->stop_read = mapped ? from->stop_read : 0;
        to->stop_decision = mapped ? from->stop_decision : 0;
        to->restored = mapped ? from->restored : 0;
        for (unsigned code = 0; code < ACCU_IPL3_AUTO_CODES; ++code)
            to->readback[code] = code < count ? from->readback[code] : ACCU_IPL3_CURRENT_MISSING;
    }
    asm volatile ("sync" ::: "memory");
    saved->header.magic = ACCU_IPL3_AUTO_MAGIC;
}
