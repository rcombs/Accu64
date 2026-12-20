#include "dirty_walk_line_layout.h"
#include "test_policy.h"

enum {
    DLC_ID = 2449, DLC_MAGIC = 0x444c4331, /* DLC1 */
    DLC_FULL = 1, DLC_WINDOWS = 2, DLC_CELLS = 13, DLC_ITERATIONS = 3,
    DLC_COMPACT_LATE = 2768,
    DLC_ROWS = PASSES * DLC_WINDOWS * IPD_MODES * DLC_CELLS * IPD_HALVES,
};
static const uint8_t dlc_scored_cells[] = {0, 5, 12};

struct dlc_edge { uint32_t line, lo, hi; };

struct dlc_work {
    struct ipd_work pair;
    uint32_t age, anchor, after[3];
};

struct dlc_row {
    uint32_t window, cell;
    struct ipd_row store;
    uint32_t after[3];
    struct dlc_edge edge, next;
};

struct dlc_report {
    uint32_t magic, version, stride, count, done, flags, elapsed, full, code, body, close;
    uint32_t a, b, resident_b, walk[2], spill, hit, prime, origin;
    uint32_t video[DLC_WINDOWS][VIDEO_WORDS];
    struct dlc_row rows[DLC_ROWS];
};

#define DLC_REPORT (*(struct dlc_report *)ACCU_SCRATCH(probe_packet))
#define DLC_WORK (*(struct dlc_work *)IPD_LIVE)
#define DLC_PC(label) (IPD_CODE + 4 * ((label) - dlc_image))

extern const uint32_t dlc_image[], dlc_body[], dlc_close[], dlc_end[];

_Static_assert(offsetof(struct dlc_work, age) == DLC_AGE && offsetof(struct dlc_work, anchor) == DLC_ANCHOR &&
    offsetof(struct dlc_work, after) == DLC_AFTER && sizeof(struct dlc_work) == DLC_BYTES &&
    sizeof(struct dlc_row) == 396 && offsetof(struct dlc_report, rows) == 192 &&
    sizeof DLC_REPORT + 64 <= ACCU_probe_packet_BYTES, "DLC1 sampler and wire layout");

static unsigned dlc_age(unsigned cell, bool full)
{
    /* The compact schedule uses later beam lines than the full sweep.
       At 2736 its walk-only path could reach the transition before the
       extra service appeared. Open 32 Count later for that compact cut,
       keeping the resident body before the edge and the full sweep intact. */
    if (!full && cell == DLC_CELLS - 1)
        return DLC_COMPACT_LATE;
    return cell ? 2604 + 12 * (cell - 1) : 768;
}

static unsigned dlc_anchor(unsigned cell, unsigned phase)
{
    /* Leave time after the successor edge for both visit setups. */
    return DLC_REPORT.full ? 192 : 80 + 12 * (cell * IPD_HALVES + phase);
}

static bool dlc_find_edge(unsigned line, struct dlc_edge *edge)
{
    uint32_t previous = UINT32_MAX, prior_lo = 0;
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t lo = TICKS_READ();
        const unsigned beam = vi[4] & 0x3fe;
        const uint32_t hi = TICKS_READ();
        if (beam == line && previous == line - 2) {
            *edge = (struct dlc_edge){beam, prior_lo, hi};
            return hi - prior_lo <= 128;
        }
        if (beam >= line)
            return false;
        previous = beam;
        prior_lo = lo;
    } while (TICKS_READ() - start < 8000);
    return false;
}

static void dlc_measure(struct dlc_row *r)
{
    struct ipd_row *const s = &r->store;
    const unsigned age = dlc_age(r->cell, DLC_REPORT.full), anchor = dlc_anchor(r->cell, s->phase);
    const uint32_t b = ipd_prepare_memory(s->mode & IPD_DIRTY);
    DLC_WORK = (struct dlc_work){
        .pair = {.b = b, .cold = !!(s->mode & IPD_WALK), .iterations = DLC_ITERATIONS,
                 .origin = DLC_REPORT.origin, .phase = s->phase},
        .age = age, .anchor = anchor,
    };
    dma_barrier();
    s->ri[0] = *ri;
    const unsigned bad = ((unsigned (*)(struct dlc_work *))IPD_CODE)(&DLC_WORK);
    s->ri[1] = *ri;
    s->beam_after = vi[4];
    s->live = DLC_WORK.pair;
    memcpy(r->after, DLC_WORK.after, sizeof r->after);
    if (bad) {
        s->flags |= BAD_BEAM;
        return;
    }
    if ((r->after[1] & 0x3fe) == anchor && !dlc_find_edge(anchor + 2, &r->edge))
        r->edge = (struct dlc_edge){0};
    const struct ipd_work *const w = &s->live;
    const unsigned after = r->after[1] & 0x3fe;
    if (!dlc_find_edge(anchor + 4, &r->next) || w->beam[1] != anchor ||
        (after != anchor && after != anchor + 2) || r->after[2] - r->after[0] > 128 ||
        r->after[0] - w->ordered > 64 || r->next.hi - w->edge[0] > 6200 ||
        r->next.lo - w->edge[1] < 5750)
        s->flags |= BAD_BEAM;
    ipd_validate(s, age);
}

static void dlc_sweep(unsigned visits, unsigned windows, unsigned cells)
{
    int current_window = -1;
    for (unsigned pass = 0; pass < visits; ++pass)
        for (unsigned video = 0; video < windows; ++video) {
            const unsigned window = pass ? windows - 1 - video : video;
            const uint32_t vertical = window ? 0x03ff0000 : 0x002501ff;
            if (current_window != (int)window) {
                if (!configure_video_window(DLC_REPORT.video[window], vertical)) {
                    DLC_REPORT.flags |= BAD_SETUP;
                    return;
                }
                current_window = window;
            }
            /* Equivalent arms share a fixed half-line. Reverse the mode
               order. The compact path schedules successive cells in one field. */
            for (unsigned group = 0; group < IPD_MODES; ++group) {
                const unsigned mode = pass ? IPD_MODES - 1 - group : group;
                for (unsigned i = 0; i < cells; ++i)
                    for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
                        const unsigned cell = DLC_REPORT.full ? i : dlc_scored_cells[i];
                        struct dlc_row *const r = &DLC_REPORT.rows[DLC_REPORT.done++];
                        *r = (struct dlc_row){.window = window, .cell = cell,
                            .store = {.pass = pass, .gap = 1, .phase = phase, .mode = mode}};
                        dlc_measure(r);
                        DLC_REPORT.flags |= r->store.flags;
                        if (r->store.flags & (BAD_BEAM | BAD_DEVICE))
                            return;
                    }
            }
        }
}

static const struct dlc_row *dlc_at(unsigned pass, unsigned window, unsigned cell, unsigned phase, unsigned mode)
{
    if (!DLC_REPORT.full)
        return &DLC_REPORT.rows[(mode * sizeof dlc_scored_cells + cell) * IPD_HALVES + phase];
    const unsigned video = pass ? DLC_WINDOWS - 1 - window : window;
    const unsigned group = pass ? IPD_MODES - 1 - mode : mode;
    return &DLC_REPORT.rows[((((pass * DLC_WINDOWS + video) * IPD_MODES + group) * DLC_CELLS
                             + dlc_scored_cells[cell]) * IPD_HALVES) + phase];
}

static bool dlc_open_together(unsigned pass, unsigned window, unsigned cell, unsigned phase)
{
    struct band shared = {0, INT32_MAX};
    for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
        const struct ipd_work *w = &dlc_at(pass, window, cell, phase, mode)->store.live;
        const int32_t lo = w->stamp[2] - w->edge[1], hi = w->stamp[2] - w->edge[0];
        if (lo > shared.lo)
            shared.lo = lo;
        if (hi < shared.hi)
            shared.hi = hi;
    }
    return shared.lo <= shared.hi;
}

static bool dlc_score(unsigned visits, unsigned windows)
{
    /* VR4300 User's Manual Table 3-1 and §§4.6.5–7, 4.9 explain the
       issue interlocks. The signed edge waits are console measurements
       across periodic clients, beyond the CPU instruction timings. */
    static const struct band bounds[DLC_WINDOWS][sizeof dlc_scored_cells][IPD_MODES] = {
        {{{196, 196}, {448, 456}, {436, 475}, {690, 735}},
         {{0, 0}, {-8, 8}, {-24, 24}, {70, 175}},
         {{0, 0}, {65, 175}, {65, 175}, {65, 175}}},
        {{{196, 196}, {448, 456}, {428, 466}, {685, 730}},
         {{0, 0}, {-8, 8}, {-24, 24}, {20, 115}},
         {{0, 0}, {25, 120}, {25, 120}, {25, 125}}},
    };
    const unsigned required = visits == PASSES ? 3 : IPD_HALVES;
    for (unsigned i = 0; i < DLC_REPORT.count; ++i)
        if (DLC_REPORT.rows[i].store.mode == IPD_WARM &&
            DLC_REPORT.rows[i].store.clocks != 196)
            return false;

    bool enough = true;
    for (unsigned window = 0; window < windows; ++window)
        for (unsigned cell = 0; cell < sizeof dlc_scored_cells; ++cell) {
            struct accu_result samples[IPD_MODES][PASSES * IPD_HALVES];
            unsigned n = 0;
            for (unsigned pass = 0; pass < visits; ++pass)
                for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
                    if (!dlc_open_together(pass, window, 0, phase) ||
                        (cell && !dlc_open_together(pass, window, cell, phase)))
                        continue;
                    for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
                        int32_t clocks = dlc_at(pass, window, cell, phase, mode)->store.clocks;
                        if (cell)
                            clocks -= dlc_at(pass, window, 0, phase, mode)->store.clocks;
                        const struct band band = bounds[window][cell][mode];
                        accu_timing(&samples[mode][n], clocks, band.lo, band.hi);
                    }
                    ++n;
                }
            if (n < required)
                enough = false;
            else
                for (unsigned mode = 0; mode < IPD_MODES; ++mode)
                    accu_timing_require(samples[mode], n, required);
        }
    return enough;
}

static void dlc_capture(struct accu_result *result)
{
    (void)result;
    DLC_REPORT.elapsed = TICKS_READ() - DLC_REPORT.elapsed;
    accu_probe_capture(DLC_ID, &DLC_REPORT,
                       offsetof(struct dlc_report, rows) + DLC_REPORT.done * sizeof(struct dlc_row));
}

static void dirty_walk_line(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;
    const bool full = accu_test_argument() == DLC_FULL;
    const unsigned visits = full ? PASSES : 1;
    const unsigned windows = full ? DLC_WINDOWS : 1;
    const unsigned cells = full ? DLC_CELLS : sizeof dlc_scored_cells;
    DLC_REPORT = (struct dlc_report){
        .magic = DLC_MAGIC, .version = full ? 1 : 2, .stride = sizeof(struct dlc_row),
        .count = visits * windows * IPD_MODES * cells * IPD_HALVES, .elapsed = start, .full = full,
        .code = IPD_CODE, .body = DLC_PC(dlc_body), .close = DLC_PC(dlc_close),
        .a = IPD_A, .b = IPD_B, .resident_b = IPD_B_HIT, .walk = {IPD_WALK0, IPD_WALK1},
        .spill = IPD_SPILL, .hit = IPD_HIT, .prime = IPD_PRIME, .origin = TICKS_READ(),
    };
    accu_after_cleanup(dlc_capture);
    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        dlc_end - dlc_image > IPD_MAX_CODE / 4 || accu_refresh_devices_busy()) {
        DLC_REPORT.flags |= BAD_SETUP;
    } else {
        ipd_seed_walks();
        accu_install_code((void *)IPD_CODE, dlc_image, 4 * (dlc_end - dlc_image));
        ipd_install(1, 0);
        dlc_sweep(visits, windows, cells);
        if (!ipd_walks_intact())
            DLC_REPORT.flags |= BAD_DATA;
    }
    if (vi[9] || accu_refresh_devices_busy())
        DLC_REPORT.flags |= BAD_DEVICE;
    if (!DLC_REPORT.flags && DLC_REPORT.done == DLC_REPORT.count && !dlc_score(visits, windows))
        DLC_REPORT.flags |= BAD_BEAM;
    if (DLC_REPORT.flags)
        accu_exact(result, DLC_REPORT.flags, 0);
    else
        accu_exact(result, DLC_REPORT.done, DLC_REPORT.count);
}

static const struct accu_parameter_range dlc_ranges[] = {
    {DLC_FULL, DLC_FULL, 1, "Reciprocal line-edge sweep with both vertical windows"},
};
static const struct accu_parameters dlc_parameters = {
    .ranges = dlc_ranges, .range_count = sizeof dlc_ranges / sizeof *dlc_ranges,
};
const struct accu_test_meta accu_meta_2449 = {.parameters = &dlc_parameters};
