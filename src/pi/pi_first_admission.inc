enum {
    PFA_SCOPE = 7, PFA_REVERSE = 8, PFA_MAGIC = 0x50464131, /* PFA1 */
    PFA_CUTS = 2, PFA_CELLS = PDV_WINDOWS * PFA_CUTS,
    PFA_EARLIEST = -96,
    PFA_EARLY_ACTIVE = 3, PFA_DELAY_ACTIVE = 4, PFA_EARLY_EMPTY = 5,
    PFA_BEFORE = 7, PFA_SETTLED = 11, PFA_PRE_LATE = 12, PFA_LATE = 13,
    PFA_SOURCE = 0x1006c980, PFA_OFFER = 0x801d624c,
};
static const uint8_t pfa_prefixes[] PDT_DATA = {1, 21, 22, 23, 24, 32};
static const int8_t pfa_leads[] PDT_DATA = {
    PFA_EARLIEST, -84, -72, [PFA_EARLY_ACTIVE] = -60, [PFA_DELAY_ACTIVE] = -48,
    [PFA_EARLY_EMPTY] = -36, -24, [PFA_BEFORE] = -12,
    -6, 0, 12, [PFA_SETTLED] = 24, [PFA_PRE_LATE] = 36, [PFA_LATE] = 48, 60, 72, 84, 96,
};
static const struct { uint8_t buffers, pads; int8_t lead[PDV_WINDOWS]; } pfa_fine[] PDT_DATA = {
    {22, 12, {-8, -8}},
    {23, 25, {-61, -26}},
    {23, 29, {0, 8}},
    {24, 25, {-61, -34}},
    {21, 20, {36, 36}},
};
enum {
    PFA_COARSE = sizeof pfa_prefixes * sizeof pfa_leads,
    PFA_MAX_PLANS = 221,
};

struct pfa_row {
    uint32_t buffers, pad, window, held;
    int32_t lead;
    uint32_t flags, payload_errors, guard_errors, victim_errors, data_hash;
    struct pdv_setting neutral, setup;
    uint32_t origin_before, vertical_before, origin_after, vertical_after;
    struct bracket edge;
    uint32_t stop, complete;
    struct pdt_bank_trace bank;
    struct pdt_block first;
};

struct pfa_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    uint32_t origin, screen_hash;
    struct pfa_row rows[PFA_MAX_PLANS * PFA_CELLS];
};

_Static_assert(sizeof(struct pfa_row) == 296 && offsetof(struct pfa_packet, rows) == 172 &&
               sizeof(struct pfa_packet) + 64 <= ACCU_probe_packet_BYTES, "PFA1 wire layout");

extern const uint32_t pfa_pad_slot[];

static PDT_CODE bool pfa_install(void)
{
    if (!psa_install())
        return false;
    const uint32_t one = (*pdt_chunk_limit & 0xffff0000u) | 1u;
    accu_install_code((void *)pdt_pc(pdt_chunk_limit), &one, sizeof one);
    /* The first issue LUI executes in the sled-entry branch delay slot.
       Return to the second LUI so the insert costs exactly the NOPs plus
       two clocks. Both paths keep the Status separation before any
       observation (VR4300 UM ch. 16 and NEC Programming Guide §1.2). */
    const uint32_t return_pc = pdt_pc(psa_restart_return);
    const uint32_t back = 0x10000000u | (((pdt_pc(pdt_issue) - return_pc) >> 2) & 0xffff);
    accu_install_code((void *)return_pc, &back, sizeof back);
    return true;
}

static PDT_CODE bool pfa_select(struct pfa_row *r, unsigned cell)
{
    const unsigned plan = cell / PFA_CELLS;
    r->window = (cell / PFA_CUTS) % PDV_WINDOWS;
    r->held = !(cell & 1);
    if (plan < PFA_COARSE) {
        r->buffers = pfa_prefixes[plan / sizeof pfa_leads];
        r->lead = pfa_leads[plan % sizeof pfa_leads];
        r->pad = 0;
        return true;
    }
    /* Fix the compare gate while moving across each edge one CPU clock
       at a time, including the earlier 24-buffer and later 21-buffer cuts. */
    unsigned fine = plan - PFA_COARSE;
    for (unsigned i = 0; i < sizeof pfa_fine / sizeof pfa_fine[0]; ++i) {
        if (fine < pfa_fine[i].pads) {
            r->buffers = pfa_fine[i].buffers;
            r->lead = pfa_fine[i].lead[r->window];
            r->pad = 2 + fine;
            return r->pad <= PSA_MAX_DELAY;
        }
        fine -= pfa_fine[i].pads;
    }
    return false;
}

static PDT_CODE uint32_t pfa_measure_length(const struct pdt_fixture *f, struct pfa_row *r, uint32_t origin,
                                           unsigned bytes, uint32_t latest, unsigned last_beam)
{
    struct pdv_row sample = {.window = r->window, .train.mode = r->held ? PDT_HELD : PDT_WARM};
    if (!pdv_window_at(&sample, true, origin)) {
        r->flags = BAD_SETUP;
        return 0;
    }

    /* Use the PSA1 worker and source. Only the first length and the
       warmed instructions between the line-208 VI gate and offer change.
       The one-transfer stop is reached after observation and ACK. */
    const uint32_t opening = *pdt_compare_open + r->lead;
    const uint32_t slot = pdt_pc(pfa_pad_slot);
    const uint32_t sled = pdt_pc(psa_restart_return);
    const uint32_t branch = r->pad ? 0x10000000u | (((sled - slot - 4) / 4 - (r->pad - 2)) & 0xffff) : 0;
    accu_install_code((void *)pdt_pc(pdt_open_wait), &opening, sizeof opening);
    accu_install_code((void *)slot, &branch, sizeof branch);

    const unsigned lengths[PDT_CHUNKS] = {bytes};
    vi[3] = PIG_LINE;
    vi[4] = 0;
    sync_bus();
    pdt_measure_train(f, &sample.train, 1, lengths, true, &r->bank,
                      PDT_OPEN + PFA_EARLIEST, latest, last_beam);
    vi[3] = f->vi[3];
    vi[4] = 0;
    sync_bus();

    r->neutral = sample.neutral;
    r->setup = sample.setup;
    r->origin_before = sample.origin_before;
    r->vertical_before = sample.vertical_before;
    r->origin_after = vi[1];
    r->vertical_after = vi[10];
    r->edge = sample.train.time.edge;
    r->stop = sample.train.time.stop;
    r->complete = sample.train.time.complete;
    r->first = sample.train.time.blocks[0];
    r->flags = sample.train.flags;
    r->payload_errors = sample.train.payload_errors;
    r->guard_errors = sample.train.guard_errors;
    r->victim_errors = sample.train.victim_errors;
    r->data_hash = sample.train.data_hash;
    if (r->edge.hi - r->edge.lo > 16 || r->first.issue.hi - r->first.issue.lo > 4)
        r->flags |= BAD_BEAM;
    if (r->origin_after != r->origin_before || r->vertical_after != r->vertical_before)
        r->flags |= BAD_SETUP;
    return sample.train.time.tap.lo;
}

static inline void pfa_measure(const struct pdt_fixture *f, struct pfa_row *r, uint32_t origin)
{
    pfa_measure_length(f, r, origin, r->buffers * PDP_BUFFER, PDT_OPEN + 192, PIG_LINE);
}

static inline const struct pfa_row *pfa_at(const struct pfa_packet *p, unsigned plan,
                                           unsigned window, bool held)
{
    const unsigned cell = plan * PFA_CELLS + window * PFA_CUTS + !held;
    return &p->rows[p->profile == PFA_REVERSE ? p->expected - 1 - cell : cell];
}

static inline struct pdt_band pfa_opening(const struct pfa_row *r)
{
    return pdt_subtract(r->first.issue, r->edge);
}

static inline struct pdt_band pfa_duration(const struct pfa_row *r)
{
    return pdt_arrival(&r->first, r->held);
}

static inline void pfa_grade_observation(const struct pfa_row *r)
{
    const int32_t skew = r->lead + (int32_t)(r->pad / 2);
    /* Count is half the CPU rate (VR4300 UM §6.3.3). The compare
       read encloses the VI edge and the Count pair encloses WR_LEN.
       The odd padding endpoint can fall in the next Count tick. */
    ACCU_TIMING_WINDOW(pfa_opening(r), (struct pdt_band){565 + skew, 581 + skew + (r->pad & 1)});
}

static inline void pfa_grade_delivery(const struct pfa_row *r)
{
    if (!r->held)
        accu_timing_in_range(r->first.resume - r->first.eret, 2, 3);

    /* Retain transition cuts within the held-prefix sanity band.
       Separate observed outcomes at the calibrated plateau cuts. */
    const int32_t nominal = 1139 * (int32_t)r->buffers;
    ACCU_TIMING_WINDOW(pfa_duration(r), (struct pdt_band){nominal + 20, nominal + 250});
}

static PDT_CODE void pfa_grade_endpoints(const struct pfa_packet *p)
{
    static const uint16_t settled[PDV_WINDOWS][sizeof pfa_prefixes] PDT_DATA = {
        {1199, 24008, 25192, 26319, 27443, 36564},
        {1199, 23978, 25162, 26286, 27410, 36519},
    };
    for (unsigned n = 0; n < sizeof pfa_prefixes; ++n)
        for (unsigned window = 0; window < PDV_WINDOWS; ++window)
            for (unsigned held = 0; held < PFA_CUTS; ++held) {
                const unsigned base = n * sizeof pfa_leads;
                const struct pfa_row *const before = pfa_at(p, base + PFA_BEFORE, window, held);
                const struct pfa_row *const quiet = pfa_at(p, base + PFA_SETTLED, window, held);
                const struct pfa_row *const pre_late = pfa_at(p, base + PFA_PRE_LATE, window, held);
                const struct pfa_row *const delayed = pfa_at(p, base + PFA_LATE, window, held);
                const unsigned quiet_gate = window ? PFA_EARLY_EMPTY : PFA_EARLY_ACTIVE;
                const unsigned delay_gate = window ? PFA_BEFORE : PFA_DELAY_ACTIVE;
                const struct pdt_band initial = pfa_duration(pfa_at(p, base + quiet_gate, window, held));
                const struct pdt_band first_delay = pfa_duration(pfa_at(p, base + delay_gate, window, held));
                const struct pdt_band early = pfa_duration(before), steady = pfa_duration(quiet);
                const struct pdt_band pre = pfa_duration(pre_late), late = pfa_duration(delayed);
                const int32_t nominal = settled[window][n];
                ACCU_TIMING_WINDOW(steady, (struct pdt_band){nominal - 4, nominal + 4});
                ACCU_TIMING_WINDOW(pre, (struct pdt_band){nominal - 4, nominal + 4});

                /* At the nominal crossing +24 is clear. A 22-buffer
                   prefix stays flat and a 23-buffer prefix loses time
                   at -12 in both the held and vector cuts. */
                struct pdt_band cost = {-5, 5};
                if (pfa_prefixes[n] >= 23)
                    cost = window ? (struct pdt_band){20, 42} : (struct pdt_band){10, 27};
                accu_timing_overlaps(early.lo - steady.hi, early.hi - steady.lo, cost.lo, cost.hi);

                /* The original-console scout found different onset gates
                   for active and empty V. Drive the early clear and delayed
                   outcomes independently, away from the fine-sweep edge. */
                accu_timing_overlaps(initial.lo - steady.hi, initial.hi - steady.lo, -8, 8);
                if (pfa_prefixes[n] >= 23 && !window)
                    cost = (struct pdt_band){44, 69};
                accu_timing_overlaps(first_delay.lo - initial.hi, first_delay.hi - initial.lo, cost.lo, cost.hi);

                /* The later opening produces a separate delay even at
                   21 buffers. The one-buffer control clears both edges. */
                cost = (struct pdt_band){-5, 5};
                if (pfa_prefixes[n] >= 21)
                    cost = window ? (struct pdt_band){27, 53} : (struct pdt_band){51, 78};
                accu_timing_overlaps(late.lo - pre.hi, late.hi - pre.lo, cost.lo, cost.hi);
            }
}

static PDT_CODE void pfa_grade(struct accu_result *result, const struct pfa_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; ++i) {
        /* The getter reverses physical row order. Check each lane's
           programmed padding against its two-cycle opening. */
        const struct pfa_row *const r = pfa_at(p, i / PFA_CELLS,
                                              i / PFA_CUTS % PDV_WINDOWS, !(i & 1));
        pfa_grade_observation(r);
        const struct pdt_band opening = pfa_opening(r);
        if (r->pad) {
            const struct pfa_row *const first = pfa_at(p, i / PFA_CELLS - (r->pad - 2), r->window, r->held);
            const struct pdt_band base = pfa_opening(first);
            const int32_t shift = (int32_t)(r->pad - 2) / 2;
            accu_timing_overlaps(opening.lo - base.hi, opening.hi - base.lo, shift - 2, shift + 3);
        }
        pfa_grade_delivery(r);
    }
    pfa_grade_endpoints(p);
    accu_timing_finish(result);
}

static PDT_CODE void pfa_run(struct accu_result *result, unsigned profile)
{
    const uint32_t begin = TICKS_READ();
    struct pfa_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    unsigned plans = PFA_COARSE;
    for (unsigned i = 0; i < sizeof pfa_fine / sizeof pfa_fine[0]; ++i)
        plans += pfa_fine[i].pads;
    *p = (struct pfa_packet){.magic = PFA_MAGIC, .version = 3, .profile = profile,
        .expected = plans * PFA_CELLS, .stride = sizeof(struct pfa_row), .origin = PSA_ORIGIN};
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (plans > PFA_MAX_PLANS || !pdt_setup(&p->fixture) ||
        p->fixture.source != PFA_SOURCE || p->fixture.offer != PFA_OFFER ||
        gate_bytes > PDV_GATE_BYTES || !pfa_install()) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);
        pdv_seed_screen(PSA_ORIGIN);
        for (unsigned step = 0; step < p->expected; ++step) {
            if ((pi[REG_STATUS] & 15) || (*mi & MI_PI)) {
                p->flags |= BAD_LATE_IRQ;
                break;
            }
            struct pfa_row *const r = &p->rows[p->complete++];
            if (!pfa_select(r, profile == PFA_REVERSE ? p->expected - 1 - step : step)) {
                p->flags |= BAD_SETUP;
                break;
            }
            pfa_measure(&p->fixture, r, PSA_ORIGIN);
            p->flags |= r->flags;
        }
        if (!pdv_check_screen(PSA_ORIGIN, &p->screen_hash))
            p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pfa_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct pfa_packet, rows) + p->complete * sizeof(struct pfa_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PDV_ID, p, bytes);
}
