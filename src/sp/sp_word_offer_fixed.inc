/* Sweep the legacy release PC and RSP runway with a measured CPU phase.
   Compare the unchanged Cause grid with a register-only dense observer. */
enum { SOP_FIXED_LEN12 = SOP_ARMS, SOP_FIXED_LEN23, SOP_FIXED_LEN25, SOP_FIXED_LEN22 };
struct sop_fixed_arm {
    uint8_t arm, slot;
};
static const struct sop_fixed_arm sop_fixed_arms[] = {
    {SOP_MARKER, 0}, {SOP_DRY, 0}, {SOP_FIXED_LEN12, 12}, {SOP_FIXED_LEN22, 22}, {SOP_FIXED_LEN23, 23},
    {SOP_LEN_24, 24}, {SOP_FIXED_LEN25, 25}, {SOP_LEN_32, 32},
};
static const struct { uint8_t offset, pad; } sop_fixed_trials[] = {
    {5, 0}, {8, 0}, {11, 0}, {10, 1},
};
static const struct sop_fixed_arm sop_fixed_compact[][5] = {
    {{SOP_MARKER, 0}, {SOP_DRY, 0}, {SOP_FIXED_LEN12, 12}, {SOP_FIXED_LEN23, 23}, {SOP_LEN_32, 32}},
    {{SOP_MARKER, 0}, {SOP_DRY, 0}, {SOP_FIXED_LEN12, 12}, {SOP_LEN_24, 24}, {SOP_FIXED_LEN25, 25}},
    {{SOP_MARKER, 0}, {SOP_DRY, 0}, {SOP_FIXED_LEN12, 12}, {SOP_FIXED_LEN22, 22}, {SOP_LEN_24, 24}},
};
static const uint8_t sop_fixed_compact_trials[] = {0, 1, 3};
enum {
    SOP_FIXED_VISITS = ARRAY_COUNT(sop_fixed_trials) * 2 * SOP_PHASES * 2 * ARRAY_COUNT(sop_fixed_arms),
    SOP_FIXED_COMPACT_VISITS = ARRAY_COUNT(sop_fixed_compact) * SOP_PHASES * 2 *
                               ARRAY_COUNT(sop_fixed_compact[0]),
    ACCU_sop_fixed_live_OFFSET = ACCU_dcr_work_OFFSET,
    ACCU_sop_fixed_live_BYTES = sizeof(struct sop_work),
};
ACCU_SCRATCH_CHECK(sop_fixed_live, sizeof(struct sop_work), 16);
ACCU_SCRATCH_BEFORE(dcr_code, sop_fixed_live);
ACCU_SCRATCH_BEFORE(sop_fixed_live, probe_packet);
_Static_assert(sizeof(struct sbe_packet) + SOP_FIXED_VISITS * sizeof(struct sop_precise_row) +
               2 * sizeof(uint32_t) <= ACCU_probe_packet_BYTES, "SOP1 phase sweep capture fits");

extern const uint32_t sbp_tail[], sop_fixed_release[], sop_fixed_quiet[], sop_exact_route[];
extern const uint32_t sop_fixed_coarse[], sop_fixed_dense[], sop_fixed_positive[];
extern const uint32_t sop_fixed_end[], sop_fixed_count[];

static void sop_fixed_branch(uint32_t *image, const uint32_t *from, const uint32_t *to, uint32_t delay)
{
    image[from - sbe_cpu] = scg_branch(0x10000000, from, to);
    image[from - sbe_cpu + 1] = delay;
}

static bool sop_fixed_install(bool dense)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    const unsigned bytes = (sop_fixed_end - sbe_cpu) * 4;
    if (bytes > sizeof image)
        return false;
    memcpy(image, sbe_cpu, bytes);
    image[sbp_warm_end - sbe_cpu] = (*sbp_warm_end & 0xffff0000u) | bytes;
    sop_fixed_branch(image, sbe_edge_found, sop_exact_reference, 0);
    sop_fixed_branch(image, sbp_launch, sop_exact_launch, sbp_launch[1]);
    sop_fixed_branch(image, sop_exact_route, sop_fixed_release, 0);
    sop_fixed_branch(image, sbp_tail, dense ? sop_fixed_dense : sop_fixed_coarse, 0);
    if (!dense)
        sop_fixed_branch(image, sop_fixed_quiet, sop_fixed_positive, *sop_fixed_count);
    accu_install_code(CODE, image, bytes);
    return true;
}

static bool sop_fixed_marker(struct sop_precise_row *r, bool dense)
{
    if (dense)
        return sop2_marker(r, true);
    const struct sbe_trace *const t = &r->base.tap.trace;
    const uint32_t half = r->clock.train[0] - t->irq.hi - 2;
    /* Count–Cause–Count closes the positive poll. The previous
       negative opening is eight CPU clocks before the positive opening. */
    return half < 2 && t->irq.hi - t->irq.lo == 5 &&
           (t->irq.hi - t->release.lo) % 4 == 1;
}

static int32_t sop_fixed_marker_close(const struct sop_precise_row *r, bool dense)
{
    if (dense)
        return sop2_marker_close(r);
    const struct sbe_trace *const t = &r->base.tap.trace;
    const int32_t half = r->clock.train[0] - t->irq.hi - 2;
    return 4 * (int32_t)(t->irq.hi - t->release.lo) + 2 * half - 2 - sop2_issue_quarters(r);
}

static unsigned sop_fixed_observe(struct sop_precise_row *r, const struct sbe_packet *p,
                                  uint32_t idle_mi, uint32_t origin, unsigned phase, bool dense)
{
    if (!prepare(ADDRESS_LENGTH) || !sop_patch(&r->base))
        return BAD_SETUP;
    struct sbe_row *const tap = &r->base.tap;
    /* Keep the SOP1 trace base. The added clocks go into the adjacent
       tail after the Cause observation, with no live RSP access. */
    volatile struct sop_work *const work = UncachedAddr(ACCU_SCRATCH(sop_fixed_live));
    *work = (struct sop_work){.origin = origin, .clock = {.phase = phase}};
    ((sbe_run *)CODE)(&work->base, tap->offset, tap->bank * BANK, CODE);
    tap->trace = work->base;
    r->clock = work->clock;
    unsigned errors = sop_fixed_marker(r, dense) ? 0 : SOP_BAD_TRAIN;
    errors |= sop_grade_row(tap, p, idle_mi);
    if (!sop2_launch_valid(r, origin))
        errors |= SOP_BAD_OPEN;
    return errors;
}

static unsigned sop_fixed_index(unsigned profile, unsigned count, unsigned index)
{
    return profile == SOP_FIXED_REVERSE || profile == SOP_COMPACT_REVERSE ? count - 1 - index : index;
}

static unsigned sop_fixed_match(const struct sop_precise_row *r, const struct sop_precise_row *active,
                                bool dense)
{
    const struct sbe_row *const tap = &r->base.tap, *const marker = &active->base.tap;
    const int32_t issued = sop2_issue_quarters(r), matched = sop2_issue_quarters(active);
    if (r->clock.phase != active->clock.phase || tap->bank != marker->bank ||
            tap->offset != marker->offset || r->base.pad != active->base.pad ||
            issued - 4 * tap->edge_hi > matched - 4 * marker->edge_lo ||
            matched - 4 * marker->edge_hi > issued - 4 * tap->edge_lo)
        return BAD_PHASE;
    const int32_t allowance = dense ? 4 : 16;
    const int32_t close = sop_fixed_marker_close(r, dense);
    const int32_t delta = close - sop_fixed_marker_close(active, dense);
    const int32_t expected = r->clock.phase % 3 == 2 ? 1072 : 1068;
    /* Check absolute release-to-marker as well as the compensated
       marker's same-phase control. The original grid bounds a wider
       window than the paired two-clock Cause reads. */
    const bool absolute = dense ? accu_timing_in_range(close, expected, expected)
                               : accu_timing_in_range(close, expected - 4, expected + allowance);
    const bool relative = accu_timing_in_range(delta, -allowance, allowance);
    return absolute && relative ? 0 : SWR_BAD_MARKER;
}

static unsigned sop_fixed_cut(const struct sop_row *r)
{
    /* The early cut is stable through slot 23. At +8 the taps
       around slot 24 can span the transition. The later gates
       move the proven new flank up to slot 22. */
    const struct sbe_row *const tap = &r->tap;
    if (r->slot == 12 || (tap->offset == 5 && (r->slot == 22 || r->slot == 23)))
        return tap->sample == 0 ? 0 : BAD_SAMPLE_LEN;
    if (r->slot == 32 || (tap->offset == 8 && r->slot == 25) ||
            (tap->offset >= 10 && r->slot >= 22))
        return tap->sample == 0xff8 ? 0 : BAD_SAMPLE_LEN;
    return 0;
}

static void sop_fixed(struct accu_result *result, unsigned profile)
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

    const bool compact = !profile || profile == SOP_COMPACT_REVERSE;
    const unsigned arms = compact ? ARRAY_COUNT(sop_fixed_compact[0]) : ARRAY_COUNT(sop_fixed_arms);
    const unsigned trials = compact ? ARRAY_COUNT(sop_fixed_compact) : ARRAY_COUNT(sop_fixed_trials);
    const unsigned span = 2 * arms;
    struct sbe_packet *const p = &PACKET;
    struct sop_precise_row *const rows = (void *)p->rows;
    *p = (struct sbe_packet){
        .magic = SOP_MAGIC, .version = 4, .profile = profile,
        .expected = compact ? SOP_FIXED_COMPACT_VISITS : SOP_FIXED_VISITS,
        .stride = sizeof(*rows), .period = SBE_REFRESH_PERIOD, .source = SOURCE,
        .destination = RESPONSE_DESTINATION, .offer_pc = (sbe_rsp_offer - sbe_rsp) * 4,
        .sample_pc = (sbe_rsp_slots - sbe_rsp) * 4, .end_pc = (sbe_rsp_end - sbe_rsp - 1) * 4,
        .code = (uintptr_t)CODE, .release_pc = (uintptr_t)CODE + (sbe_release_pc - sbe_cpu) * 4,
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
    p->initial_ri = *ri;
    if (idle_mi & (SWR_MI_SP | SWR_MI_VI) || !(p->initial_ri & REFRESH_ENABLE) ||
            !accu_rdp_entry_phase(&origin)) {
        p->errors = BAD_SETUP;
        goto finished;
    }
    install_rsp(p->dram_pc);
    sop_install_runway();

    bool installed_dense = false;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = sop_fixed_index(profile, p->expected, i);
        const unsigned group = cell / span, arm = cell / 2 % arms;
        const unsigned phase = group % SOP_PHASES;
        const unsigned trial = group / SOP_PHASES % trials;
        const unsigned treatment = compact ? sop_fixed_compact_trials[trial] : trial;
        const struct sop_fixed_arm *const plan = compact ? &sop_fixed_compact[trial][arm] : &sop_fixed_arms[arm];
        const bool dense = group >= SOP_PHASES * trials;
        if ((!i || dense != installed_dense) && !sop_fixed_install(dense)) {
            p->errors |= BAD_SETUP;
            break;
        }
        installed_dense = dense;
        struct sop_precise_row *const r = &rows[p->count++];
        *r = (struct sop_precise_row){.base = {
            .pad = sop_fixed_trials[treatment].pad, .slot = plan->slot, .tap = {
                .arm = plan->arm, .offset = sop_fixed_trials[treatment].offset,
                .bank = (cell ^ group ^ arm) & 1,
            },
        }};
        r->base.tap.errors = sop_fixed_observe(r, p, idle_mi, origin, phase, dense);
        p->errors |= r->base.tap.errors;
        if (r->base.tap.errors & (BAD_SETUP | BAD_STOP))
            break;
    }
    if (!p->errors) {
        for (unsigned i = 0; i < p->count; ++i) {
            struct sop_precise_row *const r = &rows[i];
            const unsigned group = sop_fixed_index(profile, p->expected, i) / span;
            const unsigned marker = span * group + (r->base.tap.bank ^ (group & 1));
            const struct sop_precise_row *const active = &rows[sop_fixed_index(profile, p->expected, marker)];
            const bool dense = group >= SOP_PHASES * trials;
            r->base.tap.errors |= sop_fixed_match(r, active, dense);
            r->base.tap.errors |= sop_fixed_cut(&r->base);
            p->errors |= r->base.tap.errors;
        }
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
    accu_exact_scored(result, p->errors, SWR_BAD_MARKER);
    const size_t bytes = sizeof(*p) + p->count * sizeof(*rows);
    const uint32_t footer[] = {idle_mi, origin};
    memcpy((uint8_t *)p + bytes, footer, sizeof footer);
    accu_probe_capture(SOP_ID, p, bytes + sizeof footer);
}
