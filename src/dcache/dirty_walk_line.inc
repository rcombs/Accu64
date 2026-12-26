#include "dirty_walk_line_layout.h"
#include "fault.h"
#include "test_policy.h"

enum {
    DLC_ID = 2449, DLC_MAGIC = 0x444c4331, /* DLC1 */
    DLC_FULL = 1, DLC_GUARDED = 2, DLC_SHIFTED = 3, DLC_ORIGIN_SHIFT = 97,
    DLC_WINDOWS = 2, DLC_CELLS = 13, DLC_ITERATIONS = 3, DLC_PHASES = 6, DLC_GATES = 6,
    DLC_COMPARE_CUT = 4, DLC_TRANSITION_AGE = 2734,
    DLC_LATE_AGE = 2775, DLC_EMPTY_LATE_AGE = 2783, DLC_COMPARE_WIDTH = 8,
    DLC_MI_VI = 1u << 3, DLC_MI_CLEAR_MASK = 0x555, DLC_MI_SET_VI = 0x80,
    DLC_ROWS = PASSES * DLC_WINDOWS * IPD_MODES * DLC_GATES * DLC_PHASES,
};
static const uint8_t dlc_scored_cells[] = {0, 5, 12};
static const uint16_t dlc_guarded_ages[DLC_GATES] = {768, 2652, 2700, 2712, DLC_TRANSITION_AGE, DLC_LATE_AGE};
static const uint8_t dlc_default_gates[] = {0, 1, DLC_GATES - 1};

struct dlc_edge { uint32_t line, lo, hi; };

struct dlc_work {
    struct ipd_work pair;
    uint32_t age, anchor, after[3], compare;
};

struct dlc_row {
    uint32_t window, cell;
    struct ipd_row store;
    uint32_t after[3];
    struct dlc_edge edge, next;
};

struct dlc_report {
    uint32_t magic, version, stride, count, done, flags, elapsed, profile, code, body, close;
    uint32_t a, b, resident_b, walk[2], spill, hit, prime, origin;
    uint32_t video[DLC_WINDOWS][VIDEO_WORDS];
    struct dlc_row rows[DLC_ROWS];
};

#define DLC_REPORT (*(struct dlc_report *)ACCU_SCRATCH(probe_packet))
#define DLC_WORK (*(struct dlc_work *)IPD_LIVE)
#define DLC_PC(label) (IPD_CODE + 4 * ((label) - dlc_image))

extern const uint32_t dlc_image[], dlc_body[], dlc_close[], dlc_end[];
static volatile uint32_t *const dlc_mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const dlc_mi_interrupts = (void *)0xa4300008u;
static uint32_t dlc_saved_mask;

static void dlc_restore(void)
{
    accu_overlap_ai_restore();
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (dlc_saved_mask & (1u << i)) ? 2u << (2 * i) : 1u << (2 * i);
    *dlc_mi_mask = command;
}

_Static_assert(offsetof(struct dlc_work, age) == DLC_AGE && offsetof(struct dlc_work, anchor) == DLC_ANCHOR &&
    offsetof(struct dlc_work, after) == DLC_AFTER &&
    offsetof(struct dlc_work, compare) == DLC_COMPARE && sizeof(struct dlc_work) == DLC_BYTES &&
    sizeof(struct dlc_row) == 396 && offsetof(struct dlc_report, rows) == 192 &&
    sizeof DLC_REPORT + 64 <= ACCU_probe_packet_BYTES, "DLC1 sampler and wire layout");

static bool dlc_guarded(void)
{
    return DLC_REPORT.profile != DLC_FULL;
}

static unsigned dlc_age(unsigned cell)
{
    if (dlc_guarded())
        return dlc_guarded_ages[cell];
    return cell ? 2604 + 12 * (cell - 1) : 768;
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

static void dlc_measure(struct dlc_row *r, unsigned anchor)
{
    struct ipd_row *const s = &r->store;
    const bool compare = dlc_guarded() && r->cell >= DLC_COMPARE_CUT;
    /* The empty window reaches the combined-service plateau later. */
    const unsigned age = compare && r->cell == DLC_GATES - 1 && r->window
                       ? DLC_EMPTY_LATE_AGE : dlc_age(r->cell);
    /* Count ticks at half the CPU clock (VR4300 UM §6.3.3). The
       alternate coordinate origin rotates the gate label while
       preserving the opening relative to the guarded RCP reference. */
    const unsigned shift = DLC_REPORT.profile == DLC_SHIFTED ? DLC_ORIGIN_SHIFT : 0;
    const uint32_t b = ipd_prepare_memory(s->mode & IPD_DIRTY);
    DLC_WORK = (struct dlc_work){
        .pair = {.b = b, .cold = !!(s->mode & IPD_WALK), .iterations = DLC_ITERATIONS,
                 .origin = DLC_REPORT.origin + shift, .phase = accu_count_phase_relative(s->phase, shift)},
        .age = age, .anchor = anchor, .compare = compare,
    };
    if (compare) {
        vi[3] = anchor;
        vi[4] = 0;
        dma_barrier();
        if (*dlc_mi_interrupts & DLC_MI_VI) {
            s->flags |= BAD_BEAM;
            return;
        }
    }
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
        r->next.lo - w->edge[1] < 5750 ||
        (compare && w->edge[1] - w->edge[0] > DLC_COMPARE_WIDTH))
        s->flags |= BAD_BEAM;
    ipd_validate(s, age);
    const uint32_t half = w->stamp[1] - w->stamp[0] - 1;
    if (2 * ((w->stamp[2] - DLC_REPORT.origin) % 3) + half != s->phase)
        s->flags |= BAD_STAMP;
}

static void dlc_sweep(unsigned visits, unsigned windows, unsigned cells, unsigned phases)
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
                    for (unsigned phase = 0; phase < phases; ++phase) {
                        const unsigned cell = DLC_REPORT.profile ? i : dlc_default_gates[i];
                        /* Keep twelve half-lines between compact visits so
                           the next opening is in the same field. */
                        const unsigned anchor = DLC_REPORT.profile ? 192 : 80 + 12 * (i * phases + phase);
                        struct dlc_row *const r = &DLC_REPORT.rows[DLC_REPORT.done++];
                        *r = (struct dlc_row){.window = window, .cell = cell,
                            .store = {.pass = pass, .gap = 1, .phase = phase, .mode = mode}};
                        dlc_measure(r, anchor);
                        DLC_REPORT.flags |= r->store.flags;
                        if (r->store.flags & (BAD_BEAM | BAD_DEVICE))
                            return;
                    }
            }
        }
}

static const struct dlc_row *dlc_at(unsigned pass, unsigned window, unsigned cell, unsigned phase, unsigned mode)
{
    if (!DLC_REPORT.profile)
        return &DLC_REPORT.rows[(mode * sizeof dlc_default_gates + cell) * DLC_PHASES + phase];
    const unsigned video = pass ? DLC_WINDOWS - 1 - window : window;
    const unsigned group = pass ? IPD_MODES - 1 - mode : mode;
    const unsigned cells = dlc_guarded() ? DLC_GATES : DLC_CELLS;
    const unsigned phases = dlc_guarded() ? DLC_PHASES : IPD_HALVES;
    return &DLC_REPORT.rows[(((pass * DLC_WINDOWS + video) * IPD_MODES + group) * cells + cell) * phases + phase];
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

/* A step across a cache line can trigger another replacement. Compare with steps
 * that stay on the current line to isolate the crossing. */
static bool dlc_score_legacy(unsigned visits, unsigned windows)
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
    for (unsigned i = 0; i < DLC_REPORT.count; ++i)
        if (DLC_REPORT.rows[i].store.mode == IPD_WARM &&
            DLC_REPORT.rows[i].store.clocks != 196)
            return false;

    for (unsigned window = 0; window < windows; ++window)
        for (unsigned cell = 0; cell < sizeof dlc_scored_cells; ++cell) {
            for (unsigned pass = 0; pass < visits; ++pass)
                for (unsigned phase = 0; phase < IPD_HALVES; ++phase) {
                    const unsigned gate = dlc_scored_cells[cell];
                    if (!dlc_open_together(pass, window, 0, phase) ||
                        (cell && !dlc_open_together(pass, window, gate, phase)))
                        return false;
                    for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
                        int32_t clocks = dlc_at(pass, window, gate, phase, mode)->store.clocks;
                        if (cell)
                            clocks -= dlc_at(pass, window, 0, phase, mode)->store.clocks;
                        const struct band band = bounds[window][cell][mode];
                        accu_timing_in_range(clocks, band.lo, band.hi);
                    }
                }
        }
    return true;
}

static int32_t dlc_floor_half(int32_t value)
{
    return (value - (value < 0 && value % 2 != 0)) / 2;
}

static struct band dlc_at_target(const struct dlc_row *r, uint32_t stamp)
{
    if (r->edge.line)
        return (struct band){(int32_t)(stamp - r->edge.hi), (int32_t)(stamp - r->edge.lo)};

    /* When the body spans the target, the before/after line brackets
       surround two equal NTSC line periods. Retain both bracket widths
       and a Count of rounding allowance at the interpolated middle. */
    const struct ipd_work *const w = &r->store.live;
    const int32_t lo = (int32_t)(stamp - w->edge[1]) + (int32_t)(stamp - r->next.hi);
    const int32_t hi = (int32_t)(stamp - w->edge[0]) + (int32_t)(stamp - r->next.lo);
    return (struct band){dlc_floor_half(lo) - 1, dlc_floor_half(hi + 1) + 1};
}

static bool dlc_shared_target(const struct dlc_row *const rows[IPD_MODES], struct band window)
{
    for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
        const struct band opening = dlc_at_target(rows[mode], rows[mode]->store.live.stamp[2]);
        if (opening.lo > window.lo)
            window.lo = opening.lo;
        if (opening.hi < window.hi)
            window.hi = opening.hi;
    }
    return window.lo <= window.hi;
}

static void dlc_score_line(const struct dlc_row *r, bool crossing)
{
    const struct band closing = dlc_at_target(r, r->store.live.stamp[3]);
    /* Express the independent line bracket on the test's CPU-clock
       scale. Its uncertainty stays at Count resolution. */
    if (crossing)
        accu_timing_at_least(2 * closing.lo, 2);
    else
        accu_timing_at_most(2 * closing.hi, -2);
}

static bool dlc_score_guarded(unsigned visits, unsigned windows, unsigned cells)
{
    static const struct band openings[DLC_GATES] = {
        {-2180, -2088}, {-290, -220}, {-244, -169}, {-232, -155}, {-220, -144}, {-174, -101},
    };
    /* Six launch phases refer to one guarded DPC edge. Count halves
       repeat the three resident/cold bus residues in the settled controls.
       The combined no-cross arm can meet ordinary refresh mid-body. */
    static const uint16_t quiet_walk[3] = {451, 450, 452};
    static const uint16_t quiet_dirty[DLC_WINDOWS][3] = {{450, 452, 451}, {444, 443, 442}};
    static const uint16_t quiet_combined[DLC_WINDOWS][3] = {{708, 707, 709}, {702, 701, 703}};
    static const struct band added[DLC_WINDOWS][DLC_GATES - 1][3] = {
        {{{0, 0}, {-9, 12}, {100, 151}},
         {{0, 0}, {0, 0}, {96, 158}},
         {{0, 0}, {0, 0}, {95, 151}},
         {{0, 143}, {100, 150}, {99, 146}},
         {{65, 128}, {55, 120}, {96, 151}}},
        {{{0, 0}, {-9, 12}, {51, 94}},
         {{0, 0}, {0, 0}, {34, 101}},
         {{0, 0}, {0, 0}, {49, 100}},
         {{0, 102}, {53, 99}, {47, 102}},
         {{25, 79}, {13, 64}, {42, 97}}},
    };
    for (unsigned window = 0; window < windows; ++window)
        for (unsigned pass = 0; pass < visits; ++pass)
            for (unsigned phase = 0; phase < DLC_PHASES; ++phase) {
                const struct dlc_row *control[IPD_MODES];
                for (unsigned mode = 0; mode < IPD_MODES; ++mode)
                    control[mode] = dlc_at(pass, window, 0, phase, mode);
                /* The preceding edge times the no-crossing launch. A
                   later line bracket only qualifies each quiet window. */
                if (!dlc_open_together(pass, window, 0, phase))
                    return false;
                const unsigned residue = phase % 3;
                const unsigned base[] = {196, quiet_walk[residue], quiet_dirty[window][residue], quiet_combined[window][residue]};
                for (unsigned mode = 0; mode < IPD_MODES; ++mode) {
                    const struct band opening = dlc_at_target(control[mode], control[mode]->store.live.stamp[2]);
                    if (opening.lo > openings[0].hi || opening.hi < openings[0].lo)
                        return false;
                    const int normal_refresh = mode == IPD_BOTH ? 18 : mode == IPD_DIRTY ? 9 : 0;
                    accu_timing_in_range(control[mode]->store.clocks, base[mode], base[mode] + normal_refresh);
                    dlc_score_line(control[mode], false);
                }
                for (unsigned i = 1; i < cells; ++i) {
                    const unsigned gate = DLC_REPORT.profile ? i : dlc_default_gates[i];
                    const struct dlc_row *arms[IPD_MODES];
                    for (unsigned mode = 0; mode < IPD_MODES; ++mode)
                        arms[mode] = dlc_at(pass, window, i, phase, mode);
                    if (!dlc_shared_target(arms, openings[gate]))
                        return false;
                    accu_timing_in_range(arms[IPD_WARM]->store.clocks, 196, 196);
                    dlc_score_line(arms[IPD_WARM], false);
                    dlc_score_line(arms[IPD_BOTH], true);
                    for (unsigned mode = IPD_WALK; mode <= IPD_DIRTY; ++mode) {
                        if (gate == 1)
                            dlc_score_line(arms[mode], false);
                        else if (gate >= 3)
                            dlc_score_line(arms[mode], true);
                    }
                    for (unsigned mode = IPD_WALK; mode <= IPD_BOTH; ++mode) {
                        /* Repeatable edge crossings can still contain
                           either dirty service regime. Retain those
                           aperture observations without a clock grade. */
                        if (mode == IPD_DIRTY && (gate == 2 || gate == 3))
                            continue;
                        const struct band band = added[window][gate - 1][mode - 1];
                        const int32_t delta = (int32_t)arms[mode]->store.clocks - (int32_t)control[mode]->store.clocks;
                        accu_timing_in_range(delta, band.lo, band.hi);
                    }
                }
            }
    return true;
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

    const unsigned profile = accu_test_argument();
    const bool legacy = profile == DLC_FULL;
    const unsigned visits = profile ? PASSES : 1;
    const unsigned windows = profile ? DLC_WINDOWS : 1;
    const unsigned cells = legacy ? DLC_CELLS : profile ? DLC_GATES : sizeof dlc_default_gates;
    const unsigned phases = legacy ? IPD_HALVES : DLC_PHASES;
    /* Publish each row as collected and clear only the fixed header. */
    memset(&DLC_REPORT, 0, offsetof(struct dlc_report, rows));
    DLC_REPORT.magic = DLC_MAGIC;
    DLC_REPORT.version = legacy ? 1 : 4;
    DLC_REPORT.stride = sizeof(struct dlc_row);
    DLC_REPORT.count = visits * windows * IPD_MODES * cells * phases;
    DLC_REPORT.elapsed = start;
    DLC_REPORT.profile = profile;
    DLC_REPORT.code = IPD_CODE;
    DLC_REPORT.body = DLC_PC(dlc_body);
    DLC_REPORT.close = DLC_PC(dlc_close);
    DLC_REPORT.a = IPD_A;
    DLC_REPORT.b = IPD_B;
    DLC_REPORT.resident_b = IPD_B_HIT;
    DLC_REPORT.walk[0] = IPD_WALK0;
    DLC_REPORT.walk[1] = IPD_WALK1;
    DLC_REPORT.spill = IPD_SPILL;
    DLC_REPORT.hit = IPD_HIT;
    DLC_REPORT.prime = IPD_PRIME;
    DLC_REPORT.origin = TICKS_READ();
    accu_after_cleanup(dlc_capture);
    if (!legacy) {
        dlc_saved_mask = *dlc_mi_mask;
        accu_on_cleanup(dlc_restore);
        *dlc_mi_mask = DLC_MI_CLEAR_MASK;
        *dlc_mi_mask = DLC_MI_SET_VI;
    }

    if ((uintptr_t)ipd_overlay_limit + sizeof *ipd_overlay_limit > IPD_WALK1 ||
        dlc_end - dlc_image > IPD_MAX_CODE / 4 || accu_refresh_devices_busy() ||
        (!legacy && !accu_guard_rcp_origin(&DLC_REPORT.origin))) {
        DLC_REPORT.flags |= BAD_SETUP;
    } else {
        ipd_seed_walks();
        accu_install_code((void *)IPD_CODE, dlc_image, 4 * (dlc_end - dlc_image));
        ipd_install(1, 0);
        dlc_sweep(visits, windows, cells, phases);
        if (!ipd_walks_intact())
            DLC_REPORT.flags |= BAD_DATA;
    }

    if (vi[9] || accu_refresh_devices_busy())
        DLC_REPORT.flags |= BAD_DEVICE;
    if (!DLC_REPORT.flags && DLC_REPORT.done == DLC_REPORT.count) {
        const bool scored = legacy ? dlc_score_legacy(visits, windows) : dlc_score_guarded(visits, windows, cells);
        if (!scored)
            DLC_REPORT.flags |= BAD_BEAM;
    }
    if (DLC_REPORT.flags)
        accu_exact(result, DLC_REPORT.flags, 0);
    else
        accu_exact(result, DLC_REPORT.done, DLC_REPORT.count);
}

static const struct accu_parameter_range dlc_ranges[] = {
    {DLC_FULL, DLC_FULL, 1, "Reciprocal line-edge sweep with both vertical windows"},
    {DLC_GUARDED, DLC_GUARDED, 1, "Guarded six-phase line-edge sweep"},
    {DLC_SHIFTED, DLC_SHIFTED, 1, "Guarded six-phase sweep with shifted Count origin"},
};
static const struct accu_parameters dlc_parameters = {
    .ranges = dlc_ranges, .range_count = sizeof dlc_ranges / sizeof *dlc_ranges,
};
const struct accu_test_meta accu_meta_2449 = {.parameters = &dlc_parameters};
