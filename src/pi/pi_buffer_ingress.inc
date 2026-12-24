enum {
    PBI_SCOPE = 11, PBI_REVERSE = 12, PBI_MAGIC = 0x50424931, /* PBI1 */
    PBI_CLEAR = 0, PBI_BEFORE, PBI_FINE, PBI_FINE_PADS = 40, PBI_FINE_LEAD = 32,
    PBI_LATE = PBI_FINE + PBI_FINE_PADS, PBI_DECAY, PBI_SETTLED,
    PBI_HELD_CLEAR, PBI_HELD_BEFORE, PBI_HELD_LATE, PBI_HELD_DECAY, PBI_SLOTS,
    PBI_ARMS = 2, PBI_LANES = PDV_WINDOWS * PBI_ARMS,
    PBI_OFFER_LIMIT = PDT_OPEN + 1408,
};
static const uint8_t pbi_tails[] PDT_DATA = {8, 16, 32, 64, 96, 128};
static const uint8_t pbi_leads[PBI_SLOTS] PDT_DATA = {
    [PBI_CLEAR] = 0, [PBI_BEFORE] = 24, [PBI_LATE] = 60, [PBI_DECAY] = 72,
    [PBI_SETTLED] = 120, [PBI_HELD_CLEAR] = 0, [PBI_HELD_BEFORE] = 36,
    [PBI_HELD_LATE] = 60, [PBI_HELD_DECAY] = 72,
};
enum { PBI_ROWS = sizeof pbi_tails * PBI_SLOTS * PBI_LANES };

struct pbi_row {
    uint32_t bytes, pad, window, held;
    int32_t lead;
    uint32_t flags, payload_errors, guard_errors, victim_errors, data_hash;
    struct pdv_setting neutral, setup;
    uint32_t origin_before, vertical_before, origin_after, vertical_after;
    struct bracket edge;
    uint32_t stop, complete;
    struct pdt_bank_trace bank;
    struct bracket issue, observed;
    uint32_t beam_before, end_dram, end_cart, irq_pi, reg_errors, cause, eret, resume, compare_seen;
};
struct pbi_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    uint32_t origin, screen_hash;
    struct pbi_row rows[PBI_ROWS];
};

_Static_assert(sizeof(struct pbi_row) == 220 && offsetof(struct pbi_packet, rows) == 172 &&
               sizeof(struct pbi_packet) + 64 <= ACCU_probe_packet_BYTES &&
               PBI_FINE_PADS + 3 <= PSA_MAX_DELAY, "PBI1 packet and warmed launch sled");
_Static_assert((PFA_SOURCE % 512) + PDP_BUFFER == 512 && PFL_FAR == 0x4a0000,
               "PBI1 second buffer begins a new cart page at the disjoint VI origin");

static inline unsigned pbi_compensation(const struct pdt_fixture *f, unsigned tail)
{
    /* Skip one halfword cycle per absent pair of bytes. Count runs at
       half the VR4300 clock, so four RCP clocks span three Count ticks. */
    return (PDP_BUFFER - tail) / 2 * (2 + f->domain[1] + f->domain[3]) * 3 / 4;
}

static PDT_CODE void pbi_select(const struct pdt_fixture *f, struct pbi_row *r, unsigned cell)
{
    const unsigned plan = cell / PBI_LANES, slot = plan % PBI_SLOTS;
    const unsigned tail = pbi_tails[plan / PBI_SLOTS];
    const unsigned shift = slot == PBI_CLEAR || slot == PBI_HELD_CLEAR ? 0 : pbi_compensation(f, tail);
    const bool fine = slot >= PBI_FINE && slot < PBI_LATE;
    r->window = cell / PBI_ARMS % PDV_WINDOWS;
    r->held = slot >= PBI_HELD_CLEAR;
    r->bytes = PDP_BUFFER + ((cell & 1) ? tail : 0);
    /* Advance the Count gate by an even number of ticks to preserve the
       poll's exit cadence. The original two-cycle branch supplies the
       odd Count tick, and the fine sweep adds one CPU clock per step. */
    r->lead = (fine ? PBI_FINE_LEAD : pbi_leads[slot]) + (shift & ~1u);
    r->pad = fine ? 2 + slot - PBI_FINE + 2 * (shift & 1) : 2 * (shift & 1);
}

static PDT_CODE void pbi_measure(const struct pdt_fixture *f, struct pbi_row *r)
{
    struct pfa_row sample = {.window = r->window, .held = r->held, .lead = r->lead, .pad = r->pad};
    /* Short tails can launch over a half-line later. The fixed offer
       stays within the first two lines admitted by the original compare. */
    r->compare_seen = pfa_measure_length(f, &sample, PFL_FAR, r->bytes, PBI_OFFER_LIMIT, PIG_LINE + 2);
    const struct pdt_block *const b = &sample.first;

    r->flags = sample.flags;
    r->payload_errors = sample.payload_errors;
    r->guard_errors = sample.guard_errors;
    r->victim_errors = sample.victim_errors;
    r->data_hash = sample.data_hash;
    r->neutral = sample.neutral;
    r->setup = sample.setup;
    r->origin_before = sample.origin_before;
    r->vertical_before = sample.vertical_before;
    r->origin_after = sample.origin_after;
    r->vertical_after = sample.vertical_after;
    r->edge = sample.edge;
    r->stop = sample.stop;
    r->complete = sample.complete;
    r->bank = sample.bank;
    r->issue = b->issue;
    r->observed = r->held ? b->raw : (struct bracket){b->entry, b->entry};
    r->beam_before = b->beam_before;
    r->end_dram = b->end_dram;
    r->end_cart = b->end_cart;
    r->irq_pi = b->irq_pi;
    r->reg_errors = b->reg_errors;
    r->cause = r->held ? b->raw_cause : b->cause;
    r->eret = b->eret;
    r->resume = b->resume;
    if (!r->compare_seen || r->compare_seen - r->edge.lo > r->edge.hi - r->edge.lo ||
        r->compare_seen - r->edge.lo > 8)
        r->flags |= BAD_BEAM;
}

static inline const struct pbi_row *pbi_at(const struct pbi_packet *p, unsigned cell)
{
    return &p->rows[p->profile == PBI_REVERSE ? p->expected - 1 - cell : cell];
}

static inline struct pdt_band pbi_opening(const struct pbi_row *r)
{
    return pdt_subtract(r->issue, r->edge);
}

static inline struct pdt_band pbi_poll_opening(const struct pbi_row *r)
{
    return pdt_subtract(r->issue, (struct bracket){r->edge.lo, r->compare_seen});
}

static inline struct pdt_band pbi_duration(const struct pbi_row *r)
{
    return pdt_subtract(r->observed, r->issue);
}

static PDT_CODE void pbi_grade(struct accu_result *result, const struct pbi_packet *p)
{
    static const uint16_t quiet[sizeof pbi_tails] PDT_DATA = {1337, 1406, 1546, 1824, 2104, 2383};
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned cell = 0; cell < p->complete; ++cell) {
        const struct pbi_row *const r = pbi_at(p, cell);
        const unsigned group = cell / (PBI_SLOTS * PBI_LANES);
        const unsigned slot = cell / PBI_LANES % PBI_SLOTS;
        const unsigned lane = cell % PBI_LANES;
        const unsigned reference_slot = r->held ? PBI_HELD_CLEAR : PBI_CLEAR;
        const unsigned reference_cell = (group * PBI_SLOTS + reference_slot) * PBI_LANES + lane;
        const struct pbi_row *const reference = pbi_at(p, reference_cell);
        const int32_t skew = r->lead + (int32_t)(r->pad / 2);
        ACCU_TIMING_WINDOW(pbi_opening(r), (struct pdt_band){565 + skew, 581 + skew + (r->pad & 1)});
        if (!r->held)
            accu_timing_in_range(r->resume - r->eret, 2, 3);

        const struct pdt_band duration = pbi_duration(r);
        const int32_t nominal = lane & 1 ? quiet[group] : 1199;
        if (slot == reference_slot)
            ACCU_TIMING_WINDOW(duration, (struct pdt_band){nominal - 3, nominal + 3});
        const struct pdt_band cost = pfl_delta(duration, pbi_duration(reference));
        struct pdt_band limit = {-5, 5};

        /* The one-buffer controls and both compensated clear points
           retain the quiet interval. The two-buffer excess rises and
           decays at the separated gates. Keep the fine transition
           observations around the shared VI/RI aperture. */
        if (lane & 1) {
            const bool empty = r->window != 0;
            if (slot == PBI_LATE)
                limit = empty ? (struct pdt_band){21, 36} : (struct pdt_band){41, 55};
            else if (slot == PBI_DECAY)
                limit = empty ? (struct pdt_band){7, 25} : (struct pdt_band){28, 47};
            /* Use the vector plateau's gate here too. At +48 an empty
               window can still be before admission with either poll mode. */
            else if (slot == PBI_HELD_LATE)
                limit = empty ? (struct pdt_band){18, 39} : (struct pdt_band){38, 60};
            else if (slot == PBI_HELD_DECAY)
                limit = empty ? (struct pdt_band){3, 33} : (struct pdt_band){25, 53};
            else if (slot >= PBI_FINE + 34 && slot < PBI_LATE)
                limit = empty ? (struct pdt_band){29, 45} : (struct pdt_band){47, 66};
            else if (slot >= PBI_FINE + 13 && slot < PBI_FINE + 34)
                limit = empty ? (struct pdt_band){-5, 47} : (struct pdt_band){-5, 72};
        }
        ACCU_TIMING_WINDOW(cost, limit);

        /* Measure the compensation against the same slot on the full
           tail. Use the two like-positioned Count reads before Cause
           so the common compare-poll delay cancels from the contrast. */
        const unsigned full_cell = ((sizeof pbi_tails - 1) * PBI_SLOTS + slot) * PBI_LANES + lane;
        const struct pbi_row *const full = pbi_at(p, full_cell);
        const int32_t shift = slot == reference_slot ? 0 : pbi_compensation(&p->fixture, pbi_tails[group]);
        const struct pdt_band opening = pbi_poll_opening(r);
        ACCU_TIMING_WINDOW(pfl_delta(opening, pbi_poll_opening(full)), (struct pdt_band){shift, shift});

        /* A terminal first buffer offers at the same VI-relative time
           as each two-buffer trial, including its fine-sweep padding. */
        if (cell & 1) {
            const struct pbi_row *const control = pbi_at(p, cell - 1);
            ACCU_TIMING_WINDOW(pfl_delta(opening, pbi_poll_opening(control)), (struct pdt_band){0, 0});
        }
    }
    accu_timing_finish(result);
}

static PDT_CODE void pbi_run(struct accu_result *result, unsigned profile)
{
    extern const uint32_t pdt_compare_observe[];
    const uint32_t begin = TICKS_READ();
    struct pbi_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pbi_packet){.magic = PBI_MAGIC, .version = 3, .profile = profile,
        .expected = PBI_ROWS, .stride = sizeof(struct pbi_row), .origin = PFL_FAR};
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (!pdt_setup(&p->fixture) || p->fixture.source != PFA_SOURCE ||
        p->fixture.offer != PFA_OFFER || gate_bytes > PDV_GATE_BYTES || !pfa_install()) {
        p->flags = BAD_SETUP;
    } else {
        /* The store stays at PFL1's WR_LEN PC. After the early Count
           stamp, copy the pre-offer beam using registers so the worker
           issues no VI read during DMA. The frame and log stay warmed. */
        const uint32_t beam = 0x01004825; /* OR t1, t0, zero */
        accu_install_code((void *)pdt_pc(pdt_offer_beam_after), &beam, sizeof beam);
        /* Both ends of the tighter VI interval are Count reads just
           before Cause polls. Preserve the positive read in the compare
           branch delay slot, before the original absolute wait. */
        const uint32_t positive = (0x2bu << 26) | (20u << 21) | (10u << 16) | PDE_TAP_LO;
        accu_install_code((void *)pdt_pc(pdt_compare_observe), &positive, sizeof positive);
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);
        pdv_seed_screen(PFL_FAR);
        for (unsigned step = 0; step < p->expected; ++step) {
            if ((pi[REG_STATUS] & 15) || (*mi & MI_PI)) {
                p->flags |= BAD_LATE_IRQ;
                break;
            }
            struct pbi_row *const r = &p->rows[p->complete++];
            pbi_select(&p->fixture, r, profile == PBI_REVERSE ? p->expected - 1 - step : step);
            pbi_measure(&p->fixture, r);
            p->flags |= r->flags;
        }
        if (!pdv_check_screen(PFL_FAR, &p->screen_hash))
            p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pbi_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct pbi_packet, rows) + p->complete * sizeof(struct pbi_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PDV_ID, p, bytes);
}
