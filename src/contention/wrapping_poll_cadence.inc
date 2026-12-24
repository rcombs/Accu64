enum { CADENCE_DMA, CADENCE_HALT, CADENCE_RUN, CADENCE_STATES };
enum {
    CADENCE_SLOTS = SPACING_ARMS * SPACING_PHASES,
    CADENCE_VISITS = CADENCE_STATES * (1 + 2 * CADENCE_SLOTS),
    CADENCE_PARK_FIRST = 80, CADENCE_PARK_SECOND = 123070, CADENCE_END_OFFSET = 0x2a0,
};

#define CADENCE_CODE __attribute__((noipa, section(".text.accu64.after_timing.wrapping_cadence")))

struct cadence_end {
    uint32_t status, mi, heartbeat, mem, dram;
};

struct cadence_row {
    struct spacing_row sample;
    uint32_t state, errors, timing;
    struct cadence_end end[2];
};

struct cadence_packet {
    uint32_t magic, version, order, count, errors;
    struct dma_pair_geometry geometry;
    uint32_t origin;
    struct cadence_row rows[CADENCE_VISITS];
};

_Static_assert(sizeof(struct cadence_packet) <= ACCU_probe_packet_BYTES &&
               sizeof(struct cadence_row) == 412 && offsetof(struct cadence_packet, rows) == 40,
               "WPC1 packet layout");
_Static_assert(SPACING_LIVE_OFFSET + sizeof(struct spacing_live) <= CADENCE_END_OFFSET &&
               CADENCE_END_OFFSET + sizeof(((struct cadence_row *)0)->end) <= ACCU_cache_probe_code_BYTES,
               "Parked witnesses fit beside the warmed gap work");

/* The running arm increments only local DMEM. The saved WPP DMA fixture
 * owns the overwritten IMEM, DMEM and GPR 7 through its normal cleanup. */
static CADENCE_CODE void cadence_park_stage(void)
{
    volatile uint32_t *const imem = (void *)0xa4001000;
    imem[RSP_GFX_ENTRY / 4] = 0x34070000; /* ori $7,$0,0 */
    imem[RSP_GFX_ENTRY / 4 + 1] = 0x24e70001; /* addiu $7,$7,1 */
    imem[RSP_GFX_ENTRY / 4 + 2] = 0x08000000 | ((RSP_GFX_ENTRY + 4) / 4);
    imem[RSP_GFX_ENTRY / 4 + 3] = 0xac070000 | RSP_GFX_OBSERVATION; /* sw $7,obs($0) */
    dma_barrier();
}

static CADENCE_CODE void cadence_halted_open(void)
{
    volatile uint32_t *const dmem = (void *)0xa4000000;
    dmem[RSP_GFX_OBSERVATION / 4] = 0;
    *sp_pc = RSP_GFX_ENTRY;
    dma_barrier();
    /* The launch command differs from the normal helper only in HALT. */
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SIG0 |
                 SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    dma_barrier();
}

static CADENCE_CODE unsigned cadence_parked(struct pressure_visit *v, struct spacing_live *live,
                                           bool halted, struct cadence_end *ends)
{
    const uint32_t mem = sp_regs[0], dram = sp_regs[1], dp = dpc[DPC_CURRENT];
    if (!pair_phase(&v->phase))
        return 16u;
    const uint32_t start = TICKS_READ();
    if (halted)
        cadence_halted_open();
    else
        accu_rsp_yield_start(RSP_GFX_ENTRY, false);
    v->trial.release_hi = TICKS_READ() - start;

    /* Replay the same two deadlines from the RI-bracketed release.
     * The parked state has no admission event, so Count schedules its
     * second entry in the active arm's measured opening region. All MMIO
     * witnesses are outside the unchanged no-logging WPP2 gap loops. */
    for (unsigned leg = 0; leg < 2; ++leg) {
        const unsigned enter = leg ? CADENCE_PARK_SECOND : CADENCE_PARK_FIRST;
        while (TICKS_READ() - start < enter) {}
        pair_observe_gap(v, live, start, leg);
        ends[leg].status = *sp_status;
        ends[leg].mi = *mi_interrupt;
        ends[leg].heartbeat = accu_rsp_yield_segments();
        ends[leg].mem = sp_regs[0];
        ends[leg].dram = sp_regs[1];
    }
    v->phase.release = start;
    v->phase.vi_end = vi[4];
    v->phase.ri_end = *(volatile uint32_t *)0xa4700010;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    dma_barrier();

    const uint32_t want = SP_STATUS_INTERRUPT_ON_BREAK | (halted ? SP_STATUS_HALTED : 0);
    unsigned errors = 0;
    for (unsigned leg = 0; leg < 2; ++leg) {
        const struct cadence_end *e = &ends[leg];
        if ((e->status & 0x3ffu) != want || (e->mi & (MI_SP | MI_DP)) || e->mem != mem || e->dram != dram)
            errors |= 1u;
    }
    if ((halted ? ends[0].heartbeat || ends[1].heartbeat :
                  !ends[0].heartbeat || ends[1].heartbeat <= ends[0].heartbeat) ||
        dpc[DPC_CURRENT] != dp || (dpc[DPC_STATUS] & DPC_BUSY))
        errors |= 1u;
    if (v->phase.vi_current != v->phase.vi_end || !(v->phase.ri_end & PRESSURE_ENABLE))
        errors |= 2u;
    return errors;
}

static CADENCE_CODE bool cadence_visit(struct cadence_row *r, struct dma_pair_admission_capture *capture,
                                      uint32_t origin, unsigned group, unsigned slot, unsigned state)
{
    struct pressure_visit *v = (void *)(ACCU_SCRATCH(cache_probe_code) + PRESSURE_VISIT_OFFSET);
    struct spacing_live *live = (void *)(ACCU_SCRATCH(cache_probe_code) + SPACING_LIVE_OFFSET);
    struct cadence_end *ends = (void *)(ACCU_SCRATCH(cache_probe_code) + CADENCE_END_OFFSET);
    struct dma_pair_admission_trial *t = &capture->visits[0][1];
    const unsigned arm = slot / SPACING_PHASES, phase = slot % SPACING_PHASES;
    const struct spacing_arm *config = &spacing_arms[arm];
    memset(v, 0, sizeof *v);
    memset(t, 0, sizeof *t);
    memset(r, 0, sizeof *r);
    v->round = group;
    v->arm = SPACING_FIRST + arm;
    r->state = state;
    r->sample.phase = phase;
    r->sample.nops = config->nops;
    *live = (struct spacing_live){.origin = origin, .phase = phase};
    if (state != CADENCE_DMA) {
        memset(ends, 0, sizeof r->end);
        cadence_park_stage();
    }
    install_spacing(config);
    pair_spacing_gap(&v->gaps[0], TICKS_READ(), 512, live, 0);
    pair_spacing_gap(&v->gaps[1], TICKS_READ(), 512, live, 1);
    memset(v->gaps, 0, sizeof v->gaps);
    memset(live->stamps, 0, sizeof live->stamps);

    bool complete = true;
    if (state == CADENCE_DMA) {
        complete = pair_spacing_run(&capture->geometry, t, v, live);
        v->trial = *t;
        r->errors = spacing_visit_errors(v);
    } else {
        r->errors = cadence_parked(v, live, state == CADENCE_HALT, ends);
        memcpy(r->end, ends, sizeof r->end);
    }
    r->sample.visit = *v;
    memcpy(r->sample.stamps, live->stamps, sizeof r->sample.stamps);
    for (unsigned leg = 0; leg < 2; ++leg) {
        const uint32_t age = live->stamps[leg].open - v->phase.release;
        if (!spacing_gap_valid(&r->sample, leg, origin) ||
            (group && (leg ? age < 122850 || age > 123750 : age > 640)))
            r->errors |= 32u;
    }
    return complete && !(r->errors & 16u);
}

static CADENCE_CODE void cadence_grade(struct accu_result *result, struct cadence_row *r)
{
    /* Calibrated quiet recurrence, in thousandths of Count per slot.
     * The first access skips the sled. Its entry and the recurrence's
     * phase transient are one additive allowance per gap. */
    static const struct {
        uint32_t period, first_lo, first_hi;
    } quiet[] = {
        [SPACING_BACK] = {36000, 8000, 38000},
        [SPACING_NEAR] = {36000, 8000, 38000},
        [SPACING_AHEAD] = {36750, 18000, 53000},
        [SPACING_SLOW] = {67500, 6000, 31000},
        {30750, 8500, 11750},
        {25000, 4000, 4000},
    };
    _Static_assert(sizeof quiet / sizeof *quiet == SPACING_ARMS, "All cadence arms are scored");
    const unsigned arm = r->sample.visit.arm - SPACING_FIRST;
    for (unsigned leg = 0; leg < 2; ++leg) {
        const struct spacing_stamps *s = &r->sample.stamps[leg];
        const uint32_t count = r->sample.visit.gaps[leg].slots;
        const uint32_t duration = s->stop - s->open;
        const uint32_t nominal = (count - 1) * quiet[arm].period;
        uint32_t lo = nominal + quiet[arm].first_lo;
        uint32_t hi = nominal + quiet[arm].first_hi;
        if (r->state == CADENCE_DMA && spacing_arms[arm].port == SPACING_SP) {
            /* DMA can change return cost throughout the train. Allow
             * 0.20..0.65 additional Count per iteration past the
             * quiet recurrence and its one-time opening allowance. */
            lo += 200 * count;
            hi += 650 * count;
        }

        /* Outward rounding accounts for the Count stamp quantum. The
         * resident path is exactly 4 + 25*(count-1) Count. */
        lo /= 1000;
        hi = (hi + 999) / 1000;
        if (duration < lo || duration > hi)
            r->timing |= 1u << leg;
        accu_timing_check(result, duration, lo, hi);
    }
}

/* Stay on the same launch RI age for each reciprocal triplet. The
 * compact row includes the same controls at one opening phase. */
static CADENCE_CODE void dma_pair_cadence(struct accu_result *result,
                                         struct dma_pair_admission_capture *capture, unsigned order)
{
    const unsigned near = SPACING_NEAR * SPACING_PHASES;
    const bool compact = order == CADENCE_DEFAULT;
    const unsigned groups = compact ? 1 : 2;
    struct cadence_packet *p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, offsetof(struct cadence_packet, rows));
    p->magic = 0x57504331; /* WPC1 */
    p->version = 2;
    p->order = order - CADENCE_FORWARD + 1;
    p->geometry = capture->geometry;
    if ((si_regs[6] & 3u) || (*(volatile uint32_t *)0xa4600010 & 3u) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->errors = 16u;
        goto done;
    }

    if (!compact)
        for (unsigned state = 0; state < CADENCE_STATES; ++state) {
            struct cadence_row *r = &p->rows[p->count++];
            bool complete = cadence_visit(r, capture, p->origin, 0, near, state);
            p->errors |= r->errors;
            if (!complete)
                goto done;
        }
    for (unsigned group = 1; group <= groups; ++group) {
        const bool reverse = (order == CADENCE_REVERSE) ^ (group == 2);
        const unsigned width = compact ? 3 : CADENCE_SLOTS;
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned i = 0; i < width; ++i) {
            const unsigned slot = compact ? (i ? (SPACING_SLOW + i) * SPACING_PHASES + 2 : near + 2) :
                                  reverse ? width - 1 - i : i;
            const unsigned states = compact && i ? 1 : CADENCE_STATES;
            if (!compact) {
                lo = 0;
                hi = UINT32_MAX;
            }
            for (unsigned j = 0; j < states; ++j) {
                const unsigned state = states == 1 ? CADENCE_HALT :
                                       reverse ? CADENCE_STATES - 1 - j : j;
                struct cadence_row *r = &p->rows[p->count++];
                bool complete = cadence_visit(r, capture, p->origin, group, slot, state);
                p->errors |= r->errors;
                if (!complete)
                    goto done;
                const struct pressure_phase *phase = &r->sample.visit.phase;
                const uint32_t lower = phase->release - phase->ri_upper;
                const uint32_t upper = phase->release + r->sample.visit.trial.release_hi - phase->ri_lower;
                if (lower > lo)
                    lo = lower;
                if (upper < hi)
                    hi = upper;
            }
            if (lo > hi)
                p->errors |= 8u;
        }
    }
done:
    accu_exact(result, p->errors, 0);
    if (result->kind == ACCU_EQUAL)
        for (unsigned i = 0; i < p->count; ++i)
            cadence_grade(result, &p->rows[i]);
    accu_probe_capture(compact ? DMA_PAIR_CADENCE_ID : DMA_PAIR_ADMISSION_SHORT_ID, p,
                       offsetof(struct cadence_packet, rows) + p->count * sizeof p->rows[0]);
}

#undef CADENCE_CODE
