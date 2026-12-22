#include "test_policy.h"
#include "rdp_startup.h"
#include "contention/device_overlap.h"

#include <rdk.h>

enum { BEFORE, FIRST, NEW_START, END_0, CURRENT_0, END_1, CURRENT_1, END_2, CURRENT_2,
       RAW_SP, RAW_DP, EVENTS };
enum { SETUP = 1, START_STATE = 2, END_STAGES = 4, FETCH_STAGES = 8, DRAIN = 16,
       PAYLOAD = 32, DMA_CURSOR = 64, PRODUCER_TIMING = 128 };
enum { START_TIME_NO_DMA = 1u << 16, START_TIME_DMA = 1u << 17 };
enum { MI_SP = 1, FREEZE = 2, DMA_WORDS = RSP_STARTUP_BYTES / 4, REPEATS = 3, ARMS = 2 };
static const unsigned bytes[RSP_STARTUP_OFFERS] = {8, 48, 144};

struct startup_sample {
    uint32_t lo, hi, start, end, current, status, mi;
};

struct startup_event {
    struct startup_sample sample;
    uint32_t previous;
};

struct startup_run {
    struct startup_event event[EVENTS];
    uint32_t release_lo, release_hi, failed, sp_status, pc, mem, dram, sum, mismatches, after_ack;
    uint32_t start_read_hi;
};

struct startup_buffers {
    _Alignas(64) uint32_t source[DMA_WORDS];
    _Alignas(16) uint32_t old[2], list[144 / 4];
    struct startup_run trial[REPEATS][ARMS];
};

/* Use the reserved gap between the contention SP and AI working buffers. */
static struct startup_buffers gfx_startup __attribute__((section(".gnu.linkonce.b.accu64_gfx_startup")));
static unsigned trial_count;
static bool inflight;
static uint32_t saved_sr;
static volatile uint32_t *const rsp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const rsp_pc = (void *)0xa4080000;

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void cleanup(void)
{
    accu_overlap_sp_restore();
    if (inflight) {
        dpc[DPC_STATUS] = 0x20; /* Flush a still-owned test range. */
        dma_barrier();
    }
    accu_rdp_restore();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_sr) : "memory");
}

static bool prime(void)
{
    const uint32_t prior = bus(gfx_startup.old);
    dpc[DPC_START] = prior;
    dma_barrier();
    dpc[DPC_END] = prior + sizeof gfx_startup.old;
    dma_barrier();
    inflight = true;
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    dma_barrier();
    inflight = false;
    return true;
}

static uint32_t initial_data(unsigned word, bool dma)
{
    const bool operand = word < 2 * RSP_STARTUP_OFFERS && !(word & 1);
    return !dma && operand ? gfx_startup.source[word] : ~gfx_startup.source[word];
}

static void stage(bool dma, const uint32_t *ends)
{
    volatile uint32_t *const local = dmem + RSP_STARTUP_DATA / 4;
    for (unsigned i = 0; i < DMA_WORDS; ++i)
        local[i] = initial_data(i, dma);
    local[-1] = 0x34ad7385;
    local[DMA_WORDS] = 0x8d73a39c;
    dmem[0xfc0 / 4] = 1;
    volatile uint32_t *const input = dmem + RSP_STARTUP_INPUT / 4;
    input[0] = bus(gfx_startup.list);
    input[1] = bus(gfx_startup.source);
    for (unsigned i = 0; i < RSP_STARTUP_OFFERS; ++i)
        input[2 + i] = ends[i];
    dmem[RSP_STARTUP_SUM / 4] = 0;
    const unsigned slot = RSP_STARTUP_IMEM / 4 + (accu_rsp_startup_dma - accu_rsp_startup_code);
    imem[slot] = dma ? *accu_rsp_startup_dma : 0;
    *rsp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static struct startup_sample sample(uint32_t origin)
{
    struct startup_sample s;
    s.lo = TICKS_READ() - origin;
    s.start = dpc[DPC_START];
    s.end = dpc[DPC_END];
    s.current = dpc[DPC_CURRENT];
    s.status = dpc[DPC_STATUS];
    s.mi = *mi_interrupt;
    s.hi = TICKS_READ() - origin;
    return s;
}

static void record(struct startup_event *e, const struct startup_sample *s, uint32_t previous)
{
    if (!e->sample.hi)
        *e = (struct startup_event){*s, previous};
}

static bool observe(struct startup_run *r, uint32_t origin, const uint32_t *ends)
{
    struct startup_event *const event = r->event;
    const uint32_t base = bus(gfx_startup.list);
    const uint32_t limit = TICKS_FROM_MS(6);
    uint32_t previous = r->release_lo;
    struct startup_sample s = sample(origin);
    record(&event[FIRST], &s, previous);
    if (s.start == base) {
        r->start_read_hi = s.hi;
    } else {
        /* Isolate the first START edge from the trailing reads in the
         * joint tuple. Both arms use this same START-only poll. */
        previous = s.lo;
        for (;;) {
            const uint32_t lo = TICKS_READ() - origin;
            if (dpc[DPC_START] == base) {
                r->start_read_hi = TICKS_READ() - origin;
                s = sample(origin);
                break;
            }
            previous = lo;
            if (previous >= limit)
                return false;
        }
    }
    record(&event[NEW_START], &s, previous);
    do {
        for (unsigned i = 0; i < RSP_STARTUP_OFFERS; ++i) {
            if (s.end >= ends[i])
                record(&event[END_0 + 2 * i], &s, previous);
            if (s.current >= ends[i])
                record(&event[CURRENT_0 + 2 * i], &s, previous);
        }
        if (s.mi & MI_SP)
            record(&event[RAW_SP], &s, previous);
        if (s.mi & MI_DP)
            record(&event[RAW_DP], &s, previous);
        if (event[RAW_SP].sample.hi && event[RAW_DP].sample.hi && event[CURRENT_2].sample.hi)
            return true;
        previous = s.lo;
        s = sample(origin);
    } while (previous < limit);
    return false;
}

static void check_producer_time(struct startup_run *r)
{
    /* Wide Count bands around the independent hardware startup and
     * offer apertures. Fetch timing is recorded separately. */
    const struct startup_event *const e = r->event;
    const int32_t startup_lo = (int32_t)(e[NEW_START].previous - r->release_hi);
    const int32_t startup_hi = (int32_t)(r->start_read_hi - r->release_lo);
    if ((!accu_timing_at_least(startup_lo, 1280) || !accu_timing_at_most(startup_hi, 2048)))
        r->failed |= PRODUCER_TIMING;
    uint32_t lower = e[NEW_START].previous, upper = r->start_read_hi;
    for (unsigned i = 0; i < RSP_STARTUP_OFFERS; ++i) {
        const struct startup_event *const offer = &e[END_0 + 2 * i];
        const int32_t lo = (int32_t)(offer->previous - upper);
        const int32_t hi = (int32_t)(offer->sample.hi - lower);
        /* Joint reads can widen the aperture as the CPU poll's cache
         * placement changes. Reject a gap disjoint from the band. */
        if ((!accu_timing_at_least(hi, 300) || !accu_timing_at_most(lo, 1152)))
            r->failed |= PRODUCER_TIMING;
        lower = offer->previous;
        upper = offer->sample.hi;
    }
}

static void check_data(struct startup_run *r, bool dma)
{
    volatile const uint32_t *const local = dmem + RSP_STARTUP_DATA / 4;
    uint32_t sum = 0;
    for (unsigned i = 0; i < RSP_STARTUP_OFFERS; ++i)
        sum += RSP_STARTUP_WORK * gfx_startup.source[2 * i];
    r->sum = dmem[RSP_STARTUP_SUM / 4];
    r->mismatches = (local[-1] != 0x34ad7385) + (local[DMA_WORDS] != 0x8d73a39c);
    for (unsigned i = 0; i < DMA_WORDS; ++i) {
        const uint32_t expected = dma ? gfx_startup.source[i] : initial_data(i, false);
        r->mismatches += local[i] != expected;
    }
    if (r->sum != sum || r->mismatches)
        r->failed |= PAYLOAD;
    if (dma && (r->mem != RSP_STARTUP_DATA + RSP_STARTUP_BYTES ||
                r->dram != bus(gfx_startup.source) + RSP_STARTUP_BYTES))
        r->failed |= DMA_CURSOR;
}

static bool measure(struct startup_run *r, bool dma)
{
    uint32_t ends[RSP_STARTUP_OFFERS];
    const uint32_t base = bus(gfx_startup.list), old = bus(gfx_startup.old);
    const uint32_t old_end = old + sizeof gfx_startup.old;
    for (unsigned i = 0; i < RSP_STARTUP_OFFERS; ++i)
        ends[i] = base + bytes[i];
    const uint32_t terminal = ends[RSP_STARTUP_OFFERS - 1];
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }
    stage(dma, ends);
    const uint32_t origin = TICKS_READ();
    r->event[BEFORE].sample = sample(origin);
    r->release_lo = TICKS_READ() - origin;
    inflight = true;
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    r->release_hi = TICKS_READ() - origin;
    if (!observe(r, origin, ends)) {
        r->failed = DRAIN;
        return false;
    }
    const struct startup_sample last = sample(origin);
    r->sp_status = *sp_status;
    r->pc = *rsp_pc;
    r->mem = rsp[0];
    r->dram = rsp[1];
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    *mi_mode = 0x800;
    dma_barrier();
    r->after_ack = *mi_interrupt;
    inflight = false;

    const struct startup_event *const e = r->event;
    const struct startup_sample *const before = &e[BEFORE].sample, *const first = &e[FIRST].sample;
    const struct startup_sample *const start = &e[NEW_START].sample;
    if (before->start != old || before->end != old_end || before->current != old_end ||
        (before->status & (DPC_BUSY | FREEZE)) || (before->mi & (MI_SP | MI_DP)))
        r->failed |= SETUP;
    if (first->start != old || !start->hi || start->end != old_end || start->current != old_end ||
        !(start->status & START_VALID) || (start->mi & (MI_DP | MI_SP)))
        r->failed |= START_STATE;
    for (unsigned i = 0; i < RSP_STARTUP_OFFERS; ++i) {
        const struct startup_sample *const offer = &e[END_0 + 2 * i].sample;
        const struct startup_sample *const fetch = &e[CURRENT_0 + 2 * i].sample;
        if (offer->end != ends[i])
            r->failed |= END_STAGES;
        if (fetch->current != ends[i])
            r->failed |= FETCH_STAGES;
    }
    const uint32_t halt = RSP_STARTUP_IMEM + (accu_rsp_startup_end - accu_rsp_startup_code - 1) * 4;
    if (last.end != terminal || last.current != terminal ||
        (last.status & (DPC_BUSY | FREEZE)) || (r->after_ack & (MI_SP | MI_DP)) ||
        (r->sp_status & 0x4fu) != 0x43 || r->pc != halt)
        r->failed |= DRAIN;
    check_producer_time(r);
    check_data(r, dma);
    return true;
}

static uint32_t check_start_time(const struct startup_run *r, bool dma, int32_t *lo, int32_t *hi)
{
    /* Use the union of the observed START-only apertures, including the
     * 1658–1700 Count DMA aperture from a cold direct boot. */
    const int32_t band_lo = dma ? 1610 : 1536;
    const int32_t band_hi = dma ? 1700 : 1632;
    *lo = (int32_t)(r->event[NEW_START].previous - r->release_hi);
    *hi = (int32_t)(r->start_read_hi - r->release_lo);
    if (*hi < band_lo || *lo > band_hi)
        return dma ? START_TIME_DMA : START_TIME_NO_DMA;
    return 0;
}

static void startup_case(struct accu_result *result)
{
    trial_count = 0;
    volatile const uint32_t *const ai = (void *)0xa4500000;
    if (ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    if (!accu_overlap_sp_claim(result)) {
        accu_rdp_restore();
        return;
    }
    __asm__ volatile("mfc0 %0,$12" : "=r"(saved_sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(saved_sr & ~1u) : "memory");
    inflight = false;
    accu_on_cleanup(cleanup);
    if (!accu_rsp_startup_prepare()) {
        accu_exact(result, SETUP, 0);
        return;
    }
    for (unsigned i = 0; i < DMA_WORDS; ++i)
        gfx_startup.source[i] = 0xf00b15e9u ^ (0x173b1ce7u * i);
    gfx_startup.old[0] = 0xe9000000;
    gfx_startup.old[1] = 0;
    memset(gfx_startup.list, 0, sizeof gfx_startup.list);
    gfx_startup.list[0] = 0xe7000000; /* Opening PipeSync, then NoOps. */
    gfx_startup.list[sizeof gfx_startup.list / 4 - 2] = 0xe9000000;
    data_cache_hit_writeback(gfx_startup.source, sizeof gfx_startup.source);
    data_cache_hit_writeback(gfx_startup.old, sizeof gfx_startup.old);
    data_cache_hit_writeback(gfx_startup.list, sizeof gfx_startup.list);

    uint32_t failed = 0;
    for (unsigned i = 0; i < REPEATS * ARMS; ++i) {
        const bool dma = (i + i / ARMS) & 1;
        struct startup_run *const r = &gfx_startup.trial[i / ARMS][dma];
        *r = (struct startup_run){0};
        ++trial_count;
        const bool complete = measure(r, dma);
        failed |= r->failed << (8 * dma);
        if (!complete)
            break;
    }
    /* Score the narrow START timing after the final trial. The observer
     * and the producer trace use the same schedule in both arms. */
    for (unsigned i = 0; i < trial_count; ++i) {
        const bool dma = (i + i / ARMS) & 1;
        const struct startup_run *const r = &gfx_startup.trial[i / ARMS][dma];
        if (r->start_read_hi) {
            int32_t lo, hi;
            failed |= check_start_time(r, dma, &lo, &hi);
            accu_timing_overlaps(lo, hi, dma ? 1610 : 1536, dma ? 1700 : 1632);
        }
    }
    data_cache_hit_writeback(gfx_startup.trial, sizeof gfx_startup.trial);
    accu_exact_scored(result, failed, PRODUCER_TIMING | (PRODUCER_TIMING << 8) | (1u << 16) | (1u << 17));
}

void accu_rdp_startup_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_STARTUP_ID)
        return;
    for (unsigned i = 0; i < trial_count; ++i) {
        const unsigned dma = (i + i / ARMS) & 1;
        const struct startup_run *const r = &gfx_startup.trial[i / ARMS][dma];
        emit(chunk, "ACCU64/1 GFXSTART %u %u %u %u %u %x %03x %03x %04x %06x %08x %u %02x %u\n",
             id, i, dma, r->release_lo, r->release_hi, r->failed, r->sp_status, r->pc,
             r->mem, r->dram, r->sum, r->mismatches, r->after_ack, r->start_read_hi);
        for (unsigned j = 0; j < EVENTS; ++j) {
            const struct startup_event *const e = &r->event[j];
            const struct startup_sample *const s = &e->sample;
            if (s->hi)
                emit(chunk, "ACCU64/1 GFXSTARTSTATE %u %u %u %u %u %06x %06x %06x %03x %02x\n",
                     i, j, e->previous, s->lo, s->hi, s->start, s->end, s->current, s->status, s->mi);
        }
        if (r->start_read_hi) {
            int32_t lo, hi;
            const uint32_t failed = check_start_time(r, dma, &lo, &hi);
            emit(chunk, "ACCU64/1 GFXSTARTTIMING %u %d %d %x\n", i, lo, hi, failed);
        }
        if (i % ARMS == ARMS - 1) {
            const struct startup_run *const no_dma = &gfx_startup.trial[i / ARMS][0];
            const struct startup_run *const with_dma = &gfx_startup.trial[i / ARMS][1];
            const struct startup_event *const a = &no_dma->event[NEW_START], *const b = &with_dma->event[NEW_START];
            if (a->sample.hi && b->sample.hi)
                emit(chunk, "ACCU64/1 GFXSTARTDELTA %u %d %d\n", i / ARMS,
                     (int32_t)(b->previous - with_dma->release_hi - no_dma->start_read_hi + no_dma->release_lo),
                     (int32_t)(with_dma->start_read_hi - with_dma->release_lo - a->previous + no_dma->release_hi));
        }
    }
}

void accu_rdp_startup_default(struct accu_result *) __attribute__((alias("startup_case")));
void accu_rdp_startup_profile(struct accu_result *);

void accu_rdp_startup_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_1146[] = {
    {0x4, 0x4, 4, "Scope"},
};

static const struct accu_parameters parameters_1146 = {
    .ranges = ranges_1146,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1146 = {
    .parameters = &parameters_1146
};

ACCU_TEST_TABLE(accu_rdp_startup_tests) = {
    {RDP_STARTUP_ID, "rdp.rsp-graphics-startup", accu_rdp_startup_profile, .emit = accu_rdp_startup_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1146},
    {0},
};

void accu_rdp_startup_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_rdp_startup_emit(id, chunk, line);
}
