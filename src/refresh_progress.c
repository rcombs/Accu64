#include "refresh.h"
#include "refresh_hw.h"
#include "refresh_progress_layout.h"
#include "rdram_fixtures.h"
#include "probe_capture.h"

enum {
    MAGIC = 0x52495031, VISITS = 2, ORIGINAL_CASES = 4, SHORT_EDGES = 32,
    CADENCE_EDGES = RP_MAX_EDGES / 4,
    RI_REFRESH = 0xa4700010u, VI_CURRENT = 0xa4400010u,
};
enum { BRACKETED, POST_ONLY, NO_STORES, NO_PRE_COUNT, BOTH_NEUTRAL, OBSERVERS };
enum { VI_CONTROL, VI_H_SYNC, VI_LEAP, VI_H_START, VI_V_START, VI_V_SYNC, VI_INTR, VI_SAVED };
enum {
    ENABLE = 1 << 17, BANK = 1 << 16, FAST_TOTAL = 1023, EMPTY_START = 0x03ff0000,
    ARM_DELAY = 768, LAUNCH_SLACK = 16,
    BAD_SETUP = 1, BAD_CONFIG = 2, BAD_PROGRESS = 4, BAD_TRACE = 8, BAD_RESTORE = 16,
    BAD_HORIZON = 32, BAD_CADENCE = 64,
};

struct count_bracket { uint32_t lo, hi; };
struct edge { struct count_bracket count; uint32_t ri; };
struct observer {
    uint32_t start, initial, last, elapsed, count, stop, last_edge, last_lo;
    struct edge edges[RP_MAX_EDGES];
};
struct arm {
    uint32_t sequence, target, observer, setup;
    struct count_bracket line_zero, line_two, park;
    uint32_t ri_open, ri_close, by_horizon_lo, by_horizon_hi;
    struct observer poll;
};
struct progress_report {
    uint32_t magic, version, ready, attempts, failures, busy, tv, horizon, limit, no_edge;
    uint32_t entry_ri, final_ri, saved[VI_SAVED], restored[VI_SAVED];
    struct arm arms[VISITS * OBSERVERS];
};

static const uintptr_t vi_reg[VI_SAVED] = {
    0xa4400000u, 0xa440001cu, 0xa4400020u, 0xa4400024u, 0xa4400028u, 0xa4400018u, 0xa440000cu,
};
static const uint32_t blank[VI_SAVED] = {
    0, FAST_TOTAL, (FAST_TOTAL << 16) | FAST_TOTAL, 0, EMPTY_START, 511, 1023,
};
static uint32_t saved[VI_SAVED];
static bool claimed;

#define report (*(struct progress_report *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(refresh_progress_work, sizeof(struct observer), 32);
ACCU_SCRATCH_CHECK(refresh_progress_code, RP_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(refresh_progress_work, refresh_progress_code);
_Static_assert(sizeof report <= ACCU_refresh_progress_work_OFFSET - ACCU_probe_packet_OFFSET &&
               ACCU_refresh_progress_code_OFFSET + RP_CODE_BYTES <= ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES,
               "The packet and live observer must fit in disjoint scratch views");
_Static_assert(sizeof(struct edge) == RP_EDGE_BYTES && offsetof(struct observer, start) == RP_START &&
               offsetof(struct observer, initial) == RP_INITIAL && offsetof(struct observer, last) == RP_LAST &&
               offsetof(struct observer, elapsed) == RP_ELAPSED && offsetof(struct observer, count) == RP_COUNT &&
               offsetof(struct observer, stop) == RP_STOP && offsetof(struct observer, last_edge) == RP_LAST_EDGE &&
               offsetof(struct observer, last_lo) == RP_LAST_LO && offsetof(struct observer, edges) == RP_EDGES,
               "Assembly observer layout");
_Static_assert(sizeof(struct arm) == 6232 && offsetof(struct progress_report, arms) == 104,
               "USB packet layout");

extern const uint32_t accu_refresh_progress_pre[RP_CODE_BYTES / 4];
extern const uint32_t accu_refresh_progress_post[RP_CODE_BYTES / 4];
extern const uint32_t accu_refresh_progress_pre_init[], accu_refresh_progress_pre_count[];
extern const uint32_t accu_refresh_progress_pre_elapsed[], accu_refresh_progress_pre_last[];
extern const uint32_t accu_refresh_progress_no_pre_count[3];
typedef void poll_runner(struct observer *, unsigned, uint32_t, uint32_t);

static void restore(void)
{
    if (!claimed)
        return;
    refresh_write(vi_reg[VI_CONTROL], 0);
    for (unsigned i = 1; i < VI_SAVED; ++i)
        refresh_write(vi_reg[i], saved[i]);
    claimed = false;
}

static unsigned slot(const uint32_t *instruction)
{
    return ((uintptr_t)instruction - (uintptr_t)accu_refresh_progress_pre) / sizeof *instruction;
}

static void install_observer(unsigned observer)
{
    void *const code = ACCU_SCRATCH(refresh_progress_code);
    const uint32_t *const source = observer == POST_ONLY ? accu_refresh_progress_post : accu_refresh_progress_pre;
    volatile uint32_t *const destination = UncachedAddr(code);
    data_cache_hit_writeback_invalidate(code, RP_CODE_BYTES);
    for (unsigned i = 0; i < RP_CODE_BYTES / 4; ++i)
        destination[i] = source[i];
    if (observer == NO_STORES || observer == BOTH_NEUTRAL) {
        destination[slot(accu_refresh_progress_pre_elapsed)] = 0;
        destination[slot(accu_refresh_progress_pre_last)] = 0;
    }
    if (observer == NO_PRE_COUNT || observer == BOTH_NEUTRAL) {
        const uint32_t *const replacement = accu_refresh_progress_no_pre_count;
        const unsigned before = slot(accu_refresh_progress_pre_count);
        destination[slot(accu_refresh_progress_pre_init)] = replacement[0];
        destination[before] = replacement[1];
        destination[before + 1] = replacement[2];
    }
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(code, RP_CODE_BYTES);
    for (unsigned i = 0; i < RP_CODE_BYTES; i += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"((uint8_t *)code + i) : "memory");
}

static bool align_video(struct arm *a)
{
    /* Cross a field with empty fetch windows before stopping VI, then
       release both observers at the same Count delay from that stop. */
    refresh_write(vi_reg[VI_CONTROL], 2);
    const uint32_t began = refresh_count();
    uint32_t lo = began;
    bool saw_nonzero = false, saw_zero = false;
    do {
        const uint32_t before = refresh_count();
        const uint32_t line = refresh_read(VI_CURRENT) & 0x3fe;
        const uint32_t after = refresh_count();
        if (!saw_zero && saw_nonzero && line == 0) {
            a->line_zero = (struct count_bracket){lo, after};
            saw_zero = true;
        } else if (saw_zero && line == 2) {
            a->line_two = (struct count_bracket){lo, after};
            a->park.lo = refresh_count();
            refresh_write(vi_reg[VI_CONTROL], 0);
            a->park.hi = refresh_count();
            return true;
        }
        saw_nonzero |= line != 0;
        lo = before;
    } while (refresh_count() - began < TICKS_FROM_MS(40));
    refresh_write(vi_reg[VI_CONTROL], 0);
    return false;
}

static bool has_multiline_gap(const struct edge *edges, uint32_t line_upper)
{
    for (unsigned i = 1; i < CADENCE_EDGES; ++i) {
        const uint32_t lo = edges[i].count.lo, previous = edges[i - 1].count.hi;
        if (lo > previous && lo - previous > line_upper)
            return true;
    }
    return false;
}

static unsigned run(struct arm *a, unsigned observer, unsigned target, unsigned sequence)
{
    a->sequence = sequence;
    a->target = target;
    a->observer = observer;
    struct observer *const work = (void *)ACCU_SCRATCH(refresh_progress_work);
    memset(work, 0, sizeof *work);
    install_observer(observer);
    if (!align_video(a)) {
        a->setup = BAD_CONFIG;
        return a->setup;
    }
    for (unsigned i = 0; i < VI_SAVED; ++i)
        if (refresh_read(vi_reg[i]) != blank[i])
            a->setup |= BAD_CONFIG;
    a->ri_open = refresh_read(RI_REFRESH);
    if (!(a->ri_open & ENABLE))
        a->setup |= BAD_CONFIG;
    if (a->setup)
        return a->setup;
    work->start = a->park.hi + ARM_DELAY;
    poll_runner *const poll = (void *)ACCU_SCRATCH(refresh_progress_code);
    poll(work, a->target, report.limit, report.no_edge);
    a->ri_close = refresh_read(RI_REFRESH);
    a->poll = *work;

    unsigned failed = work->count == a->target && !work->stop ? 0 : BAD_PROGRESS;
    if (!(work->initial & work->last & a->ri_close & ENABLE))
        failed |= BAD_TRACE;
    if (work->start - a->park.hi - ARM_DELAY > LAUNCH_SLACK)
        failed |= BAD_CONFIG;
    uint32_t prior = work->initial, before = 0;
    for (unsigned i = 0; i < work->count; ++i) {
        const struct edge *const e = &work->edges[i];
        a->by_horizon_lo += e->count.hi <= report.horizon;
        a->by_horizon_hi += e->count.lo <= report.horizon;
        if (!(e->ri & ENABLE) || !((prior ^ e->ri) & BANK) ||
            e->count.lo < before || e->count.hi <= e->count.lo)
            failed |= BAD_TRACE;
        prior = e->ri;
        before = e->count.hi;
    }
    if (work->count == RP_MAX_EDGES && observer <= POST_ONLY) {
        if (observer == POST_ONLY ? a->by_horizon_lo != RP_MAX_EDGES : a->by_horizon_hi == RP_MAX_EDGES)
            failed |= BAD_HORIZON;
        const uint32_t line_upper = a->line_two.hi - a->line_zero.lo;
        /* A post-only run can end with more than 32 consecutive
         * one-line gaps. Use separate quarters to check persistence. */
        if (!has_multiline_gap(work->edges, line_upper) ||
            !has_multiline_gap(work->edges + RP_MAX_EDGES - CADENCE_EDGES, line_upper))
            failed |= BAD_CADENCE;
    }
    return failed;
}

void accu_refresh_progress(struct accu_result *result, unsigned id, bool observer_controls)
{
    const unsigned cases = observer_controls ? OBSERVERS : ORIGINAL_CASES;
    const size_t bytes = offsetof(struct progress_report, arms) + VISITS * cases * sizeof(struct arm);
    memset(&report, 0, bytes);
    report.magic = MAGIC;
    report.version = observer_controls ? 2 : 1;
    report.tv = get_tv_type();
    report.horizon = TICKS_FROM_MS(14);
    report.limit = TICKS_FROM_MS(24);
    report.no_edge = TICKS_FROM_US(200);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.busy = accu_refresh_devices_busy();
    report.entry_ri = refresh_read(RI_REFRESH);
    for (unsigned i = 0; i < VI_SAVED; ++i)
        report.saved[i] = saved[i] = refresh_read(vi_reg[i]);
    if (report.tv != TV_NTSC || report.busy || saved[VI_CONTROL] || !(report.entry_ri & ENABLE)) {
        report.failures = BAD_SETUP;
        accu_skip(result, report.tv != TV_NTSC ? ACCU_SKIP_TARGETED : 1);
    } else {
        claimed = true;
        accu_on_cleanup(restore);
        for (unsigned i = 1; i < VI_SAVED; ++i)
            refresh_write(vi_reg[i], blank[i]);
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned i = 0; i < cases; ++i) {
                const unsigned mode = visit ? cases - 1 - i : i;
                const unsigned observer = observer_controls ? mode : mode % 2;
                const unsigned target = observer_controls || mode >= 2 ? RP_MAX_EDGES : SHORT_EDGES;
                report.failures |= run(&report.arms[visit * cases + mode], observer, target, ++report.attempts);
            }
        restore();
        for (unsigned i = 0; i < VI_SAVED; ++i) {
            report.restored[i] = refresh_read(vi_reg[i]);
            if (saved[i] != report.restored[i])
                report.failures |= BAD_RESTORE;
        }
        report.final_ri = refresh_read(RI_REFRESH);
        if (!(report.final_ri & ENABLE))
            report.failures |= BAD_RESTORE;
        accu_exact(result, report.failures, 0);
    }
    report.ready = 1;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(id, &report, bytes);
}
