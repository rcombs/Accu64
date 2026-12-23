#include <inttypes.h>
#include "dcache_index.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    LINE_BYTES = 16, CACHE_BYTES = LINE_BYTES * DCACHE_INDICES,
    DPC_ACTIVE = 0x740,
    INDEX_CLEAN_CLOCKS = 5123,
    INDEX_PREFIX_BASE = 256,
    /* H_SYNC 1023 at the nominal NTSC oscillator frequency. */
    INDEX_FAST_PERIOD = 986,
    INDEX_NATIVE_H_SYNC = 3093, INDEX_NATIVE_PERIOD = 2979,
    INDEX_LONG_H_SYNC = 4095, INDEX_LONG_PERIOD = 3944,
    INDEX_LONG_EXACT_PREFIX = 263,
    INDEX_FIRST_ROW_TURN = 132, INDEX_SECOND_ROW_TURN = 260, INDEX_THIRD_ROW_TURN = 388,
    INDEX_WAVE_CLOCKS = 10756, INDEX_HSYNC_MAX_EXTRA = 6,
    INDEX_HSYNC_MARKER_EXTRA = 8, INDEX_HSYNC_SERVICE_MARGIN = 21,
    INDEX_WAVE_LAST = DCACHE_INDICES - DCACHE_INDEX_WAVE_COUNT,
    INDEX_WAVE_STRIDE = DCACHE_INDEX_WAVE_COUNT - 1,
    INDEX_WAVE_WINDOWS = (DCACHE_INDICES - 2 + INDEX_WAVE_STRIDE - 1) / INDEX_WAVE_STRIDE,
    INDEX_CLOSE_SCOPE = 1, INDEX_CLOSE_COHORT = 8, INDEX_CLOSE_VISITS = 2 * INDEX_CLOSE_COHORT,
};
ACCU_SCRATCH_CHECK(dcache_scratch, (CACHE_BYTES / 4) * sizeof(uint32_t), CACHE_BYTES);
/* One padding word separates the saved doublewords from the 13 marks. */
ACCU_SCRATCH_CHECK(dcache_index_wave, 8 * sizeof(uint64_t) + (DCACHE_INDEX_WAVE_COUNT + 1) * sizeof(uint32_t), 8);
_Static_assert(ACCU_dcache_index_wave_OFFSET + ACCU_dcache_index_wave_BYTES == ACCU_dcache_index_guard_OFFSET &&
               ACCU_dcache_index_wave_OFFSET - ACCU_dcache_index_sample_OFFSET == DCACHE_INDEX_WAVE_SAVE,
               "Wave registers and snapshots must share one RDRAM page");
ACCU_SCRATCH_CHECK(dcache_index_guard, sizeof(struct dcache_index_guard), 4);
_Static_assert(ACCU_dcache_index_guard_OFFSET + sizeof(struct dcache_index_guard) ==
               ACCU_dcache_index_sample_OFFSET, "Guard and sample placement");
ACCU_SCRATCH_CHECK(dcache_index_sample, sizeof(struct dcache_index_sample), 4);
_Static_assert((ACCU_SCRATCH_BASE + ACCU_dcache_index_sample_OFFSET) % DCACHE_INDEX_RDRAM_PAGE_BYTES +
               sizeof(struct dcache_index_sample) <= DCACHE_INDEX_RDRAM_PAGE_BYTES,
               "Index sweep snapshots must stay within one RDRAM page");
/* Keep reporting storage after the qualified RDRAM working sets. */
static struct dcache_index_trace index_traces[DCACHE_INDEX_ARMS]
    __attribute__((aligned(16), section(".accu64_trace_state.dcache_index")));
static bool index_ready[DCACHE_INDEX_ARMS];

static volatile uint32_t *const dpc_status = (void *)0xa410000cu;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pi_status = (void *)0xa4600010u;
static volatile uint32_t *const si_status = (void *)0xa4800018u;
static volatile uint32_t *const vi_control = (void *)0xa4400000u;
static uint32_t saved_vi, saved_ai;
static bool saved_geometry;
#define AI_ENABLED UINT32_C(0x02000000)

extern void accu_index_sweep(const uint32_t *cached, volatile uint32_t *backing, unsigned dirty,
                             volatile struct dcache_index_sample *sample);
_Static_assert(offsetof(struct dcache_index_sample, before) == DCACHE_INDEX_BEFORE &&
               offsetof(struct dcache_index_sample, after) == DCACHE_INDEX_AFTER &&
               offsetof(struct dcache_index_sample, halves) == DCACHE_INDEX_HALVES,
               "Sweep readback layout");

volatile const struct dcache_index_trace *accu_dcache_index_trace(unsigned id)
{
    unsigned arm = id - DCACHE_INDEX_FIRST;
    return arm < DCACHE_INDEX_ARMS && index_ready[arm] ? UncachedAddr(&index_traces[arm]) : NULL;
}

static void restore_devices(void)
{
    ai[2] = saved_ai;
    if (saved_geometry)
        accu_probe_restore_video();
    else
        *vi_control = saved_vi;
}

static bool quiet(volatile const struct dcache_index_devices *a)
{
    return (a->sp & 0xdu) == 1 && !(a->dpc & DPC_ACTIVE) &&
           !a->ai_length && !(a->ai & AI_ENABLED) && !(a->pi & 3u) && !(a->si & 3u) && !a->vi;
}

static uint32_t sweep_clocks(uint32_t count, uint32_t halves)
{
    return 2 * count + (halves >> 1) - (halves & 1);
}

static const uint16_t index_long_checks[] = {
    1, 2, 3, 4, 5, 6,
    127, 128, 129, 130, 131, 132, 133,
    255, 256, 257, 258, 259, 260, 261, 262,
};

static unsigned index_profile_prefix(unsigned dirty, unsigned step, unsigned step_count)
{
    if (dirty == DCACHE_INDICES)
        return index_long_checks[step];
    /* The compact 128-dirty-line row checks startup and the transition
       back to clean operations. The full profile checks every prefix. */
    return step_count == 8 && step >= 6 ? 122 + step : step + 1;
}

static unsigned index_prefix_clocks(unsigned prefix, unsigned dirty)
{
    const unsigned active = prefix < dirty ? prefix : dirty;
    /* Each clean operation takes 10 clocks. The initial four writebacks
       add four apiece, the fifth adds seven, and service adds eleven
       per operation after that. Compare every dirty prefix separately. */
    const unsigned extra = active <= 4 ? 4 * active : 23 + 11 * (active - 5);
    /* The pending writes hide the page turn from the first three
       operations on each new page. The fourth operation pays it. */
    const unsigned page_turn = 11 * (active >= INDEX_FIRST_ROW_TURN) +
                               10 * (active >= INDEX_SECOND_ROW_TURN) +
                               11 * (active >= INDEX_THIRD_ROW_TURN);
    return 3 + 10 * prefix + extra + page_turn;
}

static bool index_clear_of_horizontal_edge(const volatile struct dcache_index_guard *guard,
                                           unsigned busy_count)
{
    const uint32_t age = guard->opening - guard->upper;
    const uint32_t period = guard->period;
    const uint32_t phase = age % period;
    const uint32_t bracket = guard->upper - guard->lower;

    /* Allow 1/512 relative error (1953 ppm), including rounding the
       nominal period to whole Count ticks. Project both edges from the
       observed BANK bracket, which precedes the timer gate. */
    const uint32_t error = (age + period + 511) / 512 + 2;
    return bracket <= 128 && phase >= error + 32 &&
           phase + busy_count + bracket + error + 32 < period;
}

struct index_hsync_window {
    int32_t lower, upper;
};

static bool index_hsync_window(const volatile struct dcache_index_guard *guard,
                               struct index_hsync_window *window)
{
    const uint32_t age = guard->opening - guard->upper;
    const uint32_t bracket = guard->upper - guard->lower;
    if (age > TICKS_FROM_MS(3) || bracket > 128)
        return false;

    /* Compute the physical line position from the nominal period even
       when testing a biased launch estimate. The lower bound propagates
       the complete BANK bracket. Allow 1/512 for error and drift. */
    const int32_t next = INDEX_LONG_PERIOD - age % INDEX_LONG_PERIOD;
    const int32_t error = (age + next + INDEX_LONG_PERIOD + 511) / 512 + 2;
    const int32_t lower = 2 * (next - (int32_t)bracket - error);
    const int32_t upper = 2 * (next + error) + 1;
    if (upper - 2 * INDEX_LONG_PERIOD + INDEX_HSYNC_SERVICE_MARGIN >= 0 ||
        lower + 2 * INDEX_LONG_PERIOD - INDEX_HSYNC_SERVICE_MARGIN <= INDEX_WAVE_CLOCKS + INDEX_HSYNC_MAX_EXTRA)
        return false;
    window->lower = lower - INDEX_HSYNC_SERVICE_MARGIN;
    window->upper = upper + INDEX_HSYNC_SERVICE_MARGIN;
    return window->lower > 0 && window->upper < INDEX_WAVE_CLOCKS;
}

static int32_t index_wave_marker(unsigned iteration)
{
    /* The branch-slot Count witness is one CPU clock before the
       corresponding prefix's ordinary closing read. */
    return index_prefix_clocks(iteration, DCACHE_INDICES) - 1;
}

static bool index_score_wave(struct accu_result *result, volatile struct dcache_index_wave_report *report,
                             const volatile struct dcache_index_guard *guard,
                             const volatile uint32_t *stamps, unsigned half, int32_t clocks, int32_t baseline)
{
    struct index_hsync_window window;
    if (!index_hsync_window(guard, &window))
        return false;

    const int32_t excess = clocks - baseline;
    accu_timing_check(result, clocks, baseline, baseline + INDEX_HSYNC_MAX_EXTRA);
    const int32_t tail = excess >= 0 && excess <= INDEX_HSYNC_MAX_EXTRA ? excess : 0;

    if (!report->sweeps || (unsigned)window.lower < report->edge_lo)
        report->edge_lo = window.lower;
    if (!report->sweeps || (unsigned)window.upper > report->edge_hi)
        report->edge_hi = window.upper;
    ++report->sweeps;
    if (excess > 0) {
        ++report->delayed;
        if ((unsigned)excess > report->max_extra)
            report->max_extra = excess;
    }

    for (unsigned k = 0; k < DCACHE_INDEX_WAVE_COUNT; ++k) {
        const unsigned iteration = guard->wave_first + k;
        const int32_t marker = index_wave_marker(iteration);
        const int32_t prior = iteration == 1 ? 0 : index_wave_marker(iteration - 1);
        unsigned lower, upper;
        if (marker + INDEX_HSYNC_MARKER_EXTRA < window.lower) {
            lower = upper = (marker + half) / 2;
        } else if (prior > window.upper) {
            /* The third page turn restores one clock when the
               writeback train reaches it two CPU clocks late modulo
               three. Before it, the exact carry was 2 or 5 clocks
               when the full sweep retained 1 or 4. */
            const unsigned recovered = iteration < INDEX_THIRD_ROW_TURN && tail % 3 == 1;
            lower = upper = (marker + tail + recovered + half) / 2;
        } else {
            lower = (marker + half) / 2;
            upper = (marker + INDEX_HSYNC_MARKER_EXTRA + half) / 2;
            if (!report->first_allowed || iteration < report->first_allowed)
                report->first_allowed = iteration;
            if (iteration > report->last_allowed)
                report->last_allowed = iteration;
        }

        const uint32_t elapsed = stamps[k] - guard->opening;
        accu_timing_check(result, elapsed, lower, upper);
        if (!report->first_bad && (elapsed < lower || elapsed > upper)) {
            report->first_bad = iteration;
            report->expected_lo = lower;
            report->expected_hi = upper;
            report->actual = elapsed;
            report->window_first = guard->wave_first;
            report->phase = half ? 5 : 2;
            report->clocks = clocks;
            for (unsigned j = 0; j < DCACHE_INDEX_WAVE_COUNT; ++j)
                report->stamps[j] = stamps[j] - guard->opening;
        }
    }
    return true;
}

struct index_close_row {
    struct dcache_index_guard guard;
    struct dcache_index_sample sample;
    uint32_t selected, distinct, terminal, closing[2], flags;
    uint32_t stamps[DCACHE_INDEX_WAVE_COUNT];
};

struct index_close_packet {
    uint32_t magic, version, stride, count, expected, limit_pc, terminal_pc, closing_pc;
    struct index_close_row rows[INDEX_CLOSE_VISITS];
};

#define INDEX_CLOSE_PACKET (*(struct index_close_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct index_close_row) == 244 && offsetof(struct index_close_packet, rows) == 32 &&
               sizeof(INDEX_CLOSE_PACKET) <= ACCU_probe_packet_BYTES &&
               DCACHE_INDEX_WAVE_TERMINAL + 4 == DCACHE_INDEX_WAVE_STAMPS,
               "Indexed closing packet fits the export and wave scratch layouts");

extern uint32_t accu_index_wave_limit[], accu_index_wave_last[], accu_index_wave_save_terminal[];
extern const uint32_t accu_index_wave_close[], accu_index_close_instructions[];

static void index_close_install(bool shortened, bool distinct)
{
    /* These words belong to the resident sweep. Both arms install the
       same three slots before any cache-state or phase preparation. */
    accu_install_code(accu_index_wave_limit, &accu_index_close_instructions[shortened], 4);
    accu_install_code(accu_index_wave_last, &accu_index_close_instructions[2 + distinct], 4);
    accu_install_code(accu_index_wave_save_terminal, &accu_index_close_instructions[4 + distinct], 4);
}

static void index_close_restore(void)
{
    index_close_install(false, false);
    restore_devices();
}

static void index_close_capture(struct accu_result *result)
{
    (void)result;
    const struct index_close_packet *const p = &INDEX_CLOSE_PACKET;
    accu_probe_capture(DCACHE_INDEX_FIRST + 3, p, offsetof(struct index_close_packet, rows) + p->count * sizeof p->rows[0]);
}

static void index_close_score(struct accu_result *result, const struct index_close_row *row)
{
    const unsigned halves = row->sample.halves;
    if (halves > 3)
        return;
    if (row->selected == DCACHE_INDEX_CLOSE_SHORT) {
        const unsigned clocks = sweep_clocks(row->sample.count, halves);
        const unsigned expected = index_prefix_clocks(row->selected, 0) + !row->distinct;
        accu_timing_check(result, clocks, expected, expected);
        for (unsigned i = 0; i < DCACHE_INDEX_WAVE_COUNT; ++i) {
            const unsigned iteration = row->guard.wave_first + i;
            const unsigned stamp = (index_prefix_clocks(iteration, 0) - 1 + (halves & 1)) / 2;
            accu_timing_check(result, row->stamps[i] - row->guard.opening, stamp, stamp);
        }
    }
    if (row->distinct) {
        /* Adjacent reads one CPU clock apart cross a Count boundary if
           the closing half is even. The retained delay-slot read is
           the only observation at the terminal branch. VR4300 §6.3.3. */
        const unsigned advance = 1 - (halves >> 1);
        accu_timing_check(result, row->closing[0] - row->terminal, advance, advance);
    }
}

/* Keep the index sweep fixed while changing how many lines need writeback.
 * Check the cached and backing patterns before the sweep, then publication
 * and stale data afterwards. Check every clean sweep in CPU clocks.
 * Both dirty Count extrema must fit the row limits. */
static void sweep_case(struct accu_result *result, unsigned arm)
{
    /* Refresh-free bands include the observed Count and CPU/RCP phases. */
    static const struct { unsigned dirty, lower, upper; } cases[] = {
        {0, 2561, 2562}, {16, 2633, 2639}, {DCACHE_INDEX_PRIMED_DIRTY, 3249, 3255}, {512, 5378, 5389},
    };
    const bool clean = cases[arm].dirty == 0;
    const unsigned param = accu_test_argument();
    const bool closing = arm == 3 && param == INDEX_CLOSE_SCOPE;
    const bool full_profile = param == INDEX_PREFIX_BASE;
    const bool single_prefix = param > INDEX_PREFIX_BASE && param <= INDEX_PREFIX_BASE + DCACHE_INDICES;
    const bool profile = full_profile || single_prefix;
    const unsigned prefix = single_prefix ? param - INDEX_PREFIX_BASE :
                            full_profile && arm == 3 ? INDEX_LONG_EXACT_PREFIX : DCACHE_INDICES;
    const bool guarded = !clean && get_tv_type() == TV_NTSC;
    if (closing && !guarded) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool wave = guarded && arm == 3 && prefix == DCACHE_INDICES;
    const unsigned repeats = profile || wave ? 1 : DCACHE_INDEX_REPEATS;
    const unsigned total = arm == 2 ? INDEX_NATIVE_H_SYNC : arm == 3 ? INDEX_LONG_H_SYNC : 0;
    const unsigned period = arm == 2 ? INDEX_NATIVE_PERIOD : arm == 3 ? INDEX_LONG_PERIOD : INDEX_FAST_PERIOD;
    const unsigned step_count = !guarded || single_prefix || wave ? 0 :
                                arm == 1 ? DCACHE_INDEX_STARTUP_CHECKS :
                                arm == 2 ? (full_profile ? DCACHE_INDEX_PROFILE_CHECKS : 8) :
                                sizeof index_long_checks / sizeof *index_long_checks;
    index_ready[arm] = false;
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if ((*sp_status & 0xdu) != 1 || (*dpc_status & DPC_ACTIVE) || ai[1] ||
        (*pi_status & 3u) || (*si_status & 3u)) {
        accu_skip(result, 1);
        return;
    }
    saved_ai = (ai[3] & AI_ENABLED) != 0;
    saved_vi = *vi_control;
    saved_geometry = guarded;
    if (guarded)
        accu_probe_save_video();
    accu_on_cleanup(closing ? index_close_restore : restore_devices);
    ai[2] = 0;
    uint32_t origin = 0;
    if (guarded) {
        if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
            accu_exact(result, 1u << 7, 0);
            return;
        }
    } else {
        *vi_control = 0;
    }

    if (!accu_refresh_begin(result))
        return;

    volatile struct dcache_index_trace *trace = UncachedAddr(&index_traces[arm]);
    volatile uint32_t *backing = UncachedAddr(accu_dcache_scratch);
    /* A page crossing in the pre-Count device stores can delay writeback. */
    volatile struct dcache_index_sample *sample = UncachedAddr(ACCU_SCRATCH(dcache_index_sample));
    data_cache_hit_writeback_invalidate(&index_traces[arm], sizeof *trace);
    volatile struct dcache_index_guard *guard = UncachedAddr(ACCU_SCRATCH(dcache_index_guard));
    trace->dirty = cases[arm].dirty;
    trace->repeats = repeats;
    trace->prefix = prefix;
    trace->step_count = step_count;
    trace->wave = (struct dcache_index_wave_report){0};
    struct index_close_packet *const packet = &INDEX_CLOSE_PACKET;
    if (closing) {
        packet->magic = 0x49435731; /* ICW1 */
        packet->version = 1;
        packet->stride = sizeof packet->rows[0];
        packet->count = 0;
        packet->expected = INDEX_CLOSE_VISITS;
        packet->limit_pc = (uintptr_t)accu_index_wave_limit;
        packet->terminal_pc = (uintptr_t)accu_index_wave_last;
        packet->closing_pc = (uintptr_t)accu_index_wave_close;
        accu_after_cleanup(index_close_capture);
    }
    const unsigned visits = closing ? INDEX_CLOSE_VISITS : wave ? 2 * INDEX_WAVE_WINDOWS : step_count + repeats;
    uint32_t counts[DCACHE_INDEX_REPEATS];
    uint32_t lower = UINT32_MAX, upper = 0, failed = 0;
    for (unsigned visit = 0; visit < visits; ++visit) {
        const unsigned slot = closing && visit >= INDEX_CLOSE_COHORT ? INDEX_CLOSE_VISITS - 1 - visit : visit;
        const bool shortened = closing && !(slot & 4), distinct = closing && (slot & 1);
        const bool odd = closing ? slot & 2 : visit & 1;
        const bool step = !wave && visit >= repeats;
        const unsigned position = step ? visit - repeats : 0;
        const unsigned selected = shortened ? DCACHE_INDEX_CLOSE_SHORT :
                                  step ? index_profile_prefix(trace->dirty, position, step_count) : prefix;
        const unsigned dirty = shortened ? 0 : trace->dirty;
        const unsigned wave_start = 1 + (visit / 2) * INDEX_WAVE_STRIDE;
        const unsigned timed_dirty = selected < dirty ? selected : dirty;
        if (closing)
            index_close_install(shortened, distinct);
        data_cache_hit_writeback_invalidate(accu_dcache_scratch, sizeof accu_dcache_scratch);
        for (unsigned word = 0; word < CACHE_BYTES / 4; ++word)
            backing[word] = 0x11000000u | word;
        __asm__ volatile("sync" ::: "memory");

        struct accu_refresh_edge edge = {0};
        if (guarded) {
            if (!accu_refresh_rising_window_horizontal(result, &edge, total))
                return;
        } else if (!accu_refresh_pause(result)) {
            return;
        }
        guard->lower = edge.lower;
        guard->upper = edge.upper;
        guard->period = guarded ? period : 0;
        guard->origin = origin;
        guard->prefix = selected;
        guard->wave_first = closing ? selected - DCACHE_INDEX_WAVE_COUNT :
                            !wave ? 0 : wave_start > INDEX_WAVE_LAST ? INDEX_WAVE_LAST : wave_start;
        /* The two Count halves use the same relative RCP issue phase. */
        guard->phase_target = wave && odd ? 1 : 4;
        accu_index_sweep(accu_dcache_scratch, backing, dirty, sample);
        if (!accu_refresh_resume(result))
            return;
        const volatile struct dcache_index_sample *s = sample;
        if (visit < repeats) {
            const unsigned i = visit;
            trace->samples[i] = *s;
            trace->guards[i] = *guard;
            counts[i] = s->count;
            if (s->count < lower)
                lower = s->count;
            if (s->count > upper)
                upper = s->count;
        }
        uint32_t row_failed = 0;
        row_failed |= (uint32_t)!!s->cached_before;
        row_failed |= (uint32_t)!!s->backing_before << 1;
        row_failed |= (uint32_t)!!s->backing_after << 2;
        row_failed |= (uint32_t)!!s->stale_after << 3;
        row_failed |= (uint32_t)(!quiet(&s->before) || !quiet(&s->after)) << 4;
        row_failed |= (uint32_t)(s->before.start != s->after.start ||
                             s->before.end != s->after.end ||
                             s->before.current != s->after.current) << 5;
        const bool exact = clean || (guarded && (arm < 3 || selected <= INDEX_LONG_EXACT_PREFIX));
        if (clean || guarded) {
            const uint32_t halves = s->halves;
            if (halves > 3) {
                row_failed |= 1u << 6;
                if (step)
                    trace->steps[position] = 0;
            } else {
                const unsigned clocks = sweep_clocks(s->count, halves);
                if (step)
                    trace->steps[position] = clocks;
                if (exact && !closing) {
                    const unsigned expected = clean ? INDEX_CLEAN_CLOCKS : index_prefix_clocks(selected, trace->dirty);
                    accu_timing_check(result, clocks, expected, expected);
                }
                const unsigned opening_phase = wave && odd ? 5 : 2;
                if (guarded && 2 * ((guard->opening - origin) % 3) + (halves & 1) != opening_phase)
                    row_failed |= 1u << 7;
                if (wave && !shortened) {
                    const volatile uint32_t *stamps =
                        (const volatile uint32_t *)((uintptr_t)s + DCACHE_INDEX_WAVE_STAMPS);
                    if (!index_score_wave(result, &trace->wave, guard, stamps, halves & 1, clocks,
                                          INDEX_WAVE_CLOCKS - distinct))
                        row_failed |= 1u << 8;
                }
            }
            if (guarded && exact && !index_clear_of_horizontal_edge(guard,
                    shortened ? 5 * selected + 8 : timed_dirty * 12 + 20))
                row_failed |= 1u << 8;
        }
        if (closing) {
            struct index_close_row *const row = &packet->rows[packet->count++];
            row->guard = *guard;
            row->sample = *s;
            row->selected = selected;
            row->distinct = distinct;
            row->terminal = distinct ? *(const volatile uint32_t *)((uintptr_t)s + DCACHE_INDEX_WAVE_TERMINAL) : 0;
            row->closing[0] = guard->opening + s->count;
            row->closing[1] = row->closing[0] + (s->halves >> 1);
            row->flags = row_failed;
            for (unsigned i = 0; i < DCACHE_INDEX_WAVE_COUNT; ++i)
                row->stamps[i] = ((const volatile uint32_t *)((uintptr_t)s + DCACHE_INDEX_WAVE_STAMPS))[i];
        }
        failed |= row_failed;
    }
    if (closing)
        for (unsigned visit = 0; visit < packet->count; ++visit)
            index_close_score(result, &packet->rows[visit]);
    trace->minimum = lower;
    trace->maximum = upper;

    int32_t median2 = accu_twice_median(counts, repeats);
    int32_t lo = cases[arm].lower, hi = cases[arm].upper;
    trace->median2 = median2;
    trace->offset2 = median2 - lo - hi;
    index_ready[arm] = !closing;
    if (failed)
        accu_exact(result, failed, 0);
    else if (profile && (!guarded || (arm == 3 && !wave && prefix > INDEX_LONG_EXACT_PREFIX)))
        accu_observe(result, sweep_clocks(counts[0], trace->samples[0].halves));
    else if (!clean && !guarded)
        accu_timing(result, lower < (uint32_t)lo ? (int32_t)lower :
                            upper > (uint32_t)hi ? (int32_t)upper : median2 / 2, lo, hi);
}

#include "dcache_index_page.inc"

static const struct accu_parameter_range index_prefix_ranges[] = {
    {INDEX_PREFIX_BASE, INDEX_PREFIX_BASE, 1, "Clock the dirty prefix profile"},
    {INDEX_PREFIX_BASE + 1, INDEX_PREFIX_BASE + DCACHE_INDICES, 1, "Clock an indexed writeback prefix"},
    {INDEX_CLOSE_SCOPE, INDEX_CLOSE_SCOPE, 1, "Compare indexed writeback closing Count destinations"},
};
static const struct accu_parameters index_prefix_parameters = {
    .ranges = index_prefix_ranges, .range_count = 2,
};
static const struct accu_parameters index_close_parameters = {
    .ranges = index_prefix_ranges, .range_count = sizeof index_prefix_ranges / sizeof *index_prefix_ranges,
};
const struct accu_test_meta accu_meta_dcache_index_prefix = {.parameters = &index_prefix_parameters};
const struct accu_test_meta accu_meta_35 = {.parameters = &index_close_parameters};



static void sweep_clean(struct accu_result *r) { sweep_case(r, 0); }
static void sweep_16(struct accu_result *r)
{
    const unsigned scope = accu_test_argument();
    if (scope == IVW_SCOPE) {
        index_ready[1] = false;
        ivw_test(r);
    } else if (scope == IPR_SCOPE || scope == IPR_REFRESH_SCOPE) {
        index_ready[1] = false;
        accu_index_primer_test(r, IWP_ID, scope == IPR_REFRESH_SCOPE);
    } else if (scope == IWB_SCOPE) {
        index_ready[1] = false;
        iwb_test(r);
    } else if (scope == IWP_SCOPE || scope == IWK_SCOPE || scope == IWL_SCOPE || scope == IWR_SCOPE) {
        index_ready[1] = false;
        iwp_test(r, scope);
    } else {
        sweep_case(r, 1);
    }
}
static void sweep_128(struct accu_result *r) { sweep_case(r, 2); }
static void sweep_512(struct accu_result *r) { sweep_case(r, 3); }

void accu_dcache_index_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_dcache_index_tests) = {
    {DCACHE_INDEX_FIRST, "cpu.dcache.index-wbinv-clean (CPU clocks)", sweep_clean, .emit = accu_dcache_index_report, .flags = ACCU_TEST_QUIET},
    {DCACHE_INDEX_FIRST + 1, "cpu.dcache.index-wbinv-dirty-16", sweep_16, .emit = accu_dcache_index_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_33},
    {DCACHE_INDEX_FIRST + 2, "cpu.dcache.index-wbinv-dirty-128", sweep_128, .emit = accu_dcache_index_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_dcache_index_prefix},
    {DCACHE_INDEX_FIRST + 3, "cpu.dcache.index-wbinv-dirty-512", sweep_512, .emit = accu_dcache_index_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_35},
    {0},
};

void accu_dcache_index_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    volatile const struct dcache_index_trace *index = accu_dcache_index_trace(id);
    if (index) {
        line(chunk, "ACCU64/1 DCIDX %u %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32
                  " %+" PRId32 "\n", id, index->dirty, index->minimum, index->maximum,
                  index->median2, index->offset2);

        for (unsigned j = 0; j < index->step_count; ++j) {
            const unsigned n = index_profile_prefix(index->dirty, j, index->step_count);
            const bool adjacent = !j || n == index_profile_prefix(index->dirty, j - 1, index->step_count) + 1;
            const unsigned previous = j ? index->steps[j - 1] : 3;
            const unsigned at = index->steps[j];
            line(chunk, "ACCU64/1 DCIDXSTEP %u %u %u %d\n",
                 id, n, at, adjacent && at && previous ? (int)at - (int)previous : 0);
        }

        const volatile struct dcache_index_wave_report *wave = &index->wave;
        if (wave->sweeps) {
            line(chunk, "ACCU64/1 DCIDXWINDOW %u %u %u %u %u %u %u %u\n", id, wave->sweeps,
                 wave->edge_lo, wave->edge_hi, wave->first_allowed, wave->last_allowed,
                 wave->delayed, wave->max_extra);
            if (wave->first_bad) {
                line(chunk, "ACCU64/1 DCIDXWAVEBAD %u %u %u %u %u %u %u %u", id,
                     wave->first_bad, wave->expected_lo, wave->expected_hi, wave->actual,
                     wave->window_first, wave->phase, wave->clocks);
                for (unsigned k = 0; k < DCACHE_INDEX_WAVE_COUNT; ++k)
                    line(chunk, " %u", wave->stamps[k]);
                line(chunk, "\n");
            }
        }

        for (unsigned j = 0; j < index->repeats; ++j) {
            volatile const struct dcache_index_sample *row = &index->samples[j];
            line(chunk, "ACCU64/1 DCIDXROW %u %u %" PRIu32 " %" PRIu32 " %" PRIu32
                      " %" PRIu32 " %" PRIu32 "\n", id, j, row->count, row->cached_before,
                      row->backing_before, row->backing_after, row->stale_after);
            const uint32_t halves = row->halves;
            line(chunk, "ACCU64/1 DCIDXPH %u %u %" PRIu32 " %" PRIu32 "\n",
                      id, j, halves, halves <= 3 ? sweep_clocks(row->count, halves) : 0);
            const volatile struct dcache_index_guard *g = &index->guards[j];
            if (g->period)
                line(chunk, "ACCU64/1 DCIDXGATE %u %u %u %" PRIu32 " %" PRIu32
                            " %" PRIu32 " %" PRIu32 " %" PRIu32 "\n",
                     id, j, index->prefix, g->period, g->lower, g->upper, g->origin, g->opening);
            for (unsigned phase = 0; phase < 2; ++phase) {
                volatile const struct dcache_index_devices *d = phase ? &row->after : &row->before;
                line(chunk, "ACCU64/1 DCIDXDEV %u %u %u %08" PRIx32 " %08" PRIx32
                          " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                          " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                          " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                          id, j, phase, d->sp, d->dpc, d->start, d->end, d->current, d->clock,
                          d->buffer_busy, d->pipe_busy, d->ai, d->ai_length, d->mi,
                          d->pi, d->si, d->vi);
            }
        }
    }

}
