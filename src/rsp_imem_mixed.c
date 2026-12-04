#include "device_overlap.h"

#include <libdragon.h>

enum { SP_MEM, SP_DRAM, SP_RD_LEN, SP_WR_LEN, STATUS_WORD };
enum { MI_SP = 1, BUSY = SP_STATUS_DMA_BUSY, FULL = SP_STATUS_DMA_FULL, DMA = BUSY | FULL };
enum { STOPPED = SP_STATUS_HALTED | SP_STATUS_BROKE };
enum { FIRST, QUEUED, PRIMARY_IDLE, HALT, IRQ, SUCCESSOR, DRAIN, EDGES };
enum { DMEM_EARLY, DMEM_LATE, IMEM_EARLY, IMEM_LATE, ARMS };
enum { MARKER, BEFORE_STATUS, BEFORE_RD_LEN, BEFORE_WR_LEN, AFTER_STATUS, AFTER_RD_LEN, AFTER_WR_LEN, RSP_FIELDS };
enum { SETUP = 1, OFFER = 2, FIRST_DMA = 4, SECOND_DMA = 8, BREAK_ORDER = 16, DATA = 32 };

struct mixed_edge {
    uint32_t lo, hi, status, dram, mem, dram_after, rd_len, wr_len, status_after, mi, mi_after, pc;
};

struct mixed_run {
    struct mixed_edge edge[EDGES];
    uint32_t rsp[RSP_FIELDS], tags[6], failed, payload, ack, last_primary, beam, beam_final, before_status, before_mi;
};

static struct mixed_imem_geometry geometry
    __attribute__((section(".gnu.linkonce.b.accu64_imem_mixed_geometry")));
static struct mixed_run mixed_runs[OVERLAP_REPEATS][ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_mixed")));

static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const mi = (void *)0xa4300008;
static volatile uint32_t *const vi = (void *)0xa4400010;

static void edge(struct mixed_edge *e, uint32_t start, uint32_t lo, uint32_t status, uint32_t dram, uint32_t raw)
{
    e->lo = lo;
    e->status = status;
    e->dram = dram;
    e->mi = raw;
    e->mem = sp[SP_MEM];
    e->dram_after = sp[SP_DRAM];
    e->rd_len = sp[SP_RD_LEN];
    e->wr_len = sp[SP_WR_LEN];
    e->status_after = sp[STATUS_WORD];
    e->mi_after = *mi;
    e->pc = *pc;
    e->hi = TICKS_READ() - start;
}

static bool in_first(uint32_t dram)
{
    return dram - geometry.first < geometry.first_end - geometry.first;
}

static bool in_next(uint32_t dram)
{
    return dram - geometry.next < geometry.next_end - geometry.next;
}

static bool observe(struct mixed_run *r, uint32_t start)
{
    uint32_t lo = 0;
    do {
        const uint32_t status = sp[STATUS_WORD], dram = sp[SP_DRAM], raw = *mi;
        const uint32_t flags = status & DMA;
        const bool halted = (status & STOPPED) == STOPPED;
        const uint32_t now = TICKS_READ() - start;
        unsigned hit = 0;
        if (flags & BUSY && in_first(dram)) {
            r->last_primary = now;
            hit |= 1u << FIRST;
            if (flags & FULL)
                hit |= 1u << QUEUED;
        }
        if (!flags && dram == geometry.first_end)
            hit |= 1u << PRIMARY_IDLE;
        if (halted)
            hit |= 1u << HALT;
        if (raw & MI_SP)
            hit |= 1u << IRQ;
        if (flags == BUSY && in_next(dram))
            hit |= 1u << SUCCESSOR;
        if (halted && !flags)
            hit |= 1u << DRAIN;

        /* One checkpoint can witness several events. Keep its common bracket. */
        struct mixed_edge sample;
        bool captured = false;
        for (unsigned i = 0; i < EDGES && hit; ++i) {
            if (!(hit & (1u << i)) || r->edge[i].hi)
                continue;
            if (!captured)
                edge(&sample, start, lo, status, dram, raw);
            captured = true;
            r->edge[i] = sample;
        }
        if (hit & (1u << DRAIN))
            return true;
        lo = now;
    } while (lo < TICKS_FROM_MS(20));
    return false;
}

/* The two DRAM readings bound the sequential SP_MEM_ADDR read. */
static bool active_next(const struct mixed_edge *e, unsigned local)
{
    if (!e->hi || !in_next(e->dram) || !(e->status & BUSY) || (e->status & FULL))
        return false;
    const uint32_t before = e->dram - geometry.next, after = e->dram_after - geometry.next;
    if (after < before || after > geometry.next_end - geometry.next)
        return false;
    const unsigned lo = before / MIXED_STRIDE * 8 + before % MIXED_STRIDE;
    const unsigned hi = after / MIXED_STRIDE * 8 + after % MIXED_STRIDE;
    return (e->mem & 0x1007u) == (local & 0x1000u) &&
           ((e->mem - local - lo) & 0xfffu) <= hi - lo;
}

static bool primary_edge(const struct mixed_edge *e)
{
    if (!e->hi || !in_first(e->dram) || !(e->status & BUSY) || (e->mem & 0x1007u) != 0x1000)
        return false;
    const uint32_t before = e->dram - geometry.first, after = e->dram_after - geometry.first;
    if (after < before || after > geometry.first_end - geometry.first)
        return false;
    const unsigned lo = before / 0x1ff8 * 4096 + before % 0x1ff8;
    const unsigned hi = after / 0x1ff8 * 4096 + after % 0x1ff8;
    return ((e->mem - 0x13f0 - lo) & 0xfffu) <= hi - lo;
}

static void score(struct mixed_run *r, bool late, unsigned local)
{
    const struct mixed_edge *first = &r->edge[FIRST], *queued = &r->edge[QUEUED];
    const struct mixed_edge *halt = &r->edge[HALT], *irq = &r->edge[IRQ];
    const struct mixed_edge *next = &r->edge[SUCCESSOR], *drain = &r->edge[DRAIN];
    const unsigned before = r->rsp[BEFORE_STATUS] & DMA, after = r->rsp[AFTER_STATUS] & DMA;
    const uint32_t len_skip = 0xff800000, primary = 0xff800000, successor = 0x43000000;
    const uint32_t after_skip = late ? successor : primary;
    if (r->rsp[MARKER] != 0x2547 || before != (late ? 0 : BUSY) || after != (late ? BUSY : DMA) ||
        (r->rsp[BEFORE_RD_LEN] & len_skip) != primary || (r->rsp[BEFORE_WR_LEN] & len_skip) != primary ||
        (r->rsp[AFTER_RD_LEN] & len_skip) != after_skip || (r->rsp[AFTER_WR_LEN] & len_skip) != after_skip ||
        (late && (r->rsp[BEFORE_RD_LEN] != 0xff800ff8 || r->rsp[BEFORE_WR_LEN] != 0xff800ff8)))
        r->failed |= OFFER;
    if (!primary_edge(first) || (late ? queued->hi != 0 : !primary_edge(queued)) ||
        !r->last_primary)
        r->failed |= FIRST_DMA;
    if (!active_next(next, local) || !drain->hi || drain->lo < next->lo ||
        drain->dram_after != geometry.next_end ||
        drain->mem != ((local & 0x1000) | ((local + MIXED_ROWS * 8) & 0xfff)) ||
        drain->rd_len != 0x43000ff8 || drain->wr_len != 0x43000ff8)
        r->failed |= SECOND_DMA;
    if ((r->before_mi & MI_SP) || (r->before_status & (STOPPED | DMA)) != SP_STATUS_HALTED ||
        !halt->hi || !irq->hi || !(irq->mi & MI_SP) || (r->ack & MI_SP) || !(drain->mi & MI_SP) ||
        (halt->status & (STOPPED | SP_STATUS_INTERRUPT_ON_BREAK)) != (STOPPED | SP_STATUS_INTERRUPT_ON_BREAK))
        r->failed |= BREAK_ORDER;
    if (late) {
        /* The RSP sees BUSY in its continuation before executing BREAK.
         * A CPU bracket may first see the successor and BREAK together. */
        if (!in_next(halt->dram) || !in_next(irq->dram) || (halt->status & DMA) != BUSY)
            r->failed |= BREAK_ORDER;
    } else if (!in_first(halt->dram) || !in_first(irq->dram) || (halt->status & DMA) != DMA ||
               (next->status & STOPPED) != STOPPED || !(next->mi & MI_SP) ||
               halt->hi > next->lo || irq->hi > next->lo) {
        r->failed |= BREAK_ORDER;
    }
    if (r->payload)
        r->failed |= DATA;
}

static bool trial(struct mixed_run *r, unsigned arm)
{
    const bool late = arm == DMEM_LATE || arm == IMEM_LATE;
    const bool same_bank = arm == IMEM_EARLY || arm == IMEM_LATE;
    const unsigned local = same_bank ? MIXED_IMEM_LOCAL : MIXED_DMEM_LOCAL;
    accu_mixed_imem_stage(&geometry, late, same_bank);
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                    SP_WSTATUS_SET_INTR_BREAK;
    __asm__ volatile("sync" ::: "memory");
    r->beam = *vi;
    r->before_status = sp[STATUS_WORD];
    r->before_mi = *mi;
    const uint32_t start = TICKS_READ();
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_HALT;
    const bool complete = observe(r, start);
    r->beam_final = *vi;
    if (complete)
        r->payload = accu_mixed_imem_payload(same_bank, r->rsp, r->tags);
    else
        r->failed |= SETUP;
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_INTR;
    __asm__ volatile("sync" ::: "memory");
    r->ack = *mi;
    score(r, late, local);
    return complete;
}

void accu_rsp_imem_mixed(struct accu_result *result)
{
    geometry = (struct mixed_imem_geometry){0};
    memset(mixed_runs, 0, sizeof mixed_runs);
    if (!accu_overlap_sp_claim(result))
        return;
    if (!accu_mixed_imem_prepare(&geometry)) {
        accu_skip(result, 2);
        return;
    }
    uint32_t failed = 0;
    bool complete = true;
    for (unsigned n = 0; n < OVERLAP_REPEATS && complete; ++n)
        for (unsigned i = 0; i < ARMS && complete; ++i) {
            unsigned arm = (n + i) % ARMS;
            struct mixed_run *r = &mixed_runs[n][arm];
            complete = trial(r, arm);
            failed |= r->failed << (8 * arm);
        }
    data_cache_hit_writeback(&geometry, sizeof geometry);
    data_cache_hit_writeback(mixed_runs, sizeof mixed_runs);
    accu_exact(result, failed, 0);
}

void accu_rsp_imem_mixed_emit(struct text_chunk *chunk, overlap_text_line emit)
{
    const unsigned id = SP_IMEM_MIXED_ID;
    if (!geometry.first)
        return;
    emit(chunk, "ACCU64/1 IMEMMIXEDGEOM %u %06x %06x %06x %06x 13f0 fffffffe 43160000\n",
         id, geometry.first, geometry.first_end, geometry.next | 4, geometry.next_end);
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < ARMS; ++arm) {
            const struct mixed_run *r = &mixed_runs[n][arm];
            if (!r->edge[FIRST].hi && !r->edge[DRAIN].hi && !r->failed)
                continue;
            unsigned local = arm >= IMEM_EARLY ? MIXED_IMEM_LOCAL : MIXED_DMEM_LOCAL;
            emit(chunk, "ACCU64/1 IMEMMIXED %u %u %u %02x %04x %x %02x %u %03x %03x %03x %02x\n",
                 id, n, arm, r->failed, local | 5, r->payload, r->ack, r->last_primary, r->beam, r->beam_final,
                 r->before_status, r->before_mi);
            emit(chunk, "ACCU64/1 IMEMMIXEDRSP %u %u %u %08x %03x %08x %08x %03x %08x %08x\n",
                 id, n, arm, r->rsp[MARKER], r->rsp[BEFORE_STATUS], r->rsp[BEFORE_RD_LEN], r->rsp[BEFORE_WR_LEN],
                 r->rsp[AFTER_STATUS], r->rsp[AFTER_RD_LEN], r->rsp[AFTER_WR_LEN]);
            emit(chunk, "ACCU64/1 IMEMMIXEDDATA %u %u %u %08x %08x %08x %08x %08x %08x\n",
                 id, n, arm, r->tags[0], r->tags[1], r->tags[2], r->tags[3], r->tags[4], r->tags[5]);
            for (unsigned i = 0; i < EDGES; ++i) {
                const struct mixed_edge *e = &r->edge[i];
                if (e->hi)
                    emit(chunk, "ACCU64/1 IMEMMIXEDEDGE %u %u %u %u %u %u %03x %06x %04x %06x %08x %08x %03x %02x %02x %03x\n",
                         id, n, arm, i, e->lo, e->hi, e->status, e->dram, e->mem, e->dram_after,
                         e->rd_len, e->wr_len, e->status_after, e->mi, e->mi_after, e->pc);
            }
        }
}
