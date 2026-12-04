#include "cpu_rsp_timing.h"
#include "device_overlap.h"
#include "dmem_bandwidth.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"

#include <inttypes.h>
#include <libdragon.h>

enum { QUIET, VI_ONLY, RDP_ONLY };
enum { PARKED_DMA, READ_DMA, READ_IDLE, ARMS, REPEATS = 4, PHASE = 192 };
static const uint32_t read_value = 0xb58327e1u;
static _Alignas(64) uint32_t read_words[1024] ACCU_FIXED_RDRAM(bandwidth_reads);
static volatile uint32_t *const bw_sp = (void *)0xa4040000;
static volatile uint32_t *const bw_vi = (void *)0xa4400000;
static volatile uint32_t *const bw_ai = (void *)0xa4500004;

struct bw_edge {
    uint32_t lo, hi, status, mem, dram_before, dram_after, vi, dpc, current, mi;
};

struct bw_sample {
    struct bw_edge before, after;
    uint32_t elapsed, loads, checksum, failed;
    int32_t bytes_lo, bytes_hi;
};

struct bw_trace {
    struct dmem_bw_geometry geometry;
    uint32_t count, vi_control, h_start, dp_end;
    struct bw_sample sample[REPEATS][ARMS];
};

static struct bw_trace bw_traces[3];
static uint32_t saved_vi[14];
static bool dp_owned, sp_owned, vi_owned, dp_pending;

extern uint32_t accu_cpu_rsp_uncached(volatile const uint32_t *, uint32_t *, uint32_t *);
extern uint32_t accu_cpu_rsp_parked(void);

static void restore(void)
{
    if (vi_owned)
        accu_vi_stop_scanout();
    if (sp_owned)
        accu_overlap_sp_restore();
    if (dp_owned) {
        if (dp_pending && !accu_rdp_wait_dp())
            dpc[DPC_STATUS] = 0x20;
        accu_rdp_restore();
    }
    if (vi_owned) {
        for (unsigned i = 1; i < 14; ++i)
            if (i != 4)
                bw_vi[i] = saved_vi[i];
        bw_vi[0] = saved_vi[0];
        dma_barrier();
    }
}

static bool setup_vi(const struct dmem_bw_video *v, bool visible)
{
    uint32_t mode[14] = {
        0x13016, v->scanout, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        visible ? 0x006c02ec : 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    for (unsigned i = 0; i < 14; ++i)
        saved_vi[i] = bw_vi[i];
    vi_owned = true;
    bw_vi[0] = 0;
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            bw_vi[i] = mode[i];
    if (visible)
        return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
    bw_vi[0] = mode[0];
    dma_barrier();
    return true;
}

static bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((bw_vi[4] & 0x3feu) == line)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(40));
    return false;
}

static struct bw_edge edge(uint32_t origin)
{
    struct bw_edge e;
    e.lo = TICKS_READ() - origin;
    e.vi = bw_vi[4];
    e.status = bw_sp[4];
    e.dram_before = bw_sp[1];
    e.mem = bw_sp[0];
    e.dram_after = bw_sp[1];
    e.dpc = dpc[DPC_STATUS];
    e.current = dpc[DPC_CURRENT];
    e.mi = *mi_interrupt;
    e.hi = TICKS_READ() - origin;
    return e;
}

static int32_t position(const struct dmem_bw_geometry *g, uint32_t cursor)
{
    if (cursor < g->source || cursor >= g->source + g->span || (cursor & 7))
        return -1;
    uint32_t offset = cursor - g->source;
    unsigned slot = offset % g->stride;
    return slot <= g->width ? (int32_t)(offset / g->stride * g->width + slot) : -1;
}

static bool cursor(const struct dmem_bw_geometry *g, const struct bw_edge *e,
                   int32_t *first, int32_t *last)
{
    *first = position(g, e->dram_before);
    *last = position(g, e->dram_after);
    return (e->status & 0xcu) == 4 && *first >= 0 && *last >= *first &&
           e->mem < g->width && ((e->mem - (uint32_t)*first) & (g->width - 1)) <= (uint32_t)(*last - *first);
}

static bool sample(struct bw_sample *s, const struct dmem_bw_geometry *g,
                   const struct dmem_bw_video *v, unsigned context, unsigned arm)
{
    const bool renders = context == RDP_ONLY;
    const bool running = arm != READ_IDLE;
    s->bytes_lo = s->bytes_hi = -1;
    accu_dmem_bw_reset();
    if (renders)
        accu_dmem_bw_dp_reset();
    if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
        s->failed = 1;
        return false;
    }
    if (renders) {
        dpc[DPC_START] = v->start;
        dma_barrier();
        dp_pending = true;
        dpc[DPC_END] = v->end;
        dma_barrier();
    }
    uint32_t origin = TICKS_READ();
    if (running)
        accu_dmem_bw_start();
    while ((uint32_t)(TICKS_READ() - origin) < 512) {}
    s->before = edge(origin);
    if (arm == PARKED_DMA)
        s->elapsed = accu_cpu_rsp_parked();
    else
        s->loads = accu_cpu_rsp_uncached(UncachedAddr(read_words), &s->elapsed, &s->checksum);
    s->after = edge(origin);

    if ((s->before.vi & 0x3feu) != PHASE ||
        (s->after.vi & 0x3feu) < PHASE + 4 || (s->after.vi & 0x3feu) > PHASE + 12)
        s->failed |= 1u << 1;
    if (s->elapsed < CPU_RSP_BEAM_BUDGET || s->elapsed > CPU_RSP_BEAM_BUDGET + 256 ||
        (arm != PARKED_DMA && (!s->loads || s->checksum != (s->loads & 1 ? read_value : 0))))
        s->failed |= 1u << 2;
    if (running) {
        int32_t start_lo, start_hi, end_lo, end_hi;
        if (cursor(g, &s->before, &start_lo, &start_hi) &&
            cursor(g, &s->after, &end_lo, &end_hi) && end_lo > start_hi) {
            s->bytes_lo = end_lo - start_hi;
            s->bytes_hi = end_hi - start_lo;
        } else {
            s->failed |= 1u << 3;
        }
    } else if ((s->before.status & 0xf) != 1 || (s->after.status & 0xf) != 1 ||
               s->before.dram_before != s->after.dram_after || s->before.mem != s->after.mem) {
        s->failed |= 1u << 4;
    }
    if (renders) {
        if (((s->before.mi | s->after.mi) & MI_DP) ||
            !(s->before.dpc & (DPC_BUSY | 0x20)) || !(s->after.dpc & (DPC_BUSY | 0x20)))
            s->failed |= 1u << 5;
    } else if (((s->before.dpc | s->after.dpc) & DPC_BUSY) ||
               ((s->before.mi | s->after.mi) & MI_DP)) {
        s->failed |= 1u << 5;
    }
    bool sp_done = accu_dmem_bw_finish(g, running);
    if (!sp_done)
        s->failed |= 1u << 6;
    if (renders) {
        if (!accu_rdp_wait_dp()) {
            s->failed |= 1u << 7;
            return false;
        }
        *mi_mode = 0x800;
        dma_barrier();
        dp_pending = false;
        if (dpc[DPC_CURRENT] != v->end || !accu_dmem_bw_dp_payload() || (*mi_interrupt & MI_DP))
            s->failed |= 1u << 7;
    }
    return sp_done;
}

static uint32_t timing_failures(const struct bw_trace *t, unsigned context)
{
    /* N64 paired bands in CPU loads and DMA bytes per window. */
    static const struct {
        int32_t cpu_lo, cpu_hi, dma_lo, dma_hi;
    } bands[] = {
        {-230, -208, -28500, -22000},
        {-200, -160, -27500, -20500},
        {-230, -205, -29000, -21500},
    };
    enum { BIAS = 1 << 20 };
    uint32_t cpu[REPEATS], dma[REPEATS];
    for (unsigned r = 0; r < REPEATS; ++r) {
        const struct bw_sample *s = t->sample[r];
        cpu[r] = BIAS + s[READ_DMA].loads - s[READ_IDLE].loads;
        dma[r] = BIAS + s[READ_DMA].bytes_lo + s[READ_DMA].bytes_hi -
                 s[PARKED_DMA].bytes_lo - s[PARKED_DMA].bytes_hi;
    }
    const int32_t cpu2 = accu_twice_median(cpu, REPEATS) - 2 * BIAS;
    const int32_t dma4 = accu_twice_median(dma, REPEATS) - 2 * BIAS;
    return ((uint32_t)(cpu2 < 2 * bands[context].cpu_lo || cpu2 > 2 * bands[context].cpu_hi) << 25) |
           ((uint32_t)(dma4 < 4 * bands[context].dma_lo || dma4 > 4 * bands[context].dma_hi) << 26);
}

static void bandwidth_case(struct accu_result *result, unsigned context)
{
    dp_owned = sp_owned = vi_owned = dp_pending = false;
    struct bw_trace *t = &bw_traces[context];
    *t = (struct bw_trace){0};
    if (*bw_ai || (bw_ai[2] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    dp_owned = true;
    accu_on_cleanup(restore);
    if (!accu_overlap_sp_claim(result))
        return;
    sp_owned = true;
    accu_on_cleanup(restore);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if (!accu_dmem_bw_prepare(&t->geometry)) {
        accu_exact(result, 1, 0);
        return;
    }

    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, context == VI_ONLY, context == RDP_ONLY);
    for (unsigned i = 0; i < sizeof read_words / sizeof *read_words; ++i)
        read_words[i] = read_value;
    data_cache_hit_writeback_invalidate(read_words, sizeof read_words);
    if (!setup_vi(&v, context == VI_ONLY) || !wait_line(2) || !wait_line(0) ||
        !wait_line(2) || !wait_line(0)) {
        accu_exact(result, 1, 0);
        return;
    }
    t->vi_control = bw_vi[0];
    t->h_start = bw_vi[9];
    t->dp_end = v.end;

    uint32_t failed = 0;
    for (unsigned r = 0; r < REPEATS; ++r) {
        for (unsigned i = 0; i < ARMS; ++i) {
            unsigned arm = (i + r) % ARMS;
            struct bw_sample *s = &t->sample[r][arm];
            bool drained = sample(s, &t->geometry, &v, context, arm);
            t->count = r + 1;
            failed |= s->failed << (arm * 8);
            if (!drained) {
                accu_exact(result, failed, 0);
                return;
            }
        }
    }
    if (t->vi_control != 0x13016 || t->h_start != (context == VI_ONLY ? 0x006c02ec : 0))
        failed |= 1u << 24;
    if (!failed)
        failed = timing_failures(t, context);
    accu_exact(result, failed, 0);
}

static void bw_quiet(struct accu_result *r) { bandwidth_case(r, QUIET); }
static void bw_vi_only(struct accu_result *r) { bandwidth_case(r, VI_ONLY); }
static void bw_rdp_only(struct accu_result *r) { bandwidth_case(r, RDP_ONLY); }

void accu_dmem_bw_emit(unsigned id, struct text_chunk *chunk, dmem_bw_text_line emit)
{
    if (id < DMEM_BW_FIRST || id > DMEM_BW_LAST)
        return;
    const struct bw_trace *t = &bw_traces[id - DMEM_BW_FIRST];
    if (!t->count)
        return;
    const struct dmem_bw_geometry *g = &t->geometry;
    emit(chunk, "ACCU64/1 DMEMBW %u %06" PRIx32 " %" PRIu32 " %" PRIu32 " %" PRIu32
                " %" PRIu32 " %08" PRIx32 " %08" PRIx32 " %06" PRIx32 "\n",
         id, g->source, g->span, g->width, g->stride, g->rows, t->vi_control, t->h_start, t->dp_end);
    for (unsigned r = 0; r < t->count; ++r) {
        for (unsigned arm = 0; arm < ARMS; ++arm) {
            const struct bw_sample *s = &t->sample[r][arm];
            if (!s->elapsed && !s->failed)
                continue;
            emit(chunk, "ACCU64/1 DMEMBWROW %u %u %u %" PRIu32 " %" PRIu32 " %08" PRIx32
                        " %+" PRId32 " %+" PRId32 " %02" PRIx32 "\n",
                 id, r, arm, s->elapsed, s->loads, s->checksum, s->bytes_lo, s->bytes_hi, s->failed);
            for (unsigned i = 0; i < 2; ++i) {
                const struct bw_edge *e = i ? &s->after : &s->before;
                emit(chunk, "ACCU64/1 DMEMBWEDGE %u %u %u %u %" PRIu32 " %" PRIu32
                            " %03" PRIx32 " %04" PRIx32 " %06" PRIx32 " %06" PRIx32
                            " %" PRIu32 " %03" PRIx32 " %06" PRIx32 " %02" PRIx32 "\n",
                     id, r, arm, i, e->lo, e->hi, e->status, e->mem,
                     e->dram_before, e->dram_after, e->vi, e->dpc, e->current, e->mi);
            }
        }
        const struct bw_sample *s = t->sample[r];
        if (s[READ_DMA].elapsed && s[READ_IDLE].elapsed)
            emit(chunk, "ACCU64/1 DMEMBWDELTA %u %u %+" PRId32 " %+" PRId32 "\n",
                 id, r, (int32_t)s[READ_DMA].loads - (int32_t)s[READ_IDLE].loads,
                 s[PARKED_DMA].bytes_lo >= 0 && s[READ_DMA].bytes_lo >= 0 ?
                 s[READ_DMA].bytes_lo + s[READ_DMA].bytes_hi -
                 s[PARKED_DMA].bytes_lo - s[PARKED_DMA].bytes_hi : INT32_MIN);
    }
}

const struct accu_test accu_dmem_bw_tests[] = {
    {DMEM_BW_FIRST, "rsp.dmem-bandwidth.quiet", bw_quiet},
    {DMEM_BW_FIRST + 1, "rsp.dmem-bandwidth.vi", bw_vi_only},
    {DMEM_BW_LAST, "rsp.dmem-bandwidth.rdp", bw_rdp_only},
    {0},
};
