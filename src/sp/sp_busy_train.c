#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "sp_busy_train_layout.h"
#include "sp_parcel_refill_layout.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 2410, MAGIC = 0x53425431, /* SBT1 */
    ROW_ID = 2411, ROW_MAGIC = 0x53425131, /* SBQ1 */
    SOURCE = SBT_SOURCE & 0x1fffffffu, DEMAND = SBT_DEMAND & 0x1fffffffu,
    SAME_REGION = SOURCE ^ 0x800, OTHER_REGION = SOURCE ^ 0x200000,
    COMMAND = 0x500000, LENGTH = 72, GUARD = 0x697bc355, OLD = 0xc18bae2d, CPU_WORD = 0x4fca8321,
    RI_ENABLE = 0x20000, RI_BANK = 0x10000, MI_SP = 1, DP_ACTIVE = 0x752,
    BAD_SETUP = 1, BAD_EDGE = 2, BAD_TIMEOUT = 4, BAD_STATE = 8, BAD_DATA = 16,
    BAD_SAMPLE = 32, BAD_PHASE = 64, BAD_GRADE = 128, MAX_ROWS = 640,
};
enum { BUSY, TAIL, ANCHOR };
enum { SINGLE, BEFORE_4, BEFORE_5, BEFORE_6, TWICE, DEPENDENT, READY };
enum { PRIME_READ, PRIME_WRITE, PRIME_OPS };
static const uint32_t prime_addresses[] = {SOURCE, SAME_REGION, OTHER_REGION};
enum { PRIME_LOCATIONS = sizeof prime_addresses / sizeof *prime_addresses, PRIMES = PRIME_LOCATIONS * PRIME_OPS };
static const uint8_t cuts[] = {
    9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 32, 64,
};
static const uint8_t short_cuts[] = {11, 13, 14, 16, 18, 20, 22, 24, 26, 64};
static const uint8_t dry_cuts[] = {14, 26, 64};
static const uint8_t row_prefix_cuts[] = {20, 21, 22, 23, 24, 26};
static const uint8_t row_short_cuts[] = {18, 20, 22, 24, 26, 30};

struct span { uint32_t lo, hi; };
struct clock_trace {
    struct span edge;
    uint32_t bank_before, bank_after;
    struct span release, load;
    uint32_t cpu;
    struct span negative, positive;
    uint32_t cause, prime;
};
struct row {
    uint32_t visit, length, cut, schedule, observer, failed, sampler;
    uint32_t refresh_before, refresh_after, beam_before, beam_after;
    struct clock_trace clock;
    uint32_t first, second, sample, polls;
    uint32_t status, pc, mem, dram, rd, pending, ack, hash;
};
struct prime_trace {
    uint32_t address, operation;
    struct span stamp;
};
struct packet {
    uint32_t magic, version, stride, expected, count, flags;
    uint32_t source, demand, dmem, code, release, load, offer, tap, marker, drain;
    uint32_t latency_before, latency_after, vi_control, h_start, v_start;
    struct row rows[MAX_ROWS];
};
struct work {
    struct clock_trace clock;
    struct span prime;
    uint32_t saved_cpu, seeded, claimed, mask, pc, vi_control, h_start, v_start;
    uint32_t source[LENGTH / 4 + 2];
    uint32_t neighbor[PRIME_LOCATIONS - 1];
};

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PRIMES_RAW ((struct prime_trace *)((uint8_t *)&PACKET + sizeof(PACKET)))
#define WORK (*(struct work *)ACCU_SCRATCH(cache_pressure_live))
#define CODE ACCU_SCRATCH(cache_pressure_code)
#define CPU_PC(symbol) ((uintptr_t)CODE + 4 * ((symbol) - sbt_cpu))
#define RSP_PC(symbol) (PCR_RSP_START + 4 * ((symbol) - sbt_rsp))

extern const uint32_t sbt_cpu[], sbt_cpu_end[], sbt_release[], sbt_load[];
extern const uint32_t sbt_row_cpu[], sbt_row_cpu_end[], sbt_row_prime[], sbt_store_prime[];
extern const uint32_t sbt_rsp[], sbt_rsp_end[], sbt_length[], sbt_offer[], sbt_break[];
extern const uint32_t sbt_tap[], sbt_marker[], sbt_return[], sbt_restore_rsp[];

_Static_assert(sizeof(struct clock_trace) == SBT_CLOCK_BYTES && offsetof(struct clock_trace, release) == SBT_RELEASE &&
               offsetof(struct clock_trace, load) == SBT_LOAD && offsetof(struct clock_trace, negative) == SBT_IRQ &&
               offsetof(struct clock_trace, prime) == SBT_PRIME && sizeof(struct row) == 152, "SBT1 offsets");
_Static_assert(offsetof(struct work, prime) == SBT_PRIME_SPAN && sizeof(struct prime_trace) == 16 &&
               sizeof(PACKET) + MAX_ROWS * sizeof(struct prime_trace) + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(WORK) <= ACCU_cache_pressure_live_BYTES &&
               SBT_CODE_BYTES <= ACCU_cache_pressure_code_BYTES, "SBT1 scratch storage");
_Static_assert(2 * (3 + 10 * sizeof cuts + 4 * 8 + 4 * sizeof short_cuts + 2 * sizeof dry_cuts) <= MAX_ROWS,
               "SBT1 complete reciprocal matrix fits its packet");
_Static_assert(2 * PRIMES * (3 + 2 * (11 + sizeof row_prefix_cuts + sizeof row_short_cuts)) <= MAX_ROWS,
               "SBQ1 complete reciprocal matrix fits its packet");
_Static_assert((SOURCE & 7) == 0 && (SOURCE & 0x7ff) + LENGTH + 4 < 0x800 &&
               DEMAND >= ACCU_EXPANSION_FIXTURE_BASE && SOURCE + LENGTH + 4 < ACCU_EXPANSION_FIXTURE_END &&
               (DEMAND & 0x1fffu) != ((uintptr_t)ACCU_SCRATCH(cache_pressure_live) & 0x1fffu) &&
               SBT_RSP_RESULT + 12 < PCR_LOCAL, "SBT1 source, resident CPU word, and local memory");
_Static_assert(SAME_REGION >= ACCU_EXPANSION_FIXTURE_BASE && SAME_REGION + 4 <= ACCU_EXPANSION_FIXTURE_END &&
               OTHER_REGION >= ACCU_EXPANSION_FIXTURE_BASE && OTHER_REGION + 4 <= ACCU_EXPANSION_FIXTURE_END,
               "SBQ1 alternate prime words lie in expansion scratch");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
ACCU_SCRATCH_BEFORE(cache_pressure_live, probe_packet);

static volatile uint32_t *const ri = (void *)0xa4700000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mask = (void *)0xa430000cu;
static volatile uint32_t *const src = (void *)SBT_SOURCE;
static volatile uint32_t *const cpu_backing = (void *)(0xa0000000u | DEMAND);

static volatile uint32_t *prime_word(unsigned address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static uint32_t pattern(unsigned word)
{
    return 0xdf601bcdu ^ (word * UINT32_C(0x9e3779b9));
}

static bool parked(void)
{
    return dpc[0] == COMMAND && dpc[1] == COMMAND && dpc[2] == COMMAND && !(dpc[3] & DP_ACTIVE);
}

static void restore(void)
{
    accu_probe_restore_rdp_sp_video();
    if (WORK.seeded) {
        data_cache_hit_invalidate((void *)SBT_DEMAND, 16);
        *cpu_backing = WORK.saved_cpu;
        for (unsigned i = 0; i < LENGTH / 4 + 2; ++i)
            src[(int)i - 1] = WORK.source[i];
        if (PACKET.magic == ROW_MAGIC)
            for (unsigned i = 1; i < PRIME_LOCATIONS; ++i)
                *prime_word(prime_addresses[i]) = WORK.neighbor[i - 1];
        dma_barrier();
    }
}

static void seed(void)
{
    data_cache_hit_writeback_invalidate((void *)SBT_DEMAND, 4);
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (SOURCE - 4)), LENGTH + 8);
    WORK.saved_cpu = *cpu_backing;
    for (unsigned i = 0; i < LENGTH / 4 + 2; ++i)
        WORK.source[i] = src[(int)i - 1];
    if (PACKET.magic == ROW_MAGIC) {
        for (unsigned i = 1; i < PRIME_LOCATIONS; ++i) {
            data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | prime_addresses[i]), 4);
            WORK.neighbor[i - 1] = *prime_word(prime_addresses[i]);
        }
    }
    WORK.seeded = 1;
    *cpu_backing = CPU_WORD;
    src[-1] = src[LENGTH / 4] = GUARD;

    for (unsigned i = 0; i < LENGTH / 4; ++i)
        src[i] = pattern(i);
    if (PACKET.magic == ROW_MAGIC)
        for (unsigned i = 1; i < PRIME_LOCATIONS; ++i)
            *prime_word(prime_addresses[i]) = pattern(0);
    dma_barrier();
}

static uint32_t rsp_jump(unsigned address)
{
    return 0x08000000u | (address >> 2);
}

static unsigned preceding(unsigned schedule)
{
    switch (schedule) {
    case SINGLE: return 0;
    case BEFORE_4: return 4;
    case BEFORE_6: return 6;
    default: return 5;
    }
}

static bool prepare(const struct row *r)
{
    if (accu_refresh_devices_busy() || !parked() || (*mi_interrupt & (MI_SP | MI_DP)))
        return false;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *pc = PCR_RSP_START;
    sp[0] = PCR_LOCAL;
    sp[1] = SOURCE;
    dmem[(PCR_RSP_SAVED + 16) / 4] = SOURCE;
    dmem[PCR_RSP_POLL_COUNT / 4] = GUARD;

    for (unsigned i = 0; i < 3; ++i)
        dmem[SBT_RSP_RESULT / 4 + i] = GUARD;
    volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    local[-1] = local[LENGTH / 4] = GUARD;
    for (unsigned i = 0; i < LENGTH / 4; ++i)
        local[i] = OLD;

    volatile uint32_t *const offer = imem + RSP_PC(sbt_offer) / 4;
    volatile uint32_t *const tap = imem + RSP_PC(sbt_tap) / 4;
    imem[RSP_PC(sbt_length) / 4] = (*sbt_length & 0xffff0000u) | (r->length ? r->length - 1 : 7);
    offer[0] = r->length ? *sbt_offer : 0;
    if (r->observer == ANCHOR) {
        offer[1] = sbt_offer[1];
        offer[2] = sbt_offer[2];
    } else {
        /* RSP Programmer's Guide pp. 88 and 96 cover COP0 $6 and DMA.
         * The jump and its delay slot take the first two slots after the
         * offer. The runway keeps the final sample address fixed. */
        offer[1] = rsp_jump(RSP_PC(sbt_tap) - 4 * (r->cut - 3));
        offer[2] = 0x34040010u;  /* ori $4,$zero,SET_INTR in the jump delay slot. */
        for (int i = -10; i < 0; ++i)
            tap[i] = 0;
        const unsigned gap = preceding(r->schedule);
        if (gap)
            tap[-(int)gap] = 0x40013000u;
        if (r->schedule == TWICE)
            tap[-10] = 0x40023000u;
        /* Both branch paths reach the same next instruction after the
         * delay slot. READY substitutes an always-ready operand. */
        if (r->schedule == DEPENDENT || r->schedule == READY)
            tap[-4] = r->schedule == DEPENDENT ? 0x10200001u : 0x10000001u;
        tap[0] = r->observer == BUSY ? 0x40033000u : 0x8c030000u | (PCR_LOCAL + r->length - 4);
        if (r->observer == TAIL && !r->length)
            tap[0] = 0x8c030000u | (PCR_LOCAL + LENGTH - 4);
    }
    dma_barrier();
    return true;
}

static bool payload(struct row *r)
{
    const volatile uint32_t *const local = dmem + PCR_LOCAL / 4;
    bool good = src[-1] == GUARD && src[LENGTH / 4] == GUARD &&
                local[-1] == GUARD && local[LENGTH / 4] == GUARD && *cpu_backing == CPU_WORD;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < LENGTH / 4; ++i) {
        const uint32_t word = local[i];
        good &= src[i] == pattern(i) && word == (i < r->length / 4 ? pattern(i) : OLD);
        hash = (hash ^ word) * 16777619u;
    }

    if (PACKET.magic == ROW_MAGIC)
        for (unsigned i = 1; i < PRIME_LOCATIONS; ++i)
            good &= *prime_word(prime_addresses[i]) == pattern(0);
    r->hash = hash;
    return good;
}

static void measure(struct row *r, struct prime_trace *prime)
{
    if (!prepare(r)) {
        r->failed = BAD_SETUP;
        return;
    }
    WORK.clock = (struct clock_trace){0};
    if (prime) {
        const uint32_t *const instructions = prime->operation == PRIME_WRITE ? sbt_store_prime : sbt_row_prime;
        accu_install_code(CODE + 4 * (sbt_row_prime - sbt_row_cpu), instructions, 8);
        WORK.prime = (struct span){0};
    }
    r->refresh_before = ri[4];
    r->beam_before = vi[4];
    r->sampler = ((unsigned (*)(struct clock_trace *, void *, volatile uint32_t *, uint32_t))(uintptr_t)CODE)(
        &WORK.clock, CODE, prime ? prime_word(prime->address) : src, pattern(0));
    r->clock = WORK.clock;

    if (prime)
        prime->stamp = WORK.prime;
    if (r->sampler) {
        r->failed = r->sampler == 2 ? BAD_EDGE : BAD_TIMEOUT;
        return;
    }
    r->refresh_after = ri[4];
    r->beam_after = vi[4];
    r->pending = *mi_interrupt;
    r->status = sp[4];
    r->pc = *pc;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd = sp[2];
    r->polls = dmem[PCR_RSP_POLL_COUNT / 4];
    r->first = preceding(r->schedule) ? dmem[SBT_RSP_RESULT / 4] : UINT32_MAX;
    r->second = r->schedule == TWICE ? dmem[SBT_RSP_RESULT / 4 + 1] : UINT32_MAX;
    r->sample = dmem[SBT_RSP_RESULT / 4 + 2];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;

    const struct clock_trace *const c = &r->clock;
    if (!(r->refresh_after & r->refresh_before & RI_ENABLE) || ((r->refresh_after ^ r->refresh_before) & ~RI_BANK) ||
        r->beam_before || r->beam_after || ri[5] != PACKET.latency_before || !parked() ||
        (r->pending & (MI_SP | MI_DP)) != MI_SP || (r->ack & (MI_SP | MI_DP)) ||
        (r->status & 15) != 3 || r->pc != RSP_PC(sbt_break) + 4)
        r->failed |= BAD_STATE;
    if (r->length && (r->mem != PCR_LOCAL + r->length || r->dram != SOURCE + r->length || (r->rd & 0xfff) != 0xff8))
        r->failed |= BAD_STATE;
    if (!payload(r) || c->cpu != CPU_WORD || c->prime != pattern(0))
        r->failed |= BAD_DATA;

    if ((c->bank_before & RI_BANK) || !(c->bank_after & RI_BANK) || c->edge.hi - c->edge.lo >= 128 ||
        c->release.lo - c->edge.hi - SBT_RELEASE_AGE >= 8 || c->release.hi - c->release.lo >= 64 ||
        !c->negative.hi || c->positive.hi - c->release.lo >= SBT_DONE_AGE)
        r->failed |= BAD_PHASE;
    if (prime && (prime->stamp.lo - c->edge.hi - SBT_PRIME_AGE >= 8 ||
                  prime->stamp.hi - prime->stamp.lo >= SBT_RELEASE_AGE ||
                  c->release.lo - prime->stamp.hi >= SBT_RELEASE_AGE))
        r->failed |= BAD_PHASE;
    if (r->observer != ANCHOR) {
        const unsigned word = (r->length ? r->length : LENGTH) / 4 - 1;

        if ((preceding(r->schedule) && r->first > 1) || (r->schedule == TWICE && r->second > 1) ||
            (r->observer == BUSY ? r->sample > 1 : r->sample != OLD && r->sample != pattern(word)) ||
            r->polls != GUARD)
            r->failed |= BAD_SAMPLE;
    }
}

static bool same_opening(const struct clock_trace *a, const struct clock_trace *b)
{
    return a->release.lo - a->edge.hi <= b->release.hi - b->edge.lo &&
           b->release.lo - b->edge.hi <= a->release.hi - a->edge.lo &&
           a->load.lo - a->release.hi <= b->load.lo - b->release.lo &&
           b->load.lo - b->release.hi <= a->load.lo - a->release.lo;
}

struct matched_visits { struct row *single, *one_prior, *train, *dependent, *ready; };
static const uint8_t matched_cuts[] = {21, 23, 26};

static void score_pair(const struct row *control, struct row *probe, int32_t marker_lo, int32_t marker_hi,
                       int32_t difference_lo, int32_t difference_hi)
{
    if (!control || !probe || !same_opening(&control->clock, &probe->clock)) {
        PACKET.flags |= BAD_PHASE;
        if (probe)
            probe->failed |= BAD_PHASE;
        return;
    }

    const int32_t alo = control->clock.negative.lo - control->clock.release.hi;
    const int32_t ahi = control->clock.positive.hi - control->clock.release.lo;
    const int32_t blo = probe->clock.negative.lo - probe->clock.release.hi;
    const int32_t bhi = probe->clock.positive.hi - probe->clock.release.lo;
    accu_timing_overlaps(alo, ahi, 69, 79);
    accu_timing_overlaps(blo, bhi, marker_lo, marker_hi);
    accu_timing_overlaps(blo - ahi, bhi - alo, difference_lo, difference_hi);
}

static void score(struct accu_result *result)
{
    /* Cold direct-SC64 calibration and supported Count apertures are
     * recorded in docs/qualification/rsp-dma.md under SBT1. */
    struct matched_visits pairs[sizeof matched_cuts][2][2] = {0};
    for (unsigned i = 0; i < PACKET.count; ++i) {
        struct row *const r = &PACKET.rows[i];
        const struct clock_trace *const c = &r->clock;
        const unsigned final = pattern((r->length ? r->length : LENGTH) / 4 - 1);
        if (r->observer == ANCHOR) {
            if (r->polls != (r->length ? 3u : 0u) || r->sample != GUARD)
                r->failed |= BAD_GRADE;
            accu_timing_overlaps(c->negative.lo - c->release.hi, c->positive.hi - c->release.lo,
                                 r->length ? 85 : 69, r->length ? 95 : 79);
        } else if (!r->length || r->cut == 64) {
            const uint32_t expected = r->observer == BUSY ? 0 : r->length ? final : OLD;
            if ((preceding(r->schedule) && r->first) || (r->schedule == TWICE && r->second) || r->sample != expected)
                r->failed |= BAD_GRADE;
        } else if (r->cut <= (r->length == LENGTH ? 18u : 13u)) {
            if ((preceding(r->schedule) && !r->first) || (r->schedule == TWICE && !r->second) ||
                r->sample != (r->observer == BUSY ? 1 : OLD))
                r->failed |= BAD_GRADE;
        } else if (r->length == LENGTH && r->cut >= 21 && r->cut <= 23) {
            const bool five_slot_history = r->schedule == BEFORE_5 || r->schedule == TWICE;
            const bool busy = r->cut == 21 && !five_slot_history;
            const bool visible = r->cut == 23 && five_slot_history;
            if ((preceding(r->schedule) && r->first != 1) || (r->schedule == TWICE && r->second != 1) ||
                r->sample != (r->observer == BUSY ? busy : visible ? final : OLD))
                r->failed |= BAD_GRADE;
        } else if (r->length == LENGTH && r->cut == 26) {
            if (r->sample != (r->observer == BUSY ? 0 : final) ||
                (r->schedule == BEFORE_4 && r->first != 0) ||
                ((r->schedule == BEFORE_5 || r->schedule == BEFORE_6 ||
                  r->schedule == DEPENDENT || r->schedule == READY) && r->first != 1) ||
                (r->schedule == TWICE && (r->second != 1 || r->first != 0)))
                r->failed |= BAD_GRADE;
        }

        if (r->length == LENGTH) {
            for (unsigned j = 0; j < sizeof matched_cuts; ++j) {
                if (r->cut != matched_cuts[j])
                    continue;
                struct matched_visits *const pair = &pairs[j][r->visit][r->observer];
                if (r->schedule == SINGLE)
                    pair->single = r;
                if (r->schedule == BEFORE_5)
                    pair->one_prior = r;
                if (r->schedule == TWICE)
                    pair->train = r;
                if (r->schedule == DEPENDENT)
                    pair->dependent = r;
                if (r->schedule == READY)
                    pair->ready = r;
            }
        }
        PACKET.flags |= r->failed;

        accu_timing_check(result, c->load.hi - c->load.lo, 2, 2);
    }
    for (unsigned j = 0; j < sizeof matched_cuts; ++j) {
        for (unsigned visit = 0; visit < 2; ++visit) {
            for (unsigned observer = BUSY; observer <= TAIL; ++observer) {
                const struct matched_visits *const pair = &pairs[j][visit][observer];
                score_pair(pair->single, pair->one_prior, 69, 79, -10, 10);
                if (matched_cuts[j] == 26) {
                    score_pair(pair->one_prior, pair->train, 75, 84, -4, 15);
                    score_pair(pair->ready, pair->dependent, 75, 84, -4, 15);
                } else {
                    score_pair(pair->single, pair->train, 69, 79, -10, 10);
                }
            }
        }
    }
}

static void append(unsigned length, unsigned cut, unsigned schedule, unsigned observer)
{
    PACKET.rows[PACKET.expected++] = (struct row){
        .length = length, .cut = cut, .schedule = schedule, .observer = observer,
    };
}

static void append_prime_group(unsigned length, unsigned cut, unsigned schedule, unsigned observer)
{
    for (unsigned i = 0; i < PRIMES; ++i)
        append(length, cut, schedule, observer);
}

static void reciprocate(void)
{
    const unsigned cells = PACKET.expected;
    for (unsigned i = 0; i < cells; ++i) {
        PACKET.rows[cells + i] = PACKET.rows[cells - 1 - i];
        PACKET.rows[cells + i].visit = 1;
    }
    PACKET.expected = 2 * cells;
}

static void plan_row_prime(void)
{
    append_prime_group(0, 0, SINGLE, ANCHOR);
    append_prime_group(64, 0, SINGLE, ANCHOR);
    append_prime_group(LENGTH, 0, SINGLE, ANCHOR);
    for (unsigned cut = 20; cut <= 30; ++cut)
        for (unsigned observer = BUSY; observer <= TAIL; ++observer)
            append_prime_group(LENGTH, cut, SINGLE, observer);
    for (unsigned i = 0; i < sizeof row_prefix_cuts; ++i)
        for (unsigned observer = BUSY; observer <= TAIL; ++observer)
            append_prime_group(LENGTH, row_prefix_cuts[i], BEFORE_5, observer);

    for (unsigned i = 0; i < sizeof row_short_cuts; ++i)
        for (unsigned observer = BUSY; observer <= TAIL; ++observer)
            append_prime_group(64, row_short_cuts[i], SINGLE, observer);
    reciprocate();

    for (unsigned i = 0; i < PACKET.expected; ++i) {
        const unsigned j = (i < PACKET.expected / 2 ? i : PACKET.expected - 1 - i) % PRIMES;
        PRIMES_RAW[i] = (struct prime_trace){
            .address = prime_addresses[j % PRIME_LOCATIONS], .operation = j / PRIME_LOCATIONS,
        };
    }
}

static bool same_prime_opening(const struct row *a, const struct prime_trace *x,
                               const struct row *b, const struct prime_trace *y)
{
    return same_opening(&a->clock, &b->clock) &&
           a->clock.release.lo - x->stamp.lo <= b->clock.release.hi - y->stamp.lo &&
           b->clock.release.lo - y->stamp.lo <= a->clock.release.hi - x->stamp.lo;
}

/* The reads in the polling train consume time themselves. Preserve the position
 * at which BUSY changed instead of treating the last read as the completion
 * instant. */
static void score_row_observation(struct accu_result *result, struct row *r, const struct prime_trace *prime)
{
    /* These cuts describe observed BUSY and DMEM publication separately.
       See RSP Programmer's Guide pp. 88, 96 and the SBQ1 calibration in
       docs/qualification/rsp-dma.md. */
    const bool source = prime->address == SOURCE;
    const bool neighbor_store = prime->address == SAME_REGION && prime->operation == PRIME_WRITE;
    const struct clock_trace *const c = &r->clock;
    const int32_t lo = c->negative.lo - c->release.hi;
    const int32_t hi = c->positive.hi - c->release.lo;
    if (r->observer == ANCHOR) {
        const unsigned polls = r->length ? source ? 3 : 4 : 0;
        const int32_t irq = r->length ? source ? 85 : 91 : 69;
        if (r->polls != polls || r->sample != GUARD)
            r->failed |= BAD_GRADE;

        accu_timing_overlaps(lo, hi, irq, irq + 10);
        return;
    }

    bool busy, visible;
    if (r->length == 64) {
        const unsigned settled = source ? 22 : 30;
        busy = r->cut < settled;
        visible = r->cut >= settled;
    } else if (r->schedule == BEFORE_5) {
        busy = r->cut < (source ? 21 : neighbor_store ? 27 : 26);
        visible = source && r->cut >= 23;
        if (r->first != 1)
            r->failed |= BAD_GRADE;
    } else {
        busy = r->cut < (source ? 22 : neighbor_store ? 29 : 27);
        visible = source ? r->cut >= 24 : !neighbor_store && r->cut >= 29;
    }

    const uint32_t expected = r->observer == BUSY ? busy : visible ? pattern(r->length / 4 - 1) : OLD;
    if (r->sample != expected)
        r->failed |= BAD_GRADE;
    accu_timing_overlaps(lo, hi, 69, 79);
}

static void score_row_prime(struct accu_result *result)
{
    for (unsigned i = 0; i < PACKET.count; ++i) {
        struct row *const r = &PACKET.rows[i];
        const struct clock_trace *const c = &r->clock;
        const unsigned forward = r->visit ? PACKET.count - 1 - i : i;
        const unsigned location = forward % PRIME_LOCATIONS;
        const unsigned reference = r->visit ? i + location : i - location;
        const struct prime_trace *const prime = &PRIMES_RAW[i];

        const bool write = prime->operation == PRIME_WRITE;
        if (!same_prime_opening(r, prime, &PACKET.rows[reference], &PRIMES_RAW[reference]))
            r->failed |= BAD_PHASE;
        accu_timing_check(result, c->load.hi - c->load.lo, 2, 2);
        accu_timing_overlaps(c->release.lo - prime->stamp.hi, c->release.hi - prime->stamp.hi,
                             write ? 91 : 72, write ? 98 : 80);
        score_row_observation(result, r, prime);
        PACKET.flags |= r->failed;
    }
}

static void plan(void)
{
    append(0, 0, SINGLE, ANCHOR);
    append(64, 0, SINGLE, ANCHOR);
    append(LENGTH, 0, SINGLE, ANCHOR);
    for (unsigned i = 0; i < sizeof cuts; ++i) {
        const unsigned cut = cuts[i];
        for (unsigned schedule = SINGLE; schedule <= (cut >= 13 ? TWICE : BEFORE_6); ++schedule)
            for (unsigned observer = BUSY; observer <= TAIL; ++observer)
                append(LENGTH, cut, schedule, observer);

        if ((cut >= 13 && cut <= 18) || cut == 24 || cut == 26)
            for (unsigned schedule = DEPENDENT; schedule <= READY; ++schedule)
                for (unsigned observer = BUSY; observer <= TAIL; ++observer)
                    append(LENGTH, cut, schedule, observer);
    }
    for (unsigned i = 0; i < sizeof short_cuts; ++i)
        for (unsigned schedule = SINGLE; schedule <= BEFORE_5; schedule += BEFORE_5)
            for (unsigned observer = BUSY; observer <= TAIL; ++observer)
                append(64, short_cuts[i], schedule, observer);

    for (unsigned i = 0; i < sizeof dry_cuts; ++i)
        for (unsigned observer = BUSY; observer <= TAIL; ++observer)
            append(0, dry_cuts[i], TWICE, observer);

    reciprocate();
}

static void capture(struct accu_result *result)
{
    PACKET.latency_after = ri[5];
    if (PACKET.latency_before != PACKET.latency_after ||
        (WORK.claimed && (*mask != WORK.mask || *pc != WORK.pc || vi[0] != WORK.vi_control ||
                          vi[9] != WORK.h_start || vi[10] != WORK.v_start)))
        PACKET.flags |= BAD_STATE;
    if (PACKET.flags && result->kind != ACCU_FAULT)
        accu_exact(result, PACKET.flags, 0);
    size_t size = offsetof(struct packet, rows) + PACKET.count * sizeof(struct row);

    const bool row_prime = PACKET.magic == ROW_MAGIC;
    if (row_prime) {
        const size_t extra = PACKET.count * sizeof(struct prime_trace);
        memmove((uint8_t *)&PACKET + size, PRIMES_RAW, extra);
        size += extra;
    }
    accu_probe_capture(row_prime ? ROW_ID : ID, &PACKET, size);
}

static void run_scope(struct accu_result *result, bool row_prime)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    PACKET = (struct packet){
        .magic = row_prime ? ROW_MAGIC : MAGIC, .version = 1, .stride = sizeof(struct row),
        .source = SOURCE, .demand = DEMAND, .dmem = PCR_LOCAL, .code = (uintptr_t)CODE,
        .release = CPU_PC(sbt_release), .load = CPU_PC(sbt_load), .offer = RSP_PC(sbt_offer),
        .tap = RSP_PC(sbt_tap), .marker = RSP_PC(sbt_marker), .drain = RSP_PC(sbt_break),
        .latency_before = ri[5],
    };
    accu_after_cleanup(capture);
    WORK.seeded = 0;
    WORK.claimed = 0;

    if (!(ri[4] & RI_ENABLE) || accu_refresh_devices_busy()) {
        PACKET.flags = BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    WORK.mask = *mask;
    WORK.pc = *pc;
    WORK.vi_control = vi[0];
    WORK.h_start = vi[9];
    WORK.v_start = vi[10];

    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    WORK.claimed = 1;
    accu_on_cleanup(restore);
    const uint32_t *const code = row_prime ? sbt_row_cpu : sbt_cpu;
    const uint32_t *const end = row_prime ? sbt_row_cpu_end : sbt_cpu_end;
    if (!accu_probe_quiet_ntsc_video() || 4 * (end - code) != SBT_CODE_BYTES ||
        RSP_PC(sbt_rsp_end) > 4096) {
        PACKET.flags = BAD_SETUP;
        return;
    }
    PACKET.vi_control = vi[0];
    PACKET.h_start = vi[9];
    PACKET.v_start = vi[10];
    *mask = 0x556;
    dpc[0] = COMMAND;
    dpc[1] = COMMAND;
    dma_barrier();

    const uint32_t start = TICKS_READ();
    while (!parked() && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    if (!parked() || PACKET.vi_control || PACKET.h_start) {
        PACKET.flags = BAD_SETUP;
        return;
    }
    seed();
    accu_install_code(CODE, code, SBT_CODE_BYTES);
    for (unsigned i = 0; i < sbt_rsp_end - sbt_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = sbt_rsp[i];
    imem[RSP_PC(sbt_return) / 4] = rsp_jump(RSP_PC(sbt_restore_rsp));

    if (row_prime)
        plan_row_prime();
    else
        plan();
    for (unsigned i = 0; i < PACKET.expected; ++i) {
        struct row *const r = &PACKET.rows[PACKET.count++];
        measure(r, row_prime ? &PRIMES_RAW[i] : NULL);
        PACKET.flags |= r->failed;
        if (r->failed & (BAD_SETUP | BAD_EDGE | BAD_TIMEOUT | BAD_STATE))
            break;
    }

    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags && PACKET.count == PACKET.expected) {
        if (row_prime)
            score_row_prime(result);
        else
            score(result);
        if (PACKET.flags)
            accu_exact(result, PACKET.flags, 0);
    }
}

static void run(struct accu_result *result) { run_scope(result, false); }
static void run_row_prime(struct accu_result *result) { run_scope(result, true); }

ACCU_TEST_TABLE(accu_sp_busy_train_tests) = {
    {ID, "sp.busy-poll-train", run, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {ROW_ID, "sp.busy-poll-row-prime", run_row_prime, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
