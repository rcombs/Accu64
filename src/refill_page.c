#include "refill_page.h"
#include "cop1_pack.h"
#include "ai_setup.h"
#include "dcache_index.h"
#include "refresh.h"

#include <libdragon.h>
#include <malloc.h>
#include <string.h>

enum { LINES = 64, LINE_BYTES = 16, PAGE_BYTES = 2048, VISITS = 8, PRIME_OFFSET = 2 * PAGE_BYTES };
enum { WITHIN_A, WITHIN_B, CROSS, INTERLEAVED, LAYOUTS };
enum { INTEGER, COP1, OPERATIONS };
enum { HOT, COLD, STATES };
enum { ARMS = OPERATIONS * LAYOUTS * STATES, TRIALS = VISITS * ARMS };
enum { SETUP, BUSY, PAUSE, LINE, RESUME, CLEANUP, COMPLETE };
enum { BAD_LOAD = 1, BAD_GUARD = 2, BAD_IDLE = 4 };

struct page_sample { uint32_t count, hash, last, prime, line_timeout; };
struct page_trace {
    uint32_t stage, timeout, completed, busy_before, busy_after;
    struct page_sample samples[TRIALS];
    struct accu_ai_sample setup_ai[2];
};
static struct page_trace *refill_pages[2];
static _Alignas(16) struct page_sample readback;

typedef void (*page_probe)(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
extern void accu_page_lw(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
extern void accu_page_lwc1(uintptr_t, unsigned, uintptr_t, volatile struct page_sample *);
static const page_probe probes[] = {accu_page_lw, accu_page_lwc1};
static const unsigned offsets[LAYOUTS] = {0x400, PAGE_BYTES, 0x600, 0x600};

_Static_assert(offsetof(struct page_sample, line_timeout) == 16, "Assembly readback layout");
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
    capture->line_timeout = 0;
    capture->count = 0;
    if (quiet && !accu_refresh_quiet_pause(r)) {
        trace->stage = PAUSE;
        trace->timeout = accu_refresh_timeout_reason();
        return false;
    }
    const unsigned flags = (layout == INTERLEAVED) | ((state == HOT) << 8) | ((unsigned)quiet << 9);
    const uintptr_t base = (uintptr_t)accu_dcache_scratch;
    const uintptr_t prime = (uintptr_t)UncachedAddr(accu_dcache_scratch) + PRIME_OFFSET;
    probes[op](base + offsets[layout], flags, prime, capture);
    const bool resumed = !quiet || accu_refresh_resume(r);
    if (capture->line_timeout) {
        trace->stage = LINE;
        accu_exact(r, 0x56494c4e, 0); /* VILN: no measured Count interval. */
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
static void page_deltas(const struct page_trace *trace, unsigned visit, unsigned op, int32_t d[DELTAS])
{
    for (unsigned layout = 0; layout < LAYOUTS; ++layout)
        d[layout] = excess(trace, visit, op, layout);
    d[4] = d[CROSS] - d[WITHIN_A];
    d[5] = d[CROSS] - d[WITHIN_B];
    d[6] = d[INTERLEAVED] - d[CROSS];
}

static uint32_t timing_failures(const struct page_trace *trace)
{
    /* Score repeatable median contrasts. A single seam shares the
       observed refresh spread, so its two signed differences stay raw. */
    enum { MEDIAN_BIAS = 0x200000 };
    static const struct {
        unsigned delta;
        int32_t lo, hi;
    } bands[] = {
        {WITHIN_A, 1000, 1150}, {WITHIN_B, 1000, 1150}, {CROSS, 1000, 1150},
        {INTERLEAVED, 1240, 1390}, {6, 175, 310},
    };
    uint32_t bad = 0;
    for (unsigned op = 0; op < OPERATIONS; ++op) {
        uint32_t samples[DELTAS][VISITS];
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            int32_t d[DELTAS];
            page_deltas(trace, visit, op, d);
            for (unsigned i = 0; i < DELTAS; ++i)
                samples[i][visit] = (uint32_t)(d[i] + MEDIAN_BIAS);
        }
        for (unsigned i = 0; i < sizeof bands / sizeof *bands; ++i) {
            const unsigned delta = bands[i].delta;
            const int32_t twice_median = accu_twice_median(samples[delta], VISITS) - 2 * MEDIAN_BIAS;
            if (twice_median < 2 * bands[i].lo || twice_median > 2 * bands[i].hi)
                bad |= 1u << (8 + op * DELTAS + delta);
        }
    }
    return bad;
}

static void page_refill(struct accu_result *result, bool quiet)
{
    struct page_trace *trace = refill_pages[quiet];
    if (!trace) {
        trace = malloc(sizeof *trace);
        if (!trace) {
            accu_skip(result, 2);
            return;
        }
        refill_pages[quiet] = trace;
        data_cache_hit_writeback(refill_pages, sizeof refill_pages);
    }
    memset(trace, 0, sizeof *trace);
    accu_cop1_begin_timing();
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
    }
    trace->setup_ai[1] = accu_ai_sample_status();

    data_cache_hit_writeback_invalidate(accu_dcache_scratch, PRIME_OFFSET + LINE_BYTES);
    volatile uint32_t *const ram = UncachedAddr(accu_dcache_scratch);
    for (unsigned i = 0; i < 2 * PAGE_BYTES; i += LINE_BYTES)
        ram[i / 4] = tag(i);
    ram[PRIME_OFFSET / 4] = 0x013c9d54;
    ram[PRIME_OFFSET / 4 + 1] = 0x7e2b590d;
    ram[PRIME_OFFSET / 4 + 2] = 0x98274cb6;
    __asm__ volatile("sync" ::: "memory");

    uint32_t bad = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = (visit & 1) ? ARMS - 1 - i : i;
            const unsigned op = arm / (LAYOUTS * STATES);
            const unsigned layout = arm / STATES % LAYOUTS, state = arm % STATES;
            struct page_sample *s = &trace->samples[trace->completed];
            if (!measure(result, trace, quiet, op, layout, state, s))
                return;
            ++trace->completed;
            if (!data_matches(s, layout))
                bad |= BAD_LOAD;
        }
    for (unsigned i = 0; i < 2 * PAGE_BYTES; i += LINE_BYTES)
        if (ram[i / 4] != tag(i))
            bad |= BAD_GUARD;
    if (ram[PRIME_OFFSET / 4] != 0x013c9d54 || ram[PRIME_OFFSET / 4 + 1] != 0x7e2b590d ||
        ram[PRIME_OFFSET / 4 + 2] != 0x98274cb6)
        bad |= BAD_GUARD;
    trace->busy_after = busy_devices();
    if (trace->busy_after)
        bad |= BAD_IDLE;
    trace->stage = COMPLETE;
    data_cache_hit_writeback(trace, sizeof *trace);
    if (!bad)
        bad = timing_failures(trace);
    accu_exact(result, bad, 0);
}

__attribute__((cold)) void accu_refill_page(struct accu_result *r)
{
    page_refill(r, false);
}

__attribute__((cold)) void accu_refill_page_quiet(struct accu_result *r)
{
    page_refill(r, true);
}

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
