enum {
    PDI_SCOPE = 3, PDI_MAGIC = 0x50444931, /* PDI1 */
};
static const uint8_t pdi_ladder[] PDT_DATA = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 16, 21};
static const uint8_t pdi_buffers[] PDT_DATA = {22, 23, 24, 32};
static const int8_t pdi_skews[] PDT_DATA = {-24, -12, 0, 12, 24};
static const uint8_t pdi_late_buffers[] PDT_DATA = {23, 32};
static const int8_t pdi_late_skews[] PDT_DATA = {36, 48, 60, 72, 84};
enum {
    PDI_LATE = sizeof pdi_late_buffers * sizeof pdi_late_skews,
    PDI_PASSING = sizeof pdi_ladder + sizeof pdi_buffers * sizeof pdi_skews + PDI_LATE,
    PDI_EMPTY = sizeof pdi_ladder + sizeof pdi_buffers * 3 + PDI_LATE,
    PDI_CELLS = PDV_ORIGINS * (PDI_PASSING + PDI_EMPTY),
    PDI_VISITS = PDV_VISITS * PDI_CELLS,
    PDE_ADJACENT_TAPS = 2,
    PDE_VISITS = PDI_VISITS + PDV_VISITS * PDE_ADJACENT_TAPS,
};

struct pdi_row {
    struct pdv_row base;
    struct pdt_bank_trace bank;
    uint32_t buffers;
    int32_t skew;
};

struct pdi_packet {
    uint32_t magic, version, full, expected, complete, flags, stride, elapsed;
    struct pdt_fixture fixture;
    struct accu_result grade;
    uint32_t origins[PDV_ORIGINS], screen_hash[PDV_ORIGINS];
    struct pdi_row rows[PDE_VISITS];
};

_Static_assert(sizeof(struct pdi_row) == 808 && offsetof(struct pdi_packet, rows) == 180 &&
               sizeof(struct pdi_packet) + 64 <= ACCU_probe_packet_BYTES, "PDI1 wire packet and scratch capacity");

extern const uint32_t pdt_chunk_limit[];

static inline const struct pdi_row *pdi_at(const struct pdi_packet *p, unsigned visit, unsigned cell)
{
    const unsigned cells = p->expected / PDV_VISITS;
    return &p->rows[visit * cells + (visit ? cells - 1 - cell : cell)];
}

#include "pi_second_buffer_edge.inc"

static PDT_CODE void pdi_select(struct pdi_row *r, unsigned visit, unsigned cell)
{
    r->base.placement = cell % PDV_ORIGINS;
    unsigned step = cell / PDV_ORIGINS;
    r->base.window = step >= PDI_PASSING;
    r->base.train.visit = visit;
    r->base.train.mode = PDT_HELD;
    if (r->base.window)
        step -= PDI_PASSING;
    if (step < sizeof pdi_ladder) {
        r->buffers = pdi_ladder[step];
        r->skew = 0;
    } else {
        step -= sizeof pdi_ladder;
        const unsigned count = r->base.window ? 3 : sizeof pdi_skews;
        if (step < sizeof pdi_buffers * count) {
            r->buffers = pdi_buffers[step / count];
            r->skew = pdi_skews[(step % count) * (r->base.window ? 2 : 1)];
        } else {
            step -= sizeof pdi_buffers * count;
            r->buffers = pdi_late_buffers[step / sizeof pdi_late_skews];
            r->skew = pdi_late_skews[step % sizeof pdi_late_skews];
        }
    }
}

static PDT_CODE void pdi_measure(const struct pdt_fixture *f, struct pdi_row *r)
{
    struct pdv_row *const b = &r->base;
    if (!pdv_window(b, true)) {
        b->train.flags |= BAD_SETUP;
        return;
    }

    /* Change the immediate in the original ORI and ADDIU. The WR_LEN
       store, its bracket and the held Cause loop retain their PCs and
       instruction stream in every arm. The one-chunk patch runs after
       the Cause bracket, ACK and terminal address snapshots. */
    const unsigned bytes = r->buffers * PDP_BUFFER;
    const uint32_t length = (*pdt_length_slot & 0xffff0000u) | bytes;
    const uint32_t delay = *pdt_compare_open + r->skew;
    accu_install_code((void *)pdt_pc(pdt_length_slot), &length, sizeof length);
    accu_install_code((void *)pdt_pc(pdt_open_wait), &delay, sizeof delay);

    vi[3] = PIG_LINE;
    vi[4] = 0;
    sync_bus();
    pdt_measure_prefix(f, &b->train, bytes, 0, &r->bank);

    vi[3] = f->vi[3];
    vi[4] = 0;
    sync_bus();
    if (b->train.time.edge.hi - b->train.time.edge.lo > 16)
        b->train.flags |= BAD_BEAM;
    b->origin_after = vi[1];
    b->vertical_after = vi[10];
    if (b->origin_after != b->origin_before || b->vertical_after != b->vertical_before)
        b->train.flags |= BAD_SETUP;
}

static PDT_CODE void pdi_grade(struct accu_result *result, const struct pdi_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pdi_row *const r = &p->rows[i];
        const struct pdt_live *const s = &r->base.train.time;
        const struct pdt_block *const b = &s->blocks[0];
        ACCU_TIMING_WINDOW(pdt_subtract(b->issue, s->edge),
                           (struct pdt_band){553 + r->skew, 595 + r->skew});
        ACCU_TIMING_WINDOW(pdt_subtract(b->issue, r->base.setup.write),
                           (struct pdt_band){315900, 316500});
        ACCU_TIMING_WINDOW(pdt_subtract(r->base.setup.write, r->base.neutral.write),
                           (struct pdt_band){786350, 786650});

        /* The established held-prefix band allows for fixed setup,
           a terminal drain, and which prefix reaches a page service
           boundary. Keep the small origin/window differences separate. */
        const int32_t nominal = 1139 * (int32_t)r->buffers;
        ACCU_TIMING_WINDOW(pdt_arrival(b, true), (struct pdt_band){nominal + 35, nominal + 215});
    }
    if (p->full != PDI_SCOPE) {
        if (p->full == PDE_SCOPE)
            pde_grade(p);
        accu_timing_finish(result);
        return;
    }
    /* The passing-window 22-buffer prefix is flat across the outer
       skews. At 23 buffers the inner pair resolves the slope on both
       origins. The -24 cut can cross an unresolved earlier edge. */
    for (unsigned visit = 0; visit < PDV_VISITS; ++visit)
        for (unsigned n = 0; n < 2; ++n)
            for (unsigned placement = 0; placement < PDV_ORIGINS; ++placement) {
                const unsigned cell = PDV_ORIGINS * (sizeof pdi_ladder + n * sizeof pdi_skews) + placement;
                const unsigned early_cell = cell + n * PDV_ORIGINS;
                const unsigned late_cell = cell + PDV_ORIGINS * (sizeof pdi_skews - 1 - n);
                const struct pdt_live *const early = &pdi_at(p, visit, early_cell)->base.train.time;
                const struct pdt_live *const late = &pdi_at(p, visit, late_cell)->base.train.time;
                const struct pdt_block *const a = &early->blocks[0], *const b = &late->blocks[0];
                const struct pdt_band ea = pdt_subtract(a->issue, early->edge);
                const struct pdt_band eb = pdt_subtract(b->issue, late->edge);
                const int32_t skew = n ? 24 : 48;
                accu_timing_overlaps(eb.lo - ea.hi, eb.hi - ea.lo, skew - 2, skew + 2);
                const struct pdt_band ca = pdt_arrival(a, true), cb = pdt_arrival(b, true);
                accu_timing_overlaps(cb.lo - ca.hi, cb.hi - ca.lo, n ? -45 : -12, n ? -10 : 12);
            }
    accu_timing_finish(result);
}

static PDT_CODE void pdi_run(struct accu_result *result, unsigned profile)
{
    const uint32_t begin = TICKS_READ();
    const bool edge = profile != PDI_SCOPE, compact = profile == PDE_COMPACT;
    const unsigned groups = compact ? 1 : PDV_VISITS;
    const unsigned cells = compact ? PDE_COMPACT_CELLS : edge ? PDE_CELLS : PDI_CELLS;
    const unsigned origins = compact ? 1 : PDV_ORIGINS;
    struct pdi_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pdi_packet){.magic = PDI_MAGIC, .version = edge ? 5 : 2, .full = profile,
                            .expected = groups * cells, .stride = sizeof(struct pdi_row)};
    memcpy(p->origins, pdv_origins, sizeof pdv_origins);
    const size_t gate_bytes = (uintptr_t)pdv_gate_end - (uintptr_t)pdv_gate;
    if (!pdt_setup(&p->fixture) || gate_bytes > PDV_GATE_BYTES || !pdv_compare_image() ||
        (edge && !pde_install())) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)PDV_GATE, pdv_gate, gate_bytes);
        const uint32_t one = (*pdt_chunk_limit & 0xffff0000u) | 1u;
        accu_install_code((void *)pdt_pc(pdt_chunk_limit), &one, sizeof one);

        for (unsigned origin = 0; origin < origins; ++origin)
            pdv_seed(origin);
        bool was_tap = false;
        for (unsigned visit = 0; !p->flags && visit < groups; ++visit)
            for (unsigned step = 0; !p->flags && step < cells; ++step) {
                const unsigned cell = visit ? cells - 1 - step : step;
                struct pdi_row *const r = &p->rows[p->complete++];
                unsigned age = 0;
                if (edge) {
                    age = pde_select(r, visit, cell, compact);
                    pde_observer(age, was_tap);
                    was_tap = age != 0;
                } else {
                    pdi_select(r, visit, cell);
                }
                pdi_measure(&p->fixture, r);
                if (edge && !r->base.train.flags)
                    pde_bracket(&r->base.train, age);
                p->flags |= r->base.train.flags;
            }

        for (unsigned origin = 0; origin < origins; ++origin)
            if (!pdv_screen(origin, &p->screen_hash[origin]))
                p->flags |= BAD_DATA;
    }
    p->flags |= pdt_finish();
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    pdi_grade(result, p);
    p->grade = *result;
    /* Preserve the Cause grade even when an independent tap is wrong.
       Tap data never stops the reciprocal interrupt-only visits. */
    if (edge && !p->flags) {
        p->flags = pde_grade_words(p, cells, compact);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
    p->elapsed = TICKS_READ() - begin;
    const size_t bytes = offsetof(struct pdi_packet, rows) + p->complete * sizeof(struct pdi_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(compact ? PDE_COMPACT_ID : PDV_ID, p, bytes);
}
