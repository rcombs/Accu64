enum {
    PDP_SCOPE = 2, PDP_MAGIC = 0x50445031, /* PDP1 */
    PDP_BUFFER = 128, PDP_PREFIXES = 4096 / PDP_BUFFER,
};
static const uint8_t pdp_empty[] PDT_DATA = {16, 24, 32};
enum { PDP_CELLS = PDV_ORIGINS * (PDP_PREFIXES + sizeof pdp_empty), PDP_TRAINS = PDV_VISITS * PDP_CELLS };

struct pdp_row {
    struct pdv_row base;
    struct pdt_bank_trace bank;
    uint32_t prefix;
};
struct pdp_packet {
    uint32_t magic, version, full, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    uint32_t origins[PDV_ORIGINS], screen_hash[PDV_ORIGINS];
    uint32_t matched[PDV_VISITS][PDV_WINDOWS];
    struct pdp_row rows[PDP_TRAINS];
};

_Static_assert(sizeof(struct pdp_row) == 804 && offsetof(struct pdp_packet, rows) == 196 &&
               sizeof(struct pdp_packet) <= ACCU_probe_packet_BYTES, "PDP1 wire packet and scratch capacity");

extern const uint32_t pdt_length_slot[], pdt_length_record[];

static PDT_CODE void pdp_install(void)
{
    /* The live row supplies the length in the existing branch delay
       slot. Its warmed load has the former record slot before its use. */
    const uint32_t load = 0x8e0f0000u | PDT_BYTES_FIELD; /* LW t7, bytes(s0) */
    const uint32_t nop = 0;
    accu_install_code((void *)pdt_pc(pdt_length_slot), &load, sizeof load);
    accu_install_code((void *)pdt_pc(pdt_length_record), &nop, sizeof nop);
}

static PDT_CODE void pdp_measure(const struct pdt_fixture *f, struct pdp_row *r)
{
    struct pdv_row *const b = &r->base;
    if (!pdv_window(b, true)) {
        b->train.flags |= BAD_SETUP;
        return;
    }
    pdt_measure_prefix(f, &b->train, 0, r->prefix * PDP_BUFFER, &r->bank);
    b->origin_after = vi[1];
    b->vertical_after = vi[10];
    if (b->origin_after != b->origin_before || b->vertical_after != b->vertical_before)
        b->train.flags |= BAD_SETUP;
}

static inline bool pdp_overlaps(struct pdt_band a, struct pdt_band b)
{
    return a.lo <= b.hi && b.lo <= a.hi;
}

static PDT_CODE bool pdp_matched(const struct pdp_row *a, const struct pdp_row *b)
{
    const struct pdt_live *const x = &a->base.train.time, *const y = &b->base.train.time;
    const struct pdt_band setup_x = pdt_subtract(x->blocks[0].issue, a->base.setup.write);
    const struct pdt_band setup_y = pdt_subtract(y->blocks[0].issue, b->base.setup.write);
    const struct pdt_band neutral_x = pdt_subtract(a->base.setup.write, a->base.neutral.write);
    const struct pdt_band neutral_y = pdt_subtract(b->base.setup.write, b->base.neutral.write);
    if (a->base.train.flags || b->base.train.flags || a->bank.rise.after != b->bank.rise.after ||
        setup_x.lo - setup_y.hi > PDV_DWELL_TOLERANCE || setup_y.lo - setup_x.hi > PDV_DWELL_TOLERANCE ||
        neutral_x.lo - neutral_y.hi > PDV_DWELL_TOLERANCE || neutral_y.lo - neutral_x.hi > PDV_DWELL_TOLERANCE ||
        !pdp_overlaps(pdt_subtract(x->edge, a->bank.rise.time), pdt_subtract(y->edge, b->bank.rise.time)))
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        const struct pdt_block *const u = &x->blocks[i], *const v = &y->blocks[i];
        if (((u->beam_before ^ v->beam_before) & 0x3fe) || ((u->beam_after ^ v->beam_after) & 0x3fe) ||
            !pdp_overlaps(pdt_subtract(u->issue, x->edge), pdt_subtract(v->issue, y->edge)))
            return false;
    }
    const struct pdt_block *const u = &x->blocks[2], *const v = &y->blocks[2];
    const struct bracket px = x->blocks[1].raw, py = y->blocks[1].raw;
    return pdp_overlaps(pdt_subtract(px, x->edge), pdt_subtract(py, y->edge)) &&
           pdp_overlaps(pdt_subtract(px, a->bank.rise.time), pdt_subtract(py, b->bank.rise.time)) &&
           pdp_overlaps(pdt_subtract(u->issue, a->bank.rise.time), pdt_subtract(v->issue, b->bank.rise.time)) &&
           pdp_overlaps(pdt_subtract(u->issue, px), pdt_subtract(v->issue, py));
}

static PDT_CODE void pdp_grade(struct accu_result *result, struct pdp_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pdp_row *const r = &p->rows[i];
        const struct pdt_live *const s = &r->base.train.time;
        ACCU_TIMING_WINDOW(pdt_subtract(s->blocks[0].issue, s->edge), (struct pdt_band){553, 595});
        ACCU_TIMING_WINDOW(pdt_subtract(s->blocks[0].issue, r->base.setup.write),
                           (struct pdt_band){315900, 316500});
        ACCU_TIMING_WINDOW(pdt_arrival(&s->blocks[0], true), (struct pdt_band){36505, 36608});
        ACCU_TIMING_WINDOW(pdt_arrival(&s->blocks[1], true), (struct pdt_band){36500, 36588});
        /* PBD1's steady 1124-Count buffer and one approximately 60-Count
           page per four buffers give this reference slope. Allow for the
           terminal drain, origin and RI service overhead in each visit. */
        const int32_t nominal = 1139 * (int32_t)r->prefix;
        const struct pdt_band arrival = pdt_arrival(&s->blocks[2], true);
        ACCU_TIMING_WINDOW(arrival, (struct pdt_band){nominal + 35, nominal + 215});

        if (i % PDV_ORIGINS || !pdp_matched(r, r + 1))
            continue;
        p->matched[r->base.train.visit][r->base.window] |= 1u << (r->prefix - 1);
        if (!r->base.window) {
            const struct pdt_band other = pdt_arrival(&r[1].base.train.time.blocks[2], true);
            const struct pdt_band delta = r->base.placement ? (struct pdt_band){other.lo - arrival.hi, other.hi - arrival.lo} :
                                                               (struct pdt_band){arrival.lo - other.hi, arrival.hi - other.lo};
            /* Independent reciprocal scouts put the first distinct origin
               cost at the three-buffer cut. Later prefixes retain the cost. */
            ACCU_TIMING_WINDOW(delta, r->prefix < 3 ? (struct pdt_band){-16, 16} : (struct pdt_band){35, 128});
        }
    }
    accu_timing_finish(result);
}

static PDT_CODE void pdp_run(struct accu_result *result)
{
    const uint32_t begin = TICKS_READ();
    struct pdp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pdp_packet){.magic = PDP_MAGIC, .version = 1, .full = PDP_SCOPE,
                             .expected = PDP_TRAINS, .stride = sizeof(struct pdp_row)};
    memcpy(p->origins, pdv_origins, sizeof pdv_origins);
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (!pdt_setup(&p->fixture) || gate_bytes > PDV_GATE_BYTES) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);
        pdp_install();
        for (unsigned origin = 0; origin < PDV_ORIGINS; ++origin)
            pdv_seed(origin);
        for (unsigned visit = 0; !p->flags && visit < PDV_VISITS; ++visit)
            for (unsigned step = 0; !p->flags && step < PDP_CELLS; ++step) {
                const unsigned cell = visit ? PDP_CELLS - 1 - step : step;
                const unsigned n = cell / PDV_ORIGINS;
                struct pdp_row *const row = &p->rows[p->complete++];
                row->base.placement = cell % PDV_ORIGINS;
                row->base.window = n >= PDP_PREFIXES;
                row->base.train.visit = visit;
                row->base.train.mode = PDT_HELD;
                row->prefix = row->base.window ? pdp_empty[n - PDP_PREFIXES] : n + 1;
                pdp_measure(&p->fixture, row);
                p->flags |= row->base.train.flags;
            }
        for (unsigned origin = 0; origin < PDV_ORIGINS; ++origin)
            if (!pdv_screen(origin, &p->screen_hash[origin]))
                p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pdp_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct pdp_packet, rows) + p->complete * sizeof(struct pdp_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(PDV_ID, p, bytes);
}
