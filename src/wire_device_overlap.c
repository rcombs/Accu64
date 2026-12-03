#include "device_overlap.h"
#include "rdp_test.h"

#include <inttypes.h>
#include <libdragon.h>

enum {
    EVENT_DP, EVENT_SI, EVENT_SP, EVENT_COUNT,
    MI_SI = 2, MI_SP = 1,
    PHASE = 192, SI_DELAY = 1024, DP_WIDTH = 128, DP_HEIGHT = 48,
    FILL = 0x2d592d59, VI_CONTROL = 0x13016,
};
static const uint32_t pending_bits[] = {MI_DP, MI_SI, MI_SP};
static volatile uint32_t *const si_regs = (void *)0xa4800000;
static volatile uint32_t *const sp_regs = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500004;
static uint32_t draw[DP_WIDTH * DP_HEIGHT / 2] __attribute__((aligned(64)));
static uint32_t commands[12] __attribute__((aligned(16)));

struct overlap_event {
    uint32_t lo, hi, mi, after_ack;
};

struct overlap_sp_sample {
    uint32_t lo, hi, status, pc, dram_before, mem, dram_after;
};

struct overlap_trial {
    uint32_t beam, dpc_end, dpc_current, dpc_status, dpc_mi, completed_dpc;
    uint32_t trigger_lo, trigger_hi, si_status, si_guard;
    struct overlap_event events[EVENT_COUNT];
    struct overlap_sp_sample at_si, at_break;
    int32_t first_bytes;
    uint32_t reply[4], failed;
};

struct overlap_trace {
    struct overlap_sp_geometry geometry;
    unsigned connected, count;
    struct overlap_trial trials[OVERLAP_REPEATS][2];
};

static struct overlap_trace overlap;
static uint32_t saved_vi[14];
static bool owned_si, owned_dp, owned_sp, owned_vi, dp_inflight;

static uint32_t physical(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void restore_overlap(void)
{
    if (owned_vi)
        vi[0] = 0;
    if (owned_sp)
        accu_overlap_sp_restore();
    if (owned_dp) {
        if (dp_inflight && !accu_rdp_wait_dp()) {
            dpc[DPC_STATUS] = 0x20;
            dma_barrier();
        }
        accu_rdp_restore();
    }
    if (owned_si)
        accu_overlap_si_restore();
    if (owned_vi) {
        for (unsigned i = 1; i < 14; ++i)
            if (i != 4)
                vi[i] = saved_vi[i];
        vi[0] = saved_vi[0];
        dma_barrier();
    }
}

static void configure_vi(void)
{
    static const uint32_t mode[14] = {
        VI_CONTROL, 0, DP_WIDTH, 1023, 0, 0x03e52239, 0x20d, 0xc15,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    for (unsigned i = 0; i < 14; ++i)
        saved_vi[i] = vi[i];
    owned_vi = true;
    vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[1] = physical(draw);
    vi[0] = mode[0];
    dma_barrier();
}

static bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3feu) == line)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(40));
    return false;
}

static void submit_dp(void)
{
    uint32_t base = physical(commands);
    dpc[DPC_START] = base;
    dma_barrier();
    dp_inflight = true;
    dpc[DPC_END] = base + sizeof commands;
    dma_barrier();
}

static void ack_dp(void)
{
    *mi_mode = 0x800;
    dma_barrier();
    dp_inflight = false;
}

static struct overlap_sp_sample sample_sp(uint32_t start)
{
    struct overlap_sp_sample s;
    s.lo = TICKS_READ() - start;
    s.status = *sp_status;
    s.pc = *sp_pc;
    s.dram_before = sp_regs[1];
    s.mem = sp_regs[0];
    s.dram_after = sp_regs[1];
    s.hi = TICKS_READ() - start;
    return s;
}

static int32_t first_position(uint32_t cursor)
{
    if (cursor < overlap.geometry.first || cursor >= overlap.geometry.first_end || (cursor & 7))
        return -1;
    uint32_t offset = cursor - overlap.geometry.first;
    enum { STRIDE = OVERLAP_FIRST_WIDTH + OVERLAP_FIRST_SKIP };
    if (offset % STRIDE > OVERLAP_FIRST_WIDTH)
        return -1;
    return offset / STRIDE * OVERLAP_FIRST_WIDTH + offset % STRIDE;
}

static void poll_events(struct overlap_trial *t, bool outstanding, uint32_t start)
{
    uint32_t previous[EVENT_COUNT] = {0};
    do {
        uint32_t before = TICKS_READ() - start;
        uint32_t mi = *mi_interrupt;
        uint32_t after = TICKS_READ() - start;
        if ((mi & MI_SI) && !t->events[EVENT_SI].hi) {
            t->at_si = sample_sp(start);
            t->si_status = si_regs[6];
        }
        for (unsigned i = 0; i < EVENT_COUNT; ++i) {
            if (!(mi & pending_bits[i])) {
                previous[i] = before;
                continue;
            }
            struct overlap_event *event = &t->events[i];
            if (event->hi)
                continue;
            *event = (struct overlap_event){previous[i], after, mi, 0};
            switch (i) {
            case EVENT_DP:
                t->completed_dpc = dpc[DPC_CURRENT];
                ack_dp();
                break;
            case EVENT_SI:
                t->si_guard = accu_overlap_si_finish(overlap.connected, t->reply);
                break;
            case EVENT_SP:
                t->at_break = sample_sp(start);
                *sp_status = 8; /* ACK MI.SP, preserving HALT and BROKE. */
                dma_barrier();
                break;
            }
            event->after_ack = *mi_interrupt;
        }
        if (t->events[EVENT_SI].hi && t->events[EVENT_SP].hi &&
            (!outstanding || t->events[EVENT_DP].hi))
            return;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(20));
}

static void trial(struct overlap_trial *t, bool outstanding)
{
    const struct overlap_sp_geometry *g = &overlap.geometry;
    volatile uint32_t *const pixels = UncachedAddr(draw);
    const unsigned last = sizeof draw / sizeof *draw - 1;
    const uint32_t end = physical(commands) + sizeof commands;
    t->first_bytes = -1;
    if (!accu_overlap_si_stage()) {
        t->failed = 1;
        return;
    }
    accu_overlap_sp_reset();
    pixels[0] = pixels[last] = ~FILL;
    dma_barrier();
    if (!outstanding) {
        submit_dp();
        if (!accu_rdp_wait_dp()) {
            t->failed = 2;
            return;
        }
        ack_dp();
    }
    if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
        t->failed = 4;
        return;
    }
    if (outstanding)
        submit_dp();
    uint32_t start = TICKS_READ();
    accu_overlap_sp_launch();
    t->beam = vi[4];
    t->dpc_end = dpc[DPC_END];
    t->dpc_current = dpc[DPC_CURRENT];
    t->dpc_status = dpc[DPC_STATUS];
    t->dpc_mi = *mi_interrupt;
    while ((uint32_t)(TICKS_READ() - start) < SI_DELAY) {}
    t->trigger_lo = TICKS_READ() - start;
    si_regs[1] = 0x1fc007c0;
    dma_barrier();
    t->trigger_hi = TICKS_READ() - start;
    poll_events(t, outstanding, start);

    const struct overlap_event *dp = &t->events[EVENT_DP];
    const struct overlap_event *si = &t->events[EVENT_SI];
    const struct overlap_event *sp = &t->events[EVENT_SP];
    const struct overlap_sp_sample *s = &t->at_si;
    const struct overlap_sp_sample *last_sp = &t->at_break;
    bool old = (t->dpc_status & DPC_BUSY) && !(t->dpc_mi & MI_DP);
    if ((t->beam & 0x3feu) != PHASE || t->trigger_hi > SI_DELAY + 256)
        t->failed |= 1u << 3;
    if (old != outstanding || (!outstanding && t->dpc_current != end) ||
        (outstanding ? !dp->hi || dp->hi >= si->lo || t->completed_dpc != end : dp->hi != 0))
        t->failed |= 1u << 4;
    if (!si->hi || !sp->hi || si->hi >= sp->lo || (si->after_ack & MI_SI) ||
        (sp->after_ack & MI_SP) || (dp->after_ack & MI_DP))
        t->failed |= 1u << 5;
    if (t->si_guard || (t->si_status & 0x1003u) != 0x1000u)
        t->failed |= 1u << 6;
    int32_t first = first_position(s->dram_before);
    int32_t last_position = first_position(s->dram_after);
    if ((s->status & 0xfu) == 4 && first > 0 && last_position >= first)
        t->first_bytes = first;
    const uint32_t local_gap = (s->mem - (uint32_t)first) & (OVERLAP_FIRST_WIDTH - 1);
    if (t->first_bytes < 0 || s->mem >= OVERLAP_FIRST_WIDTH ||
        local_gap > (uint32_t)(last_position - first))
        t->failed |= 1u << 7;
    if ((last_sp->status & 0x30fu) != 3 || last_sp->pc != g->break_pc ||
        last_sp->dram_before != g->second_end || last_sp->dram_after != g->second_end ||
        last_sp->mem != OVERLAP_SECOND_DEST + OVERLAP_SECOND_ROWS * OVERLAP_SECOND_WIDTH)
        t->failed |= 1u << 8;
    if (sp->hi && !(last_sp->status & 0xcu) && !accu_overlap_sp_payload())
        t->failed |= 1u << 9;
    if (dpc[DPC_CURRENT] != end || pixels[0] != FILL || pixels[last] != FILL)
        t->failed |= 1u << 10;
}

static void overlap_case(struct accu_result *result)
{
    owned_si = owned_dp = owned_sp = owned_vi = dp_inflight = false;
    overlap = (struct overlap_trace){0};
    if (*ai || (ai[2] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_overlap_si_claim(result, &overlap.connected))
        return;
    owned_si = true;
    accu_on_cleanup(restore_overlap);
    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_overlap);
    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_overlap);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if (!accu_overlap_sp_prepare(&overlap.geometry)) {
        accu_exact(result, 1, 0);
        return;
    }
    configure_vi();
    const uint32_t list[] = {
        0xff100000u | (DP_WIDTH - 1), physical(draw),
        0xed000000u, (DP_WIDTH * 4 << 12) | (DP_HEIGHT * 4),
        0xef300000u, 0,
        0xf7000000u, FILL,
        0xf6000000u | ((DP_WIDTH - 1) << 14) | ((DP_HEIGHT - 1) << 2), 0,
        0xe9000000u, 0,
    };
    for (unsigned i = 0; i < sizeof list / sizeof *list; ++i)
        commands[i] = list[i];
    data_cache_hit_writeback(commands, sizeof commands);
    data_cache_hit_writeback_invalidate(draw, sizeof draw);

    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < OVERLAP_REPEATS; ++repeat) {
        for (unsigned i = 0; i < 2; ++i) {
            unsigned arm = i ^ (repeat & 1);
            struct overlap_trial *t = &overlap.trials[repeat][arm];
            trial(t, arm);
            overlap.count = repeat + 1;
            failed |= t->failed << (arm * 12);
            if (!t->events[EVENT_SP].hi || !t->events[EVENT_SI].hi || dp_inflight) {
                accu_exact(result, failed, 0);
                return;
            }
        }
    }
    accu_exact(result, failed, 0);
}

static void emit_sp(unsigned id, unsigned rep, unsigned arm, unsigned point,
                    const struct overlap_sp_sample *s, struct text_chunk *chunk, overlap_text_line emit)
{
    emit(chunk, "ACCU64/1 OVERLAPSP %u %u %u %u %" PRIu32 " %" PRIu32
                " %03" PRIx32 " %03" PRIx32 " %06" PRIx32 " %04" PRIx32 " %06" PRIx32 "\n",
         id, rep, arm, point, s->lo, s->hi, s->status, s->pc, s->dram_before, s->mem, s->dram_after);
}

void accu_overlap_emit(unsigned id, struct text_chunk *chunk, overlap_text_line emit)
{
    if (id != SI_SP_DP_ID || !overlap.count)
        return;
    const struct overlap_sp_geometry *g = &overlap.geometry;
    emit(chunk, "ACCU64/1 OVERLAP %u %u %06" PRIx32 " %06" PRIx32 " %06" PRIx32 " %06" PRIx32
                " %03" PRIx32 " %03" PRIx32 "\n",
         id, overlap.connected, g->first, g->first_end, g->second, g->second_end, g->launch_pc, g->break_pc);
    for (unsigned n = 0; n < overlap.count; ++n) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct overlap_trial *t = &overlap.trials[n][arm];
            if (!t->beam && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 OVERLAPROW %u %u %u %" PRIu32 " %" PRIu32 " %" PRIu32
                        " %06" PRIx32 " %06" PRIx32 " %03" PRIx32 " %02" PRIx32 " %06" PRIx32
                        " %04" PRIx32 " %03" PRIx32 " %+" PRId32 " %03" PRIx32 "\n",
                 id, n, arm, t->beam, t->trigger_lo, t->trigger_hi, t->dpc_end, t->dpc_current,
                 t->dpc_status, t->dpc_mi, t->completed_dpc, t->si_status, t->si_guard, t->first_bytes, t->failed);
            for (unsigned i = 0; i < EVENT_COUNT; ++i) {
                const struct overlap_event *e = &t->events[i];
                emit(chunk, "ACCU64/1 OVERLAPMI %u %u %u %u %" PRIu32 " %" PRIu32
                            " %02" PRIx32 " %02" PRIx32 "\n",
                     id, n, arm, i, e->lo, e->hi, e->mi, e->after_ack);
            }
            emit_sp(id, n, arm, 0, &t->at_si, chunk, emit);
            emit_sp(id, n, arm, 1, &t->at_break, chunk, emit);
            emit(chunk, "ACCU64/1 OVERLAPREPLY %u %u %u %08" PRIx32 " %08" PRIx32
                        " %08" PRIx32 " %08" PRIx32 "\n",
                 id, n, arm, t->reply[0], t->reply[1], t->reply[2], t->reply[3]);
        }
        const struct overlap_trial *a = &overlap.trials[n][0], *b = &overlap.trials[n][1];
        if (!a->events[EVENT_SI].hi || !b->events[EVENT_SI].hi)
            continue;
        int32_t latency2[2];
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct overlap_trial *t = &overlap.trials[n][arm];
            const struct overlap_event *e = &t->events[EVENT_SI];
            latency2[arm] = (int32_t)(e->lo + e->hi - t->trigger_lo - t->trigger_hi);
        }
        emit(chunk, "ACCU64/1 OVERLAPDELTA %u %u %+" PRId32 " %+" PRId32 "\n",
             id, n, latency2[1] - latency2[0],
             a->first_bytes >= 0 && b->first_bytes >= 0 ? b->first_bytes - a->first_bytes : INT32_MIN);
    }
}

const struct accu_test accu_overlap_tests[] = {
    {SI_SP_DP_ID, "si.sp-dma-with-prior-dp", overlap_case},
    {0},
};
