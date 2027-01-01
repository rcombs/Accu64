enum { SOP_PRECISE_MAGIC = 0x534f5032, SOP_PHASES = 6, SOP_BAD_OPEN = 1 << 24, SOP_BAD_TRAIN = 1 << 25 };
enum { SOP2_ACTIVE, SOP2_DRY, SOP2_LEN16, SOP2_LEN20, SOP2_LEN22, SOP2_LEN23,
       SOP2_LEN24, SOP2_LEN25, SOP2_LEN28, SOP2_BUSY24, SOP2_LEN12, SOP2_ARMS };
static const uint8_t sop2_slots[] = {0, 0, 16, 20, 22, 23, 24, 25, 28, 24, 12};
static const struct { uint8_t offset, pad; } sop2_trials[] = {
    {8, 0}, {8, 1}, {8, 2}, {8, 3}, {10, 0}, {10, 1},
};
enum { SOP2_ROWS = ARRAY_COUNT(sop2_trials) * SOP_PHASES * 2 * SOP2_ARMS };

struct sop_clock_trace {
    uint32_t phase, bank_check, open_first, open_second, close_second, close_third;
    uint32_t train[3], cause[SOP_CAUSE_COUNT];
};

struct sop_work {
    struct sbe_trace base;
    uint32_t origin;
    struct sop_clock_trace clock;
};

struct sop_precise_row {
    struct sop_row base;
    struct sop_clock_trace clock;
};

extern const uint32_t sbe_edge_found[], sbp_warm_end[];
extern const uint32_t sop_exact_reference[], sop_exact_launch[], sop_exact_store[], sop_exact_end[];
extern const uint32_t sop_exact_observer[], smp_prepare[], smp_observe[], smp_end[];
extern const uint32_t smi_prepare[], smi_address[], smi_end[], smp_address[], smp_load[];
extern bool accu_rdp_entry_phase(uint32_t *origin);

_Static_assert(offsetof(struct sop_work, origin) == SOP_PHASE_ORIGIN &&
               offsetof(struct sop_work, clock.phase) == SOP_PHASE_REQUEST &&
               offsetof(struct sop_work, clock.bank_check) == SOP_BANK_CHECK &&
               offsetof(struct sop_work, clock.open_first) == SOP_OPEN_FIRST &&
               offsetof(struct sop_work, clock.open_second) == SOP_OPEN_SECOND &&
               offsetof(struct sop_work, clock.close_second) == SOP_CLOSE_SECOND &&
               offsetof(struct sop_work, clock.close_third) == SOP_CLOSE_THIRD &&
               offsetof(struct sop_work, clock.train) == SOP_CAUSE_FIRST &&
               offsetof(struct sop_work, clock.cause) == SOP_CAUSE_WORDS &&
               sizeof(struct sop_work) <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct sop_precise_row) == 328 &&
               sizeof(struct sbe_packet) + SOP2_ROWS * sizeof(struct sop_precise_row) + 2 * sizeof(uint32_t)
                   <= ACCU_probe_packet_BYTES - 64, "SOP2 clock trace and scope placement");

enum { SOP_CPU_LENGTH, SOP_CPU_MARKER, SOP_CPU_COMMON };

static bool sop2_install(unsigned observer)
{
    /* Fill the whole worker, including the dense Cause train and both
       observer detours. Patch only the opt-in profiles' scratch image. */
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    const uint32_t *const end = observer == SOP_CPU_COMMON ? smi_end
                                : observer == SOP_CPU_MARKER ? smp_end : sop_exact_end;
    const unsigned bytes = (end - sbe_cpu) * 4;
    if (bytes > sizeof image)
        return false;
    memcpy(image, sbe_cpu, bytes);
    image[sbp_warm_end - sbe_cpu] = (*sbp_warm_end & 0xffff0000u) | bytes;
    image[sbe_edge_found - sbe_cpu] = scg_branch(0x10000000, sbe_edge_found, sop_exact_reference);
    image[sbe_edge_found - sbe_cpu + 1] = 0;
    image[sbp_launch - sbe_cpu] = scg_branch(0x10000000, sbp_launch, sop_exact_launch);
    if (observer != SOP_CPU_LENGTH) {
        const uint32_t *const prepare = observer == SOP_CPU_COMMON ? smi_prepare : smp_prepare;
        image[sop_exact_launch - sbe_cpu] = scg_branch(0x10000000, sop_exact_launch, prepare);
        image[sop_exact_launch - sbe_cpu + 1] = 0;
        image[sop_exact_observer - sbe_cpu] = scg_branch(0x10000000, sop_exact_observer, smp_observe);
    }
    if (observer == SOP_CPU_COMMON)
        image[smp_address - sbe_cpu] = *smi_address;
    accu_install_code(CODE, image, bytes);
    return true;
}

static bool sop2_patch(struct sop_row *row)
{
    const unsigned arm = row->tap.arm;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    imem[sbe_rsp_offer - sbe_rsp] = arm == SOP2_DRY ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= SOP_MARKER_SLOT; ++i)
        imem[slots + i] = 0;
    imem[slots + SOP_MARKER_SLOT - row->pad] = *sbe_rsp_marker;
    row->slot = sop2_slots[arm];
    if (row->slot)
        imem[slots + row->slot] = swr_read(arm == SOP2_BUSY24 ? SWB_BUSY : SWB_LEN, 15);
    const unsigned entry = (-4u * row->pad) & (SOP_IMEM_BYTES - 1);
    *pc = entry;
    sync_bus();
    return *pc == entry;
}

static bool sop_launch_valid(const struct sbe_trace *t, uint32_t origin, const uint32_t marks[5],
                             unsigned requested_phase)
{
    const uint32_t last_high = t->pre[SBE_PREFETCH - 1].hi;
    const uint32_t high_half = marks[0] - last_high - 3;
    const uint32_t clocks[6] = {marks[1], marks[2], t->release.lo, t->release.hi, marks[3], marks[4]};
    uint32_t elapsed;
    if (high_half > 1 || !accu_count_phase_cycles(clocks, &elapsed))
        return false;
    const unsigned half = marks[2] - marks[1] - 1;
    const uint32_t phase = (2 * ((t->release.lo - origin) % 3) + half + 1) % SOP_PHASES;
    const uint32_t advance = 2 * (t->release.lo - t->gate - 2) + half - high_half;
    return phase == requested_phase && advance < SOP_PHASES;
}

static bool sop2_launch_valid(const struct sop_precise_row *r, uint32_t origin)
{
    const struct sop_clock_trace *const c = &r->clock;
    const uint32_t marks[5] = {c->bank_check, c->open_first, c->open_second, c->close_second, c->close_third};
    return sop_launch_valid(&r->base.tap.trace, origin, marks, c->phase);
}

static bool sop2_marker(struct sop_precise_row *r, bool rising)
{
    const struct sop_clock_trace *const c = &r->clock;
    struct sbe_trace *const t = &r->base.tap.trace;
    const uint32_t half = c->train[1] - c->train[0] - 1;
    if (half > 1 || c->train[2] - c->train[0] != 14 || !!(c->cause[0] & 0x400) == rising)
        return false;
    unsigned i = 1;
    while (i < SOP_CAUSE_COUNT && !!(c->cause[i] & 0x400) != rising)
        ++i;
    if (i == SOP_CAUSE_COUNT)
        return false;
    for (unsigned j = i + 1; j < SOP_CAUSE_COUNT; ++j)
        if (!!(c->cause[j] & 0x400) != rising)
            return false;
    /* First Cause is four CPU clocks after the first train Count.
       Consecutive Cause samples are two CPU clocks apart. */
    t->irq.hi = c->train[0] + 2 + i;
    t->irq.lo = t->irq.hi - 1;
    t->cause = c->cause[i];
    return true;
}

static unsigned sop2_observe(struct sop_precise_row *r, const struct sbe_packet *p, uint32_t idle_mi,
                             uint32_t origin, unsigned phase)
{
    if (!prepare(ADDRESS_LENGTH) || !sop2_patch(&r->base))
        return BAD_SETUP;
    struct sbe_row *const tap = &r->base.tap;
    volatile struct sop_work *const work = UncachedAddr(ACCU_SCRATCH(cache_pressure_live));
    *work = (struct sop_work){.origin = origin, .clock = {.phase = phase}};
    ((sbe_run *)CODE)(&work->base, tap->offset, tap->bank * BANK, CODE);
    tap->trace = work->base;
    r->clock = work->clock;
    const bool marker = sop2_marker(r, true);
    unsigned errors = terminal_common(tap, p->end_pc, SOURCE, tap->arm == SOP2_DRY, true) |
                      launch_checks(tap, p->initial_ri);
    if (tap->raw != (idle_mi | SWR_MI_SP) || tap->acked != idle_mi)
        errors |= SWR_BAD_MI;
    if (!sop2_launch_valid(r, origin))
        errors |= SOP_BAD_OPEN;
    if (!marker)
        errors |= SOP_BAD_TRAIN;
    if (tap->arm < SOP2_LEN16)
        return errors | (tap->sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM);
    if (tap->arm == SOP2_BUSY24)
        return errors | (tap->sample <= 1 ? 0 : BAD_BUSY);
    return errors | (tap->sample == 0 || tap->sample == 0xff8 ? 0 : BAD_SAMPLE_LEN);
}

static unsigned sop2_index(unsigned profile, unsigned cell)
{
    return profile == 4 ? SOP2_ROWS - 1 - cell : cell;
}

static int32_t sop2_issue_quarters(const struct sop_precise_row *r)
{
    /* CPU launch occurs on the instruction immediately after the last
       opening Count. A CPU clock is two quarter-Count units. */
    return 2 * (int32_t)(r->clock.open_second - r->clock.open_first);
}

static int32_t sop2_marker_close(const struct sop_precise_row *r)
{
    const struct sbe_trace *const t = &r->base.tap.trace;
    const int32_t half = r->clock.train[1] - r->clock.train[0] - 1;
    return 4 * (int32_t)(t->irq.hi - t->release.lo) + 2 * half - sop2_issue_quarters(r);
}

static void sop2_score_markers(struct sbe_packet *p, struct sop_precise_row *rows)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct sop_precise_row *const r = &rows[i];
        struct sbe_row *const tap = &r->base.tap;
        if (tap->arm == SOP2_ACTIVE) {
            /* The two original cold sweeps measured the same first
               positive sample at each realized DPC release phase. */
            const int32_t expected = r->clock.phase % 3 == 2 ? 1072 : 1068;
            if (!accu_timing_in_range(sop2_marker_close(r), expected, expected))
                tap->errors |= SWR_BAD_MARKER;
            p->errors |= tap->errors;
            continue;
        }
        const unsigned group = sop2_index(p->profile, i) / (2 * SOP2_ARMS);
        const unsigned reference = 2 * group * SOP2_ARMS + (tap->bank ^ (group & 1));
        const struct sop_precise_row *const active = &rows[sop2_index(p->profile, reference)];
        const struct sbe_row *const control = &active->base.tap;
        const int32_t issued = sop2_issue_quarters(r), matched = sop2_issue_quarters(active);
        /* The BANK brackets are independent of the Cause train. Only
           compare the fixed marker slot when the measured release
           intervals allow a common BANK-relative opening. */
        if (issued - 4 * tap->edge_hi > matched - 4 * control->edge_lo ||
            matched - 4 * control->edge_hi > issued - 4 * tap->edge_lo)
            tap->errors |= BAD_PHASE;
        const int32_t marker_delta = sop2_marker_close(r) - sop2_marker_close(active);
        if (marker_delta < -4 || marker_delta > 4)
            tap->errors |= SWR_BAD_MARKER;
        /* At +8, pad zero, the earliest phase-1 launch after the BANK
           sample still read old at slot 24. Check that tap at +10
           with one more RSP clock, and score both measured flanks
           on every visit. BUSY is a separate publication witness. */
        const bool new_length = tap->arm == SOP2_LEN25 || tap->arm == SOP2_LEN28 ||
                                (tap->arm == SOP2_LEN24 && tap->offset == 10 && r->base.pad == 1);
        if ((tap->arm == SOP2_LEN12 && tap->sample != 0) ||
            (new_length && tap->sample != 0xff8) ||
            (tap->arm == SOP2_BUSY24 && tap->sample != 1))
            tap->errors |= SOP_BAD_CUT;
        p->errors |= tap->errors;
    }
}

static void sop_precise(struct accu_result *result, unsigned profile)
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
    struct sop_precise_row *const rows = (void *)p->rows;
    *p = (struct sbe_packet){
        .magic = SOP_PRECISE_MAGIC, .version = 2, .profile = profile, .expected = SOP2_ROWS,
        .stride = sizeof(*rows), .period = SBE_REFRESH_PERIOD, .source = SOURCE,
        .destination = RESPONSE_DESTINATION, .offer_pc = (sbe_rsp_offer - sbe_rsp) * 4,
        .sample_pc = (sbe_rsp_slots - sbe_rsp) * 4, .end_pc = (sbe_rsp_end - sbe_rsp - 1) * 4,
        .code = (uintptr_t)CODE, .release_pc = (uintptr_t)CODE + (sop_exact_store - sbe_cpu) * 4,
    };
    p->dram_pc = p->offer_pc - 4;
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
    if (idle_mi & (SWR_MI_SP | SWR_MI_VI)) {
        p->errors = SWR_BAD_MI;
        goto finished;
    }
    p->initial_ri = *ri;
    if (!(p->initial_ri & REFRESH_ENABLE) || !accu_rdp_entry_phase(&origin) || !sop2_install(SOP_CPU_LENGTH)) {
        p->errors = BAD_SETUP;
        goto finished;
    }
    install_rsp(p->dram_pc);
    sop_install_runway();

    for (unsigned i = 0; i < SOP2_ROWS; ++i) {
        const unsigned cell = sop2_index(profile, i);
        const unsigned group = cell / (2 * SOP2_ARMS);
        const unsigned arm = cell / 2 % SOP2_ARMS;
        const unsigned phase = group % SOP_PHASES;
        const unsigned trial = group / SOP_PHASES;
        struct sop_precise_row *const r = &rows[p->count++];
        *r = (struct sop_precise_row){.base = {.pad = sop2_trials[trial].pad, .tap = {
            .offset = sop2_trials[trial].offset, .bank = (cell ^ group ^ arm) & 1, .arm = arm,
        }}};
        r->base.tap.errors = sop2_observe(r, p, idle_mi, origin, phase);
        p->errors |= r->base.tap.errors;
        if (r->base.tap.errors & (BAD_SETUP | BAD_STOP))
            break;
    }
finished:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;
    if (!address_video_guard(device_state(), false) ||
            p->vi_before[7] != 3093 || p->vi_after[7] != p->vi_before[7] || ((p->initial_ri ^ p->final_ri) & ~BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    if (!p->errors)
        sop2_score_markers(p, rows);
    accu_exact_scored(result, p->errors, SWR_BAD_MARKER | SOP_BAD_CUT);
    const size_t bytes = sizeof(*p) + p->count * sizeof(*rows);
    const uint32_t footer[] = {idle_mi, origin};
    memcpy((uint8_t *)p + bytes, footer, sizeof footer);
    accu_probe_capture(SOP_ID, p, bytes + sizeof footer);
}
