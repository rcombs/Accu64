#include "refresh.h"
#include "refresh_hw.h"

enum {
    RI_REFRESH = 0xa4700010u, VI_CONTROL = 0xa4400000u,
    VI_H_TOTAL = 0xa440001cu, VI_LEAP = 0xa4400020u,
    ENABLE = 1u << 17, BANK = 1u << 16,
    FAST_TOTAL = 1023, SLOW_TOTAL = 2047,
};

enum {
    BANK_PERIODS = 8, BANK_EDGES = BANK_PERIODS + 1, BANK_SETTINGS = 2, BANK_HOLD = 16384,
    BAD_CLOCK = 1, BAD_ENABLED = 2, BAD_DISABLED = 4, BAD_RESTORED = 8,
};
struct bank_edge { uint32_t lo, hi, ri; };
struct bank_phase {
    unsigned count;
    uint32_t first, last, elapsed;
    struct bank_edge edge[BANK_EDGES];
};
struct bank_run {
    uint32_t total, leap, failed;
    uint32_t off_lo, off_hi, off_first, off_last, off_edges, on_lo, on_hi;
    struct bank_phase phase[2];
};
static struct bank_run bank_runs[BANK_SETTINGS]
    __attribute__((section(".gnu.linkonce.b.accu64_ri_bank_runs")));
static uint32_t bank_saved_total, bank_saved_leap;
static bool bank_paused, bank_claimed;

void accu_refresh_bank_fault(void)
{
    if (bank_paused) {
        const uint32_t ri = refresh_read(RI_REFRESH);
        if (!(ri & ENABLE))
            refresh_write(RI_REFRESH, ri | ENABLE);
        bank_paused = false;
    }
}

static void restore_bank_witness(void)
{
    if (!bank_claimed)
        return;
    accu_refresh_bank_fault();
    bank_claimed = false;
    refresh_write(VI_H_TOTAL, bank_saved_total);
    refresh_write(VI_LEAP, bank_saved_leap);
}

static bool collect_bank_edges(struct bank_phase *p, uint32_t epoch)
{
    uint32_t lo = refresh_count() - epoch;
    const uint32_t began = lo;
    uint32_t prior = p->first = refresh_read(RI_REFRESH);
    do {
        const uint32_t before = refresh_count() - epoch;
        const uint32_t word = refresh_read(RI_REFRESH);
        p->elapsed = refresh_count() - epoch;
        if ((word ^ prior) & BANK) {
            p->edge[p->count++] = (struct bank_edge){lo, p->elapsed, word};
            prior = word;
        }
        p->last = word;
        lo = before;
    } while (p->count < BANK_EDGES && p->elapsed - began < TICKS_FROM_US(700));
    p->elapsed -= began;
    return p->count == BANK_EDGES && (p->first & ENABLE) && (p->last & ENABLE);
}

static bool pause_bank_witness(struct bank_run *r, uint32_t epoch)
{
    /* The last observed edge is fresh. Let its refresh complete before
       changing enable, mirroring the guard used for other quiet probes. */
    uint32_t t = refresh_count();
    while (refresh_count() - t < TICKS_FROM_US(2)) {}
    const uint32_t on = refresh_read(RI_REFRESH);
    if (!(on & ENABLE))
        return false;
    bank_paused = true;
    r->off_lo = refresh_count() - epoch;
    refresh_write(RI_REFRESH, on & ~ENABLE);
    r->off_hi = refresh_count() - epoch;
    r->off_first = r->off_last = refresh_read(RI_REFRESH);
    do {
        const uint32_t word = refresh_read(RI_REFRESH);
        r->off_edges += !!((word ^ r->off_last) & BANK);
        r->off_last = word;
        r->on_lo = refresh_count() - epoch;
    } while (r->on_lo - r->off_hi < BANK_HOLD);
    refresh_write(RI_REFRESH, r->off_last | ENABLE);
    r->on_hi = refresh_count() - epoch;
    bank_paused = false;
    return !r->off_edges && !((r->off_first | r->off_last) & ENABLE) &&
           !((r->off_first ^ on) & BANK);
}

static void bank_witness(struct accu_result *r)
{
    memset(bank_runs, 0, sizeof bank_runs);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    const uint32_t busy = accu_refresh_devices_busy();
    const uint32_t vi = refresh_read(VI_CONTROL);
    if (vi || busy) {
        accu_skip(r, 1);
        return;
    }
    bank_saved_total = refresh_read(VI_H_TOTAL);
    bank_saved_leap = refresh_read(VI_LEAP);
    bank_claimed = true;
    accu_on_cleanup(restore_bank_witness);
    uint32_t failures = 0;
    static const unsigned totals[BANK_SETTINGS] = {FAST_TOTAL, SLOW_TOTAL};
    for (unsigned i = 0; i < BANK_SETTINGS; ++i) {
        struct bank_run *run = &bank_runs[i];
        run->total = totals[i];
        run->leap = (run->total << 16) | run->total;
        refresh_write(VI_H_TOTAL, run->total);
        refresh_write(VI_LEAP, run->leap);
        const uint32_t epoch = refresh_count();
        if (refresh_read(VI_H_TOTAL) != run->total || refresh_read(VI_LEAP) != run->leap ||
            refresh_read(VI_CONTROL))
            run->failed |= BAD_CLOCK;
        if (!collect_bank_edges(&run->phase[0], epoch)) {
            run->failed |= BAD_ENABLED;
        } else {
            if (!pause_bank_witness(run, epoch))
                run->failed |= BAD_DISABLED;
            if (!collect_bank_edges(&run->phase[1], epoch))
                run->failed |= BAD_RESTORED;
        }
        failures |= run->failed << (8 * i);
    }
    /* Compare the full eight-interval spans. Individual intervals overlap
     * across settings on hardware. The trace keeps every bracket. */
    if (!failures)
        for (unsigned phase = 0; phase < 2; ++phase) {
            const struct bank_edge *fast = bank_runs[0].phase[phase].edge;
            const struct bank_edge *slow = bank_runs[1].phase[phase].edge;
            const uint32_t fast_upper = fast[BANK_PERIODS].hi - fast[0].lo;
            const uint32_t slow_lower = slow[BANK_PERIODS].lo - slow[0].hi;
            if (fast_upper >= slow_lower)
                failures |= 1u << 16;
        }
    restore_bank_witness();
    if (refresh_read(VI_H_TOTAL) != bank_saved_total || refresh_read(VI_LEAP) != bank_saved_leap ||
        !(refresh_read(RI_REFRESH) & ENABLE))
        failures |= 1u << 17;
    data_cache_hit_writeback(bank_runs, sizeof bank_runs);
    accu_exact(r, failures, 0);
}

const struct accu_test accu_refresh_bank_tests[] = {
    {RI_BANK_WITNESS, "ri.refresh-bank-period", bank_witness, NULL},
    {0},
};

void accu_refresh_bank_emit(unsigned id, struct text_chunk *chunk,
                           void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id != RI_BANK_WITNESS)
        return;
    for (unsigned i = 0; i < BANK_SETTINGS; ++i) {
        const struct bank_run *r = &bank_runs[i];
        if (!r->total)
            continue;
        emit(chunk, "ACCU64/1 RIBANK %u %u %u %08x %02x %u %u %08x %08x %u %u %u\n",
             id, i, r->total, r->leap, r->failed, r->off_lo, r->off_hi, r->off_first, r->off_last,
             r->off_edges, r->on_lo, r->on_hi);
        for (unsigned j = 0; j < 2; ++j) {
            const struct bank_phase *p = &r->phase[j];
            emit(chunk, "ACCU64/1 RIBANKPHASE %u %u %u %u %u %08x %08x\n",
                 id, i, j, p->count, p->elapsed, p->first, p->last);
            for (unsigned k = 0; k < p->count; ++k) {
                const struct bank_edge *e = &p->edge[k];
                const int32_t lo = k ? (int32_t)e->lo - (int32_t)p->edge[k - 1].hi : 0;
                const int32_t hi = k ? (int32_t)e->hi - (int32_t)p->edge[k - 1].lo : 0;
                emit(chunk, "ACCU64/1 RIBANKEDGE %u %u %u %u %u %u %08x %+d %+d\n",
                     id, i, j, k, e->lo, e->hi, e->ri, lo, hi);
            }
        }
    }
}
