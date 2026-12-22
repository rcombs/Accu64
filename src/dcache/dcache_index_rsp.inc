#include "dcache_index_rsp_layout.h"

enum {
    INDEX_RSP_MAGIC = 0x44495231, INDEX_RSP_LINE = 192, INDEX_RSP_DELAY = 256,
    INDEX_RSP_DELAYS = 10, BAD_RSP_EDGE = 32, BAD_RSP_DATA = 64,
};
enum { INDEX_RSP_SHAM, INDEX_RSP_DMA, INDEX_RSP_CLOCK, INDEX_RSP_MODES };
#define INDEX_RSP_GUARD UINT32_C(0xd4315ec2)

static const struct rsp_selection { unsigned layout, dirty, last; } rsp_selections[] = {
    {LEADING, 1, 0}, {LEADING, 2, 0}, {LEADING, 2, 1},
    {LEADING, 16, 0}, {LEADING, 16, 1}, {SPACED, 16, 0}, {SPACED, 16, 1},
};
enum { INDEX_RSP_SELECTIONS = sizeof rsp_selections / sizeof rsp_selections[0] };
static const uint32_t rsp_delays[][INDEX_RSP_DELAYS] = {
    {0, 64, 72, 80, 84, 88, 92, 96, 112, 1400},
    {0, 88, 104, 116, 128, 140, 152, 164, 184, 1400},
    {0, 808, 848, 864, 880, 896, 912, 928, 960, 1400},
};

static volatile uint32_t *const index_dmem = (void *)0xa4000000;
static volatile uint32_t *const index_imem = (void *)0xa4001000;
static volatile uint32_t *const index_sp = (void *)0xa4040000;
static volatile uint32_t *const index_pc = (void *)0xa4080000;
static volatile const uint32_t *const index_mi = (void *)0xa4300008;

struct rsp_interval { uint32_t lo, hi; };
struct index_rsp_trace {
    struct trace cpu;
    struct rsp_interval release;
    uint32_t synced, post_lo, post_status, post_hi, halt;
};
struct index_rsp_trial {
    uint32_t sequence, failure, dirty, layout, index, delay, mode, source;
    struct index_rsp_trace trace;
    struct rsp_interval issue_signal, drain_signal, raw_sp, ack;
    struct devices before, after;
    uint32_t sp_mem, sp_dram, sp_len, mi_before, mi_raw, mi_acked;
    uint32_t rsp[7], copied[2], guard_errors;
};
struct index_rsp_report {
    uint32_t magic, version, ready, failed, tv, complete, base, screen_bus, local;
    uint32_t vi[VI_REGS];
    struct index_rsp_trial trials[VISITS][INDEX_RSP_SELECTIONS][INDEX_RSP_DELAYS][INDEX_RSP_MODES];
};
#define index_rsp_packet (*(struct index_rsp_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct index_rsp_trace) == INDEX_RSP_TRACE_BYTES &&
               offsetof(struct index_rsp_trace, release) == AT_RSP_RELEASE_LO &&
               offsetof(struct index_rsp_trace, halt) == AT_RSP_HALTED, "Indexed RSP assembly record");
_Static_assert(sizeof index_rsp_packet <= ACCU_probe_packet_BYTES &&
               sizeof(struct index_rsp_trial) == 276, "Indexed RSP wire layout");
_Static_assert(INDEX_RSP_RELEASE == (SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
               SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK), "SP release");

extern const uint32_t index_rsp_program[], index_rsp_offer[], index_rsp_program_end[];
extern unsigned accu_dcache_index_rsp_work(volatile uint32_t *, volatile struct trace *,
                                           volatile struct config *);

static void prepare_rsp_read(volatile struct index_rsp_trial *r)
{
    index_dmem[0] = r->source;
    index_dmem[1] = r->delay;
    for (unsigned i = 2; i < 9; ++i)
        index_dmem[i] = INDEX_RSP_GUARD;
    for (unsigned i = INDEX_RSP_LOCAL / 4 - 1; i <= INDEX_RSP_LOCAL / 4 + 2; ++i)
        index_dmem[i] = INDEX_RSP_GUARD;
    index_imem[index_rsp_offer - index_rsp_program] = r->mode == INDEX_RSP_SHAM ? 0 : *index_rsp_offer;
    *index_pc = 0;
    index_sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                  SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SSTEP;
    sync_bus();
}

static bool wait_index_rsp_edge(volatile struct trace *t)
{
    if (!wait_line(INDEX_RSP_LINE - 2))
        return false;
    uint32_t last = TICKS_READ();
    const uint32_t begin = last;
    for (;;) {
        const uint32_t before = TICKS_READ();
        const uint32_t line = vi[4];
        if ((line & 0x3fe) == INDEX_RSP_LINE) {
            t->edge_lo = last;
            t->edge_hi = TICKS_READ();
            t->previous_line = INDEX_RSP_LINE - 2;
            t->current_line = line;
            return true;
        }
        if (before - begin > TICKS_FROM_MS(4))
            return false;
        last = before;
    }
}

/* Clocking visits use the same RSP program under STATUS/MI polling.
 * These visits have no concurrent CACHE sweep. */
static bool clock_rsp_read(volatile struct index_rsp_trial *r)
{
    if (!wait_index_rsp_edge(&r->trace.cpu))
        return false;
    r->trace.release.lo = TICKS_READ();
    index_sp[4] = INDEX_RSP_RELEASE;
    sync_bus();
    r->trace.release.hi = TICKS_READ();
    uint32_t offer_clear = r->trace.release.lo, drain_clear = offer_clear, irq_clear = offer_clear;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t status = index_sp[4], mi = *index_mi;
        const uint32_t hi = TICKS_READ();
        if (!r->issue_signal.hi) {
            if (status & SP_STATUS_SIG0)
                r->issue_signal = (struct rsp_interval){offer_clear, hi};
            else
                offer_clear = lo;
        }
        if (!r->drain_signal.hi) {
            if (status & SP_STATUS_SIG1)
                r->drain_signal = (struct rsp_interval){drain_clear, hi};
            else
                drain_clear = lo;
        }
        if (!r->raw_sp.hi) {
            if (mi & 1)
                r->raw_sp = (struct rsp_interval){irq_clear, hi};
            else
                irq_clear = lo;
        }
        if (r->issue_signal.hi && r->drain_signal.hi && r->raw_sp.hi) {
            r->trace.halt = hi;
            return true;
        }
    } while (TICKS_READ() - r->trace.release.lo < 20000);
    return false;
}

static unsigned read_rsp_result(volatile struct index_rsp_trial *r, bool sweep)
{
    r->sp_mem = index_sp[0];
    r->sp_dram = index_sp[1];
    r->sp_len = index_sp[2];
    r->mi_raw = *index_mi;
    for (unsigned i = 0; i < 7; ++i)
        r->rsp[i] = index_dmem[2 + i];
    for (unsigned i = 0; i < 2; ++i)
        r->copied[i] = index_dmem[INDEX_RSP_LOCAL / 4 + i];
    r->guard_errors += (index_dmem[INDEX_RSP_LOCAL / 4 - 1] != INDEX_RSP_GUARD) +
                       (index_dmem[INDEX_RSP_LOCAL / 4 + 2] != INDEX_RSP_GUARD);
    r->ack.lo = TICKS_READ();
    index_sp[4] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->mi_acked = *index_mi;
    r->ack.hi = TICKS_READ();
    r->after = devices();
    const unsigned stopped = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_SIG0 | SP_STATUS_SIG1;
    if ((r->after.sp & stopped) != stopped || !(r->mi_raw & 1) || (r->mi_acked & 1) ||
        !quiet(r->after, BLANK) || r->rsp[0] > 1)
        return BAD_RSP_EDGE;
    if (r->mode == INDEX_RSP_SHAM)
        return r->copied[0] == INDEX_RSP_GUARD && r->copied[1] == INDEX_RSP_GUARD &&
               !r->guard_errors ? 0 : BAD_RSP_DATA;
    const uint32_t old = BACKING_TAG ^ r->index, newer = DIRTY_TAG ^ r->index;
    const bool cursor = r->rsp[4] == INDEX_RSP_LOCAL + 8 && r->sp_mem == r->rsp[4] &&
                        r->rsp[5] == r->source + 8 && r->sp_dram == r->rsp[5];
    return cursor && (r->copied[0] == old || (sweep && r->copied[0] == newer)) &&
           r->copied[1] == neighbor(0, r->index, 1) && !r->guard_errors ? 0 : BAD_RSP_DATA;
}

static bool setup_index_rsp(volatile struct index_rsp_trial *r, bool sweep)
{
    volatile struct bank *const backing = UncachedAddr(&bank_low);
    data_cache_hit_writeback_invalidate(bank_low.line, CACHE_BYTES);
    seed_bank(backing, 0);
    volatile uint32_t *const p = UncachedAddr(plan);
    for (unsigned i = 0; i < INDICES; ++i)
        p[i] = (uintptr_t)bank_low.line[i];
    for (unsigned i = 0; i < r->dirty; ++i)
        p[index_of(r->layout, r->dirty, i)] |= 1;
    if (!sweep)
        backing->line[r->index][0] = BACKING_TAG ^ r->index;
    volatile struct config *const c = UncachedAddr(&config);
    *c = (struct config){.base = (uintptr_t)bank_low.line, .read = (uintptr_t)backing->line[r->index],
                         .delay = INDEX_RSP_DELAY, .line = INDEX_RSP_LINE};
    prepare_rsp_read(r);
    r->before = devices();
    r->mi_before = *index_mi;
    return quiet(r->before, BLANK) && !(r->mi_before & 1);
}

static unsigned measure_index_rsp(volatile struct index_rsp_trial *r)
{
    const bool sweep = r->mode != INDEX_RSP_CLOCK;
    if (!setup_index_rsp(r, sweep))
        return BAD_DEVICE;
    volatile const struct bank *const backing = UncachedAddr(&bank_low);
    volatile uint32_t *const p = UncachedAddr(plan);
    volatile struct config *const c = UncachedAddr(&config);
    if (sweep) {
        if (accu_dcache_index_rsp_work(p, &r->trace.cpu, c))
            return BAD_PHASE;
        const volatile struct trace *const t = &r->trace.cpu;
        r->guard_errors = verify_bank(backing, 0, r->layout, r->dirty);
        if (t->pre_cache_errors || t->pre_back_errors || t->writeback_errors || t->invalid_errors ||
            t->read_value != (DIRTY_TAG ^ r->index))
            return BAD_DATA;
    } else if (!clock_rsp_read(r)) {
        return BAD_PHASE;
    }
    return read_rsp_result(r, sweep);
}

static void test_index_rsp(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&index_rsp_packet, 0, sizeof index_rsp_packet);
    data_cache_hit_writeback_invalidate(&index_rsp_packet, sizeof index_rsp_packet);
    volatile struct index_rsp_report *const p = UncachedAddr(&index_rsp_packet);
    p->magic = INDEX_RSP_MAGIC;
    p->version = 1;
    p->tv = get_tv_type();
    p->base = PhysicalAddr(bank_low.line);
    p->screen_bus = PhysicalAddr(screen);
    p->local = INDEX_RSP_LOCAL;
    if (ai[AI_LEN] || (ai[AI_STATUS] & 0xc0000000u)) {
        p->failed = BAD_DEVICE;
    } else if (configure_video(p->vi, BLANK)) {
        for (unsigned i = 0; i < index_rsp_program_end - index_rsp_program; ++i)
            index_imem[i] = index_rsp_program[i];
        unsigned sequence = 0;
        for (unsigned visit = 0; visit < VISITS && !p->failed; ++visit)
            for (unsigned i = 0; i < INDEX_RSP_SELECTIONS && !p->failed; ++i)
                for (unsigned j = 0; j < INDEX_RSP_DELAYS && !p->failed; ++j)
                    for (unsigned k = 0; k < INDEX_RSP_MODES && !p->failed; ++k) {
                        const unsigned cell = visit ? INDEX_RSP_SELECTIONS - 1 - i : i;
                        const unsigned delay = visit ? INDEX_RSP_DELAYS - 1 - j : j;
                        const unsigned mode = visit ? INDEX_RSP_MODES - 1 - k : k;
                        const struct rsp_selection s = rsp_selections[cell];
                        volatile struct index_rsp_trial *const r = &p->trials[visit][cell][delay][mode];
                        r->sequence = ++sequence;
                        r->mode = mode;
                        r->dirty = s.dirty;
                        r->layout = s.layout;
                        r->index = index_of(s.layout, s.dirty, s.last ? s.dirty - 1 : 0);
                        r->delay = rsp_delays[r->index == 480 ? 2 : r->index == 15][delay];
                        r->source = p->base + r->index * LINE_BYTES;
                        r->failure = measure_index_rsp(r);
                        p->failed |= r->failure;
                        p->complete += !r->failure;
                    }
    } else {
        p->failed = BAD_VIDEO;
    }
    p->ready = 1;
    sync_bus();
    accu_probe_capture(PROBE_ID, &index_rsp_packet, sizeof index_rsp_packet);
    accu_exact(result, p->failed, 0);
}
