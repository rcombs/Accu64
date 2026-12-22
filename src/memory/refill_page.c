#include "refill_page.h"
#include "rdram_fixtures.h"
#include "cop1/cop1_pack.h"
#include "ai/ai_setup.h"
#include "dcache/dcache_index.h"
#include "refresh.h"
#include "probe_capture.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { LINES = 64, LINE_BYTES = 16, PAGE_BYTES = 2048, VISITS = 8, PRIME_OFFSET = 2 * PAGE_BYTES };
enum { WITHIN_A, WITHIN_B, CROSS, INTERLEAVED, LAYOUTS };
enum { INTEGER, COP1, OPERATIONS };
enum { HOT, COLD, STATES };
enum { ARMS = OPERATIONS * LAYOUTS * STATES, TRIALS = VISITS * ARMS };
enum { SETUP, BUSY, PAUSE, LINE, RESUME, CLEANUP, COMPLETE };
enum { BAD_LOAD = 1, BAD_GUARD = 2, BAD_IDLE = 4, BAD_OPEN = 8, BAD_BANK = 16, BAD_RESTORE = 32 };
enum { LONG_LINE = 1, LONG_SYNC = 3093, LEAD = 192 };
enum { MAGIC = 0x52504731, BANK = 0x10000, REFRESH = 0x20000, PERIOD_EDGES = 10 }; /* RPG1 */

struct bank_sample { uint32_t lo, hi, word; };
struct page_sample {
    uint32_t count, hash, last, prime, timeout, edge_lo, edge_hi, start;
    struct bank_sample after;
};
struct page_trace {
    uint32_t magic, version, id, profile, stride, expected, bad, lead;
    uint32_t stage, timeout, completed, busy_before, busy_after;
    uint32_t h_sync_entry, h_sync_live, h_sync_after, vi_entry, vi_live, vi_after;
    uint32_t ri_entry, ri_live, ri_after, edges, physical;
    struct accu_ai_sample setup_ai[2];
    struct bank_sample period[PERIOD_EDGES];
    struct page_sample samples[TRIALS];
};
static struct page_trace *refill_pages[2];
static _Alignas(16) struct page_sample readback;

typedef void (*page_probe)(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
extern void accu_page_lw(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
extern void accu_page_lwc1(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
extern void accu_page_lw_bank(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
extern void accu_page_lwc1_bank(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
static const page_probe probes[] = {accu_page_lw, accu_page_lwc1};
static const page_probe bank_probes[] = {accu_page_lw_bank, accu_page_lwc1_bank};
static const unsigned offsets[LAYOUTS] = {0x400, PAGE_BYTES, 0x600, 0x600};
static volatile uint32_t *const page_vi = (void *)0xa4400000u;
static volatile const uint32_t *const page_ri = (void *)0xa4700010u;

_Static_assert(offsetof(struct page_sample, timeout) == 16 &&
               offsetof(struct page_sample, start) == 28 && offsetof(struct page_sample, after) == 32 &&
               sizeof(struct page_sample) == 44 && offsetof(struct page_trace, samples) == 256,
               "Assembly readback and raw packet layout");
_Static_assert(PRIME_OFFSET + LINE_BYTES <= sizeof accu_dcache_scratch, "Page fixture inside scratch");
_Static_assert(0x600 + LINES * LINE_BYTES == 0xa00, "Boundary is midway through the sweep");

static uint32_t tag(unsigned offset)
{
    return 0x13579bdfu ^ (0x9e3779b9u * (offset / LINE_BYTES));
}

static uint32_t busy_devices(void)
{
    uint32_t busy = accu_refresh_devices_busy();
    if (!(*(volatile uint32_t *)0xa450000cu & 0x80000000u))
        busy &= ~8u; /* A zero-byte AI descriptor can latch BUSY without traffic. */
    return busy;
}

static void restore_bank_video(void)
{
    const struct page_trace *const trace = refill_pages[0];
    if (trace->profile == LONG_LINE) {
        page_vi[7] = trace->h_sync_entry;
        __asm__ volatile("sync" ::: "memory");
    }
    accu_cop1_restore_timing();
}

static void capture_page(struct accu_result *result, struct page_trace *trace)
{
    trace->h_sync_after = page_vi[7];
    trace->vi_after = page_vi[0];
    trace->ri_after = *page_ri;
    if (trace->h_sync_after != trace->h_sync_entry || trace->vi_after != trace->vi_entry) {
        trace->bad |= BAD_RESTORE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, trace->bad, 0);
    }

    data_cache_hit_writeback(trace, offsetof(struct page_trace, samples) + trace->completed * sizeof(struct page_sample));
    accu_probe_capture(trace->id, trace, offsetof(struct page_trace, samples) + trace->completed * sizeof(struct page_sample));
}

static void capture_bank(struct accu_result *result)
{
    capture_page(result, refill_pages[0]);
}

static void capture_quiet(struct accu_result *result)
{
    capture_page(result, refill_pages[1]);
}

static inline struct bank_sample read_bank(void)
{
    struct bank_sample sample;
    __asm__ volatile(
        ".set push; .set noreorder\n"
        "mfc0 %0,$9; lw %1,0(%3); mfc0 %2,$9\n"
        ".set pop"
        : "=&r"(sample.lo), "=&r"(sample.word), "=&r"(sample.hi)
        : "r"(page_ri) : "memory");
    return sample;
}

static void bank_period(struct page_trace *trace)
{
    /* Calibrate from ordinary bank reads outside the 64-load window. A
       retained latch can omit a transition, so keep the brackets. */
    struct bank_sample prior = read_bank(), next;
    const uint32_t start = prior.lo;
    do {
        next = read_bank();
        if ((prior.word ^ next.word) & BANK) {
            trace->period[trace->edges++] = (struct bank_sample){prior.lo, next.hi, next.word};
            if (trace->edges == PERIOD_EDGES)
                return;
        }
        prior = next;
    } while (next.hi - start < 90000);
}

static void restore_quiet(void)
{
    struct page_trace *const trace = refill_pages[1];
    if (trace->stage == COMPLETE) {
        trace->timeout = accu_refresh_timeout_reason();
        if (trace->timeout)
            trace->stage = CLEANUP;
    }
    data_cache_hit_writeback(trace, sizeof *trace);
    accu_cop1_restore_timing();
}

static bool data_matches(const struct page_sample *s, unsigned layout)
{
    uint32_t hash = 0x811c9dc5, last = 0;
    for (unsigned i = 0; i < LINES; ++i) {
        unsigned index = layout == INTERLEAVED ? (i >> 1) | ((i & 1) * (LINES / 2)) : i;
        last = tag(offsets[layout] + index * LINE_BYTES);
        hash = 33 * hash ^ last;
    }
    return s->count && s->count < 1000000 && s->hash == hash && s->last == last &&
           s->prime == 0x7e2b590d;
}

static bool measure(struct accu_result *r, struct page_trace *trace, bool quiet,
                    unsigned op, unsigned layout, unsigned state, struct page_sample *s)
{
    volatile struct page_sample *const capture = UncachedAddr(&readback);
    capture->timeout = 0;
    capture->count = 0;
    capture->after = (struct bank_sample){0};
    if (quiet && !accu_refresh_quiet_pause(r)) {
        trace->stage = PAUSE;
        trace->timeout = accu_refresh_timeout_reason();
        return false;
    }

    const unsigned flags = (layout == INTERLEAVED) | ((state == HOT) << 8) | ((unsigned)quiet << 9);
    const uintptr_t base = (uintptr_t)accu_dcache_scratch;
    const uintptr_t prime = (uintptr_t)UncachedAddr(accu_dcache_scratch) + PRIME_OFFSET;
    const page_probe *const selected = quiet ? probes : bank_probes;
    selected[op](base + offsets[layout], flags, prime, capture);
    const bool resumed = !quiet || accu_refresh_resume(r);
    if (capture->timeout) {
        trace->stage = quiet ? LINE : PAUSE;
        trace->timeout = quiet ? 0 : ACCU_REFRESH_BANK_EDGE_TIMEOUT;

        accu_exact(r, quiet ? 0x56494c4e : 0x52494544, 0); /* VILN / RIED */
        return false;
    }
    if (!resumed) {
        trace->stage = RESUME;
        trace->timeout = accu_refresh_timeout_reason();
        return false;
    }
    *s = *capture;
    return true;
}

static int32_t excess(const struct page_trace *trace, unsigned visit, unsigned op, unsigned layout)
{
    const unsigned arm = (op * LAYOUTS + layout) * STATES;
    const unsigned i = visit * ARMS + ((visit & 1) ? ARMS - 1 - arm : arm);
    const unsigned j = (visit & 1) ? i - 1 : i + 1;
    return (int32_t)trace->samples[j].count - (int32_t)trace->samples[i].count;
}

enum { DELTAS = 7 };

/* Subtract the matching refill cost within a page to expose the additional cost
 * of crossing the RDRAM page boundary. */
static void page_deltas(const struct page_trace *trace, unsigned visit, unsigned op, int32_t d[DELTAS])
{
    for (unsigned layout = 0; layout < LAYOUTS; ++layout)
        d[layout] = excess(trace, visit, op, layout);
    d[4] = d[CROSS] - d[WITHIN_A];
    d[5] = d[CROSS] - d[WITHIN_B];
    d[6] = d[INTERLEAVED] - d[CROSS];
}

static void score_timing(struct accu_result *result, const struct page_trace *trace)
{
    /* Keep the single seam's two unresolved differences in the trace. */
    static const struct {
        unsigned delta;
        int32_t lo, hi;
    } bands[] = {
        {WITHIN_A, 1000, 1150}, {WITHIN_B, 1000, 1150}, {CROSS, 1000, 1150},
        {INTERLEAVED, 1240, 1390}, {6, 175, 310},
    };
    for (unsigned op = 0; op < OPERATIONS; ++op) {
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            int32_t d[DELTAS];
            page_deltas(trace, visit, op, d);
            for (unsigned i = 0; i < sizeof bands / sizeof *bands; ++i)
                accu_timing_check(result, 2 * d[bands[i].delta], 2 * bands[i].lo, 2 * bands[i].hi);
        }
    }
}

static void page_refill(struct accu_result *result, bool quiet)
{
    static struct page_trace layout[2] ACCU_TRACE_LAYOUT;
    struct page_trace *const trace = accu_trace_work(&layout[quiet], sizeof *trace);
    refill_pages[quiet] = trace;
    data_cache_hit_writeback(refill_pages, sizeof refill_pages);
    memset(trace, 0, sizeof *trace);
    trace->magic = MAGIC;
    trace->version = 1;
    trace->id = quiet ? REFILL_PAGE_QUIET_ID : REFILL_PAGE_ID;
    trace->profile = quiet ? 0 : accu_test_argument();
    trace->stride = sizeof(struct page_sample);
    trace->expected = TRIALS;
    trace->lead = LEAD;
    trace->physical = PhysicalAddr(accu_dcache_scratch);
    trace->h_sync_entry = page_vi[7];
    trace->vi_entry = page_vi[0];
    trace->ri_entry = *page_ri;
    accu_cop1_begin_timing();
    accu_after_cleanup(quiet ? capture_quiet : capture_bank);
    trace->setup_ai[0] = accu_ai_sample_status();
    trace->busy_before = busy_devices();

    if (trace->busy_before) {
        trace->stage = BUSY;
        accu_skip(result, 1);
        return;
    }
    if (quiet) {
        accu_on_cleanup(restore_quiet);
        if (!accu_refresh_quiet_begin(result)) {
            trace->timeout = accu_refresh_timeout_reason();
            trace->setup_ai[1] = accu_ai_sample_status();
            return;
        }
    } else if (trace->profile == LONG_LINE) {
        accu_on_cleanup(restore_bank_video);
        page_vi[7] = LONG_SYNC;
        __asm__ volatile("sync" ::: "memory");
    }
    trace->setup_ai[1] = accu_ai_sample_status();
    trace->h_sync_live = page_vi[7];
    trace->vi_live = page_vi[0];
    trace->ri_live = *page_ri;

    if (!quiet)
        bank_period(trace);

    data_cache_hit_writeback_invalidate(accu_dcache_scratch, PRIME_OFFSET + LINE_BYTES);
    volatile uint32_t *const ram = UncachedAddr(accu_dcache_scratch);
    for (unsigned i = 0; i < 2 * PAGE_BYTES; i += LINE_BYTES)
        ram[i / 4] = tag(i);
    ram[PRIME_OFFSET / 4] = 0x013c9d54;
    ram[PRIME_OFFSET / 4 + 1] = 0x7e2b590d;
    ram[PRIME_OFFSET / 4 + 2] = 0x98274cb6;
    __asm__ volatile("sync" ::: "memory");

    if (!quiet && (trace->edges != PERIOD_EDGES || !(trace->ri_live & REFRESH) || trace->vi_live ||
                   trace->h_sync_live != (trace->profile == LONG_LINE ? LONG_SYNC : trace->h_sync_entry)))
        trace->bad |= BAD_BANK;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = (visit & 1) ? ARMS - 1 - i : i;
            const unsigned op = arm / (LAYOUTS * STATES);
            const unsigned layout = arm / STATES % LAYOUTS, state = arm % STATES;
            struct page_sample *s = &trace->samples[trace->completed];
            if (!measure(result, trace, quiet, op, layout, state, s))
                return;
            ++trace->completed;
            const uint32_t age = s->start - s->edge_hi;
            if (s->edge_hi - s->edge_lo > 128 || age < LEAD || age > LEAD + 12)
                trace->bad |= BAD_OPEN;
            if (!quiet && (!(s->after.word & REFRESH) || s->after.hi - s->after.lo > 128 ||
                           s->after.lo - (s->start + s->count) > 24))
                trace->bad |= BAD_BANK;
            if (!data_matches(s, layout))
                trace->bad |= BAD_LOAD;
        }

    for (unsigned i = 0; i < 2 * PAGE_BYTES; i += LINE_BYTES)
        if (ram[i / 4] != tag(i))
            trace->bad |= BAD_GUARD;
    if (ram[PRIME_OFFSET / 4] != 0x013c9d54 || ram[PRIME_OFFSET / 4 + 1] != 0x7e2b590d ||
        ram[PRIME_OFFSET / 4 + 2] != 0x98274cb6)
        trace->bad |= BAD_GUARD;
    trace->busy_after = busy_devices();
    if (trace->busy_after)
        trace->bad |= BAD_IDLE;
    trace->stage = COMPLETE;

    data_cache_hit_writeback(trace, sizeof *trace);
    accu_exact(result, trace->bad, 0);
    score_timing(result, trace);
}

__attribute__((cold)) void accu_refill_page(struct accu_result *r)
{
    page_refill(r, false);
}

__attribute__((cold)) void accu_refill_page_quiet(struct accu_result *r)
{
    page_refill(r, true);
}

static const struct accu_parameter_range page_ranges[] = {
    {LONG_LINE, LONG_LINE, 1, "Stopped VI with H_SYNC 3093"},
};
static const struct accu_parameters page_parameters = {.ranges = page_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_798 = {.parameters = &page_parameters};

__attribute__((cold)) void accu_refill_page_emit(unsigned id, struct text_chunk *chunk,
                                                void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < REFILL_PAGE_ID || id > REFILL_PAGE_QUIET_ID)
        return;
    const struct page_trace *trace = refill_pages[id == REFILL_PAGE_QUIET_ID];
    if (!trace)
        return;
    static const char *const stages[] = {"SETUP", "BUSY", "PAUSE", "LINE", "RESUME", "CLEANUP", "COMPLETE"};
    static const char *const reasons[] = {"NONE", "RI_EDGE_TIMEOUT", "RI_SWEEP_TIMEOUT", "VI_FIELD_TIMEOUT"};

    const char *reason = trace->stage == LINE ? "VI_LINE_TIMEOUT" : reasons[trace->timeout];
    emit(chunk, "ACCU64/1 REFILLPAGESETUP %u %s %s %u %02x %02x\n",
         id, stages[trace->stage], reason, trace->completed, trace->busy_before, trace->busy_after);
    for (unsigned i = 0; i < 2; ++i) {
        const struct accu_ai_sample *s = &trace->setup_ai[i];
        emit(chunk, "ACCU64/1 REFILLPAGEAI %u %u %08x %08x %08x %02x %02x\n",
             id, i, s->status, s->length, s->confirmed, s->mi, s->mask);
    }
    for (unsigned i = 0; i < trace->completed; ++i) {
        const unsigned visit = i / ARMS, step = i % ARMS;

        const unsigned arm = (visit & 1) ? ARMS - 1 - step : step;
        const unsigned op = arm / (LAYOUTS * STATES), layout = arm / STATES % LAYOUTS;
        const struct page_sample *s = &trace->samples[i];
        emit(chunk, "ACCU64/1 REFILLPAGEEDGE %u %u %u %u %u\n",
             id, i, s->edge_lo, s->edge_hi, s->start);
        const uint32_t physical = ((uintptr_t)accu_dcache_scratch + offsets[layout]) & 0x1fffffffu;
        emit(chunk, "ACCU64/1 REFILLPAGE %u %u %u %u %u %06x %u %08x %08x %08x\n",
             id, i, op, layout, arm % STATES, physical, s->count, s->hash, s->last, s->prime);
    }

    const unsigned complete_visits = trace->completed / ARMS;
    for (unsigned op = 0; op < OPERATIONS && complete_visits; ++op) {
        int32_t lo[DELTAS], hi[DELTAS];
        page_deltas(trace, 0, op, lo);
        memcpy(hi, lo, sizeof hi);
        for (unsigned visit = 0; visit < complete_visits; ++visit) {
            int32_t d[DELTAS];
            page_deltas(trace, visit, op, d);
            emit(chunk, "ACCU64/1 REFILLPAGEDELTA %u %u %u %d %d %d %d %d %d %d\n",
                 id, visit, op, d[0], d[1], d[2], d[3], d[4], d[5], d[6]);
            for (unsigned i = 0; i < DELTAS; ++i) {
                if (d[i] < lo[i])
                    lo[i] = d[i];
                if (d[i] > hi[i])
                    hi[i] = d[i];
            }
        }

        for (unsigned i = 0; i < DELTAS; ++i)
            emit(chunk, "ACCU64/1 REFILLPAGERANGE %u %u %u %d %d\n", id, op, i, lo[i], hi[i]);
    }
}
