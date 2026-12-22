#include "contention/device_overlap.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "rsp_imem_mixed_brackets_layout.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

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
static struct mixed_imem_geometry mirror_geometry
    __attribute__((section(".gnu.linkonce.b.accu64_imem_mirror_geometry")));
struct mirror_start {
    uint32_t status, mi, pc, mem, dram, rd, wr, adjacent, mailbox[8], marker;
};
static struct mirror_start mirror_starts[OVERLAP_REPEATS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_mirror_starts")));
static struct mixed_run mirror_runs[OVERLAP_REPEATS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_mirror")));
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

static bool in_first(const struct mixed_imem_geometry *g, uint32_t dram)
{
    return dram - g->first < g->first_end - g->first;
}

static bool in_next(const struct mixed_imem_geometry *g, uint32_t dram)
{
    return dram - g->next < g->next_end - g->next;
}

static bool observe(const struct mixed_imem_geometry *g, struct mixed_run *r, uint32_t start)
{
    uint32_t lo = 0;
    do {
        const uint32_t status = sp[STATUS_WORD], dram = sp[SP_DRAM], raw = *mi;
        const uint32_t flags = status & DMA;
        const bool halted = (status & STOPPED) == STOPPED;
        const uint32_t now = TICKS_READ() - start;
        unsigned hit = 0;

        if (flags & BUSY && in_first(g, dram)) {
            r->last_primary = now;
            hit |= 1u << FIRST;
            if (flags & FULL)
                hit |= 1u << QUEUED;
        }
        if (!flags && dram == g->first_end)
            hit |= 1u << PRIMARY_IDLE;
        if (halted)
            hit |= 1u << HALT;

        if (raw & MI_SP)
            hit |= 1u << IRQ;
        if (flags == BUSY && in_next(g, dram))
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
static bool active_next(const struct mixed_imem_geometry *g, const struct mixed_edge *e, unsigned local)
{
    if (!e->hi || !in_next(g, e->dram) || !(e->status & BUSY) || (e->status & FULL))
        return false;
    const uint32_t before = e->dram - g->next, after = e->dram_after - g->next;
    if (after < before || after > g->next_end - g->next)
        return false;
    const unsigned lo = before / MIXED_STRIDE * 8 + before % MIXED_STRIDE;
    const unsigned hi = after / MIXED_STRIDE * 8 + after % MIXED_STRIDE;
    return (e->mem & 0x1007u) == (local & 0x1000u) &&
           ((e->mem - local - lo) & 0xfffu) <= hi - lo;
}

/* Locate the end of the first transfer before interpreting the queued one. The
 * same final cursor can hide a delay at the handoff. */
static bool primary_edge(const struct mixed_imem_geometry *g, const struct mixed_edge *e)
{
    if (!e->hi || !in_first(g, e->dram) || !(e->status & BUSY) || (e->mem & 0x1007u) != 0x1000)
        return false;
    const uint32_t before = e->dram - g->first, after = e->dram_after - g->first;
    if (after < before || after > g->first_end - g->first)
        return false;
    const unsigned lo = before / 0x1ff8 * 4096 + before % 0x1ff8;
    const unsigned hi = after / 0x1ff8 * 4096 + after % 0x1ff8;
    return ((e->mem - 0x13f0 - lo) & 0xfffu) <= hi - lo;
}

static inline bool valid_offer(const uint32_t rsp[RSP_FIELDS], bool late)
{
    const unsigned before = rsp[BEFORE_STATUS] & DMA, after = rsp[AFTER_STATUS] & DMA;
    const uint32_t len_skip = 0xff800000, primary = 0xff800000, successor = 0x43000000;
    const uint32_t after_skip = late ? successor : primary;
    return rsp[MARKER] == 0x2547 && before == (late ? 0 : BUSY) && after == (late ? BUSY : DMA) &&
           (rsp[BEFORE_RD_LEN] & len_skip) == primary && (rsp[BEFORE_WR_LEN] & len_skip) == primary &&
           (rsp[AFTER_RD_LEN] & len_skip) == after_skip && (rsp[AFTER_WR_LEN] & len_skip) == after_skip &&
           (!late || (rsp[BEFORE_RD_LEN] == 0xff800ff8 && rsp[BEFORE_WR_LEN] == 0xff800ff8));
}

static void score(const struct mixed_imem_geometry *g, struct mixed_run *r, bool late, unsigned local)
{
    const struct mixed_edge *first = &r->edge[FIRST], *queued = &r->edge[QUEUED];
    const struct mixed_edge *halt = &r->edge[HALT], *irq = &r->edge[IRQ];
    const struct mixed_edge *next = &r->edge[SUCCESSOR], *drain = &r->edge[DRAIN];
    if (!valid_offer(r->rsp, late))
        r->failed |= OFFER;

    if (!primary_edge(g, first) || (late ? queued->hi != 0 : !primary_edge(g, queued)) ||
        !r->last_primary)
        r->failed |= FIRST_DMA;
    if (!active_next(g, next, local) || !drain->hi || drain->lo < next->lo ||
        drain->dram_after != g->next_end ||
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
        if (!in_next(g, halt->dram) || !in_next(g, irq->dram) || (halt->status & DMA) != BUSY)
            r->failed |= BREAK_ORDER;
    } else if (!in_first(g, halt->dram) || !in_first(g, irq->dram) || (halt->status & DMA) != DMA ||
               (next->status & STOPPED) != STOPPED || !(next->mi & MI_SP) ||
               halt->hi > next->lo || irq->hi > next->lo) {
        r->failed |= BREAK_ORDER;
    }
    if (r->payload)
        r->failed |= DATA;
}

static bool trial(const struct mixed_imem_geometry *g, struct mixed_run *r, unsigned arm, struct mirror_start *initial)
{
    const bool late = arm == DMEM_LATE || arm == IMEM_LATE;
    const bool same_bank = arm == IMEM_EARLY || arm == IMEM_LATE;
    const unsigned local = initial ? MIXED_MIRROR_LOCAL : same_bank ? MIXED_IMEM_LOCAL : MIXED_DMEM_LOCAL;
    accu_mixed_imem_stage(g, late, local, false);
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                    SP_WSTATUS_SET_INTR_BREAK;
    __asm__ volatile("sync" ::: "memory");
    r->beam = *vi;
    r->before_status = sp[STATUS_WORD];
    r->before_mi = *mi;

    if (initial) {
        volatile const uint32_t *const dmem = (void *)0xa4000000;
        volatile const uint32_t *const imem = (void *)0xa4001000;
        *initial = (struct mirror_start){
            .status = r->before_status, .mi = r->before_mi, .pc = *pc,
            .mem = sp[SP_MEM], .dram = sp[SP_DRAM], .rd = sp[SP_RD_LEN], .wr = sp[SP_WR_LEN],
            .adjacent = imem[MIXED_MIRROR_PC / 4 + 7],
        };
        for (unsigned i = 0; i < 8; ++i)
            initial->mailbox[i] = dmem[3 + i];
    }

    const uint32_t start = TICKS_READ();
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_HALT;
    const bool complete = observe(g, r, start);
    r->beam_final = *vi;
    if (complete)
        r->payload = accu_mixed_imem_payload(local, r->rsp, r->tags);
    else
        r->failed |= SETUP;
    sp[STATUS_WORD] = SP_WSTATUS_CLEAR_INTR;
    __asm__ volatile("sync" ::: "memory");
    r->ack = *mi;
    score(g, r, late, local);

    if (initial) {
        if (initial->pc != MIXED_MIRROR_PC || initial->adjacent != 0x340c2547)
            r->failed |= SETUP;
        for (unsigned i = 0; i < 8; ++i)
            if (initial->mailbox[i] != UINT32_MAX)
                r->failed |= SETUP;
        if (complete) {
            initial->marker = *(volatile const uint32_t *)0xa4000028;
            if (initial->marker != 0x4268 || r->edge[HALT].pc != MIXED_MIRROR_PC + 33 * 4)
                r->failed |= DATA;
        }
    }
    return complete;
}

#include "rsp_imem_mixed_brackets.inc"

void accu_rsp_imem_mixed(struct accu_result *result)
{
    const bool scoped = accu_test_argument() != 0;
    if (scoped && get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (scoped)
        accu_probe_save_video();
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
            complete = trial(&geometry, r, arm, NULL);
            failed |= r->failed << (8 * arm);
        }

    data_cache_hit_writeback(&geometry, sizeof geometry);
    data_cache_hit_writeback(mixed_runs, sizeof mixed_runs);
    if (scoped && complete)
        mixed_brackets(result, &geometry, failed, SP_IMEM_MIXED_ID);
    else
        accu_exact(result, failed, 0);
}

void accu_rsp_imem_mixed_timing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    struct mixed_imem_geometry compact_geometry;
    if (!accu_overlap_sp_claim(result))
        return;
    if (!accu_mixed_imem_prepare(&compact_geometry)) {
        accu_skip(result, 2);
        return;
    }
    mixed_brackets(result, &compact_geometry, 0, SP_IMEM_MIXED_TIMING_ID);
}

void accu_rsp_imem_mirror(struct accu_result *result)
{
    mirror_geometry = (struct mixed_imem_geometry){0};
    memset(mirror_starts, 0, sizeof mirror_starts);
    memset(mirror_runs, 0, sizeof mirror_runs);
    if (!accu_overlap_sp_claim(result))
        return;
    if (!accu_mixed_imem_prepare(&mirror_geometry)) {
        accu_skip(result, 2);
        return;
    }

    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        const bool complete = trial(&mirror_geometry, &mirror_runs[n], IMEM_EARLY, &mirror_starts[n]);
        failed |= mirror_runs[n].failed;
        if (!complete)
            break;
    }
    data_cache_hit_writeback(&mirror_geometry, sizeof mirror_geometry);
    data_cache_hit_writeback(mirror_runs, sizeof mirror_runs);

    data_cache_hit_writeback(mirror_starts, sizeof mirror_starts);
    accu_exact(result, failed, 0);
}

void accu_rsp_imem_mixed_emit(unsigned id, struct text_chunk *chunk, overlap_text_line emit)
{
    const bool mirror = id == SP_IMEM_MIRROR_ID;
    const struct mixed_imem_geometry *g = mirror ? &mirror_geometry : &geometry;
    if (!g->first)
        return;
    emit(chunk, "ACCU64/1 IMEMMIXEDGEOM %u %06x %06x %06x %06x 13f0 fffffffe 43160000\n",
         id, g->first, g->first_end, g->next | (mirror ? 0 : 4), g->next_end);
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < (mirror ? 1 : ARMS); ++arm) {
            const struct mixed_run *r = mirror ? &mirror_runs[n] : &mixed_runs[n][arm];
            if (!r->edge[FIRST].hi && !r->edge[DRAIN].hi && !r->failed)
                continue;
            unsigned local = mirror ? MIXED_MIRROR_LOCAL : (arm >= IMEM_EARLY ? MIXED_IMEM_LOCAL : MIXED_DMEM_LOCAL) | 5;
            if (mirror) {
                const struct mirror_start *s = &mirror_starts[n];
                emit(chunk, "ACCU64/1 IMEMMIRRORINIT %u %u %03x %02x %03x %04x %06x %08x %08x %08x %08x\n",
                     id, n, s->status, s->mi, s->pc, s->mem, s->dram, s->rd, s->wr, s->adjacent, s->marker);
                emit(chunk, "ACCU64/1 IMEMMIRRORSENT %u %u %08x %08x %08x %08x %08x %08x %08x %08x\n",
                     id, n, s->mailbox[0], s->mailbox[1], s->mailbox[2], s->mailbox[3],
                     s->mailbox[4], s->mailbox[5], s->mailbox[6], s->mailbox[7]);
            }
            emit(chunk, "ACCU64/1 IMEMMIXED %u %u %u %02x %04x %x %02x %u %03x %03x %03x %02x\n",
                 id, n, arm, r->failed, local, r->payload, r->ack, r->last_primary, r->beam, r->beam_final,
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
