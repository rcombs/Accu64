enum {
    DPX_SCOPE = 2, DPX_MAGIC = 0x44505831, /* DPX1 */
    DPX_MIDDLE_AGE = 64, DPX_STEP = 3, DPX_RADIUS = 18,
    DPX_AGES = 1 + 2 * DPX_RADIUS / DPX_STEP,
    DPX_FIRST = DPX_EARLY_START, DPX_PREFIXES = 8, DPX_SECOND = 163, DPX_LATE_PREFIXES = 5,
    DPX_FIRST_CELLS = DPX_AGES * DPX_PREFIXES,
    DPX_LATE_CELLS = 2 * DPX_LATE_PREFIXES * 2,
    DPX_CELLS = DPX_FIRST_CELLS + DPX_LATE_CELLS,
    DPX_VISITS = 2 * 2 * DPX_CELLS, DPX_REPORT_OFFSET = 0x10000,
    DPH_SCOPE = 3, DPH_MAGIC = 0x44504831, /* DPH1 */
    /* Leave time for the IRQ bracket and fixed phase selector. */
    DPH_AGE = 42, DPH_FIRST = 162, DPH_LAST = 172,
    DPH_CUTS = DPH_LAST - DPH_FIRST + 1,
    DPH_CELLS = DPH_CUTS * DPH_SHIFT_STEPS * 2,
    DPH_VISITS = 2 * 2 * DPH_CELLS,
    DPE_SCOPE = 4, DPE_MAGIC = 0x44504531, /* DPE1 */
    DPE_FIRST_EDGE = DPE_COLLISION_BASE + 1, DPE_LAST_EDGE = 85,
    DPE_CUTS = 2 + DPE_LAST_EDGE - DPE_FIRST_EDGE + 1,
    DPE_AGES = 2, DPE_LATE_AGE = DPH_AGE + 96,
    DPE_CELLS = DPE_AGES * DPE_CUTS, DPE_VISITS = 2 * 2 * DPE_CELLS,
};

struct dpx_row {
    struct dpt_row train;
    struct dpx_observation tap;
};
struct dph_row {
    struct dpx_row sample;
    struct dph_cut cut;
};
struct dpx_report {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, clock_origin;
    uint32_t target, victim, sink, origin, code, loop, post, observer;
    uint32_t initial_vi[VI_REGS];
    struct dvt_edge survey[2][6];
    union {
        struct dpx_row trace[DPX_VISITS];
        struct dph_row hold[DPH_VISITS];
    } rows;
};
_Static_assert(DPX_REPORT_OFFSET >= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET +
                                    ACCU_cache_triples_live_BYTES &&
               DPX_REPORT_OFFSET + sizeof(struct dpx_report) <= ACCU_probe_packet_BYTES &&
               sizeof(struct dpx_row) == 320 && sizeof(struct dph_row) == 360 &&
               offsetof(struct dpx_report, rows) == 264,
               "Crossing packet is separate from the DPT1 live scratch");
_Static_assert(DPX_FIRST >= DPX_EARLY_START && DPX_FIRST + DPX_PREFIXES <= DPX_EARLY_START + 8 &&
               DPX_SECOND >= DPX_LATE_START && DPX_SECOND + DPX_LATE_PREFIXES <= DPX_LATE_START + 8,
               "Each cut selects one tap in the warmed eight-allocation window");
_Static_assert(DPH_FIRST >= DPH_LATE_START + 2 && DPH_LAST < DPH_LATE_START + DPH_WINDOW,
               "Leave the pad close intact and branch before the next allocation");
_Static_assert(DPE_VISITS <= DPH_VISITS, "Admission rows reuse the terminal-cut packet");

static DSV_CODE void dpx_collect(struct dpx_report *p, uint32_t *code)
{
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned passing = mode ^ order;
            const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
            if (!dsv_vertical_window(vertical) ||
                (!order && !dvt_survey(p->survey[passing], DWS_ANCHOR_LINE, 6))) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned visit = 0; visit < DPX_CELLS; ++visit) {
                const unsigned i = order ? DPX_CELLS - 1 - visit : visit;
                struct dpx_row *const row = &p->rows.trace[p->complete++];
                *row = (struct dpx_row){
                    .train = {.order = order, .run.store = {.visible = passing, .dense = 1}},
                };
                if (i < DPX_FIRST_CELLS) {
                    row->tap.prefix = DPX_FIRST + i % DPX_PREFIXES;
                    row->tap.age = DPX_MIDDLE_AGE - DPX_RADIUS + DPX_STEP * (i / DPX_PREFIXES);
                } else {
                    const unsigned cell = i - DPX_FIRST_CELLS;
                    row->tap.prefix = DPX_SECOND + cell / 2 % DPX_LATE_PREFIXES;
                    row->tap.age = cell < DPX_LATE_PREFIXES * 2 ? DPX_MIDDLE_AGE - 12 : DPX_MIDDLE_AGE + 12;
                    row->train.arm = cell & DPT_POST;
                }
                dpt_measure(&row->train, code, p->origin, vertical, p->clock_origin, &row->tap, NULL, NULL, NULL, NULL);
                p->flags |= row->train.run.store.flags;
                if (row->train.run.store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                    return;
            }
        }
}

/* These launches put the long allocating return at different taps
 * in the two V windows. The reported tap indices are zero-based.
 * Other launches can split the wait across neighboring allocations.
 * Count measures the CPU return (§6.3.3, VR4300 User's Manual).
 * RI BANK remains a witness for the service timing (see §11.3.2). */
static const struct {
    uint8_t age, empty_long, passing_long;
} dpx_landmark[] DSV_DATA = {{49, 80, 79}, {76, 79, 78}};

static DSV_CODE void dpx_score(struct dpx_report *p)
{
    for (unsigned order = 0; order < 2; ++order) {
        const struct dpx_row *const start = p->rows.trace + 2 * order * DPX_CELLS;
        const struct dpx_row *const empty = start + order * DPX_CELLS;
        const struct dpx_row *const passing = start + (1 - order) * DPX_CELLS;
        for (unsigned landmark = 0; landmark < sizeof dpx_landmark / sizeof *dpx_landmark; ++landmark) {
            const unsigned age_slot = (dpx_landmark[landmark].age - (DPX_MIDDLE_AGE - DPX_RADIUS)) / DPX_STEP;
            for (unsigned tap = 0; tap < 4; ++tap) {
                const unsigned cell = age_slot * DPX_PREFIXES + tap;
                const unsigned index = order ? DPX_CELLS - 1 - cell : cell;
                const struct dpx_row *const a = &empty[index], *const b = &passing[index];
                const struct dws_sample *const ea = &a->train.run.store.sample, *const eb = &b->train.run.store.sample;
                /* Each visit already grades the DPC phase, the Count half
                   and the RI bracket. Pair only the same order and overlap
                   of the realized Cause apertures. Both BANK states
                   use the same timing bands at these two landmarks. */
                if (ea->open - ea->edge_hi > eb->open - eb->edge_lo ||
                    eb->open - eb->edge_hi > ea->open - ea->edge_lo) {
                    p->flags |= DWS_PHASE_ERROR;
                    continue;
                }
                const unsigned prefix = DPX_FIRST + tap;
                const bool empty_long = prefix == dpx_landmark[landmark].empty_long;
                const bool passing_long = prefix == dpx_landmark[landmark].passing_long;
                const int32_t empty_return = a->tap.close - a->tap.open;
                const int32_t passing_return = b->tap.close - b->tap.open;
                const int32_t delta = passing_return - empty_return;
                accu_timing_in_range(empty_return, empty_long ? 55 : 26, empty_long ? 72 : 37);
                accu_timing_in_range(passing_return, passing_long ? 76 : 26, passing_long ? 103 : 37);
                accu_timing_in_range(delta, passing_long ? 44 : empty_long ? -43 : -5,
                                            passing_long ? 77 : empty_long ? -20 : 5);
            }
        }
    }
}

#include "dcache_dirty_train_hold.inc"

/* Measure the first allocation, a quiet prefix and the first full line
 * crossing in the original sham. Keep the later launch whole-RCP-period
 * shifted and pair every cut against the legacy Cause aperture. */
static DSV_CODE void dpe_collect(struct dpx_report *p, uint32_t *code)
{
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned passing = mode ^ order;
            const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
            if (!dsv_vertical_window(vertical) ||
                (!order && !dvt_survey(p->survey[passing], DWS_ANCHOR_LINE, 6))) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned visit = 0; visit < DPE_CELLS; ++visit) {
                const unsigned cell = order ? DPE_CELLS - 1 - visit : visit;
                const unsigned cut = cell % DPE_CUTS;
                const unsigned prefix = cut == 0 ? 1 : cut == 1 ? DPE_QUIET : DPE_FIRST_EDGE + cut - 2;
                struct dph_row *const row = &p->rows.hold[p->complete++];
                *row = (struct dph_row){
                    .sample.train = {.order = order, .run.store = {.visible = passing, .dense = 1}},
                    .sample.tap = {.prefix = prefix, .age = cell < DPE_CUTS ? DPH_AGE : DPE_LATE_AGE},
                };
                dpt_measure(&row->sample.train, code, p->origin, vertical, p->clock_origin,
                            &row->sample.tap, &row->cut, NULL, NULL, NULL);
                p->flags |= row->sample.train.run.store.flags;
                if (p->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                    return;
            }
        }
}

static DSV_CODE void dpe_score(struct dpx_report *p)
{
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned cell = 0; cell < DPE_CELLS; ++cell) {
            const unsigned index = 2 * order * DPE_CELLS + cell;
            const struct dph_row *const a = &p->rows.hold[index + order * DPE_CELLS];
            const struct dph_row *const b = &p->rows.hold[index + (1 - order) * DPE_CELLS];
            const struct dws_sample *const empty = &a->sample.train.run.store.sample;
            const struct dws_sample *const pass = &b->sample.train.run.store.sample;
            if (empty->open - empty->edge_hi > pass->open - pass->edge_lo ||
                pass->open - pass->edge_hi > empty->open - empty->edge_lo) {
                p->flags |= DWS_PHASE_ERROR;
                continue;
            }
            /* Both visits finish the last line after the Count cut. The
               extra instructions differ only between odd and even cuts. */
            const struct dph_row *const arms[] = {a, b};
            int32_t prefix[2], allocation[2];
            for (unsigned arm = 0; arm < 2; ++arm) {
                const struct dpx_observation *const tap = &arms[arm]->sample.tap;
                const struct dws_sample *const c = &arms[arm]->sample.train.run.store.sample;
                prefix[arm] = tap->open - c->open;
                allocation[arm] = tap->close - tap->open;
                accu_timing_in_range(c->close - tap->close, 3, 8);
                if (tap->prefix == 1) {
                    accu_timing_in_range(prefix[arm], 0, 0);
                    accu_timing_in_range(allocation[arm], arm ? 22 : 18, arm ? 24 : 20);
                } else if (tap->prefix == DPE_QUIET) {
                    accu_timing_in_range(prefix[arm], arm ? 2208 : 2205, arm ? 2214 : 2211);
                    accu_timing_in_range(allocation[arm], 30, 35);
                }
            }
            if (a->sample.tap.prefix == 1)
                accu_timing_in_range(allocation[1] - allocation[0], 3, 5);
            else if (a->sample.tap.prefix == DPE_QUIET)
                accu_timing_in_range(prefix[1] - prefix[0], 1, 6);
            /* The RI BANK aperture moves the long return between the
               collision coordinates. Retain those cuts without requiring
               a particular allocation to absorb the wait. */
        }
}

/* One selected Count aperture per complete train. The placement and
 * post/sham midpoint are fixed. After collecting every raw tap, score
 * each profile's phase-matched timing and functional checks. */
static DSV_CODE void dpx_test(struct accu_result *result, unsigned profile)
{
    const bool early = profile == DPE_SCOPE;
    const bool terminal = profile != DPX_SCOPE;
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080;
    fence();

    struct dpx_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet) + DPX_REPORT_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct dpx_report, rows));
    p->magic = early ? DPE_MAGIC : terminal ? DPH_MAGIC : DPX_MAGIC;
    p->version = terminal ? 2 : 1;
    p->stride = terminal ? sizeof(struct dph_row) : sizeof(struct dpx_row);
    p->expected = early ? DPE_VISITS : terminal ? DPH_VISITS : DPX_VISITS;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->sink = DSV_SINK_PHYS;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->loop = p->code + 4 * (terminal ? dpt_hold_loop - dpt_hold_image : dpx_loop - dpx_image);
    p->post = p->code + 4 * (terminal ? dpt_hold_image_post - dpt_hold_image : dpx_image_post - dpx_image);
    p->observer = p->code + 4 * (terminal ? dpt_hold_taps - dpt_hold_image : dpx_taps - dpx_image);
    const uint32_t scan_hash = dws_fill_scanout(screen);
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin)) {
        p->clock_origin = origin;
        if (early)
            dpe_collect(p, code);
        else if (terminal)
            dph_collect(p, code);
        else
            dpx_collect(p, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags) {
        if (early)
            dpe_score(p);
        else if (terminal)
            dph_score(p);
        else
            dpx_score(p);
    }
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, p, offsetof(struct dpx_report, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}
