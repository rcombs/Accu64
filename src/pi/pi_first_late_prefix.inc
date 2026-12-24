enum {
    PFL_SCOPE = 9, PFL_REVERSE = 10, PFL_MAGIC = 0x50464c31, /* PFL1 */
    PFL_FAR = PSA_ORIGIN + 0x300000,
    PFL_CLEAR = 2, PFL_DELAYED = 3, PFL_DECAY = 4, PFL_TAIL = 6,
    PFL_COARSE_CELLS = PFA_CELLS * PDV_ORIGINS,
    PFL_FINE_LEAD = 36, PFL_FINE_PADS = 28,
};
static const uint8_t pfl_prefixes[] PDT_DATA = {1, 2, 3, 9, 10, 11, 21};
static const uint8_t pfl_leads[] PDT_DATA = {
    0, 24, [PFL_CLEAR] = 36, [PFL_DELAYED] = 48, [PFL_DECAY] = 60, 72, [PFL_TAIL] = 96,
};
static const uint8_t pfl_fine_prefixes[] PDT_DATA = {2, 10, 21};
enum {
    PFL_COARSE_ROWS = sizeof pfl_prefixes * sizeof pfl_leads * PFL_COARSE_CELLS,
    PFL_ROWS = PFL_COARSE_ROWS + sizeof pfl_fine_prefixes * PFL_FINE_PADS * PFA_CELLS,
};

_Static_assert(PFL_ROWS <= PFA_MAX_PLANS * PFA_CELLS && PFL_FINE_PADS + 1 <= PSA_MAX_DELAY,
               "PFL1 rows and padding fit PFA1 storage and warmed sled");
_Static_assert(PFL_FAR >= ACCU_EXPANSION_FIXTURE_BASE &&
               PFL_FAR + PDV_SCREEN_BYTES <= ACCU_EXPANSION_FIXTURE_END &&
               (PFL_FAR & 0xfffff) == (PSA_ORIGIN & 0xfffff) && (PFL_FAR >> 20) != (PDT_DEST >> 20),
               "Disjoint VI origin retains the low address bits");

static PDT_CODE uint32_t pfl_select(struct pfa_row *r, unsigned cell)
{
    r->window = (cell / PFA_CUTS) % PDV_WINDOWS;
    r->held = !(cell & 1);
    if (cell < PFL_COARSE_ROWS) {
        const unsigned plan = cell / PFL_COARSE_CELLS;
        r->buffers = pfl_prefixes[plan / sizeof pfl_leads];
        r->lead = pfl_leads[plan % sizeof pfl_leads];
        return cell & PFA_CELLS ? PFL_FAR : PSA_ORIGIN;
    }

    /* Step the original near-origin crossing one CPU clock at a time.
       The full matrix retains both origins at its coarse endpoints. */
    const unsigned step = (cell - PFL_COARSE_ROWS) / PFA_CELLS;
    r->buffers = pfl_fine_prefixes[step / PFL_FINE_PADS];
    r->lead = PFL_FINE_LEAD;
    r->pad = 2 + step % PFL_FINE_PADS;
    return PSA_ORIGIN;
}

static inline const struct pfa_row *pfl_at(const struct pfa_packet *p, unsigned cell)
{
    return &p->rows[p->profile == PFL_REVERSE ? p->expected - 1 - cell : cell];
}

static inline struct pdt_band pfl_delta(struct pdt_band later, struct pdt_band earlier)
{
    return (struct pdt_band){later.lo - earlier.hi, later.hi - earlier.lo};
}

static inline struct pdt_band pfl_excess(const struct pfa_row *r, const struct pfa_row *clear)
{
    return pfl_delta(pfa_duration(r), pfa_duration(clear));
}

static PDT_CODE void pfl_grade_endpoints(const struct pfa_packet *p)
{
    /* Quiet near-origin active V adds a length-dependent cost of its
       own. Choose the clear band by placement and window before
       subtracting that particular row from a delayed visit. */
    static const uint16_t quiet[2][sizeof pfl_prefixes] PDT_DATA = {
        {1199, 2383, 3506, 10308, 11493, 12616, 23978},
        {1199, 2383, 3510, 10319, 11507, 12631, 24008},
    };
    const unsigned series = sizeof pfl_leads * PFL_COARSE_CELLS;
    for (unsigned n = 0; n < sizeof pfl_prefixes; ++n)
        for (unsigned lane = 0; lane < PFL_COARSE_CELLS; ++lane) {
            const unsigned base = n * series + lane;
            const struct pfa_row *const clear = pfl_at(p, base + PFL_CLEAR * PFL_COARSE_CELLS);
            const bool near = lane < PFA_CELLS, active = !clear->window;
            const int32_t nominal = quiet[near && active][n];
            for (unsigned step = 0; step <= PFL_CLEAR; ++step) {
                const struct pfa_row *const r = pfl_at(p, base + step * PFL_COARSE_CELLS);
                ACCU_TIMING_WINDOW(pfa_duration(r), (struct pdt_band){nominal - 4, nominal + 4});
            }
            for (unsigned step = PFL_DELAYED; step < sizeof pfl_leads; ++step) {
                const struct pfa_row *const r = pfl_at(p, base + step * PFL_COARSE_CELLS);
                const int32_t skew = r->lead - clear->lead;
                const struct pdt_band opening = pfl_delta(pfa_opening(r), pfa_opening(clear));
                ACCU_TIMING_WINDOW(opening, (struct pdt_band){skew - 3, skew + 3});
                const struct pdt_band excess = pfl_excess(r, clear);
                struct pdt_band band = {-6, 6};
                if (n) {
                    /* The late edge affects buffer two on either
                       placement. The later gates follow its release. */
                    if (step == PFL_DELAYED)
                        band = active ? (struct pdt_band){52, 78} : (struct pdt_band){29, 52};
                    else if (step == PFL_DECAY)
                        band = active ? (near ? (struct pdt_band){43, 65} : (struct pdt_band){38, 56})
                                      : (struct pdt_band){19, 35};
                    else if (step == PFL_TAIL)
                        band = active ? (near ? (struct pdt_band){11, 27} : (struct pdt_band){5, 20}) : band;
                    else
                        band = active ? (struct pdt_band){30, 54} : (struct pdt_band){7, 23};
                }
                ACCU_TIMING_WINDOW(excess, band);

                /* Subtract the shorter prefix's excess at the same two
                   launch gates. The first jump belongs to buffer two.
                   At +48 and +60, the cuts either side of buffers three,
                   ten and eleven bound any further increment. */
                if (step <= PFL_DECAY && n && pfl_prefixes[n] == pfl_prefixes[n - 1] + 1) {
                    const struct pfa_row *const short_clear =
                        pfl_at(p, base - series + PFL_CLEAR * PFL_COARSE_CELLS);
                    const struct pfa_row *const short_late = pfl_at(p, base - series + step * PFL_COARSE_CELLS);
                    ACCU_TIMING_WINDOW(pfl_delta(pfa_opening(clear), pfa_opening(short_clear)),
                                       (struct pdt_band){0, 0});
                    ACCU_TIMING_WINDOW(pfl_delta(pfa_opening(r), pfa_opening(short_late)),
                                       (struct pdt_band){0, 0});
                    const struct pdt_band increment = pfl_delta(excess, pfl_excess(short_late, short_clear));
                    ACCU_TIMING_WINDOW(increment, n == 1 ? band : (struct pdt_band){-11, 11});
                }
                if (step == PFL_DELAYED && near && (n == 1 || pfl_prefixes[n] == 21)) {
                    const struct pfa_row *const far_clear =
                        pfl_at(p, base + PFL_CLEAR * PFL_COARSE_CELLS + PFA_CELLS);
                    const struct pfa_row *const far_late =
                        pfl_at(p, base + PFL_DELAYED * PFL_COARSE_CELLS + PFA_CELLS);
                    ACCU_TIMING_WINDOW(pfl_delta(pfa_opening(clear), pfa_opening(far_clear)),
                                       (struct pdt_band){0, 0});
                    ACCU_TIMING_WINDOW(pfl_delta(pfa_opening(r), pfa_opening(far_late)),
                                       (struct pdt_band){0, 0});
                    ACCU_TIMING_WINDOW(pfl_delta(excess, pfl_excess(far_late, far_clear)),
                                       (struct pdt_band){-12, 12});
                }
            }
        }
}

static PDT_CODE void pfl_grade(struct accu_result *result, const struct pfa_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pfa_row *const r = pfl_at(p, i);
        pfa_grade_observation(r);
        pfa_grade_delivery(r);
        if (r->pad) {
            const struct pfa_row *const first = pfl_at(p, i - (r->pad - 2) * PFA_CELLS);
            const struct pdt_band shift = pfl_delta(pfa_opening(r), pfa_opening(first));
            const int32_t ticks = (int32_t)(r->pad - 2) / 2;
            ACCU_TIMING_WINDOW(shift, (struct pdt_band){ticks - 2, ticks + 3});
            if (r->pad == PFL_FINE_PADS + 1) {
                const struct pdt_band excess = pfl_excess(r, first);
                ACCU_TIMING_WINDOW(excess, r->window ? (struct pdt_band){25, 52} : (struct pdt_band){50, 77});
            }
        }
    }
    pfl_grade_endpoints(p);
    accu_timing_finish(result);
}

static PDT_CODE void pfl_run(struct accu_result *result, unsigned profile)
{
    const uint32_t begin = TICKS_READ();
    struct pfa_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pfa_packet){.magic = PFL_MAGIC, .version = 1, .profile = profile,
        .expected = PFL_ROWS, .stride = sizeof(struct pfa_row), .origin = PSA_ORIGIN};
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (!pdt_setup(&p->fixture) || p->fixture.source != PFA_SOURCE ||
        p->fixture.offer != PFA_OFFER || gate_bytes > PDV_GATE_BYTES || !pfa_install()) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);
        pdv_seed_screen(PSA_ORIGIN);
        pdv_seed_screen(PFL_FAR);
        for (unsigned step = 0; step < p->expected; ++step) {
            if ((pi[REG_STATUS] & 15) || (*mi & MI_PI)) {
                p->flags |= BAD_LATE_IRQ;
                break;
            }
            struct pfa_row *const r = &p->rows[p->complete++];
            const uint32_t origin = pfl_select(r, profile == PFL_REVERSE ? p->expected - 1 - step : step);
            pfa_measure(&p->fixture, r, origin);
            p->flags |= r->flags;
        }
        uint32_t far_hash;
        const bool near_intact = pdv_check_screen(PSA_ORIGIN, &p->screen_hash);
        const bool far_intact = pdv_check_screen(PFL_FAR, &far_hash);
        if (!near_intact || !far_intact || far_hash != p->screen_hash)
            p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pfl_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct pfa_packet, rows) + p->complete * sizeof(struct pfa_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PDV_ID, p, bytes);
}
