#include "test_policy.h"
#include "cache_victim.h"
#include "dcache_index_spacing.h"
#include "dcache_index.h"
#include "memory/memory_map.h"
#include "rdp/rdp_vi.h"

#include <rdk.h>
#include <string.h>

#include "dcache_index_spacing_fixture.inc"

enum {
    MODES = 2, GAPS = 5, BURSTS = 5, SUFFIXES = 2,
    ARMS_PER_MODE = GAPS * BURSTS * SUFFIXES * VARIANTS,
    ARMS = VISITS * MODES * ARMS_PER_MODE,
    PHASE_GAPS = 4, PHASE_ARMS_PER_OFFSET = PHASE_GAPS * SUFFIXES * VARIANTS,
    PHASE_ARMS = VISITS * MODES * PHASES * PHASE_ARMS_PER_OFFSET,
    FOURTH_VIDEO_MODES = 4, FOURTH_ROWS_PER_POINT = SUFFIXES * VARIANTS,
    COUNT_HALVES = 2, COUNT_CACHE_ARMS = VISITS * MODES * COUNT_HALVES * VARIANTS,
    COUNT_CP0_ARMS = VISITS * MODES * COUNT_HALVES * VARIANTS,
};

static const unsigned clocks[GAPS] = {0, 2, 4, 8, INDEX_SPACING_MAX_GAP};
/* The measured peak and its nearest coordinates from the original sweep. */
static const struct fourth_point { int8_t spacing, offset; } fourth_points[] = {
    {0, 12}, {0, 24}, {2, 0}, {2, 12}, {2, 24}, {4, -12}, {4, 0}, {4, 12}, {8, -24}, {8, -12},
};
enum {
    FOURTH_POINTS = sizeof fourth_points / sizeof *fourth_points,
    FOURTH_ARMS = VISITS * FOURTH_VIDEO_MODES * FOURTH_POINTS * FOURTH_ROWS_PER_POINT,
};

/* Same-population change from the zero-gap issue duration. The two VI
 * configurations have different stalls during a dense dirty burst. */
static const struct issue_bounds { int16_t min, max; } dirty_gap_delta[MODES][GAPS] = {
    {{0, 0}, {-1, 1}, {-1, 1}, {-1, 2}, {57, 62}},
    {{0, 0}, {-6, 6}, {-5, 5}, {-3, 3}, {26, 40}},
};
/* Keep the original small-data object so timing-sensitive resident state
 * in other overlays stays at the same cache indices. */
static const unsigned populations[] = {2, INDEX_SPACING_LINES};
struct spacing_report {
    uint32_t magic, version, count, failures, target, distinct, code, origin;
    struct sample samples[ARMS];
};
struct count_timing {
    struct timing time;
    uint32_t issue_previous, issue_next, order_previous, order_next, sync_next;
};

struct count_cache_row {
    struct sample sample;
    uint32_t visit, requested_half;
    struct count_timing timing;
};

struct count_cp0_row {
    uint32_t visit, requested_half, count, separated, errors, mi_before, mi_after;
    uint32_t begin, begin_next, end, end_next, raw, value, cause_before, cause_after;
};

struct count_report {
    uint32_t magic, version, cache_count, failures, target, distinct, code, origin, cp0_count;
    struct count_cache_row cache[COUNT_CACHE_ARMS];
    struct count_cp0_row cp0[COUNT_CP0_ARMS];
};

_Static_assert(offsetof(struct count_timing, issue_previous) == IX_ISSUE_PREVIOUS &&
               offsetof(struct count_timing, sync_next) == IX_SYNC_NEXT &&
               offsetof(struct count_cp0_row, cause_after) - offsetof(struct count_cp0_row, begin) ==
                   IX_CP0_CAUSE_AFTER &&
               sizeof(struct count_cache_row) == 240 && sizeof(struct count_cp0_row) == 60 &&
               sizeof(struct count_report) <= ACCU_probe_packet_BYTES, "Count phase capture layout");

struct fourth_witness { uint32_t origin, tag; };
struct fourth_capture {
    struct spacing_report report;
    struct fourth_witness witness[FOURTH_ARMS];
};
_Static_assert(PHASE_ARMS <= ARMS && (unsigned)FOURTH_ARMS <= ARMS &&
               sizeof(struct fourth_capture) <= ACCU_probe_packet_BYTES, "Capture size");
_Static_assert(sizeof(struct fourth_witness) == 8, "Fourth-line witness layout");
_Static_assert(offsetof(struct timing, invalid_errors) == IX_INVALID_ERRORS &&
               sizeof(struct timing) == IX_TIMING_BYTES && sizeof(struct sample) == 156,
               "Capture layout");
extern void accu_index_cp0_trial(volatile uint32_t *stamps, unsigned mode);
static int32_t issue_delta(volatile const struct timing *base, volatile const struct timing *other)
{
    return (int32_t)(other->issue_end - other->issue_begin) -
           (int32_t)(base->issue_end - base->issue_begin);
}

static bool admission_in_bounds(volatile const struct sample *sample, int32_t issue)
{
    switch (sample->burst) {
    case 1:
        return accu_timing_in_range(issue, 1, 3);
    case 2:
        return accu_timing_in_range(issue, 3, 5);
    case 3:
        return accu_timing_in_range(issue, 4, 8);
    case 4:
        if (sample->spacing == 0)
            return accu_timing_in_range(issue, 8, 12);

        if (sample->visible && sample->spacing == 4)
            return accu_timing_in_range(issue, 18, 24); /* Calibrated at intersecting 327–328 Count openings. */
        return accu_timing_in_range(issue, 6, 10);
    default:
        return (sample->visible || sample->spacing != INDEX_SPACING_MAX_GAP || accu_timing_in_range(issue, 31, 33));
    }
}

static uint32_t score_pair(volatile const struct sample *first, volatile const struct sample *second,
                           bool score_admission)
{
    volatile const struct timing *clean = first->dirty ? &second->time : &first->time;
    volatile const struct timing *dirty = first->dirty ? &first->time : &second->time;
    if (!phases_overlap(clean, dirty, clean->issue_begin, dirty->issue_begin) ||
        !phases_overlap(clean, dirty, clean->order_begin, dirty->order_begin))
        return BAD_PAIR_PHASE;

    const int32_t issue = issue_delta(clean, dirty);
    const bool legacy_suffix = first->burst == 2 || first->burst == INDEX_SPACING_LINES;
    const int32_t ordered = (int32_t)(dirty->order_end - dirty->order_begin) -
                            (int32_t)(clean->order_end - clean->order_begin);
    const bool same_final_sync = dirty->sync_end - dirty->order_end == clean->sync_end - clean->order_end;
    const bool issue_ok = !score_admission || admission_in_bounds(first, issue);
    return !issue_ok || (legacy_suffix && !accu_timing_in_range(ordered, -1, 2)) ||
                   !accu_timing_in_range(dirty->sync_end - dirty->order_end, clean->sync_end - clean->order_end,
                                         clean->sync_end - clean->order_end) ||
                   !same_final_sync
               ? BAD_TIMING
               : 0;
}

static uint32_t score_spacing(volatile const struct sample *zero, volatile const struct sample *sample,
                              unsigned gap)
{
    volatile const struct timing *base = &zero->time;
    volatile const struct timing *other = &sample->time;
    if (!phases_overlap(base, other, base->issue_begin, other->issue_begin))
        return BAD_PAIR_PHASE;

    const int32_t expected = (INDEX_SPACING_LINES - 1) * clocks[gap] / 2;
    const struct issue_bounds bounds = sample->dirty ? dirty_gap_delta[sample->visible][gap] :
                                                       (struct issue_bounds){expected - 1, expected + 1};
    const int32_t delta = issue_delta(base, other);
    return !accu_timing_in_range(delta, bounds.min, bounds.max) ? BAD_TIMING : 0;
}

static uint32_t score_spacing_group(volatile struct sample *group, bool reverse)
{
    const unsigned per_gap = BURSTS * SUFFIXES * VARIANTS;
    uint32_t failures = 0;
    for (unsigned gap = 1; gap < GAPS; ++gap)
        for (unsigned arm = per_gap - SUFFIXES * VARIANTS; arm < per_gap; ++arm) {
            const unsigned spaced_arm = gap * per_gap + arm;
            volatile const struct sample *zero = &group[reverse ? ARMS_PER_MODE - 1 - arm : arm];
            volatile struct sample *s = &group[reverse ? ARMS_PER_MODE - 1 - spaced_arm : spaced_arm];
            if (!((zero->errors | s->errors) & ~BAD_TIMING))
                s->errors |= score_spacing(zero, s, gap);
            failures |= s->errors;
        }
    return failures;
}

static void measure_arm(volatile struct sample *s, int32_t phase_offset, volatile struct fourth_witness *fourth,
                        volatile struct count_timing *count, unsigned half)
{
    prepare_data(fourth ? 4 : s->burst, fourth || s->dirty);
    if (fourth) {
        volatile uint32_t *const ram = UncachedAddr(accu_dcache_scratch);
        ram[DATA_WORD + (INDEX_SPACING_LINES - 1) * LINE_WORDS] = INDEX_SPACING_DIRTY | (INDEX_SPACING_LINES - 1);
        barrier();
    }

    const uint32_t *entry = prepare_code(s->spacing);
    spacing_runner *const run = (void *)ACCU_SCRATCH(index_spacing_runner);
    const unsigned args = (fourth ? 4 : s->burst) | (s->dirty ? INDEX_SPACING_DIRTY_FLAG : 0) |
                          (s->read ? INDEX_SPACING_READ_FLAG : 0) | (half ? INDEX_SPACING_COUNT_SLIDE : 0);
    s->before = devices();
    if (!quiet(s->before, s->visible) || reg(0xa430000cu) != MI_VI) {
        s->errors = BAD_DEVICE;
        return;
    }

    uint32_t saved_tag = 0;
    if (fourth)
        __asm__ volatile("mfc0 %0,$28" : "=r"(saved_tag));
    const unsigned result = run(accu_dcache_scratch + DATA_WORD, count ? &count->time : &s->time, entry, args);
    if (count)
        s->time = count->time;
    if (fourth) {
        uint32_t tag;
        __asm__ volatile("mfc0 %0,$28" : "=r"(tag));
        __asm__ volatile("mtc0 %0,$28; nop; nop; nop" :: "r"(saved_tag) : "memory");
        fourth->tag = tag;
    }

    if (result) {
        s->errors = BAD_EDGE;
        return;
    }
    s->after = devices();
    if (!quiet(s->after, s->visible))
        s->errors |= BAD_DEVICE;
    volatile const struct timing *t = &s->time;
    if (!(s->after.mi & MI_VI) || (t->line_after_order & 0x3fe) != INDEX_SPACING_BEAM ||
        (t->line_end & 0x3fe) != INDEX_SPACING_BEAM)
        s->errors |= BAD_VIDEO;

    const uint32_t edge_width = t->edge_after - t->edge_before;
    if (!edge_width || edge_width > 10 || !ordered_counts(t))
        s->errors |= BAD_COUNTS;
    /* Apply the original gates relative to the selected epoch. */
    const uint32_t epoch = t->edge_after + phase_offset;
    const uint32_t issue_age = t->issue_begin - epoch;
    const uint32_t order_age = t->order_begin - epoch;
    /* At the latest launch the epoch wait changes the gate's exit phase. */
    const bool latest = phase_offset == PHASES / 2 * PHASE_STEP;
    const unsigned issue_min = count ? 325 : 327 - latest;
    const unsigned issue_max = count ? 331 : 328 + latest;
    if (issue_age < issue_min || issue_age > issue_max)
        s->errors |= BAD_ISSUE_PHASE;
    if (order_age < 838 || order_age > (count ? 845 : 844))
        s->errors |= BAD_ORDER_PHASE;
    volatile const uint32_t *ram = UncachedAddr(accu_dcache_scratch);
    if (t->prime_errors || t->writeback_errors || t->invalid_errors ||
        t->value != (s->read ? DISTINCT_TAG : 0) ||
        ram[BEFORE] != GUARD_TAG || ram[AFTER] != ~GUARD_TAG || ram[DISTINCT_WORD] != DISTINCT_TAG)
        s->errors |= BAD_DATA;

    if (fourth) {
        const uint32_t backing = PhysicalAddr(accu_dcache_scratch + DATA_WORD +
                                             (INDEX_SPACING_LINES - 1) * LINE_WORDS);
        /* Index Load Tag D reports valid for either writeback state. */
        const uint32_t expected = ((backing & 0x1ffff000u) >> 4) | 0xc0u;
        if ((fourth->tag & 0xffffffc0u) != expected)
            s->errors |= BAD_DATA;
    }
    for (unsigned i = 0; i <= INDEX_SPACING_LINES; ++i)
        for (unsigned w = 1; w < LINE_WORDS; ++w)
            if (ram[DATA_WORD + i * LINE_WORDS + w] != neighbor(i, w))
                s->errors |= BAD_DATA;
}

static void measure(volatile struct sample *s, int32_t phase_offset, volatile struct fourth_witness *fourth)
{
    measure_arm(s, phase_offset, fourth, NULL, 0);
}

static uint32_t score_scanout_peak(volatile struct sample *visible, volatile const struct sample *blank)
{
    uint32_t failed = 0;
    for (unsigned read = 0; read < SUFFIXES; ++read) {
        volatile struct sample *v = visible + read * VARIANTS;
        volatile const struct sample *b = blank + read * VARIANTS;
        if (v[0].errors || v[1].errors || b[0].errors || b[1].errors)
            continue;
        for (unsigned i = 0; i < VARIANTS; ++i)
            for (unsigned j = 0; j < VARIANTS; ++j)
                if (!phases_overlap(&v[i].time, &b[j].time, v[i].time.issue_begin, b[j].time.issue_begin))
                    v[1].errors |= BAD_PAIR_PHASE;

        const unsigned clean = v[0].dirty;
        const unsigned dirty = clean ^ 1;
        const int32_t difference = issue_delta(&v[clean].time, &v[dirty].time) -
                                   issue_delta(&b[clean].time, &b[dirty].time);
        /* Four durations contribute to the contrast. Require a rise
         * above the two-Count combined quantization allowance. */
        if (!v[1].errors && difference <= 2)
            v[1].errors = BAD_TIMING;
        failed |= v[1].errors;
    }
    return failed;
}

__attribute__((noinline, section(".text.accu64.after_timing.index_spacing_phases")))
static void measure_phase_sweep(volatile struct spacing_report *p, volatile uint32_t *runner)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned order = 0; order < MODES; ++order) {
            const bool visible = order ^ visit;
            if (!setup_video(visible, 0)) {
                p->failures |= BAD_VIDEO;
                return;
            }
            for (unsigned i = 0; i < PHASES; ++i) {
                const unsigned phase = visit ? PHASES - 1 - i : i;
                const int32_t offset = ((int32_t)phase - PHASES / 2) * PHASE_STEP;
                set_launch_phase(runner, offset);
                volatile struct sample *group = &p->samples[p->count];
                for (unsigned n = 0; n < PHASE_ARMS_PER_OFFSET; ++n) {
                    const unsigned arm = visit ? PHASE_ARMS_PER_OFFSET - 1 - n : n;
                    const unsigned index = p->count;
                    volatile struct sample *s = &p->samples[index];
                    s->sequence = index;
                    s->visible = visible;
                    s->dirty = arm % VARIANTS;
                    s->read = arm / VARIANTS % SUFFIXES;
                    s->burst = 4;
                    const unsigned gap = arm / (VARIANTS * SUFFIXES);
                    s->spacing = clocks[gap];
                    measure(s, offset, NULL);
                    if ((n & 1) && !s->errors && !s[-1].errors)
                        s->errors = score_pair(&s[-1], s, !visible || !offset);
                    p->failures |= s->errors;
                    p->count = index + 1;
                }
                if (order && offset && offset != -PHASE_STEP) {
                    const unsigned peak = offset < 0 ? 3 : offset == PHASE_STEP ? 1 : 0;
                    const unsigned slot = visit ? PHASE_GAPS - 1 - peak : peak;
                    group += slot * SUFFIXES * VARIANTS;
                    volatile struct sample *previous = group - PHASES * PHASE_ARMS_PER_OFFSET;
                    p->failures |= score_scanout_peak(visible ? group : previous,
                                                      visible ? previous : group);
                }
            }
        }
}

__attribute__((section(".text.accu64.after_timing.index_spacing_fourth")))
static uint32_t score_fourth_sweep(volatile struct spacing_report *p)
{
    enum { PER_MODE = FOURTH_POINTS * FOURTH_ROWS_PER_POINT, PER_VISIT = FOURTH_VIDEO_MODES * PER_MODE };
    uint32_t failed = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned origin = 0; origin < FOURTH_VIDEO_MODES / MODES; ++origin)
            for (unsigned point = 0; point < FOURTH_POINTS; ++point)
                for (unsigned read = 0; read < SUFFIXES; ++read) {
                    const unsigned base = origin * MODES * PER_MODE + point * FOURTH_ROWS_PER_POINT + read * VARIANTS;
                    const unsigned start = visit * PER_VISIT + (visit ? PER_VISIT - 1 - base : base);
                    volatile struct sample *const b3 = &p->samples[start];
                    volatile struct sample *const b4 = b3 + (visit ? -1 : 1);
                    volatile struct sample *const v3 = b3 + (visit ? -PER_MODE : PER_MODE);
                    volatile struct sample *const v4 = v3 + (visit ? -1 : 1);
                    if (!(b3->errors || b4->errors)) {
                        const int32_t blank = issue_delta(&b3->time, &b4->time);
                        if ((b4->spacing == 0 ? !accu_timing_in_range(blank, 3, 6)
                                              : !accu_timing_in_range(blank, 0, 4)))
                            b4->errors |= BAD_TIMING;
                    }
                    const struct fourth_point *const phase = &fourth_points[point];
                    if (!origin && phase->offset + 6 * phase->spacing == 24 &&
                        !(b3->errors || b4->errors || v3->errors || v4->errors)) {
                        volatile const struct timing *const blank[] = {&b3->time, &b4->time};
                        volatile const struct timing *const visible[] = {&v3->time, &v4->time};
                        for (unsigned i = 0; i < VARIANTS; ++i)
                            for (unsigned j = 0; j < VARIANTS; ++j)
                                if (!phases_overlap(blank[i], visible[j],
                                                    blank[i]->issue_begin, visible[j]->issue_begin))
                                    v4->errors |= BAD_PAIR_PHASE;
                        /* Four intervals contribute Count rounding to the contrast. */
                        if ((!v4->errors &&
                             !accu_timing_at_least(
                                 issue_delta(visible[0], visible[1]) - issue_delta(blank[0], blank[1]), (2) + 1)))
                            v4->errors |= BAD_TIMING;
                    }
                    failed |= b4->errors | v4->errors;
                }
    return failed;
}

__attribute__((noinline, section(".text.accu64.after_timing.index_spacing_fourth")))
static void measure_fourth_sweep(volatile struct fourth_capture *capture, volatile uint32_t *runner)
{
    volatile struct spacing_report *const p = &capture->report;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned order = 0; order < FOURTH_VIDEO_MODES; ++order) {
            const unsigned mode = visit ? FOURTH_VIDEO_MODES - 1 - order : order;
            const bool visible = mode & 1;
            const unsigned shift = mode & 2 ? INDEX_SPACING_ORIGIN_SHIFT : 0;
            if (!setup_video(visible, shift)) {
                p->failures |= BAD_VIDEO;
                return;
            }
            for (unsigned point = 0; point < FOURTH_POINTS; ++point) {
                const unsigned i = visit ? FOURTH_POINTS - 1 - point : point;
                const int32_t offset = fourth_points[i].offset;
                set_launch_phase(runner, offset);
                for (unsigned n = 0; n < FOURTH_ROWS_PER_POINT; ++n) {
                    const unsigned arm = visit ? FOURTH_ROWS_PER_POINT - 1 - n : n;
                    const unsigned index = p->count;
                    volatile struct sample *const s = &p->samples[index];
                    s->sequence = index;
                    s->visible = visible;
                    s->spacing = fourth_points[i].spacing;
                    s->dirty = arm % VARIANTS;
                    s->burst = 3 + s->dirty;
                    s->read = arm / VARIANTS;
                    capture->witness[index].origin = vi[1];
                    measure(s, offset, &capture->witness[index]);
                    if (capture->witness[index].origin != p->origin + shift ||
                        vi[1] != p->origin + shift || vi[2] != 320)
                        s->errors |= BAD_VIDEO;
                    if ((n & 1) && !s->errors && !s[-1].errors)
                        s->errors = score_pair(&s[-1], s, false);
                    p->failures |= s->errors;
                    p->count = index + 1;
                }
            }
        }
}

static uint32_t count_half_errors(volatile const struct count_cache_row *r)
{
    const volatile struct count_timing *c = &r->timing;
    const volatile struct timing *t = &c->time;
    return t->issue_begin - c->issue_previous != 1 - r->requested_half || c->issue_next - t->issue_end > 1 ||
           t->order_begin - c->order_previous > 1 || c->order_next - t->order_end > 1 ||
           c->sync_next - t->sync_end > 1 ? BAD_COUNTS : 0;
}

/* A Count tick spans two CPU clocks. Keep the uncertainty in the launch phase
 * when deciding whether two spacings can be compared. */
static bool count_apertures_overlap(volatile const struct count_cache_row *first, bool order)
{
    int32_t lo = 0, hi = INT32_MAX;
    for (unsigned i = 0; i < COUNT_HALVES * VARIANTS; ++i) {
        const volatile struct count_timing *c = &first[i].timing;
        const volatile struct timing *t = &c->time;
        const uint32_t start = order ? t->order_begin : t->issue_begin;
        const uint32_t previous = order ? c->order_previous : c->issue_previous;
        const int32_t half = 1 - (int32_t)(start - previous);
        /* The IP2 brackets have Count resolution. Include both possible
         * halves at each edge of the bracket. */
        const int32_t begin = 2 * (int32_t)(start - t->edge_after) + half - 1;
        const int32_t end = 2 * (int32_t)(start - t->edge_before) + half;
        if (begin > lo)
            lo = begin;
        if (end < hi)
            hi = end;
    }
    return lo <= hi;
}

static void measure_count_sweep(volatile struct count_report *p)
{
    /* Select both issue halves around the legacy aperture without
     * changing the generated CACHE body or its addresses. */
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            const bool visible = mode ^ visit;
            if (!setup_video(visible, 0)) {
                p->failures |= BAD_VIDEO;
                return;
            }
            volatile struct count_cache_row *const group = &p->cache[p->cache_count];
            uint32_t errors = 0;
            for (unsigned n = 0; n < COUNT_HALVES * VARIANTS; ++n) {
                const unsigned arm = visit ? COUNT_HALVES * VARIANTS - 1 - n : n;
                const unsigned index = p->cache_count;
                volatile struct count_cache_row *const row = &p->cache[index];
                volatile struct sample *const s = &row->sample;
                row->visit = visit;
                row->requested_half = arm / VARIANTS;
                s->sequence = index;
                s->visible = visible;
                s->spacing = visible ? 4 : 8;
                s->burst = visible ? 4 : INDEX_SPACING_LINES;
                s->read = !visible;
                s->dirty = arm % VARIANTS;
                measure_arm(s, 0, NULL, &row->timing, row->requested_half);
                s->errors |= count_half_errors(row);
                errors |= s->errors;
                p->cache_count = index + 1;
            }
            if (!errors && (!count_apertures_overlap(group, false) || !count_apertures_overlap(group, true)))
                errors |= BAD_PAIR_PHASE;
            p->failures |= errors;
        }

    /* Mask MI sources so Cause.IP2 stays stable throughout the register
     * comparison. The test harness restores the original mask. */
    *(volatile uint32_t *)0xa430000cu = 0x555u;
    barrier();
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned n = 0; n < MODES * COUNT_HALVES * VARIANTS; ++n) {
            const unsigned mode = visit ? MODES * COUNT_HALVES * VARIANTS - 1 - n : n;
            volatile struct count_cp0_row *const r = &p->cp0[p->cp0_count];
            r->visit = visit;
            r->requested_half = mode & 1;
            r->count = (mode >> 1) & 1;
            r->separated = mode >> 2;
            r->mi_before = reg(0xa4300008u);
            accu_index_cp0_trial(&r->begin, mode);
            r->mi_after = reg(0xa4300008u);
            const uint32_t opening_half = r->begin_next - r->begin;
            const uint32_t closing_half = r->end_next - r->end;
            const uint32_t elapsed = r->end - r->begin;
            if (opening_half != r->requested_half || closing_half > 1 || elapsed < IX_CP0_REPETITIONS) {
                r->errors |= BAD_COUNTS;
            } else {
                const uint32_t clocks = 2 * elapsed + closing_half - opening_half;
                const unsigned expected = 3 + IX_CP0_REPETITIONS * (r->separated ? 4 : 5);
                if (!accu_timing_in_range(clocks, expected, expected))
                    r->errors |= BAD_TIMING;
            }
            if (r->mi_before != r->mi_after || reg(0xa430000cu) ||
                ((r->cause_before | r->cause_after) & INDEX_SPACING_CAUSE_IP2))
                r->errors |= BAD_DEVICE;
            if (r->count) {
                const uint32_t sampled = r->raw - r->begin;
                /* An adjacent SUBU can consume the earlier Count value
                 * one half before the value retained in the GPR. */
                const uint32_t advance = !r->separated && opening_half == 1;
                if (sampled > elapsed || r->value + advance != sampled)
                    r->errors |= BAD_DATA;
            } else if (r->raw != r->cause_before || r->raw != r->cause_after ||
                       r->value != (r->raw & INDEX_SPACING_CAUSE_IP2)) {
                r->errors |= BAD_DATA;
            }
            p->failures |= r->errors;
            ++p->cp0_count;
        }
}

static void accu_index_spacing_count(struct accu_result *result)
{
    void *const runner = ACCU_SCRATCH(index_spacing_runner);
    data_cache_hit_writeback_invalidate(runner, INDEX_SPACING_RUNNER_BYTES);
    volatile uint32_t *const runner_ram = UncachedAddr(runner);
    for (unsigned i = 0; i < INDEX_SPACING_RUNNER_BYTES / sizeof *runner_ram; ++i)
        runner_ram[i] = accu_index_spacing_count_runner[i];
    barrier();
    inst_cache_hit_invalidate(runner, INDEX_SPACING_RUNNER_BYTES);

    struct count_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    memset(report, 0, sizeof *report);
    data_cache_hit_writeback_invalidate(report, sizeof *report);
    volatile struct count_report *const p = UncachedAddr(report);
    p->magic = 0x49585331;
    p->version = 7;
    p->target = PhysicalAddr(accu_dcache_scratch + DATA_WORD);
    p->distinct = PhysicalAddr(accu_dcache_scratch + DISTINCT_WORD);
    p->code = PhysicalAddr(accu_dcache_scratch + CODE_WORD);
    p->origin = PhysicalAddr(SCANOUT);

    data_cache_hit_writeback_invalidate(SCANOUT, sizeof SCANOUT);
    volatile uint16_t *const pixels = UncachedAddr(SCANOUT);
    for (unsigned i = 0; i < sizeof SCANOUT / sizeof *pixels; ++i)
        pixels[i] = 0x296b;
    barrier();
    measure_count_sweep(p);
    if (p->cache_count != COUNT_CACHE_ARMS || p->cp0_count != COUNT_CP0_ARMS)
        p->failures |= BAD_COMPLETE;
    barrier();

    accu_probe_capture(ACCU_INDEX_SPACING_ID, report, sizeof *report);
    accu_exact_scored(result, p->failures, BAD_TIMING);
}

__attribute__((noinline)) static void accu_index_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim_vi_irq(result))
        return;
    const unsigned profile = accu_test_argument();

    if (profile == ACCU_INDEX_SPACING_COUNT_MODE) {
        accu_index_spacing_count(result);
        return;
    }
    const bool fourth = profile == ACCU_INDEX_SPACING_FOURTH_MODE;
    const bool phase_sweep = profile == ACCU_INDEX_SPACING_PHASE_MODE;
    const uint32_t *const program = fourth ? accu_index_spacing_fourth_runner : accu_index_spacing_runner;
    void *const runner = ACCU_SCRATCH(index_spacing_runner);
    data_cache_hit_writeback_invalidate(runner, INDEX_SPACING_RUNNER_BYTES);

    volatile uint32_t *const runner_ram = UncachedAddr(runner);
    for (unsigned i = 0; i < INDEX_SPACING_RUNNER_BYTES / sizeof *runner_ram; ++i)
        runner_ram[i] = program[i];
    barrier();
    inst_cache_hit_invalidate(runner, INDEX_SPACING_RUNNER_BYTES);

    struct spacing_report *report = (void *)ACCU_SCRATCH(probe_packet);
    const size_t bytes = fourth ? sizeof(struct fourth_capture) : sizeof *report;
    memset(report, 0, bytes);
    data_cache_hit_writeback_invalidate(report, bytes);
    volatile struct spacing_report *p = UncachedAddr(report);
    p->magic = 0x49585331;
    const unsigned count = fourth ? FOURTH_ARMS : phase_sweep ? PHASE_ARMS : ARMS;
    p->version = fourth ? 6 : phase_sweep ? 5 : 4;
    p->target = PhysicalAddr(accu_dcache_scratch + DATA_WORD);
    p->distinct = PhysicalAddr(accu_dcache_scratch + DISTINCT_WORD);
    p->code = PhysicalAddr(accu_dcache_scratch + CODE_WORD);
    p->origin = PhysicalAddr(SCANOUT);

    const unsigned scanout_bytes = sizeof SCANOUT + (fourth ? INDEX_SPACING_ORIGIN_SHIFT : 0);
    data_cache_hit_writeback_invalidate(SCANOUT, scanout_bytes);
    volatile uint16_t *pixels = UncachedAddr(SCANOUT);
    for (unsigned i = 0; i < scanout_bytes / sizeof *pixels; ++i)
        pixels[i] = 0x296b;
    barrier();
    if (fourth) {
        measure_fourth_sweep((volatile void *)p, runner_ram);
        if (p->count == FOURTH_ARMS)
            p->failures |= score_fourth_sweep(p);
        goto done;
    }

    if (phase_sweep) {
        measure_phase_sweep(p, runner_ram);
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned order = 0; order < MODES; ++order) {
            unsigned visible = order ^ visit;
            if (!setup_video(visible, 0)) {
                p->failures |= BAD_VIDEO;
                goto done;
            }
            volatile struct sample *group = &p->samples[p->count];
            for (unsigned n = 0; n < ARMS_PER_MODE; ++n) {
                unsigned arm = visit ? ARMS_PER_MODE - 1 - n : n;
                const unsigned population = arm / (VARIANTS * SUFFIXES) % BURSTS;
                const unsigned gap = arm / (VARIANTS * SUFFIXES * BURSTS);
                unsigned index = p->count;
                volatile struct sample *s = &p->samples[index];
                s->sequence = index;
                s->visible = visible;
                s->dirty = arm % VARIANTS;
                s->read = arm / VARIANTS % SUFFIXES;
                s->burst = population == 1 || population == BURSTS - 1 ?
                           populations[population == BURSTS - 1] : population + 1;
                s->spacing = clocks[gap];
                measure(s, 0, NULL);
                if ((n & 1) && !s->errors && !s[-1].errors)
                    s->errors = score_pair(&s[-1], s, true);
                p->failures |= s->errors;
                p->count = index + 1;
            }
            p->failures |= score_spacing_group(group, visit != 0);
        }
done:
    if (p->count != count)
        p->failures |= BAD_COMPLETE;
    barrier();

    accu_probe_capture(ACCU_INDEX_SPACING_ID, report,
                       fourth ? bytes : offsetof(struct spacing_report, samples) + count * sizeof(struct sample));
    accu_exact_scored(result, p->failures, BAD_TIMING);
}

__attribute__((section(".text.accu64.after_timing.index_spacing_dispatch")))
static void accu_index_spacing_dispatch(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_INDEX_SPACING_PUBLICATION_MODE)
        accu_index_publication(result);
    else
        accu_index_spacing(result);
}

static const struct accu_parameter_range ranges_1361[] = {
    {0x1, 0x4, 1, "Index spacing"},
};

static const struct accu_parameters parameters_1361 = {
    .ranges = ranges_1361,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1361 = {
    .parameters = &parameters_1361
};

ACCU_TEST_TABLE(accu_index_spacing_tests) = {
    ACCU_ON_DEMAND(ACCU_INDEX_SPACING_ID, "cpu.dcache-index-writeback-spacing", accu_index_spacing_dispatch, .meta = &accu_meta_1361),
    {0},
};
