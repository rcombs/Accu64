#include <inttypes.h>
#include "dcache_index.h"
#include "refresh.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>

enum {
    LINE_BYTES = 16, CACHE_BYTES = LINE_BYTES * DCACHE_INDICES,
    DPC_ACTIVE = 0x740,
    INDEX_CLEAN_CLOCKS = 5123,
};
ACCU_SCRATCH_CHECK(dcache_scratch, (CACHE_BYTES / 4) * sizeof(uint32_t), CACHE_BYTES);
ACCU_SCRATCH_CHECK(dcache_index_sample, sizeof(struct dcache_index_sample), 4);
_Static_assert((ACCU_SCRATCH_BASE + ACCU_dcache_index_sample_OFFSET) % DCACHE_INDEX_RDRAM_PAGE_BYTES +
               sizeof(struct dcache_index_sample) <= DCACHE_INDEX_RDRAM_PAGE_BYTES,
               "Index sweep snapshots must stay within one RDRAM page");
/* Keep reporting storage after the qualified RDRAM working sets. */
static struct dcache_index_trace index_traces[DCACHE_INDEX_ARMS]
    __attribute__((aligned(16), section(".gnu.linkonce.b.accu64_index_traces")));
static bool index_ready[DCACHE_INDEX_ARMS];

static volatile uint32_t *const dpc_status = (void *)0xa410000cu;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pi_status = (void *)0xa4600010u;
static volatile uint32_t *const si_status = (void *)0xa4800018u;
static volatile uint32_t *const vi_control = (void *)0xa4400000u;
static uint32_t saved_vi, saved_ai;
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
    accu_on_cleanup(restore_devices);
    ai[2] = 0;
    *vi_control = 0;

    if (!accu_refresh_begin(result))
        return;

    volatile struct dcache_index_trace *trace = UncachedAddr(&index_traces[arm]);
    volatile uint32_t *backing = UncachedAddr(accu_dcache_scratch);
    /* A page crossing in the pre-Count device stores can delay writeback. */
    volatile struct dcache_index_sample *sample = UncachedAddr(ACCU_SCRATCH(dcache_index_sample));
    data_cache_hit_writeback_invalidate(&index_traces[arm], sizeof *trace);
    trace->dirty = cases[arm].dirty;
    uint32_t counts[DCACHE_INDEX_REPEATS];
    uint32_t lower = UINT32_MAX, upper = 0, failed = 0;
    for (unsigned i = 0; i < DCACHE_INDEX_REPEATS; ++i) {
        data_cache_hit_writeback_invalidate(accu_dcache_scratch, sizeof accu_dcache_scratch);
        for (unsigned word = 0; word < CACHE_BYTES / 4; ++word)
            backing[word] = 0x11000000u | word;
        __asm__ volatile("sync" ::: "memory");

        if (!accu_refresh_pause(result))
            return;
        accu_index_sweep(accu_dcache_scratch, backing, trace->dirty, sample);
        if (!accu_refresh_resume(result))
            return;
        volatile struct dcache_index_sample *s = &trace->samples[i];
        *s = *sample;
        counts[i] = s->count;
        if (s->count < lower)
            lower = s->count;

        if (s->count > upper)
            upper = s->count;
        failed |= (uint32_t)!!s->cached_before;
        failed |= (uint32_t)!!s->backing_before << 1;
        failed |= (uint32_t)!!s->backing_after << 2;
        failed |= (uint32_t)!!s->stale_after << 3;
        failed |= (uint32_t)(!quiet(&s->before) || !quiet(&s->after)) << 4;
        failed |= (uint32_t)(s->before.start != s->after.start ||
                             s->before.end != s->after.end ||
                             s->before.current != s->after.current) << 5;
        if (clean) {
            const uint32_t halves = s->halves;
            if (halves > 3)
                failed |= 1u << 6;
            else
                accu_timing_check(result, sweep_clocks(counts[i], halves), INDEX_CLEAN_CLOCKS, INDEX_CLEAN_CLOCKS);
        }
    }
    trace->minimum = lower;
    trace->maximum = upper;

    int32_t median2 = accu_twice_median(counts, DCACHE_INDEX_REPEATS);
    int32_t lo = cases[arm].lower, hi = cases[arm].upper;
    trace->median2 = median2;
    trace->offset2 = median2 - lo - hi;
    index_ready[arm] = true;
    if (failed)
        accu_exact(result, failed, 0);
    else if (!clean)
        accu_timing(result, lower < (uint32_t)lo ? (int32_t)lower :
                            upper > (uint32_t)hi ? (int32_t)upper : median2 / 2, lo, hi);
}

#include "dcache_index_page.inc"

static void sweep_clean(struct accu_result *r) { sweep_case(r, 0); }
static void sweep_16(struct accu_result *r)
{
    const unsigned scope = accu_test_argument();
    if (scope == IWP_SCOPE || scope == IWK_SCOPE || scope == IWL_SCOPE || scope == IWR_SCOPE) {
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
    {DCACHE_INDEX_FIRST + 2, "cpu.dcache.index-wbinv-dirty-128", sweep_128, .emit = accu_dcache_index_report, .flags = ACCU_TEST_QUIET},
    {DCACHE_INDEX_FIRST + 3, "cpu.dcache.index-wbinv-dirty-512", sweep_512, .emit = accu_dcache_index_report, .flags = ACCU_TEST_QUIET},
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

        for (unsigned j = 0; j < DCACHE_INDEX_REPEATS; ++j) {
            volatile const struct dcache_index_sample *row = &index->samples[j];
            line(chunk, "ACCU64/1 DCIDXROW %u %u %" PRIu32 " %" PRIu32 " %" PRIu32
                      " %" PRIu32 " %" PRIu32 "\n", id, j, row->count, row->cached_before,
                      row->backing_before, row->backing_after, row->stale_after);
            const uint32_t halves = row->halves;
            line(chunk, "ACCU64/1 DCIDXPH %u %u %" PRIu32 " %" PRIu32 "\n",
                      id, j, halves, halves <= 3 ? sweep_clocks(row->count, halves) : 0);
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
