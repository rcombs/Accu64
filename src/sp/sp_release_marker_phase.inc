#define SMP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.367.sp_release_marker")))

enum {
    SMP_FORWARD = 5, SMP_REVERSE = 6, SMP_MAGIC = 0x534d5031, /* SMP1 */
    SMP_PADS = 6, SMP_CAUSE_ARMS = 2, SMP_MI_ARMS = 6, SMP_ARMS = SMP_CAUSE_ARMS + SMP_MI_ARMS,
    SMP_BANKS = 2, SMP_DRY_ARMS = 3,
    SMP_GROUPS = SOP_PHASES * SMP_PADS * SMP_BANKS,
    SMP_ACTIVE_ROWS = SMP_GROUPS * SMP_ARMS,
    SMP_ROWS = SMP_ACTIVE_ROWS + SOP_PHASES * SMP_BANKS * SMP_DRY_ARMS,
    SMP_CAUSE_AT = 520, SMP_MI_AT = 510, SMP_MI_STEP = 6, SMP_MI_PREFIX = 9,
    SMP_BREAK_TAIL = 8, SMP_BREAK = 0x0000000d,
    SMP_BAD_PAIR = 1 << 26,
};

struct smp_work {
    struct sop_work precise;
    uint32_t observer;
};

struct smp_row {
    struct sop_precise_row precise;
    uint32_t target, interrupt, before_rd, before_wr, before_mem, before_dram;
};

_Static_assert(offsetof(struct smp_work, observer) == SMP_OBSERVER &&
               sizeof(struct smp_work) <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct smp_row) == 352 &&
               sizeof(struct sbe_packet) + SMP_ROWS * sizeof(struct smp_row) + 2 * sizeof(uint32_t)
                   <= ACCU_probe_packet_BYTES, "SMP1 observer and packet layout");

static unsigned smp_index(unsigned profile, unsigned cell)
{
    return profile == SMP_REVERSE ? SMP_ROWS - 1 - cell : cell;
}

static SMP_CODE bool smp_prepare_rsp(struct smp_row *r, unsigned marker_slot, uint32_t idle_mi)
{
    if ((sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return false;
    sp[4] = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK |
            SP_WSTATUS_CLEAR_SSTEP;
    for (unsigned i = RESPONSE_DESTINATION / 4 - 1; i <= RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS; ++i)
        dmem[i] = GUARD;
    dmem[RESULT_WORD] = GUARD;
    for (unsigned i = 0; i < SMP_PADS; ++i)
        imem[marker_slot + i] = 0;
    if (r->interrupt)
        imem[marker_slot + r->precise.base.pad] = *sbe_rsp_marker;
    *pc = 0;
    sync_bus();
    r->before_rd = sp[2];
    r->before_wr = sp[3];
    r->before_mem = sp[0];
    r->before_dram = sp[1];
    return *pc == 0 && *mi == idle_mi && !(sp[4] & DMA_FLAGS);
}

static SMP_CODE unsigned smp_terminal(struct smp_row *r, unsigned end_pc, uint32_t idle_mi)
{
    struct sbe_row *const tap = &r->precise.base.tap;
    unsigned errors = 0;
    tap->sample = dmem[RESULT_WORD];
    tap->status = sp[4];
    tap->raw = *mi;
    tap->mem = sp[0];
    tap->dram = sp[1];
    tap->rd_len = sp[2];
    tap->wr_len = sp[3];
    tap->pc = *pc;
    if ((tap->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || tap->pc != end_pc)
        errors |= BAD_STOP;
    if (tap->raw != (idle_mi | (r->interrupt ? SWR_MI_SP : 0)) ||
        !!(tap->trace.cause & 0x400) != (bool)r->interrupt)
        errors |= SWR_BAD_MI;
    if (tap->mem != r->before_mem || tap->dram != r->before_dram ||
        tap->rd_len != r->before_rd || tap->wr_len != r->before_wr)
        errors |= BAD_CURSOR;
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i) {
        tap->payload[i] = dmem[RESPONSE_DESTINATION / 4 + i];
        if (tap->payload[i] != GUARD)
            errors |= BAD_PAYLOAD;
    }
    tap->guard_errors = (dmem[RESPONSE_DESTINATION / 4 - 1] != GUARD) |
                        (dmem[RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS] != GUARD) << 1;
    if (tap->guard_errors || tap->sample != GUARD)
        errors |= BAD_PAYLOAD;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sync_bus();
    tap->acked = *mi;
    return errors | (tap->acked == idle_mi ? 0 : SWR_BAD_MI);
}

static SMP_CODE bool smp_inspect(const struct sop_precise_row *r, unsigned target, uint32_t idle_mi, bool active)
{
    const struct sop_clock_trace *const c = &r->clock;
    const struct sbe_row *const tap = &r->base.tap;
    const uint32_t half = c->train[1] - c->train[0] - 1;
    if (half > 1 || 4 * (c->train[0] - tap->trace.release.lo) + 2 * half
                    != 2 * target + (unsigned)sop2_issue_quarters(r))
        return false;
    if (tap->arm >= SMP_CAUSE_ARMS) {
        const uint32_t stamps[6] = {c->train[0], c->train[1], c->train[2],
                                   c->cause[1], c->cause[2], c->cause[3]};
        uint32_t clocks;
        return accu_count_phase_cycles(stamps, &clocks) && clocks < 128 &&
               (c->cause[0] & ~SWR_MI_SP) == idle_mi && (active || c->cause[0] == idle_mi);
    }
    if (c->train[2] - c->train[0] != 14)
        return false;
    if (!active)
        for (unsigned i = 0; i < SOP_CAUSE_COUNT; ++i)
            if (c->cause[i] & 0x400)
                return false;
    return true;
}

static SMP_CODE unsigned smp_visit(struct smp_row *r, const struct sbe_packet *p, uint32_t idle_mi,
                                     uint32_t origin, unsigned phase)
{
    if (!smp_prepare_rsp(r, p->sample_pc / 4, idle_mi))
        return BAD_SETUP;
    struct sop_precise_row *const sample = &r->precise;
    struct sbe_row *const tap = &sample->base.tap;
    const bool mmio = tap->arm >= SMP_CAUSE_ARMS;
    volatile struct smp_work *const work = UncachedAddr(ACCU_SCRATCH(cache_pressure_live));
    *work = (struct smp_work){.precise = {.origin = origin, .clock = {.phase = phase}},
                              .observer = r->target | (mmio ? SMP_OBSERVER_MI : 0)};
    ((sbe_run *)CODE)(&work->precise.base, tap->offset, tap->bank * BANK, CODE);
    tap->trace = work->precise.base;
    sample->clock = work->precise.clock;
    unsigned errors = smp_terminal(r, p->end_pc, idle_mi) | launch_checks(tap, p->initial_ri);
    if (!sop2_launch_valid(sample, origin))
        errors |= SOP_BAD_OPEN;
    if (!smp_inspect(sample, r->target, idle_mi, r->interrupt) ||
        (!mmio && r->interrupt && !sop2_marker(sample)))
        errors |= SOP_BAD_TRAIN;
    return errors;
}

static SMP_CODE bool smp_shared_opening(const struct sop_precise_row *a, const struct sop_precise_row *b)
{
    const int32_t a_issue = sop2_issue_quarters(a), b_issue = sop2_issue_quarters(b);
    const struct sbe_row *const x = &a->base.tap, *const y = &b->base.tap;
    return a_issue - 4 * x->edge_hi <= b_issue - 4 * y->edge_lo &&
           b_issue - 4 * y->edge_hi <= a_issue - 4 * x->edge_lo;
}

static SMP_CODE void smp_score(struct sbe_packet *p, struct smp_row *rows)
{
    for (unsigned group = 0; group < SMP_GROUPS; ++group) {
        const unsigned first = group * SMP_ARMS;
        const struct sop_precise_row *const even = &rows[smp_index(p->profile, first)].precise;
        struct sop_precise_row *const odd = &rows[smp_index(p->profile, first + 1)].precise;
        const int32_t even_close = sop2_marker_close(even), odd_close = sop2_marker_close(odd);
        const int32_t delta = odd_close - even_close;
        if (!smp_shared_opening(even, odd))
            odd->base.tap.errors |= BAD_PHASE;
        /* Interleaved trains bracket first IP2 visibility in one CPU
           clock. Each individual read train has a two-clock cadence. */
        if (!accu_timing_in_range(delta < 0 ? -delta : delta, 2, 2))
            odd->base.tap.errors |= SMP_BAD_PAIR;
        /* One RSP slot contributes three quarters of Count. On odd
           offsets the two-clock CPU lattice rounds by one quarter
           according to the DPC phase at CLEAR_HALT. */
        const int phase = even->clock.phase % 3;
        const int pad = even->base.pad;
        const int32_t expected = 1068 + 2 * (phase == 2) + 3 * pad +
                                 (phase == 1 ? pad & 1 : -(pad & 1));
        const int32_t close = even_close < odd_close ? even_close : odd_close;
        if (!accu_timing_in_range(close, expected, expected))
            odd->base.tap.errors |= SWR_BAD_MARKER;
        p->errors |= odd->base.tap.errors;

        for (unsigned arm = SMP_CAUSE_ARMS; arm < SMP_ARMS; ++arm) {
            struct sop_precise_row *const tap = &rows[smp_index(p->profile, first + arm)].precise;
            const bool irq = tap->clock.cause[0] & SWR_MI_SP;
            if (!smp_shared_opening(even, tap))
                tap->base.tap.errors |= BAD_PHASE;
            if ((arm == SMP_CAUSE_ARMS && irq) || (arm == SMP_ARMS - 1 && !irq))
                tap->base.tap.errors |= SOP_BAD_CUT;
            p->errors |= tap->base.tap.errors;
        }
    }
}

static SMP_CODE void smp_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556;

    struct sbe_packet *const p = &PACKET;
    struct smp_row *const rows = (void *)p->rows;
    const unsigned marker_slot = (sbe_rsp_slots - sbe_rsp) + SOP_MARKER_SLOT;
    const unsigned break_slot = marker_slot + SMP_BREAK_TAIL;
    *p = (struct sbe_packet){
        .magic = SMP_MAGIC, .version = 2, .profile = profile, .expected = SMP_ROWS,
        .stride = sizeof(*rows), .period = SBE_REFRESH_PERIOD,
        .destination = RESPONSE_DESTINATION, .sample_pc = marker_slot * 4,
        .end_pc = (break_slot + 1) * 4, .code = (uintptr_t)CODE,
        .release_pc = (uintptr_t)CODE + (sop_exact_store - sbe_cpu) * 4,
    };
    uint32_t idle_mi = 0, origin = 0;
    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors = BAD_VIDEO;
        goto finished;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    vi[4] = 0;
    sync_bus();
    idle_mi = *mi;
    p->initial_ri = *ri;
    if ((idle_mi & (SWR_MI_SP | SWR_MI_VI)) || !(p->initial_ri & REFRESH_ENABLE) ||
        !accu_rdp_entry_phase(&origin) || !sop2_install(true)) {
        p->errors = BAD_SETUP;
        goto finished;
    }

    /* Both marker treatments execute one fixed scalar stream ending
       in BREAK. Sweep the SP_STATUS.SET_INTR instruction over six
       neighboring slots. No RSP DMA is launched in this image. */
    for (unsigned i = 0; i <= break_slot + 1; ++i)
        imem[i] = 0;
    imem[64] = *sbe_rsp_marker_init;
    imem[break_slot] = SMP_BREAK;
    sync_bus();

    for (unsigned i = 0; i < SMP_ROWS; ++i) {
        const unsigned cell = smp_index(profile, i);
        const bool active = cell < SMP_ACTIVE_ROWS;
        const unsigned group = active ? cell / SMP_ARMS : (cell - SMP_ACTIVE_ROWS) / SMP_DRY_ARMS;
        const unsigned phase = active ? group / (SMP_BANKS * SMP_PADS) : group / SMP_BANKS;
        const unsigned pad = active ? group / SMP_BANKS % SMP_PADS : 0;
        const unsigned arm = active ? cell % SMP_ARMS : (cell - SMP_ACTIVE_ROWS) % SMP_DRY_ARMS;
        const unsigned target = arm < SMP_CAUSE_ARMS ? SMP_CAUSE_AT + arm
            : SMP_MI_AT + 3 * pad / 2 + SMP_MI_STEP * (arm - SMP_CAUSE_ARMS) - SMP_MI_PREFIX;
        struct smp_row *const r = &rows[p->count++];
        *r = (struct smp_row){.target = target, .interrupt = active, .precise = {
            .base = {.pad = pad, .slot = marker_slot + pad, .tap = {
                .offset = 8, .bank = group % SMP_BANKS, .arm = arm,
            }},
        }};
        struct sbe_row *const tap = &r->precise.base.tap;
        tap->errors = smp_visit(r, p, idle_mi, origin, phase);
        p->errors |= tap->errors;
        if (tap->errors & (BAD_SETUP | BAD_STOP))
            break;
    }

finished:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;
    if (!address_video_guard(device_state(), false) || p->vi_before[7] != 3093 ||
        p->vi_after[7] != p->vi_before[7] || ((p->initial_ri ^ p->final_ri) & ~BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    if (!p->errors)
        smp_score(p, rows);
    accu_exact_scored(result, p->errors, SMP_BAD_PAIR | SWR_BAD_MARKER);
    const size_t bytes = sizeof(*p) + p->count * sizeof(*rows);
    const uint32_t footer[] = {idle_mi, origin};
    memcpy((uint8_t *)p + bytes, footer, sizeof footer);
    accu_probe_capture(SOP_ID, p, bytes + sizeof footer);
}
