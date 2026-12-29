#include "cpu_copy64.h"
#include "rdram_fixtures.h"
#include "rsp/dmem_bandwidth.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "refresh_hw.h"
#include "test_policy.h"

#include <inttypes.h>
#include <rdk.h>

enum {
    SRC = 0x500000, DST = 0x502a00,
    STACK_BASE = 0x503800, STACK_TOP = 0x504000,
    SMALL_COPY = 301, LARGE_COPY = 309, WORDS = LARGE_COPY, GUARDS = 2,
    COPY_COUNTS = 2, DESTINATIONS = 2, CONTEXTS = 2, REPEATS = 4,
    CACHE_EXTENT = (WORDS + 2 * GUARDS + 1) / 2 * 16,
    CONTROL = 0, CURRENT = 4, H_TOTAL = 7, LEAP = 8, H_START = 9, V_START = 10,
    VI_REGS = 14, BEAM = 192,
    /* Keep the SDK console-type word out of the cache between warmup
       and readback. The deadlines are already in Count units. */
    BEAM_DEADLINE = 2000000, COPY_DEADLINE = 100000,
    SETUP = 1, BEAM_PHASE = 2, TIMEOUT = 4, DATA = 8,
    BACKING = 16, GUARD = 32, SOURCE = 64, LAST_READ = 128, LOOP_TIMING = 256, STACK_GUARD = 512,
    BAD_OPENING = 1024,
};
enum { CACHED, UNCACHED };
enum { QUIET, VISIBLE };
static const uint64_t sentinel = UINT64_C(0x154f527a409bd167);
static const uint64_t guard = UINT64_C(0xce4350e2a1b94d67);
static const unsigned doublewords[COPY_COUNTS] = {SMALL_COPY, LARGE_COPY};
static uint64_t *const source = (void *)(0x80000000u | SRC);
static uint64_t *const target = (void *)(0x80000000u | DST);
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600000;
static volatile const uint32_t *const si = (void *)0xa4800000;

struct clock_sample {
    uint32_t start, loop, sync, read, last_hi, last_lo;
    uint32_t delay, edge_lo, edge_hi, beam;
};
_Static_assert(offsetof(struct clock_sample, delay) == 24 && sizeof(struct clock_sample) == 40,
               "copy launch and result slots");

struct sample {
    struct clock_sample clock;
    uint32_t beam_before, beam_after, control, h_start, v_start, stack;
    uint32_t cached_bad, early_bad, backing_bad, guard_bad, source_bad, failed;
    bool timed;
};
struct copy_trace {
    uint32_t ready, sp, dp, ai_status, ai_len, pi_status, si_status, origin;
    uint32_t h_total, leap;
    uint32_t saved_vi[VI_REGS];
    struct sample empty[REPEATS][CONTEXTS];
    struct sample copies[REPEATS][CONTEXTS][COPY_COUNTS][DESTINATIONS];
};
static struct copy_trace *trace;

static const struct accu_parameter_range copy64_ranges[] = {
    {1, 1, 1, "Original VI cadence"},
    {2, 2, 1, "Shorter VI cadence"},
};
const struct accu_parameters accu_cpu_copy64_parameters = {
    .ranges = copy64_ranges, .range_count = sizeof copy64_ranges / sizeof *copy64_ranges,
};

extern int accu_cpu_copy64_loop(const uint64_t *source, uint64_t *dest,
                                 unsigned doublewords, struct clock_sample *);
extern uint32_t accu_cpu_copy64_stack(uint32_t (*measure)(void), void *stack_top);

static void restore(void)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != CURRENT)
            vi[i] = trace->saved_vi[i];
    vi[CONTROL] = trace->saved_vi[CONTROL];
    dma_barrier();
}

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[CURRENT] & 0x3feu) == line)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < BEAM_DEADLINE);
    return false;
}

static bool video_setup(unsigned context, uint32_t origin, unsigned total)
{
    const uint32_t mode[VI_REGS] = {
        0x13016, origin, 320, 1023, 0, 0x03e52239, 0x20d, total, total << 16 | total,
        0x006c02ec, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != CURRENT)
            vi[i] = mode[i];
    if (vi[H_TOTAL] != total || vi[LEAP] != mode[LEAP])
        return false;

    if (context == VISIBLE)
        return accu_vi_start_scanout(mode[CONTROL], mode[H_START], mode[V_START]);
    /* Cross one whole field with an empty vertical fetch window first. */
    const bool parked = accu_vi_start_scanout(mode[CONTROL], 0, 0x03ff0000);
    accu_vi_stop_scanout();
    return parked;
}

static uint64_t word(unsigned i)
{
    return (UINT64_C(0x62d509ab) ^ ((uint32_t)i * 0x1a6f1d29u)) << 32 |
           (0xe8b73c0du + (uint32_t)i * 0x51bc719fu);
}

static void warm(unsigned count)
{
    /* These aligned spans include the payload, its untouched suffix and guards.
       Resolve both aliases before warming the exact same lines for both arms. */
    data_cache_hit_writeback_invalidate(source - GUARDS, CACHE_EXTENT);
    data_cache_hit_writeback_invalidate(target - GUARDS, CACHE_EXTENT);
    volatile uint64_t *const src_ram = UncachedAddr(source);
    volatile uint64_t *const dst_ram = UncachedAddr(target);
    for (int i = -GUARDS; i < 0; ++i)
        src_ram[i] = dst_ram[i] = guard;
    for (unsigned i = 0; i < WORDS; ++i) {
        src_ram[i] = word(i);
        dst_ram[i] = sentinel;
    }

    for (unsigned i = WORDS; i < WORDS + GUARDS; ++i)
        src_ram[i] = dst_ram[i] = guard;
    dma_barrier();
    const volatile uint64_t *const src = source, *const dst = target;
    for (unsigned i = 0; i < count; ++i) {
        (void)src[i];
        (void)dst[i];
    }
}

/* A timing result is meaningful only for a complete copy. Compare the destination
 * with the pattern for each word so duplicated or reordered doublewords are
 * visible. */
static void readback(struct sample *s, unsigned count, unsigned destination)
{
    const volatile uint64_t *const src_ram = UncachedAddr(source);
    const volatile uint64_t *const dst_ram = UncachedAddr(target);
    const volatile uint64_t *const dst = target;
    if (destination == CACHED) {
        for (unsigned i = 0; i < WORDS; ++i) {
            s->cached_bad += dst[i] != (i < count ? word(i) : sentinel);
            s->early_bad += dst_ram[i] != sentinel;
        }

        data_cache_hit_writeback_invalidate(target - GUARDS, CACHE_EXTENT);
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint64_t expected = i < count ? word(i) : sentinel;
        s->backing_bad += dst_ram[i] != expected;
        s->source_bad += src_ram[i] != word(i);
    }
    for (int i = -GUARDS; i < 0; ++i)
        s->guard_bad += (src_ram[i] != guard) + (dst_ram[i] != guard);

    for (unsigned i = WORDS; i < WORDS + GUARDS; ++i)
        s->guard_bad += (src_ram[i] != guard) + (dst_ram[i] != guard);
    if (destination == UNCACHED)
        data_cache_hit_invalidate(target - GUARDS, CACHE_EXTENT);
    if (s->cached_bad)
        s->failed |= DATA;
    if (s->early_bad || s->backing_bad)
        s->failed |= BACKING;
    if (s->source_bad)
        s->failed |= SOURCE;

    if (s->guard_bad)
        s->failed |= GUARD;
}

static uint32_t take_sample(struct sample *out, unsigned context, unsigned count, unsigned destination,
                            unsigned delay)
{
    struct sample sample = {.clock.delay = delay};
    __asm__ volatile("move %0,$sp" : "=r"(sample.stack));
    warm(count);
    sample.control = vi[CONTROL];
    sample.h_start = vi[H_START];
    sample.v_start = vi[V_START];

    if (context == VISIBLE && (!wait_line(BEAM - 4) || !wait_line(BEAM - 2))) {
        sample.failed = BEAM_PHASE;
        *out = sample;
        return sample.failed;
    }
    if (!accu_cpu_copy64_loop(source, destination == CACHED ? target : UncachedAddr(target),
                              count, &sample.clock)) {
        sample.failed = BAD_OPENING;
        *out = sample;
        return sample.failed;
    }
    sample.beam_before = sample.clock.beam;
    sample.beam_after = vi[CURRENT];
    sample.timed = true;

    const struct clock_sample *t = &sample.clock;
    const uint32_t loop = t->loop - t->start;
    const uint32_t sync = t->sync - t->start;
    const uint32_t read = t->read - t->start;
    if (t->edge_hi - t->edge_lo > 96 || t->start - t->edge_hi < delay ||
        t->start - t->edge_hi > delay + 32)
        sample.failed |= BAD_OPENING;
    if ((count && !loop) || loop > sync || sync > read || read >= COPY_DEADLINE)
        sample.failed |= TIMEOUT;

    const uint64_t expected = !count ? guard : destination == CACHED ? sentinel : word(count - 1);
    if (((uint64_t)t->last_hi << 32 | t->last_lo) != expected)
        sample.failed |= LAST_READ;
    if (context == QUIET ? sample.control != 0 :
        !(sample.control & 3) || !sample.h_start ||
        (sample.beam_before & 0x3feu) != BEAM ||
        (sample.beam_after & 0x3feu) < BEAM ||
        (sample.beam_after & 0x3feu) > 0x1fe)
        sample.failed |= BEAM_PHASE;

    if (count)
        readback(&sample, count, destination);
    *out = sample;
    return sample.failed;
}

static uint32_t measure_copies(void)
{
    uint32_t failed = 0;
    for (unsigned rep = 0; rep < REPEATS; ++rep) {
        for (unsigned i = 0; i < CONTEXTS; ++i) {
            const unsigned context = i ^ (rep & 1);
            if (!video_setup(context, trace->origin, trace->h_total)) {
                return failed | SETUP;
            }
            const unsigned delay = context == VISIBLE ? 0 : (rep == 1 || rep == 2 ? 800 : 160);
            failed |= take_sample(&trace->empty[rep][context], context, 0, CACHED, delay);
            for (unsigned j = 0; j < COPY_COUNTS * DESTINATIONS; ++j) {
                const unsigned arm = rep & 1 ? COPY_COUNTS * DESTINATIONS - 1 - j : j;
                const unsigned n = arm / DESTINATIONS, alias = arm % DESTINATIONS;
                failed |= take_sample(&trace->copies[rep][context][n][alias],
                                      context, doublewords[n], alias, delay);
            }
            for (unsigned n = 0; n < COPY_COUNTS; ++n) {
                struct sample *pair = trace->copies[rep][context][n];
                const struct clock_sample *u = &pair[UNCACHED].clock;
                const struct clock_sample *c = &pair[CACHED].clock;
                if (!pair[UNCACHED].timed || !pair[CACHED].timed ||
                    (pair[UNCACHED].failed | pair[CACHED].failed) & TIMEOUT)
                    continue;
                const int32_t difference = (int32_t)(u->loop - u->start) - (int32_t)(c->loop - c->start);
                /* With VI stopped, the +800 start shifts a refresh into the loop.
                 * Visible pairs use the same 190 to 192 boundary. */
                static const int stopped[2][COPY_COUNTS][2] = {
                    {{1770, 1784}, {1818, 1832}}, {{1808, 1823}, {1856, 1871}},
                };
                static const int visible[COPY_COUNTS][2] = {{2336, 2356}, {2384, 2405}};
                const int *band = context == VISIBLE ? visible[n] : stopped[delay == 800][n];
                if (!accu_timing_in_range(difference, band[0], band[1])) {
                    pair[UNCACHED].failed |= LOOP_TIMING;
                    failed |= LOOP_TIMING;
                }
            }
        }

        if (failed)
            continue;
        /* Eight additional copies must have the right cost on each
         * alias, independently of any common shift of the two loops. */
        for (unsigned alias = CACHED; alias < DESTINATIONS; ++alias) {
            int32_t loop[CONTEXTS][COPY_COUNTS];
            for (unsigned c = 0; c < CONTEXTS; ++c) {
                for (unsigned n = 0; n < COPY_COUNTS; ++n) {
                    const struct clock_sample *s = &trace->copies[rep][c][n][alias].clock;
                    loop[c][n] = s->loop - s->start;
                }
                if (alias == CACHED) {
                    if (!accu_timing_in_range(loop[c][1] - loop[c][0], 21, 27))
                        failed |= LOOP_TIMING;
                } else {
                    /* Each size starts on a different edge. The uncached
                     * tail can stall on scanout or refresh before the
                     * loop stamp or in the subsequent dependent read.
                     * Compare loop completions from the actual edge
                     * brackets. Eight more stores cost 8 * 9 Count. */
                    const struct clock_sample *a = &trace->copies[rep][c][0][alias].clock;
                    const struct clock_sample *b = &trace->copies[rep][c][1][alias].clock;
                    const int32_t lo = (int32_t)(b->loop - b->edge_hi) - (int32_t)(a->loop - a->edge_lo);
                    const int32_t hi = (int32_t)(b->loop - b->edge_lo) - (int32_t)(a->loop - a->edge_hi);
                    if (!accu_timing_overlaps(lo, hi, 72, 72))
                        failed |= LOOP_TIMING;
                }
            }
            for (unsigned n = 0; n < COPY_COUNTS; ++n) {
                const int scanout = alias == CACHED ? 0 :
                    trace->copies[rep][QUIET][n][alias].clock.delay == 800 ? 531 : 570;
                /* The visible opening can move within a single CURRENT
                 * poll. The cached path never goes to the bus. */
                const struct clock_sample *s = &trace->copies[rep][VISIBLE][n][alias].clock;
                const int margin = alias == CACHED ? 3 : (s->edge_hi - s->edge_lo + 1) / 2;
                if (!accu_timing_in_range(loop[VISIBLE][n] - loop[QUIET][n], scanout - margin, scanout + margin))
                    failed |= LOOP_TIMING;
            }
        }
    }
    return failed;
}

__attribute__((cold)) void accu_cpu_copy64_case(struct accu_result *r)
{
    if (trace)
        trace->ready = 0;
    if (get_memory_size() != 8 * 1024 * 1024) {
        accu_skip(r, 1);
        return;
    }
    static __typeof__(*trace) layout ACCU_TRACE_LAYOUT;
    trace = accu_trace_work(&layout, sizeof layout);
    *trace = (struct copy_trace){
        .sp = *sp_status, .dp = dpc[DPC_STATUS],
        .ai_len = ai[1], .ai_status = ai[3], .pi_status = pi[4], .si_status = si[6],
    };

    if ((trace->sp & 0xd) != 1 || (trace->dp & DPC_BUSY) || trace->ai_len ||
        (trace->ai_status & 0x80000000u) || (trace->pi_status & 3) || (trace->si_status & 3)) {
        accu_skip(r, 3);
        return;
    }
    const uint32_t first = SRC - 8 * GUARDS;
    if (!accu_expansion_workspace(first, STACK_TOP - first)) {
        accu_skip(r, 4);
        return;
    }

    for (unsigned i = 0; i < VI_REGS; ++i)
        trace->saved_vi[i] = vi[i];
    accu_on_cleanup(restore);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");

    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, true, false);
    trace->origin = v.scanout;
    const unsigned profile = accu_test_argument();
    trace->h_total = profile == 1 ? REFRESH_NTSC_TOTAL :
                     profile == 2 ? REFRESH_NTSC_PAL_PERIOD_TOTAL : refresh_vi_ntsc_total();
    trace->leap = trace->h_total << 16 | trace->h_total;
    trace->ready = 1;
    /* The USB menu and startup reach this test with different stack colors.
       Use the private stack so neither can evict a copy line before readback. */
    volatile uint64_t *const stack_guard = (void *)(0x80000000u | STACK_BASE);
    *stack_guard = guard;
    uint32_t failed = accu_cpu_copy64_stack(measure_copies, (void *)(0x80000000u | STACK_TOP));
    if (*stack_guard != guard)
        failed |= STACK_GUARD;
    accu_exact_scored(r, failed, LOOP_TIMING);
}

typedef void (*line_emit)(struct text_chunk *, const char *, ...);

__attribute__((cold)) static void emit_sample(struct text_chunk *chunk, line_emit emit,
    unsigned rep, unsigned context, unsigned count, unsigned alias, const struct sample *s)
{
    if (!s->timed && !s->failed)
        return;
    const struct clock_sample *t = &s->clock;
    emit(chunk, "ACCU64/1 LDSDOPEN %u %u %u %u %u %08x %08x\n",
         rep, context, count, alias, t->delay, t->edge_lo, t->edge_hi);
    emit(chunk, "ACCU64/1 LDSD %u %u %u %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
         " %08" PRIx32 "%08" PRIx32 " %03" PRIx32 " %03" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
         " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %02" PRIx32 "\n",
         rep, context, count, alias, t->start, t->loop, t->sync, t->read, t->last_hi, t->last_lo,
         s->beam_before, s->beam_after, s->control, s->h_start, s->v_start, s->stack, s->cached_bad,
         s->early_bad, s->backing_bad, s->guard_bad, s->source_bad, s->failed);
}

__attribute__((cold)) static void emit_delta(struct text_chunk *chunk, line_emit emit,
    unsigned rep, const char *kind, unsigned first, unsigned second,
    const struct sample *a, const struct sample *b)
{
    if (!a->timed || !b->timed || (a->failed | b->failed) & TIMEOUT)
        return;
    const struct clock_sample *ta = &a->clock, *tb = &b->clock;
    const int32_t loop = (int32_t)(ta->loop - ta->start) - (int32_t)(tb->loop - tb->start);
    const int32_t sync = (int32_t)(ta->sync - ta->loop) - (int32_t)(tb->sync - tb->loop);

    const int32_t read = (int32_t)(ta->read - ta->sync) - (int32_t)(tb->read - tb->sync);
    emit(chunk, "ACCU64/1 LDSDDELTA %u %s %u %u %+" PRId32 " %+" PRId32 " %+" PRId32
         " %+" PRId32 " %+" PRId32 "\n", rep, kind, first, second, loop, sync, read,
         loop + sync, loop + sync + read);
}

__attribute__((cold)) void accu_cpu_copy64_emit(unsigned id, struct text_chunk *chunk, line_emit emit)
{
    if (id != CPU_COPY64_ID || !trace || !trace->ready)
        return;
    emit(chunk, "ACCU64/1 LDSDVI %u %08" PRIx32 "\n", trace->h_total, trace->leap);
    emit(chunk, "ACCU64/1 LDSDSETUP %06x %06x %06" PRIx32 " %08" PRIx32 " %08" PRIx32
         " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
         SRC, DST, trace->origin, trace->sp, trace->dp, trace->ai_len,
         trace->ai_status, trace->pi_status, trace->si_status);
    for (unsigned r = 0; r < REPEATS; ++r) {
        for (unsigned c = 0; c < CONTEXTS; ++c) {
            emit_sample(chunk, emit, r, c, 0, CACHED, &trace->empty[r][c]);
            for (unsigned n = 0; n < COPY_COUNTS; ++n) {
                const struct sample *pair = trace->copies[r][c][n];
                for (unsigned a = 0; a < DESTINATIONS; ++a)
                    emit_sample(chunk, emit, r, c, doublewords[n], a, &pair[a]);
                emit_delta(chunk, emit, r, "alias", c, doublewords[n], &pair[UNCACHED], &pair[CACHED]);
            }
            for (unsigned a = 0; a < DESTINATIONS; ++a)
                emit_delta(chunk, emit, r, "count", c, a,
                           &trace->copies[r][c][1][a], &trace->copies[r][c][0][a]);
        }

        for (unsigned n = 0; n < COPY_COUNTS; ++n)
            for (unsigned a = 0; a < DESTINATIONS; ++a)
                emit_delta(chunk, emit, r, "video", doublewords[n], a,
                           &trace->copies[r][VISIBLE][n][a], &trace->copies[r][QUIET][n][a]);
    }
}
