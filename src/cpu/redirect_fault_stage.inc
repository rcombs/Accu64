/* The original TRF1 JR, slot PC, targets, launch and vector stay fixed.
   Replace one marker at a time with a decode or execute exception. */
enum {
    RFS_HOT_ID = 4201, RFS_IMEM_ID = 4202, RFS_RDRAM_ID = 4203,
    RFS_MAGIC = 0x52465331, /* RFS1 */
    RFS_JUMP = UTR_STREAM_OFFSET + 4 * UTRD_BODY_WORDS,
    RFS_SLOT = 0, RFS_WORD_0, RFS_WORD_1,
};

struct fault_arm {
    uint32_t instruction;
    uint8_t position, exception;
};

static const struct fault_arm fault_arms[] = {
    {0, RFS_SLOT, 0},
    {HSR_TEQ_FALSE, RFS_SLOT, 0}, {HSR_TEQ_FALSE, RFS_WORD_0, 0}, {HSR_TEQ_FALSE, RFS_WORD_1, 0},
    {TRF_SYSCALL, RFS_SLOT, 8}, {TRF_SYSCALL, RFS_WORD_0, 8}, {TRF_SYSCALL, RFS_WORD_1, 8},
    {0x00000034, RFS_SLOT, 13}, {0x00000034, RFS_WORD_0, 13}, {0x00000034, RFS_WORD_1, 13},
};

static bool fault_install(const struct redirect_packet *p, const struct fault_arm *arm, bool imem)
{
    uint32_t words[TRF_TARGET_WORDS];
    memcpy(words, utrf_image + UTRD_TARGET_OFFSET / 4, sizeof words);
    const uint32_t slot = arm->position == RFS_SLOT && arm->instruction ?
                          arm->instruction : utrf_image[RFS_JUMP / 4 + 1];
    accu_install_code((void *)(UTR_CODE + RFS_JUMP + 4), &slot, sizeof slot);
    if (arm->position != RFS_SLOT)
        words[arm->position - 1] = arm->instruction;
    return first_write_target(p->target, words, imem);
}

/* VR4300 UM §§4.1, 4.4, 6.4.10 and 6.4.14 define the pipeline and
   SYSCALL/TEQ frames. The slot SYSCALL enters at the same hot
   clock on all three routes. A true TEQ in the slot or first word
   enters with the following word's SYSCALL. Word one advances by
   the independently measured FRT1 fetch period. */
static unsigned fault_timing(unsigned route, const struct row *r, const struct fault_arm *arm,
                             unsigned lead)
{
    const struct first_clocks clocks = first_clocks(route, r->phase + lead);
    if (!arm->exception)
        return r->exit_clocks == clocks.exit + lead ? 0 : BAD_CONTROL_CLOCK;
    const unsigned syscall[] = {16, clocks.first, clocks.next};
    const unsigned trap[] = {clocks.first, clocks.next, clocks.next + fetch_period(route)};
    const unsigned entry = (arm->exception == 13 ? trap : syscall)[arm->position] + lead;
    return (r->entry_clocks == entry ? 0 : BAD_ENTRY_CLOCK) |
           (r->exit_clocks - r->entry_clocks == HSR_RECOVERY_CLOCKS ? 0 : BAD_CONTROL_CLOCK);
}

static unsigned fault_inspect(const struct redirect_packet *p, struct row *r,
                              const struct fault_arm *arm, unsigned lead, bool paused)
{
    const struct sample *const s = &r->time;
    const uint32_t masked = p->status & ~STATUS_IM_IE;
    const unsigned marker = UTRD_BODY_WORDS + arm->position;
    const unsigned work = arm->exception ? (1u << marker) - 1 :
                          TRD_MARK_MASK & ~(arm->instruction ? 1u << marker : 0);
    const unsigned even = (work & EVEN_BITS) | (lead == 2 ? TRF_EXTRA_EVEN : 0);
    const unsigned odd = (work & ODD_BITS) | (lead ? TRF_EXTRA_ODD : 0);
    unsigned flags = redirect_opening(p, s, r->phase, TRF_SYSCALL_COMPARE, &r->exit_clocks, paused);
    r->retired = s->retire[0] | s->retire[1];
    if (s->done != 1 || s->final_work[0] != even || s->final_work[1] != odd ||
        s->final_status != masked || ((s->final_cause | s->ack_cause) & UTR_IP7))
        flags |= BAD_RESUME;
    if (!arm->exception)
        return flags | (s->hit || s->epc || s->cause || r->retired ? BAD_FRAME : 0);

    const bool slot = arm->position == RFS_SLOT;
    const uint32_t cause = (arm->exception << 2) | (slot ? TRD_BD : 0);
    const uint32_t epc = slot ? UTR_CODE + RFS_JUMP : p->target + 4 * (arm->position - 1);
    if (s->hit != 1 || (s->cause & (TRD_BD | UTR_IP7 | 0x7c)) != cause ||
        s->status != (masked | EXL) || !interval(s->open, s->entry, &r->entry_clocks))
        flags |= BAD_FRAME;
    if (s->epc != epc || s->retire[0] != even || s->retire[1] != odd)
        flags |= BAD_PREFIX;
    return flags;
}

static void fault_run(struct accu_result *result, unsigned route, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct redirect_packet *const p = &REDIRECT_PACKET;
    memset(p, 0, offsetof(struct redirect_packet, row));
    p->magic = RFS_MAGIC;
    p->version = 1;
    p->id = id;
    p->profile = accu_test_argument();
    const bool paused = route == TRF_RDRAM, imem = route == TRF_IMEM;
    const unsigned cells = (p->profile ? TRF_LEADS : 1) * PHASES;
    const unsigned arms = sizeof fault_arms / sizeof *fault_arms;
    p->expected = arms * cells;
    p->source = UTR_CODE + UTR_STREAM_OFFSET;
    p->target = imem ? UTRD_SP_TARGET : (UTR_CODE + UTRD_TARGET_OFFSET) | (paused ? 0x20000000u : 0);
    if (!redirect_prepare(result, p, utrf_image, imem, paused, redirect_cleanup))
        return;

    void (*const worker)(struct redirect_live *, uint32_t, uintptr_t, unsigned) = (void *)UTR_CODE;
    for (unsigned visit = 0; visit < arms; ++visit) {
        const struct fault_arm *const arm = &fault_arms[p->profile == 2 ? arms - 1 - visit : visit];
        if (!fault_install(p, arm, imem)) {
            p->flags |= BAD_SETUP;
            return;
        }
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = p->profile == 2 ? cells - 1 - i : i;
            const unsigned lead = cell / PHASES, phase = cell % PHASES;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.phase = phase, .ticks = TRF_SYSCALL_COMPARE, .masked = 1};
            REDIRECT_LIVE.target = p->target;
            LIVE.origin = p->origin;
            LIVE.ticks = TRF_SYSCALL_COMPARE;
            memset(&LIVE.sample, 0, sizeof LIVE.sample);
            if (paused) {
                struct accu_refresh_edge edge;
                if (!accu_refresh_rising_window(result, false, &edge)) {
                    p->flags |= BAD_SETUP;
                    return;
                }
                LIVE.sample.bank[0] = edge.lower;
                LIVE.sample.bank[1] = edge.upper;
            }
            const unsigned control = phase | UTR_MASKED | (p->profile == 2 ? UTR_LATE_BANK : 0) |
                                     (paused ? UTR_PAUSED : 0);
            worker(&REDIRECT_LIVE, p->status & ~STATUS_IM_IE, p->source - 4 * lead, control);
            const bool resumed = !paused || accu_refresh_resume(result);
            r->time = LIVE.sample;
            r->flags = fault_inspect(p, r, arm, lead, paused);
            if (!r->flags)
                r->flags = fault_timing(route, r, arm, lead);
            p->flags |= r->flags;
            if (!resumed) {
                p->flags |= BAD_RESTORE;
                return;
            }
        }
    }
}

static void fault_hot(struct accu_result *r) { fault_run(r, TRF_HOT, RFS_HOT_ID); }
static void fault_imem(struct accu_result *r) { fault_run(r, TRF_IMEM, RFS_IMEM_ID); }
static void fault_dram(struct accu_result *r) { fault_run(r, TRF_RDRAM, RFS_RDRAM_ID); }

ACCU_TEST_TABLE(accu_redirect_fault_stage_tests) = {
    {RFS_HOT_ID, "cpu.exception.redirect-hot-stage", fault_hot,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {RFS_IMEM_ID, "cpu.exception.redirect-imem-stage", fault_imem,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {RFS_RDRAM_ID, "cpu.exception.redirect-uncached-rdram-stage", fault_dram,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4175},
    {0},
};
