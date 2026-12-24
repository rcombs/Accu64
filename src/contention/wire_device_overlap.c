#include "test_policy.h"
#include "si/si_sp_publication.h"
#include "device_overlap.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "probe_capture.h"
#include "scratch_code.h"

#include <inttypes.h>
#include <rdk.h>
#include <malloc.h>
#include <string.h>

enum {
    EVENT_DP, EVENT_SI, EVENT_SP, EVENT_COUNT,
    MI_SI = 2, MI_SP = 1,
    PHASE = 192, SI_DELAY = 1024, DP_WIDTH = 128, DP_HEIGHT = 48,
    FILL = 0x2d592d59, VI_CONTROL = 0x13016,
};
static volatile uint32_t *const si_regs = (void *)0xa4800000;
static volatile uint32_t *const sp_regs = (void *)0xa4040000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500004;
#define draw ACCU_SCRATCH_ARRAY(overlap_draw, uint32_t)
ACCU_SCRATCH_CHECK(overlap_draw, (DP_WIDTH * DP_HEIGHT / 2) * sizeof(uint32_t), 64);
#define commands ACCU_SCRATCH_ARRAY(overlap_commands, uint32_t)
ACCU_SCRATCH_CHECK(overlap_commands, (12) * sizeof(uint32_t), 16);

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

enum { AUDIO_ORDER_ISSUE = 8192, PRIOR_DP_MIN = 2600, PRIOR_DP_MAX = 2900 };

/* Use the verified READ responders and the actual RD64B store bracket.
 * The INFO transaction used for detection has different wire timing. */
static bool read_latency(unsigned connected, uint32_t lo, uint32_t hi, const struct overlap_event *irq)
{
    static const int bounds[][2] = {
        {46800, 47200}, {49050, 49475}, {51300, 51750}, {53550, 54000}, {55800, 56300},
    };
    const unsigned count = __builtin_popcount(connected & 15);
    return accu_timing_at_least((int32_t)(irq->lo - hi), bounds[count][0]) &&
           accu_timing_at_most((int32_t)(irq->hi - lo), bounds[count][1]);
}
struct audio_order_trial {
    uint32_t beam, dp_end, dp_current, dp_status, launch_mi, ai_len, ai_status;
    uint32_t issue_lo, issue_hi, issue_mi, service_lo, service_hi, si_status, si_guard;
    struct overlap_event dp, si;
    uint32_t dp_current_at_irq, dp_status_at_irq, reply[4], failed;
};
static struct audio_order_trial audio_order[OVERLAP_REPEATS][2];
static unsigned audio_order_count, audio_order_connected;

static struct overlap_trace overlap, audio_overlap;

/* Fit the fixed samples before the earliest SI completion so the
 * controller reply validation cannot delay a checkpoint. */
static const uint32_t checkpoints[] = {16384, 32768, 45056};
enum { CHECKPOINTS = sizeof checkpoints / sizeof *checkpoints, AI_FIFO = 0xc0000000u };

struct audio_mark {
    struct overlap_sp_sample sp;
    uint32_t status_after, ai_len, ai_status;
    int32_t bytes;
};

struct audio_trial {
    uint32_t launch_len, launch_status, si_status_after, terminal[4];
    struct audio_mark marks[CHECKPOINTS];
};

static struct audio_trial audio_samples[OVERLAP_REPEATS][2];

static const unsigned onset_loops[] = {2048, 4096};
struct onset_edge {
    uint32_t lo, hi, status;
};
struct onset_trial {
    uint32_t beam[2], release_hi[2];
    struct onset_edge running, busy;
    uint32_t prior_cursor, after_cursor_status;
    struct overlap_sp_sample cursor;
    int32_t bytes[CHECKPOINTS];
    uint32_t sample_lo[CHECKPOINTS], sample_hi[CHECKPOINTS];
    uint32_t failed;
};
static struct onset_trial onset[OVERLAP_REPEATS][2];
static unsigned onset_count;
/* Preserve the qualified D-cache indices of the live SP/AI records. */
#define onset_work (*(__typeof__(onset) *)ACCU_SCRATCH(overlap_onset_work))
#define audio_work (*(__typeof__(audio_samples) *)ACCU_SCRATCH(overlap_audio_work))
#define poll_work (*(__typeof__(audio_overlap) *)ACCU_SCRATCH(overlap_poll_work))
ACCU_SCRATCH_CHECK(overlap_onset_work, sizeof onset_work, 8);
ACCU_SCRATCH_CHECK(overlap_audio_work, sizeof audio_work, 8);
ACCU_SCRATCH_CHECK(overlap_poll_work, sizeof poll_work, 8);
static uint32_t saved_vi[14];
static bool owned_si, owned_dp, owned_sp, owned_vi, owned_ai, dp_inflight;

static uint32_t physical(const void *p)
{
    return (uintptr_t)p & 0x1fffffffu;
}

static void restore_overlap(void)
{
    if (owned_vi)
        vi[0] = 0;
    if (owned_ai)
        accu_overlap_ai_restore();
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

static void prepare_fill_commands(uint32_t *list)
{
    static const uint32_t fill[] = {
        0xff100000u | (DP_WIDTH - 1), 0,
        0xed000000u, (DP_WIDTH * 4 << 12) | (DP_HEIGHT * 4),
        0xef300000u, 0,
        0xf7000000u, FILL,
        0xf6000000u | ((DP_WIDTH - 1) << 14) | ((DP_HEIGHT - 1) << 2), 0,
        0xe9000000u, 0,
    };

    memcpy(list, fill, sizeof fill);
    list[1] = physical(draw);
    data_cache_hit_writeback(list, sizeof fill);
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

/* Keep the sampler and following polling code at stable I-cache line
 * offsets as earlier fixtures grow. CPU MMIO cadence affects DMA progress. */
__attribute__((aligned(32)))
static struct overlap_sp_sample sample_sp(uint32_t start, uint32_t *status_after)
{
    struct overlap_sp_sample s;
    s.lo = TICKS_READ() - start;
    s.status = *sp_status;
    s.pc = *sp_pc;
    s.dram_before = sp_regs[1];
    s.mem = sp_regs[0];
    s.dram_after = sp_regs[1];

    if (status_after)
        *status_after = *sp_status;
    s.hi = TICKS_READ() - start;
    return s;
}

#include "rdp/rdp_prior_sp.inc"
#include "si/si_vi_dp.inc"

static int32_t first_position(const struct overlap_sp_geometry *g, uint32_t cursor)
{
    if (cursor < g->first || cursor >= g->first_end || (cursor & 7))
        return -1;
    uint32_t offset = cursor - g->first;
    enum { STRIDE = OVERLAP_FIRST_WIDTH + OVERLAP_FIRST_SKIP };
    if (offset % STRIDE > OVERLAP_FIRST_WIDTH)
        return -1;
    return offset / STRIDE * OVERLAP_FIRST_WIDTH + offset % STRIDE;
}

static int32_t active_position(const struct overlap_sp_geometry *g, const struct overlap_sp_sample *s)
{
    int32_t first = first_position(g, s->dram_before);
    int32_t last = first_position(g, s->dram_after);
    if ((s->status & 0xfu) != 4 || first <= 0 || last < first || s->mem >= OVERLAP_FIRST_WIDTH)
        return -1;
    uint32_t gap = (s->mem - (uint32_t)first) & (OVERLAP_FIRST_WIDTH - 1);
    return gap <= (uint32_t)(last - first) ? first : -1;
}

static __attribute__((noinline)) void finish_sp(struct overlap_trial *t, uint32_t start)
{
    t->at_break = sample_sp(start, NULL);
    *sp_status = 8; /* ACK MI.SP, preserving HALT and BROKE. */
    dma_barrier();
}

static __attribute__((noinline)) void wait_sp_after_si(struct overlap_trial *t, uint32_t start,
                                                        uint32_t last_clear, uint32_t timeout)
{
    for (;;) {
        const uint32_t before = TICKS_READ() - start;
        const uint32_t mi = *mi_interrupt;
        if (mi & MI_SP) {
            struct overlap_event *sp = &t->events[EVENT_SP];
            *sp = (struct overlap_event){last_clear, TICKS_READ() - start, mi, 0};
            finish_sp(t, start);
            sp->after_ack = *mi_interrupt;
            return;
        }

        if (before >= timeout)
            return;
        last_clear = before;
    }
}

static void poll_events(struct overlap_trial *t, unsigned connected, bool outstanding,
                        uint32_t start, struct audio_trial *audio)
{
    /* Resolve the TV clock before polling. Reading the boot TV word in
     * this loop can change the MMIO cadence when its cache index moves. */
    const uint32_t timeout = TICKS_FROM_MS(20);
    /* Keep the two small lookup tables with the live polling state. A
     * relocated ROM constant can otherwise contend with the stack. */
    uint32_t pending_bits[EVENT_COUNT] = {MI_DP, MI_SI, MI_SP};
    uint32_t deadlines[CHECKPOINTS];
    memcpy(deadlines, checkpoints, sizeof deadlines);
    __asm__ volatile("" : "+m"(pending_bits), "+m"(deadlines));
    uint32_t previous[EVENT_COUNT] = {0};
    unsigned mark = 0;
    do {
        uint32_t before = TICKS_READ() - start;
        uint32_t mi = *mi_interrupt;

        uint32_t after = TICKS_READ() - start;
        if ((mi & MI_SI) && !t->events[EVENT_SI].hi) {
            t->at_si = sample_sp(start, audio ? &audio->si_status_after : NULL);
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
                t->si_guard = accu_overlap_si_finish(connected, t->reply);
                break;
            case EVENT_SP:
                finish_sp(t, start);
                break;
            }
            event->after_ack = *mi_interrupt;
        }

        if (audio && mark < CHECKPOINTS && after >= deadlines[mark]) {
            struct audio_mark *m = &audio->marks[mark++];
            m->sp = sample_sp(start, &m->status_after);
            m->ai_len = *ai;
            m->ai_status = ai[2];
        }
        if ((!audio || mark == CHECKPOINTS) && t->events[EVENT_SI].hi &&
            (!outstanding || t->events[EVENT_DP].hi)) {
            if (t->events[EVENT_SP].hi)
                return;
            /* The full loop can delay SP completion during the active-AI arm. */
            if (audio && !(t->events[EVENT_SI].after_ack & MI_SI)) {
                wait_sp_after_si(t, start, previous[EVENT_SP], timeout);
                return;
            }
        }
    } while ((uint32_t)(TICKS_READ() - start) < timeout);
}

static uint32_t trial(struct overlap_trace *trace, struct overlap_trial *t, bool outstanding, struct audio_trial *audio,
                      bool active_ai)
{
    uint32_t timing_only = 0;
    const struct overlap_sp_geometry *g = &trace->geometry;
    volatile uint32_t *const pixels = UncachedAddr(draw);
    const unsigned last = sizeof draw / sizeof *draw - 1;
    const uint32_t end = physical(commands) + sizeof commands;
    t->first_bytes = -1;

    if (!accu_overlap_si_stage()) {
        t->failed = 1;
        return t->failed;
    }
    accu_overlap_sp_reset(audio != NULL);
    pixels[0] = pixels[last] = ~FILL;
    dma_barrier();
    if (!outstanding) {
        submit_dp();

        if (!accu_rdp_wait_dp()) {
            t->failed = 2;
            return t->failed;
        }
        ack_dp();
    }
    if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
        t->failed = 4;
        return t->failed;
    }

    if (outstanding)
        submit_dp();
    if (audio)
        accu_overlap_ai_start(active_ai);
    uint32_t start = TICKS_READ();
    accu_overlap_sp_launch(audio != NULL);
    t->beam = vi[4];
    t->dpc_end = dpc[DPC_END];
    t->dpc_current = dpc[DPC_CURRENT];
    t->dpc_status = dpc[DPC_STATUS];
    t->dpc_mi = *mi_interrupt;

    if (audio) {
        audio->launch_len = *ai;
        audio->launch_status = ai[2];
    }
    while ((uint32_t)(TICKS_READ() - start) < SI_DELAY) {}
    t->trigger_lo = TICKS_READ() - start;
    si_regs[1] = 0x1fc007c0;
    dma_barrier();
    t->trigger_hi = TICKS_READ() - start;
    poll_events(t, trace->connected, outstanding, start, audio);

    const struct overlap_event *dp = &t->events[EVENT_DP];
    const struct overlap_event *si = &t->events[EVENT_SI];
    const struct overlap_event *sp = &t->events[EVENT_SP];
    const struct overlap_sp_sample *s = &t->at_si;
    const struct overlap_sp_sample *last_sp = &t->at_break;
    bool old = (t->dpc_status & DPC_BUSY) && !(t->dpc_mi & MI_DP);
    if ((t->beam & 0x3feu) != PHASE || t->trigger_hi > SI_DELAY + 256)
        t->failed |= 1u << 3;
    if (old != outstanding || (!outstanding && t->dpc_current != end) ||
        (audio && ((t->dpc_status & DPC_BUSY) || ((t->dpc_mi | sp->mi) & MI_DP))) ||
        (outstanding ? !dp->hi || dp->hi >= si->lo || t->completed_dpc != end : dp->hi != 0))
        t->failed |= 1u << 4;
    /* The switch from SI service to SP-only polling happens earlier
     * with fewer replies. Include the first visit and both poll paths. */
    const int sp_min = active_ai ? 73900 : 73500;
    const int sp_max = active_ai ? 75050 : 74900;
    if (audio && (!read_latency(trace->connected, t->trigger_lo, t->trigger_hi, si) ||
                  !accu_timing_in_range(sp->lo, sp_min, sp_max) || !accu_timing_in_range(sp->hi, sp_min, sp_max))) {
        t->failed |= 1u << 5;
        timing_only |= 1u << 5;
    }
    if (!si->hi || !sp->hi || si->hi >= sp->lo || (si->after_ack & MI_SI) || (sp->after_ack & MI_SP) ||
        (dp->after_ack & MI_DP)) {
        t->failed |= 1u << 5;
        timing_only &= ~(1u << 5);
    }

    if (t->si_guard || (t->si_status & 0x1003u) != 0x1000u)
        t->failed |= 1u << 6;
    t->first_bytes = active_position(g, s);
    if (t->first_bytes < 0 || (audio && (audio->si_status_after & 0xfu) != 4))
        t->failed |= 1u << 7;
    const unsigned terminal_mem = audio ? OVERLAP_TAG_DEST + OVERLAP_TAG_BYTES :
                                  OVERLAP_SECOND_DEST + OVERLAP_SECOND_ROWS * OVERLAP_SECOND_WIDTH;
    if ((last_sp->status & 0x30fu) != (audio ? 0x301 : 3) || last_sp->pc != g->terminal_pc ||
        last_sp->dram_before != g->second_end || last_sp->dram_after != g->second_end ||
        last_sp->mem != terminal_mem)
        t->failed |= 1u << 8;

    if (sp->hi && !(last_sp->status & 0xcu) && !accu_overlap_sp_payload(audio ? audio->terminal : NULL))
        t->failed |= 1u << 9;
    if (audio) {
        bool valid = true, behavior_valid = true;
        static const int32_t minimum[] = {30000, 165000, 265000};
        static const int32_t maximum[] = {42000, 185000, 296000};
        int32_t previous = 0;
        for (unsigned i = 0; i < CHECKPOINTS; ++i) {
            struct audio_mark *m = &audio->marks[i];
            m->bytes = active_position(g, &m->sp);
            behavior_valid &= m->bytes > previous && (m->status_after & 0xfu) == 4 && !!m->ai_len == active_ai &&
                              (m->ai_status & AI_FIFO) == (active_ai ? AI_FIFO : 0);
            valid &= m->bytes > previous && accu_timing_in_range(m->bytes, minimum[i], maximum[i]) &&
                     (m->status_after & 0xfu) == 4 && accu_timing_at_least(m->sp.lo, checkpoints[i]) &&
                     accu_timing_at_most(m->sp.hi, checkpoints[i] + 1024) && !!m->ai_len == active_ai &&
                     (m->ai_status & AI_FIFO) == (active_ai ? AI_FIFO : 0);
            if (m->sp.hi < s->lo) {
                valid &= m->bytes <= t->first_bytes;
                behavior_valid &= m->bytes <= t->first_bytes;
            }
            if (s->hi < m->sp.lo) {
                valid &= t->first_bytes <= m->bytes;
                behavior_valid &= t->first_bytes <= m->bytes;
            }
            previous = m->bytes;
        }
        valid &= !!audio->launch_len == active_ai &&
                 (audio->launch_status & AI_FIFO) == (active_ai ? AI_FIFO : 0);
        behavior_valid &=
            !!audio->launch_len == active_ai && (audio->launch_status & AI_FIFO) == (active_ai ? AI_FIFO : 0);

        const bool drained = accu_overlap_ai_drain();
        if (!drained || !valid)
            t->failed |= 1u << 11;
        if (drained && behavior_valid)
            timing_only |= 1u << 11;
    }
    if (dpc[DPC_CURRENT] != end || pixels[0] != FILL || pixels[last] != FILL)
        t->failed |= 1u << 10;

    return t->failed & ~timing_only;
}

/* Poll status alone through the first BUSY observation. Only then do
 * the busier cursor reads. The quiet control omits both polling loops. */
static void observe_onset(const struct overlap_sp_geometry *g, struct onset_trial *t,
                          uint32_t start)
{
    uint32_t last_halted = 0, last_idle = 0;
    do {
        uint32_t lo = TICKS_READ() - start;
        uint32_t status = *sp_status;
        uint32_t hi = TICKS_READ() - start;
        if (status & SP_STATUS_HALTED)
            last_halted = lo;
        else if (!t->running.hi)
            t->running = (struct onset_edge){last_halted, hi, status};

        if (status & SP_STATUS_DMA_BUSY) {
            t->busy = (struct onset_edge){last_idle, hi, status};
            break;
        }
        last_idle = lo;
    } while (last_idle < checkpoints[0]);

    t->prior_cursor = t->busy.lo;
    if (!t->busy.hi)
        return;
    do {
        t->cursor = sample_sp(start, &t->after_cursor_status);
        if ((t->after_cursor_status & 0xfu) == 4 && active_position(g, &t->cursor) > 0)
            return;
        t->prior_cursor = t->cursor.lo;
    } while (t->cursor.hi < checkpoints[0]);
}

static bool onset_launch(const struct overlap_sp_geometry *g, struct onset_trial *t, bool quiet)
{
    accu_overlap_sp_reset(true);
    if (!wait_line(PHASE - 2) || !wait_line(PHASE))
        return false;
    t->beam[quiet] = vi[4];
    uint32_t start = TICKS_READ();
    accu_overlap_sp_launch(true);
    t->release_hi[quiet] = TICKS_READ() - start;

    if (quiet) {
        for (unsigned i = 0; i < CHECKPOINTS; ++i) {
            while ((uint32_t)(TICKS_READ() - start) < checkpoints[i]) {}
            uint32_t after;
            struct overlap_sp_sample s = sample_sp(start, &after);
            t->sample_lo[i] = s.lo;
            t->sample_hi[i] = s.hi;
            t->bytes[i] = (after & 0xfu) == 4 ? active_position(g, &s) : -1;
        }
    } else {
        observe_onset(g, t, start);
    }

    while (!(*mi_interrupt & MI_SP)) {
        if ((uint32_t)(TICKS_READ() - start) >= TICKS_FROM_MS(20))
            return false;
    }
    const struct overlap_sp_sample end = sample_sp(start, NULL);
    *sp_status = 8;
    dma_barrier();
    uint32_t tags[4];
    return (end.status & 0x30fu) == 0x301 && end.pc == g->terminal_pc &&
           end.dram_before == g->second_end && end.dram_after == g->second_end &&
           end.mem == OVERLAP_TAG_DEST + OVERLAP_TAG_BYTES &&
           !(*mi_interrupt & MI_SP) && accu_overlap_sp_payload(tags);
}

__attribute__((cold, noinline)) static uint32_t run_onset(const struct overlap_sp_geometry *g)
{
    static const uint32_t busy_min[] = {5800, 11800};
    static const uint32_t busy_max[] = {6600, 12800};
    static const int32_t first_min[] = {80000, 30000};
    static const int32_t first_max[] = {96000, 42000};
    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        onset_count = n + 1;

        for (unsigned i = 0; i < 2; ++i) {
            unsigned arm = i ^ (n & 1);
            struct onset_trial *t = &onset_work[n][arm];
            accu_overlap_sp_delay(onset_loops[arm]);
            for (unsigned mode = 0; mode < 2; ++mode) {
                const bool quiet = mode ^ (n & 1);
                if (!onset_launch(g, t, quiet)) {
                    t->failed |= 1;
                    return failed | (1u << (24 + 3 * arm));
                }
            }
            if ((t->beam[0] & 0x3feu) != PHASE || t->beam[0] != t->beam[1] || !t->release_hi[0] || !t->release_hi[1] ||
                !t->running.hi || !t->cursor.hi || t->running.hi >= t->busy.lo || active_position(g, &t->cursor) <= 0 ||
                (t->after_cursor_status & 0xfu) != 4)
                t->failed |= 2;
            const uint32_t behavior = t->failed;
            if (!accu_timing_at_most(t->release_hi[0], 128) || !accu_timing_at_most(t->release_hi[1], 128) ||
                !accu_timing_at_most(t->running.hi, 512) ||
                !accu_timing_in_range(t->busy.lo, busy_min[arm], busy_max[arm]) ||
                !accu_timing_in_range(t->busy.hi, busy_min[arm], busy_max[arm]) ||
                !accu_timing_at_most(t->cursor.hi, checkpoints[0] - 1) ||
                !accu_timing_at_most(t->cursor.hi - t->busy.lo, 768))
                t->failed |= 2;
            if (!accu_timing_in_range(t->bytes[0], first_min[arm], first_max[arm]))
                t->failed |= 4;
            for (unsigned j = 0; j < CHECKPOINTS; ++j) {
                if ((!accu_timing_at_least(t->sample_lo[j], checkpoints[j]) ||
                     !accu_timing_at_most(t->sample_hi[j], checkpoints[j] + 1024)))
                    t->failed |= 4;
                if (!j)
                    continue;
                /* Both endpoint brackets contribute to the accepted slope. */
                const int32_t bytes = t->bytes[j] - t->bytes[j - 1];
                const uint32_t dt_min = t->sample_lo[j] - t->sample_hi[j - 1];
                const uint32_t dt_max = t->sample_hi[j] - t->sample_lo[j - 1];
                if (!accu_timing_in_range(10 * bytes, 80 * (int32_t)dt_max, 92 * (int32_t)dt_min))
                    t->failed |= 4;
            }
            failed |= behavior << (24 + 3 * arm);
        }
        const struct onset_edge *short_busy = &onset_work[n][0].busy;

        const struct onset_edge *long_busy = &onset_work[n][1].busy;
        accu_timing_in_range((int32_t)(long_busy->lo - short_busy->hi), 5700, 6600);
        accu_timing_in_range((int32_t)(long_busy->hi - short_busy->lo), 5700, 6600);
    }
    return failed;
}

/* Invalid cursor readings and incoherent timestamps are functional evidence,
 * independently of the rate bands. Grade after the complete onset sweep. */
__attribute__((cold, noipa)) static uint32_t onset_behavior(void)
{
    uint32_t failed = 0;
    for (unsigned n = 0; n < onset_count; ++n)
        for (unsigned arm = 0; arm < 2; ++arm)
            for (unsigned j = 0; j < CHECKPOINTS; ++j) {
                struct onset_trial *const t = &onset_work[n][arm];
                if (t->bytes[j] < 0 || t->sample_lo[j] > t->sample_hi[j] ||
                    (j && t->sample_lo[j] < t->sample_hi[j - 1])) {
                    t->failed |= 4;
                    failed |= 1u << (26 + 3 * arm);
                }
            }
    return failed;
}

/* Use one scheduled SI issue in both arms. Prior DP completion is
 * observed and ACKed independently of that schedule. */
__attribute__((cold, noinline)) static uint32_t audio_order_trial(struct audio_order_trial *t, bool outstanding)
{
    const uint32_t end = physical(commands) + sizeof commands;
    volatile uint32_t *const pixels = UncachedAddr(draw);
    const unsigned last = sizeof draw / sizeof *draw - 1;
    if (!accu_overlap_si_stage()) {
        t->failed = 1;
        return t->failed;
    }
    pixels[0] = pixels[last] = ~FILL;
    dma_barrier();

    if (!outstanding) {
        submit_dp();
        if (!accu_rdp_wait_dp()) {
            t->failed = 2;
            return t->failed;
        }
        ack_dp();
    }
    if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
        t->failed = 4;
        return t->failed;
    }
    accu_overlap_ai_start(true);

    /* Keep the SDK console-type load outside the poll. Its cache line can
     * alias the live SI issue flag and add RDRAM requests while DP is active. */
    uint32_t timeout = TICKS_FROM_MS(20);
    __asm__ volatile("" : "+r"(timeout));
    uint32_t start = TICKS_READ();
    if (outstanding)
        submit_dp();
    t->beam = vi[4];
    t->dp_end = dpc[DPC_END];
    t->dp_current = dpc[DPC_CURRENT];
    t->dp_status = dpc[DPC_STATUS];
    t->launch_mi = *mi_interrupt;
    t->ai_len = *ai;
    t->ai_status = ai[2];

    uint32_t prior_dp = 0, prior_si = 0;
    do {
        uint32_t lo = TICKS_READ() - start;
        uint32_t mi = *mi_interrupt;
        uint32_t hi = TICKS_READ() - start;
        if (!(mi & MI_DP))
            prior_dp = lo;
        else if (!t->dp.hi) {
            t->dp = (struct overlap_event){prior_dp, hi, mi, 0};
            t->dp_current_at_irq = dpc[DPC_CURRENT];
            t->dp_status_at_irq = dpc[DPC_STATUS];
            ack_dp();
            t->dp.after_ack = *mi_interrupt;
        }

        if (!(mi & MI_SI)) {
            prior_si = lo;
        } else if (t->issue_hi) {
            t->si = (struct overlap_event){prior_si, hi, mi, 0};
            t->service_lo = TICKS_READ() - start;
            t->si_status = si_regs[6];
            t->si_guard = accu_overlap_si_finish(audio_order_connected, t->reply);
            t->si.after_ack = *mi_interrupt;
            t->service_hi = TICKS_READ() - start;
            break;
        }

        if (!t->issue_hi && hi >= AUDIO_ORDER_ISSUE) {
            t->issue_mi = *mi_interrupt;
            t->issue_lo = TICKS_READ() - start;
            si_regs[1] = 0x1fc007c0;
            dma_barrier();
            t->issue_hi = TICKS_READ() - start;
        }
    } while ((uint32_t)(TICKS_READ() - start) < timeout);

    if ((t->beam & 0x3feu) != PHASE || !t->ai_len || (t->ai_status & AI_FIFO) != AI_FIFO ||
        !accu_overlap_ai_drain())
        t->failed |= 8;
    if (t->dp_end != end || !!(t->dp_status & DPC_BUSY) != outstanding ||
        (t->launch_mi & MI_DP) || (outstanding ?
            t->dp.lo < PRIOR_DP_MIN || t->dp.hi > PRIOR_DP_MAX || t->dp.hi >= t->issue_lo || t->dp_current_at_irq != end ||
            (t->dp.after_ack & MI_DP) : t->dp.hi || t->dp_current != end) ||
        pixels[0] != FILL || pixels[last] != FILL)
        t->failed |= 16;

    const bool valid_latency = read_latency(audio_order_connected, t->issue_lo, t->issue_hi, &t->si);
    if (t->issue_lo < AUDIO_ORDER_ISSUE || t->issue_hi > AUDIO_ORDER_ISSUE + 256 ||
        (t->issue_mi & (MI_DP | MI_SI)) ||
        !valid_latency ||
        (t->si_status & 0x1003u) != 0x1000u || t->si_guard ||
        (t->si.after_ack & MI_SI))
        t->failed |= 32;

    uint32_t timing_only = 0;
    if (t->dp_end == end && !!(t->dp_status & DPC_BUSY) == outstanding && !(t->launch_mi & MI_DP) &&
        pixels[0] == FILL && pixels[last] == FILL &&
        (outstanding ? t->dp.hi < t->issue_lo && t->dp_current_at_irq == end && !(t->dp.after_ack & MI_DP)
                     : !t->dp.hi && t->dp_current == end))
        timing_only |= 16;
    if (!(t->issue_mi & (MI_DP | MI_SI)) && (t->si_status & 0x1003u) == 0x1000u && !t->si_guard &&
        !(t->si.after_ack & MI_SI))
        timing_only |= 32;

    if (outstanding) {
        accu_timing_in_range(t->dp.lo, PRIOR_DP_MIN, PRIOR_DP_MAX);
        accu_timing_in_range(t->dp.hi, PRIOR_DP_MIN, PRIOR_DP_MAX);
    }
    accu_timing_at_least(t->issue_lo, AUDIO_ORDER_ISSUE);
    accu_timing_at_most(t->issue_hi, AUDIO_ORDER_ISSUE + 256);
    return t->failed & ~timing_only;
}

enum overlap_mode { SP_PRIOR_DP, SP_AI_FIFO, AI_PRIOR_DP };

/* A final idle snapshot cannot prove concurrent execution. Keep the start and
 * completion observations for each device so a run in which the first operation
 * finished before the second began can be distinguished from genuine overlap. */
static void run_overlap(struct accu_result *result, struct overlap_trace *trace, enum overlap_mode mode)
{
    accu_timing_relative();
    const bool audio = mode == SP_AI_FIFO;
    const bool audio_dp = mode == AI_PRIOR_DP;
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if (audio_dp) {
        audio_order_count = 0;
        memset(audio_order, 0, sizeof audio_order);
    } else {
        *trace = (struct overlap_trace){0};
    }

    if (audio) {
        onset_count = 0;
        memset(onset_work, 0, sizeof onset_work);
        memset(audio_work, 0, sizeof audio_work);
    }
    if (*ai || (ai[2] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }

    if (!accu_overlap_si_claim(result, audio_dp ? &audio_order_connected : &trace->connected))
        return;
    owned_si = true;
    accu_on_cleanup(restore_overlap);
    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_overlap);
    if (!audio_dp) {
        if (!accu_overlap_sp_claim(result))
            return;
        owned_sp = true;
        accu_on_cleanup(restore_overlap);
    } else if ((*sp_status & 0xfu) != 1) {
        accu_skip(result, 2);
        return;
    }

    if (audio || audio_dp) {
        if (!accu_overlap_ai_claim(result))
            return;
        owned_ai = true;
        accu_on_cleanup(restore_overlap);
    }
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");

    if (!audio_dp && !accu_overlap_sp_prepare(&trace->geometry, audio)) {
        accu_exact(result, 1, 0);
        return;
    }
    configure_vi();
    prepare_fill_commands(commands);
    data_cache_hit_writeback_invalidate(draw, sizeof draw);

    uint32_t failed = 0;
    for (unsigned repeat = 0; repeat < OVERLAP_REPEATS; ++repeat) {
        for (unsigned i = 0; i < 2; ++i) {
            unsigned arm = i ^ (repeat & 1);
            if (audio_dp) {
                struct audio_order_trial *t = &audio_order[repeat][arm];
                const uint32_t behavior = audio_order_trial(t, arm);
                audio_order_count = repeat + 1;
                failed |= behavior << (arm * 8);
                if (dp_inflight || !t->si.hi) {
                    accu_exact(result, failed, 0);
                    return;
                }
                continue;
            }
            struct overlap_trial *t = &trace->trials[repeat][arm];
            const uint32_t behavior = trial(trace, t, !audio && arm, audio ? &audio_work[repeat][arm] : NULL, arm);
            trace->count = repeat + 1;
            failed |= behavior << (arm * 12);
            if (!t->events[EVENT_SP].hi || !t->events[EVENT_SI].hi || dp_inflight) {
                accu_exact(result, failed, 0);
                return;
            }
        }
    }

    if (audio) {
        failed |= run_onset(&trace->geometry);
        failed |= onset_behavior();
    }
    if (audio_dp) {
        for (unsigned i = 0; i < OVERLAP_REPEATS; ++i) {
            const struct audio_order_trial *a = &audio_order[i][0], *b = &audio_order[i][1];
            int32_t lower = (int32_t)(b->si.lo - b->issue_hi) - (int32_t)(a->si.hi - a->issue_lo);
            int32_t upper = (int32_t)(b->si.hi - b->issue_lo) - (int32_t)(a->si.lo - a->issue_hi);
            accu_timing_in_range(lower, -200, 200);
            accu_timing_in_range(upper, -200, 200);
        }
    }

    accu_exact(result, failed, 0);
}

static void overlap_case(struct accu_result *result)
{
    run_overlap(result, &overlap, SP_PRIOR_DP);
}

static void retain_audio(struct accu_result *result)
{
    (void)result;
    audio_overlap = poll_work;
    memcpy(audio_samples, audio_work, sizeof audio_samples);
    memcpy(onset, onset_work, sizeof onset);
}

static void audio_case(struct accu_result *result)
{
    accu_after_cleanup(retain_audio);
    run_overlap(result, &poll_work, SP_AI_FIFO);
}

static void audio_order_case(struct accu_result *result)
{
    run_overlap(result, NULL, AI_PRIOR_DP);
}

__attribute__((cold)) static void emit_audio_order(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < audio_order_count; ++n) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct audio_order_trial *t = &audio_order[n][arm];
            if (!t->beam && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 AUDIOORDER %u %u %u %u %u %06x %06x %03x %02x %03x %08x %u %u %02x %x\n",
                 SI_AI_DP_ID,n,arm,audio_order_connected,t->beam,t->dp_end,t->dp_current,t->dp_status,
                 t->launch_mi,t->ai_len,t->ai_status,t->issue_lo,t->issue_hi,t->issue_mi,t->failed);
            emit(chunk, "ACCU64/1 AUDIOORDERDP %u %u %u %u %u %02x %02x %06x %03x\n",
                 SI_AI_DP_ID,n,arm,t->dp.lo,t->dp.hi,t->dp.mi,t->dp.after_ack,
                 t->dp_current_at_irq,t->dp_status_at_irq);
            emit(chunk, "ACCU64/1 AUDIOORDERSI %u %u %u %u %u %02x %02x %u %u %04x %03x\n",
                 SI_AI_DP_ID,n,arm,t->si.lo,t->si.hi,t->si.mi,t->si.after_ack,
                 t->service_lo,t->service_hi,t->si_status,t->si_guard);
            emit(chunk, "ACCU64/1 AUDIOORDERREPLY %u %u %u %08x %08x %08x %08x\n",
                 SI_AI_DP_ID,n,arm,t->reply[0],t->reply[1],t->reply[2],t->reply[3]);
        }
    }
}

__attribute__((cold)) static void emit_sp(unsigned id, unsigned rep, unsigned arm, unsigned point,
                    const struct overlap_sp_sample *s, struct text_chunk *chunk, overlap_text_line emit)
{
    emit(chunk, "ACCU64/1 OVERLAPSP %u %u %u %u %" PRIu32 " %" PRIu32
                " %03" PRIx32 " %03" PRIx32 " %06" PRIx32 " %04" PRIx32 " %06" PRIx32 "\n",
         id, rep, arm, point, s->lo, s->hi, s->status, s->pc, s->dram_before, s->mem, s->dram_after);
}

__attribute__((cold)) static void emit_onset(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < onset_count; ++n) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct onset_trial *t = &onset[n][arm];
            if (!t->release_hi[0] && !t->release_hi[1] && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 OVERLAPONSET %u %u %u %u %u %u %u %u %u %03x %u %u %03x %u %u %03x %x\n",
                 SI_SP_AI_ID, n, arm, onset_loops[arm], t->beam[0], t->beam[1],
                 t->release_hi[0], t->release_hi[1], t->running.lo, t->running.status,
                 t->running.hi, t->busy.lo, t->busy.status, t->busy.hi,
                 t->prior_cursor, t->after_cursor_status, t->failed);
            emit_sp(SI_SP_AI_ID, n, arm, 5, &t->cursor, chunk, emit);
            for (unsigned j = 0; j < CHECKPOINTS; ++j)
                emit(chunk, "ACCU64/1 OVERLAPQUIET %u %u %u %u %u %u %+d\n",
                     SI_SP_AI_ID, n, arm, checkpoints[j], t->sample_lo[j], t->sample_hi[j], t->bytes[j]);
        }

        const struct onset_trial *a = &onset[n][0], *b = &onset[n][1];
        if (a->busy.hi && b->busy.hi)
            emit(chunk, "ACCU64/1 OVERLAPONSETDELTA %u %u %+d %+d %+d %+d\n",
                 SI_SP_AI_ID, n, (int32_t)(b->busy.lo - a->busy.hi),
                 (int32_t)(b->busy.hi - a->busy.lo),
                 (int32_t)(b->prior_cursor - a->cursor.hi),
                 (int32_t)(b->cursor.hi - a->prior_cursor));
    }
}

enum { IMEM_START, IMEM_ADMITTED, IMEM_SP, IMEM_DP, IMEM_EDGES };
struct imem_dpc_edge {
    uint32_t lo, hi, start, end, current, status, mi;
};
struct imem_dpc_run {
    struct imem_dpc_edge edge[IMEM_EDGES];
    uint32_t failed, tag, source, busy, busy_mem, busy_dram, at_sp, pc, final_mem, final_dram, post_ack;
};
static struct imem_dpc_run imem_dpc[OVERLAP_REPEATS][IMEM_DPC_ARMS];
static unsigned imem_dpc_count;
static volatile const uint32_t *const imem_dpc_tag = (void *)0xa4000700;

static void imem_dpc_capture(struct imem_dpc_edge *e, uint32_t lo, uint32_t hi, uint32_t mi)
{
    *e = (struct imem_dpc_edge){lo, hi, dpc[DPC_START], dpc[DPC_END],
                                dpc[DPC_CURRENT], dpc[DPC_STATUS], mi};
}

static bool imem_dpc_observe(struct imem_dpc_run *r, uint32_t origin, unsigned phase,
                            uint32_t prefix, uint32_t last_clear)
{
    for (;;) {
        uint32_t status = *sp_status;
        uint32_t mi = *mi_interrupt;
        uint32_t now = TICKS_READ() - origin;
        if (phase == IMEM_START && !r->busy && (status & SP_STATUS_DMA_BUSY)) {
            r->busy = now;
            r->busy_mem = sp_regs[0];
            r->busy_dram = sp_regs[1];
        }

        if ((mi & MI_SP) && !r->edge[IMEM_SP].hi) {
            r->at_sp = *sp_status;
            r->pc = *sp_pc;
            imem_dpc_capture(&r->edge[IMEM_SP], last_clear, now, mi);
        }
        if ((mi & MI_DP) && !r->edge[IMEM_DP].hi)
            imem_dpc_capture(&r->edge[IMEM_DP], last_clear, now, mi);
        if (phase == IMEM_START) {
            if (status & SP_STATUS_SIG1) {
                imem_dpc_capture(&r->edge[phase], last_clear, now, mi);
                return true;
            }
            if (mi & MI_SP)
                return true;
        } else if (phase == IMEM_ADMITTED) {
            if ((status & SP_STATUS_SIG2) && dpc[DPC_CURRENT] == prefix &&
                !(dpc[DPC_STATUS] & (START_VALID | END_VALID))) {
                imem_dpc_capture(&r->edge[phase], last_clear, TICKS_READ() - origin, mi);
                return true;
            }
        } else if (r->edge[IMEM_SP].hi && r->edge[IMEM_DP].hi) {
            return true;
        }

        if (now >= TICKS_FROM_MS(20))
            return false;
        last_clear = now;
    }
}

static bool prime_imem_dpc(uint32_t base)
{
    dpc[DPC_START] = base;
    dma_barrier();
    dpc[DPC_END] = base + 8;
    dma_barrier();
    dp_inflight = true;
    if (!accu_rdp_wait_dp() || dpc[DPC_CURRENT] != base + 8 || (dpc[DPC_STATUS] & DPC_BUSY))
        return false;
    ack_dp();
    return true;
}

static bool imem_dpc_trial(struct imem_dpc_run *r, unsigned arm, uint32_t base)
{
    const uint32_t start = base + 16, prefix = base + 24, end = base + 32;
    const uint32_t prior = base + 8;
    if (!prime_imem_dpc(base))
        goto timeout;

    r->source = accu_rsp_dpc_stage(arm);
    const uint32_t origin = TICKS_READ();
    accu_rsp_yield_start(RSP_GFX_ENTRY, false);
    if (!imem_dpc_observe(r, origin, IMEM_START, prefix, 0))
        goto timeout;
    r->tag = *imem_dpc_tag;
    if (r->tag != (arm == IMEM_DPC_EARLY ? IMEM_DPC_OLD : IMEM_DPC_NEW))
        r->failed |= 128;
    if (r->tag == IMEM_DPC_NEW && r->edge[IMEM_START].hi) {
        dp_inflight = true;

        const struct imem_dpc_edge *offer = &r->edge[IMEM_START];
        if (offer->start != start || offer->end != prior || offer->current != prior ||
            (offer->status & (START_VALID | END_VALID)) != START_VALID || (offer->mi & (MI_SP | MI_DP)))
            r->failed |= 2;
        uint32_t release = TICKS_READ() - origin;
        *sp_status = SP_WSTATUS_SET_SIG0;
        dma_barrier();
        if (!imem_dpc_observe(r, origin, IMEM_ADMITTED, prefix, release))
            goto timeout;

        const struct imem_dpc_edge *accepted = &r->edge[IMEM_ADMITTED];
        if (accepted->start != start || accepted->end != prefix || accepted->current != prefix ||
            ((accepted->mi | *mi_interrupt) & (MI_SP | MI_DP)))
            r->failed |= 4;
        release = TICKS_READ() - origin;
        *sp_status = SP_WSTATUS_CLEAR_SIG0;
        dma_barrier();
        if (!imem_dpc_observe(r, origin, IMEM_SP, prefix, release))
            goto timeout;

        const struct imem_dpc_edge *dp = &r->edge[IMEM_DP];
        if (dp->start != start || dp->end != end || dp->current != end ||
            (dp->status & DPC_BUSY) || r->edge[IMEM_SP].lo < accepted->hi || dp->lo < accepted->hi ||
            r->pc != IMEM_DPC_NEW_PC)
            r->failed |= 8;
        ack_dp();
        dp_inflight = false;
    } else if (r->tag != IMEM_DPC_OLD || arm != IMEM_DPC_EARLY ||
               r->pc != IMEM_DPC_OLD_PC || r->edge[IMEM_DP].hi ||
               dpc[DPC_START] != base || dpc[DPC_END] != prior || dpc[DPC_CURRENT] != prior) {
        r->failed |= 16;
    }

    while ((*sp_status & SP_STATUS_DMA_BUSY) && TICKS_READ() - origin < TICKS_FROM_MS(20))
        ;
    r->final_mem = sp_regs[0];
    r->final_dram = sp_regs[1];
    if ((*sp_status & 0xfu) != 3 ||
        (arm && (r->final_mem != 0x1000 || r->final_dram != r->source + IMEM_DPC_BYTES)) ||
        !accu_rsp_dpc_payload(arm))
        r->failed |= 32;
    *sp_status = 8;
    dma_barrier();
    r->post_ack = *mi_interrupt;

    if (r->post_ack & (MI_SP | MI_DP))
        r->failed |= 64;
    return !r->failed;

timeout:
    r->failed |= 1;
    return false;
}

__attribute__((cold)) static void imem_dpc_case(struct accu_result *result)
{
    imem_dpc_count = 0;
    memset(imem_dpc, 0, sizeof imem_dpc);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_overlap);

    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_overlap);
    const uint32_t base = physical(commands);
    commands[0] = commands[6] = 0xe9000000u; /* Two private FullSyncs. */
    commands[1] = commands[4] = commands[5] = commands[7] = 0;
    data_cache_hit_writeback(commands, sizeof commands);
    if (!accu_rsp_dpc_prepare(base + 16, base + 24, base + 32)) {
        accu_exact(result, 1, 0);
        return;
    }
    unsigned failed = 0;
    for (unsigned rep = 0; rep < OVERLAP_REPEATS; ++rep) {
        imem_dpc_count = rep + 1;

        for (unsigned arm = 0; arm < IMEM_DPC_ARMS; ++arm) {
            if (!imem_dpc_trial(&imem_dpc[rep][arm], arm, base)) {
                failed |= 1u << arm;
                if (dp_inflight || (imem_dpc[rep][arm].failed & 1))
                    goto done;
            }
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_imem_dpc(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned rep = 0; rep < imem_dpc_count; ++rep)
        for (unsigned arm = 0; arm < IMEM_DPC_ARMS; ++arm) {
            const struct imem_dpc_run *r = &imem_dpc[rep][arm];
            if (!r->source && !r->failed)
                continue;
            emit(chunk, "ACCU64/1 IMEMDPC %u %u %u %x %04x %06x %u %04x %06x %03x %03x %04x %06x %02x\n",
                 SP_IMEM_DPC_ID, rep, arm, r->failed, r->tag, r->source, r->busy, r->busy_mem,
                 r->busy_dram, r->at_sp, r->pc, r->final_mem, r->final_dram, r->post_ack);
            for (unsigned i = 0; i < IMEM_EDGES; ++i) {
                const struct imem_dpc_edge *e = &r->edge[i];
                if (e->hi)
                    emit(chunk, "ACCU64/1 IMEMDPCEDGE %u %u %u %u %u %u %06x %06x %06x %03x %02x\n",
                         SP_IMEM_DPC_ID, rep, arm, i, e->lo, e->hi, e->start, e->end, e->current, e->status, e->mi);
            }
        }
}

enum { BREAK_CONTROL, BREAK_DRAINED, BREAK_OUTSTANDING, BREAK_ARMS };
enum { BREAK_OLD_DP, BREAK_SI, BREAK_FIRST_SP, BREAK_SECOND_SP, BREAK_LATE_DP, BREAK_EVENTS };

struct imem_break_edge {
    struct overlap_event irq;
    struct overlap_sp_sample sp;
    uint32_t status_after, dpc_current, dpc_status;
};

struct imem_break_trial {
    struct imem_break_edge edge[BREAK_EVENTS];
    uint32_t rsp[2][5];
    uint32_t beam, launch_dpc, launch_current, launch_mi, si_issue, late_end;
    uint32_t final_status, final_dram, final_mem, final_mi, si_guard, failed;
};

static struct imem_break_trial imem_break_trials[OVERLAP_REPEATS][BREAK_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_imem_break")));
static uint32_t break_late_commands[12] __attribute__((aligned(16), section(".gnu.linkonce.b.accu64_imem_break")));
static struct imem_break_geometry imem_break_geometry;
static unsigned imem_break_connected, imem_break_count;

static void restore_imem_break_overlap(void)
{
    if (owned_sp) {
        accu_wrapping_imem_restore();
        owned_sp = false;
    }
    restore_overlap();
}

static void imem_break_capture(struct imem_break_edge *e, uint32_t start, uint32_t before, uint32_t mi)
{
    e->irq = (struct overlap_event){before, TICKS_READ() - start, mi, 0};
    e->sp = sample_sp(start, &e->status_after);
    e->dpc_current = dpc[DPC_CURRENT];
    e->dpc_status = dpc[DPC_STATUS];
}

static bool imem_break_wait(struct imem_break_trial *t, uint32_t start, uint32_t clear,
                            unsigned event, unsigned pending)
{
    struct imem_break_edge *e = &t->edge[event];
    do {
        uint32_t before = TICKS_READ() - start;
        uint32_t mi = *mi_interrupt;
        bool ready = pending ? (mi & pending) != 0 : (*sp_status & 3u) == 3;
        if (ready) {
            imem_break_capture(e, start, clear, mi);
            if (pending == MI_DP)
                ack_dp();
            else if (pending == MI_SI) {
                uint32_t reply[4];
                t->si_guard = accu_overlap_si_finish(imem_break_connected, reply);
            } else {
                *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SIG0;
                dma_barrier();
            }
            e->irq.after_ack = *mi_interrupt;
            e->status_after = *sp_status;
            return true;
        }
        clear = before;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

static int wrapping_position(uint32_t source, uint32_t end, uint32_t cursor)
{
    unsigned offset = cursor - source;
    if (offset >= end - source || (offset & 7) || offset % 8184 > 4096)
        return -1;
    return (int)(offset / 8184 * 4096 + offset % 8184);
}

static bool imem_break_active(uint32_t before, uint32_t mem, uint32_t after)
{
    int lo = wrapping_position(imem_break_geometry.source, imem_break_geometry.end, before);
    int hi = wrapping_position(imem_break_geometry.source, imem_break_geometry.end, after);
    unsigned local_gap = (mem - (unsigned)lo) & 0xfff;
    return lo >= 0 && hi >= lo && (mem & ~0xff8u) == 0x1000 && local_gap <= (unsigned)(hi - lo);
}

/* The RSP can reach BREAK while DMA is still filling IMEM. Bracket the cursor
 * with status reads to establish whether the transfer was active when the CPU
 * sampled it. */
static bool imem_break_trial(struct imem_break_trial *t, unsigned arm)
{
    const bool dma = arm != BREAK_CONTROL, outstanding = arm == BREAK_OUTSTANDING;
    const uint32_t prior_end = physical(commands) + sizeof commands;
    const uint32_t late = physical(break_late_commands), late_end = late + sizeof break_late_commands;
    uint32_t launch = SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_SET_INTR_BREAK |
                      SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_SSTEP |
                      SP_WSTATUS_CLEAR_INTR | (dma ? SP_WSTATUS_CLEAR_SIG2 : SP_WSTATUS_SET_SIG2);
    if (!accu_overlap_si_stage())
        goto timeout;
    accu_imem_break_reset(&imem_break_geometry, dma);

    if (!outstanding) {
        submit_dp();
        if (!accu_rdp_wait_dp())
            goto timeout;
        ack_dp();
    }
    if (!wait_line(PHASE - 2) || !wait_line(PHASE))
        goto timeout;
    if (outstanding)
        submit_dp();

    const uint32_t start = TICKS_READ();
    *sp_status = launch;
    dma_barrier();
    t->beam = vi[4];
    t->launch_dpc = dpc[DPC_STATUS];
    t->launch_current = dpc[DPC_CURRENT];
    t->launch_mi = *mi_interrupt;
    enum { BREAK_SI_DELAY = 4096 };
    if (outstanding && !imem_break_wait(t, start, 0, BREAK_OLD_DP, MI_DP))
        goto timeout;

    while (TICKS_READ() - start < BREAK_SI_DELAY) {}
    uint32_t issue = TICKS_READ() - start;
    si_regs[1] = 0x1fc007c0;
    dma_barrier();
    t->si_issue = TICKS_READ() - start;
    if (!imem_break_wait(t, start, issue, BREAK_SI, MI_SI))
        goto timeout;

    uint32_t release = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_SET_SIG0;
    dma_barrier();
    if (!imem_break_wait(t, start, release, BREAK_FIRST_SP, MI_SP))
        goto timeout;

    /* Offer the second list after SP1 ACK and before rearming SP2. */
    dpc[DPC_START] = late;
    dma_barrier();
    dp_inflight = true;
    dpc[DPC_END] = late_end;
    dma_barrier();
    t->late_end = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_SET_SIG0 |
                 (dma ? SP_WSTATUS_SET_INTR_BREAK : SP_WSTATUS_CLEAR_INTR_BREAK);
    dma_barrier();

    if (!imem_break_wait(t, start, t->late_end, BREAK_SECOND_SP, dma ? MI_SP : 0) ||
        !imem_break_wait(t, start, t->late_end, BREAK_LATE_DP, MI_DP))
        goto timeout;
    while ((*sp_status & SP_STATUS_DMA_BUSY) && TICKS_READ() - start < TICKS_FROM_MS(20))
        ;
    t->final_status = *sp_status;
    t->final_dram = sp_regs[1];
    t->final_mem = sp_regs[0];
    t->final_mi = *mi_interrupt;

    if (t->final_status & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))
        goto timeout;

    const struct imem_break_edge *old = &t->edge[BREAK_OLD_DP], *si = &t->edge[BREAK_SI];
    const struct imem_break_edge *first = &t->edge[BREAK_FIRST_SP];
    const struct imem_break_edge *dp = &t->edge[BREAK_LATE_DP];
    if ((t->beam & 0x3feu) != PHASE || ((t->launch_dpc & DPC_BUSY) != 0) != outstanding ||
        (t->launch_mi & (MI_DP | MI_SP)) ||
        (outstanding ? old->irq.hi >= si->irq.lo || old->dpc_current != prior_end ||
                       (old->irq.after_ack & MI_DP) : t->launch_current != prior_end || old->irq.hi))
        t->failed |= 2;
    if (t->si_issue > BREAK_SI_DELAY + 256 || t->si_guard || (si->irq.mi & (MI_DP | MI_SI | MI_SP)) != MI_SI ||
        (si->irq.after_ack & MI_SI) || si->irq.hi >= first->irq.lo ||
        (si->sp.status & 0xfu) != (dma ? SP_STATUS_DMA_BUSY : 0) ||
        (dma && !imem_break_active(si->sp.dram_before, si->sp.mem, si->sp.dram_after)))
        t->failed |= 4;

    if ((dp->irq.mi & (MI_DP | MI_SP)) != MI_DP || (dp->irq.after_ack & MI_DP) ||
        (dp->sp.status & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) || dp->dpc_current != late_end)
        t->failed |= 8;

    volatile const uint32_t *witness = (void *)0xa4000000;
    const uint32_t status_mask = 0x7fu | SP_STATUS_SIG1 | SP_STATUS_SIG2;
    for (unsigned n = 0; n < 2; ++n) {
        const struct imem_break_edge *e = &t->edge[BREAK_FIRST_SP + n];
        const bool irq = dma || n == 0;
        uint32_t expected = 3 | (irq ? SP_STATUS_INTERRUPT_ON_BREAK : 0) |
                           (dma ? SP_STATUS_DMA_BUSY : SP_STATUS_SIG2);
        if ((e->irq.mi & (MI_SP | MI_DP | MI_SI)) != (irq ? MI_SP : 0) || (e->irq.after_ack & MI_SP) ||
            (e->sp.status & status_mask) != expected || (e->status_after & status_mask) != expected ||
            e->sp.pc != imem_break_geometry.break_pc)
            t->failed |= 16;

        for (unsigned j = 0; j < 5; ++j)
            t->rsp[n][j] = witness[n * 5 + j];
        const uint32_t *s = t->rsp[n];
        if (s[0] != dma || s[4] != dma ||
            (dma && !imem_break_active(s[1], s[2], s[3])))
            t->failed |= 32;
    }
    if ((t->final_mi & (MI_DP | MI_SP | MI_SI)) || (t->final_status & 0xfu) != 3 ||
        (dma && (t->final_dram != imem_break_geometry.end || !accu_imem_break_payload())))
        t->failed |= 64;
    return true;

timeout:
    t->failed |= 1;
    return false;
}

__attribute__((cold)) static void imem_break_case(struct accu_result *result)
{
    imem_break_count = 0;
    memset(imem_break_trials, 0, sizeof imem_break_trials);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if (!accu_overlap_si_claim(result, &imem_break_connected))
        return;
    owned_si = true;
    accu_on_cleanup(restore_imem_break_overlap);

    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_imem_break_overlap);
    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_imem_break_overlap);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");

    if (!accu_imem_break_prepare(result, &imem_break_geometry))
        return;
    configure_vi();
    prepare_fill_commands(commands);
    prepare_fill_commands(break_late_commands);
    data_cache_hit_writeback_invalidate(draw, sizeof draw);
    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        imem_break_count = n + 1;

        for (unsigned arm = 0; arm < BREAK_ARMS; ++arm) {
            struct imem_break_trial *t = &imem_break_trials[n][arm];
            bool complete = imem_break_trial(t, arm);
            failed |= t->failed << (arm * 8);
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_imem_break(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < imem_break_count; ++n)
        for (unsigned arm = 0; arm < BREAK_ARMS; ++arm) {
            const struct imem_break_trial *t = &imem_break_trials[n][arm];
            if (!t->beam && !t->failed)
                continue;
            emit(chunk, "ACCU64/1 IMEMBREAK %u %u %u %02x %x %06x %06x %u %03x %06x %02x %u %u %03x %04x %06x %02x %03x\n",
                 SP_IMEM_BREAK_ID, n, arm, t->failed, imem_break_connected, imem_break_geometry.source, imem_break_geometry.end,
                 t->beam, t->launch_dpc, t->launch_current, t->launch_mi, t->si_issue,
                 t->late_end, t->final_status, t->final_mem, t->final_dram, t->final_mi, t->si_guard);
            for (unsigned i = 0; i < BREAK_EVENTS; ++i) {
                const struct imem_break_edge *e = &t->edge[i];
                if (!e->irq.hi)
                    continue;
                emit(chunk, "ACCU64/1 IMEMBREAKEDGE %u %u %u %u %u %u %02x %02x %03x %06x"
                            " %u %u %03x %03x %03x %06x %04x %06x\n",
                     SP_IMEM_BREAK_ID, n, arm, i, e->irq.lo, e->irq.hi, e->irq.mi, e->irq.after_ack,
                     e->dpc_status, e->dpc_current, e->sp.lo, e->sp.hi, e->sp.status, e->status_after,
                     e->sp.pc, e->sp.dram_before, e->sp.mem, e->sp.dram_after);
            }
            for (unsigned i = 0; i < 2; ++i) {
                const uint32_t *s = t->rsp[i];
                emit(chunk, "ACCU64/1 IMEMBREAKRSP %u %u %u %u %u %06x %04x %06x %u\n",
                     SP_IMEM_BREAK_ID, n, arm, i, s[0], s[1], s[2], s[3], s[4]);
            }
        }
}

enum { PAIR_FIRST, PAIR_START, PAIR_PREFIX, PAIR_SP, PAIR_DP, PAIR_EVENTS };
enum { PAIR_ARMS = 3, PAIR_DRAINED_GATE = 2 };
enum { PAIR_PREFIX_POLL_PERIOD = 128 };

struct dma_pair_trial {
    struct imem_dpc_edge edge[PAIR_EVENTS];
    struct overlap_sp_sample busy;
    uint32_t release, first_mem, first_dram, final_mem, final_dram, status, pc, ack;
    uint32_t words[5], failed;
};
static struct dma_pair_trial dma_pairs[OVERLAP_REPEATS][PAIR_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_dma_pair_trace")));
static struct dma_pair_geometry dma_pair_geometry;
static bool pair_reusable;

void accu_dma_pair_reset(void)
{
    pair_reusable = false;
}

static const unsigned pair_spacing[] = {0, 2048, 2048};

static void restore_dma_pair_overlap(void)
{
    if (owned_sp) {
        accu_dma_pair_restore();
        owned_sp = false;
    }
    restore_overlap();
}

static bool dma_pair_wait(struct dma_pair_trial *r, unsigned state, uint32_t start,
                          uint32_t last_clear)
{
    do {
        uint32_t status = *sp_status;
        uint32_t mi = *mi_interrupt;
        uint32_t now = TICKS_READ() - start;
        if (state == PAIR_START && !r->busy.hi && (status & SP_STATUS_DMA_BUSY))
            r->busy = sample_sp(start, NULL);

        if (state == PAIR_SP) {
            if ((mi & MI_SP) && !r->edge[PAIR_SP].hi) {
                imem_dpc_capture(&r->edge[PAIR_SP], last_clear, now, mi);
                r->status = *sp_status;
                r->pc = *sp_pc;
            }
            if ((mi & MI_DP) && !r->edge[PAIR_DP].hi)
                imem_dpc_capture(&r->edge[PAIR_DP], last_clear, now, mi);
            if (r->edge[PAIR_SP].hi && r->edge[PAIR_DP].hi)
                return true;
        } else {
            bool observed = state == PAIR_FIRST ? (status & (SP_STATUS_SIG1 | SP_STATUS_DMA_BUSY)) == SP_STATUS_SIG1 :
                            (status & SP_STATUS_SIG2) != 0;
            if (observed) {
                imem_dpc_capture(&r->edge[state], last_clear, TICKS_READ() - start, mi);
                return true;
            }
            if (mi & (MI_SP | MI_DP))
                return false;
        }
        last_clear = now;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

static __attribute__((noinline)) bool dma_pair_wait_prefix(struct imem_dpc_edge *edge, uint32_t start,
                                                          uint32_t release, uint32_t prefix)
{
    uint32_t last_clear = release;
    for (uint32_t cut = release + PAIR_PREFIX_POLL_PERIOD; cut < TICKS_FROM_MS(20);
         cut += PAIR_PREFIX_POLL_PERIOD) {
        uint32_t now;
        do {
            now = TICKS_READ() - start;
        } while (now < cut);

        const uint32_t mi = *mi_interrupt;
        if (dpc[DPC_CURRENT] == prefix && !(dpc[DPC_STATUS] & (START_VALID | END_VALID))) {
            imem_dpc_capture(edge, last_clear, TICKS_READ() - start, mi);
            return true;
        }
        if (mi & (MI_SP | MI_DP))
            return false;
        last_clear = now;
    }
    return false;
}

static bool dma_pair_run(struct dma_pair_trial *r, unsigned arm, uint32_t base)
{
    if (!prime_imem_dpc(base))
        goto timeout;
    accu_dma_pair_stage(&dma_pair_geometry, base, pair_spacing[arm], arm == PAIR_DRAINED_GATE);
    uint32_t start = TICKS_READ();
    accu_rsp_yield_start(RSP_GFX_ENTRY, false);
    if (!dma_pair_wait(r, PAIR_FIRST, start, 0))
        goto timeout;
    r->first_mem = sp_regs[0];
    r->first_dram = sp_regs[1];

    if (r->first_mem || r->first_dram != dma_pair_geometry.dmem_end)
        r->failed |= 2;

    r->release = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_SET_SIG0;
    dma_barrier();
    if (!dma_pair_wait(r, PAIR_START, start, r->release))
        goto timeout;

    const struct imem_dpc_edge *offer = &r->edge[PAIR_START];
    uint32_t range = offer->start;
    const uint32_t expected = base + (arm == PAIR_DRAINED_GATE ? DMA_PAIR_NEW : DMA_PAIR_OLD);
    if (range != expected || !r->busy.hi)
        r->failed |= 4;
    if (range != base + DMA_PAIR_OLD && range != base + DMA_PAIR_NEW)
        goto timeout;
    if ((offer->status & (START_VALID | END_VALID)) != START_VALID ||
        offer->current != base + 8 || offer->end != base + 8 || (offer->mi & (MI_SP | MI_DP)))
        r->failed |= 8;

    dp_inflight = true;
    uint32_t release = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_SET_SIG0;
    dma_barrier();
    uint32_t prefix = range + 8, end = range + 16;
    if (!dma_pair_wait_prefix(&r->edge[PAIR_PREFIX], start, release, prefix))
        goto timeout;
    const struct imem_dpc_edge *accepted = &r->edge[PAIR_PREFIX];
    if (accepted->start != range || accepted->end != prefix || (accepted->mi & (MI_SP | MI_DP)))
        r->failed |= 16;

    release = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_CLEAR_SIG0;
    dma_barrier();
    if (!dma_pair_wait(r, PAIR_SP, start, release))
        goto timeout;
    const struct imem_dpc_edge *dp = &r->edge[PAIR_DP];
    if (dp->start != range || dp->end != end || dp->current != end || (dp->status & DPC_BUSY) ||
        (r->status & 0x43u) != 0x43u || r->pc != dma_pair_geometry.pc)
        r->failed |= 32;
    ack_dp();
    *sp_status = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack = *mi_interrupt;

    while ((*sp_status & SP_STATUS_DMA_BUSY) && TICKS_READ() - start < TICKS_FROM_MS(20))
        ;
    if (*sp_status & (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL))
        goto timeout;
    r->final_mem = sp_regs[0];
    r->final_dram = sp_regs[1];
    bool payload = accu_dma_pair_payload(r->words);
    if (r->final_mem != 0x13f0 || r->final_dram != dma_pair_geometry.imem_end ||
        sp_regs[2] != 0xff800ff8u || (r->ack & (MI_SP | MI_DP)) ||
        !payload || r->words[2] != range - base)
        r->failed |= 64;
    return true;

timeout:
    r->failed |= 1;
    return false;
}

__attribute__((cold)) static void collect_dma_pair(struct accu_result *result,
                                                   struct dma_pair_trial trials[][PAIR_ARMS])
{
    memset(trials, 0, sizeof dma_pairs);
    if (get_memory_size() < 8 * 1024 * 1024) {
        accu_skip(result, 2);
        return;
    }
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;

    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_dma_pair_overlap);
    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_dma_pair_overlap);
    if (!accu_dma_pair_prepare(&dma_pair_geometry)) {
        accu_exact(result, 1, 0);
        return;
    }

    memset(commands, 0, sizeof commands);
    commands[0] = commands[4] = commands[8] = 0xe9000000u;
    data_cache_hit_writeback(commands, sizeof commands);
    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        for (unsigned arm = 0; arm < PAIR_ARMS; ++arm) {
            struct dma_pair_trial *r = &trials[n][arm];
            bool complete = dma_pair_run(r, arm, physical(commands));
            failed |= r->failed << (arm * 8);
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void dma_pair_case(struct accu_result *result)
{
    collect_dma_pair(result, dma_pairs);
    pair_reusable = result->kind == ACCU_EQUAL;
}

__attribute__((cold)) static void dma_pair_start_to_nop(struct accu_result *result)
{
    const struct dma_pair_trial (*trials)[PAIR_ARMS] = dma_pairs;
    struct dma_pair_trial local[OVERLAP_REPEATS][PAIR_ARMS];
    if (!pair_reusable) {
        collect_dma_pair(result, local);
        if (result->kind != ACCU_EQUAL)
            return;
        trials = local;
    }

    struct accu_result score = {0};
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        const struct imem_dpc_edge *edges = trials[n][0].edge;
        const struct imem_dpc_edge *start = &edges[PAIR_START], *nop = &edges[PAIR_PREFIX];
        if (!start->hi || !nop->hi) {
            accu_skip(result, 1);
            return;
        }
        int32_t lo = (int32_t)nop->lo - (int32_t)start->hi;

        int32_t hi = (int32_t)nop->hi - (int32_t)start->lo;
        accu_timing_check(&score, (lo + hi) / 2, 120000, 132000);
    }
    *result = score;
}

__attribute__((cold)) static void emit_dma_pair(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < PAIR_ARMS; ++arm) {
            const struct dma_pair_trial *r = &dma_pairs[n][arm];
            if (!r->edge[PAIR_FIRST].hi && !r->failed)
                continue;
            emit(chunk, "ACCU64/1 DMAPAIR %u %u %u %02x %06x %u %u %04x %06x %04x %06x %03x %03x %02x\n",
                 SP_DMA_PAIR_ID, n, arm, r->failed, dma_pair_geometry.source, pair_spacing[arm], r->release,
                 r->first_mem, r->first_dram, r->final_mem, r->final_dram, r->status, r->pc, r->ack);
            emit(chunk, "ACCU64/1 DMAPAIRWORDS %u %u %u %08x %08x %08x %08x %08x\n",
                 SP_DMA_PAIR_ID, n, arm, r->words[0], r->words[1], r->words[2], r->words[3], r->words[4]);
            if (r->busy.hi)
                emit_sp(SP_DMA_PAIR_ID, n, arm, 0, &r->busy, chunk, emit);
            for (unsigned i = 0; i < PAIR_EVENTS; ++i) {
                const struct imem_dpc_edge *e = &r->edge[i];
                if (e->hi)
                    emit(chunk, "ACCU64/1 DMAPAIREDGE %u %u %u %u %u %u %06x %06x %06x %03x %02x\n",
                         SP_DMA_PAIR_ID, n, arm, i, e->lo, e->hi, e->start, e->end, e->current, e->status, e->mi);
            }
        }
}

#include "dma_pair_admission.inc"

enum { SERIAL_ARMS = 2, SERIAL_PROBES = 4, SERIAL_MODES = SERIAL_PROBES + 1 };
static const uint32_t serial_targets[SERIAL_PROBES] = {6000, 40000, 84000, 180000};

struct dma_serial_trial {
    struct onset_edge admit, drain;
    struct overlap_sp_sample probe;
    uint32_t beam, len, status_after, done, short_word, expected, failed;
    int32_t first, last;
};

static struct dma_serial_trial dma_serial[OVERLAP_REPEATS][SERIAL_ARMS][SERIAL_MODES]
    __attribute__((section(".gnu.linkonce.b.accu64_dma_serial")));
static struct dma_pair_geometry dma_serial_geometry;
static unsigned dma_serial_count;

static bool wait_serial_drain(struct dma_serial_trial *t, uint32_t start, bool measure)
{
    uint32_t last = 0;
    while (TICKS_READ() - start < TICKS_FROM_MS(20)) {
        const uint32_t before = TICKS_READ() - start;
        const uint32_t status = *sp_status;
        if (measure && !t->admit.hi && (status & SP_STATUS_DMA_BUSY) &&
            (sp_regs[2] & 0xff800000u) == 0xff800000u) {
            t->admit = (struct onset_edge){last, TICKS_READ() - start, status};
        }

        if (measure && t->admit.hi && !t->drain.hi && !(status & SP_STATUS_DMA_BUSY))
            t->drain = (struct onset_edge){last, TICKS_READ() - start, status};
        if ((status & (SP_STATUS_SIG1 | 0xfu)) == (SP_STATUS_SIG1 | 3u)) {
            t->done = TICKS_READ() - start;
            return true;
        }
        last = before;
    }
    return false;
}

/* Use the drained transfer as the serial reference. A cursor observed after both
 * operations completed cannot tell us whether the second request had to wait. */
static bool dma_serial_trial(struct dma_serial_trial *t, unsigned arm, unsigned mode)
{
    t->expected = accu_dma_serial_stage(&dma_serial_geometry, arm != 0);
    t->first = t->last = -1;
    if (!wait_line(PHASE - 2) || !wait_line(PHASE)) {
        t->failed = 1;
        return false;
    }
    t->beam = vi[4];

    const uint32_t target = mode ? serial_targets[mode - 1] : 0;
    uint32_t start = TICKS_READ();
    *sp_status = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 |
                 SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    dma_barrier();
    if (target) {
        while (TICKS_READ() - start < target) {}
        t->probe = sample_sp(start, NULL);
        t->len = sp_regs[2];
        t->status_after = *sp_status;
        t->probe.hi = TICKS_READ() - start;

        const bool giant = (t->len & 0xff800000u) == 0xff800000u;
        if (giant) {
            t->first = wrapping_position(dma_serial_geometry.source, dma_serial_geometry.dmem_end, t->probe.dram_before);
            t->last = wrapping_position(dma_serial_geometry.source, dma_serial_geometry.dmem_end, t->probe.dram_after);
        }
        if (mode == SERIAL_PROBES) {
            if (!giant || (t->probe.status & 0xfu) != 3 || (t->status_after & 0xfu) != 3 ||
                !((t->probe.status & t->status_after) & SP_STATUS_SIG1) ||
                t->probe.mem || t->probe.dram_before != dma_serial_geometry.dmem_end ||
                t->probe.dram_after != dma_serial_geometry.dmem_end)
                t->failed |= 8;
        } else if (mode == 1 && arm) {
            if (giant || ((t->probe.status | t->status_after) & SP_STATUS_SIG1))
                t->failed |= 8;
        } else {
            unsigned gap = (t->probe.mem - (unsigned)t->first) & 0xfffu;
            if (t->first <= 0 || t->last < t->first || t->probe.mem >= 4096 ||
                gap > (unsigned)(t->last - t->first) ||
                (t->probe.status & 0xfu) != SP_STATUS_DMA_BUSY ||
                (t->status_after & 0xfu) != SP_STATUS_DMA_BUSY)
                t->failed |= 8;
        }
    }

    if (!wait_serial_drain(t, start, mode == 0))
        goto timeout;
    if (!mode) {
        static const uint32_t onset_min[] = {2400, 8700}, onset_max[] = {3100, 10000};
        if (!t->admit.hi || t->drain.lo <= t->admit.hi || !t->drain.hi) {
            t->failed |= 2;
        } else {
            if ((!accu_timing_at_least(t->admit.lo, onset_min[arm]) ||
                 !accu_timing_at_most(t->admit.hi, onset_max[arm])))
                t->failed |= 32;
            if ((!accu_timing_at_least(t->drain.lo - t->admit.hi, 119000) ||
                 !accu_timing_at_most(t->drain.hi - t->admit.lo, 128000)))
                t->failed |= 64;
        }
    }

    bool payload = accu_dma_serial_payload(&t->short_word, t->expected);
    if (!payload || sp_regs[0] || sp_regs[1] != dma_serial_geometry.dmem_end ||
        sp_regs[2] != 0xff800ff8u || (*mi_interrupt & MI_SP))
        t->failed |= 16;
    return true;

timeout:
    if (t->beam && !t->probe.hi)
        t->probe = sample_sp(start, &t->status_after);
    t->failed |= 1;
    return false;
}

__attribute__((cold)) static void dma_serial_case(struct accu_result *result)
{
    accu_timing_relative();
    dma_serial_count = 0;
    memset(dma_serial, 0, sizeof dma_serial);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if (get_memory_size() < 8 * 1024 * 1024 || (dpc[DPC_STATUS] & DPC_BUSY) ||
        *ai || (ai[2] & AI_FIFO)) {
        accu_skip(result, 2);
        return;
    }

    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_dma_pair_overlap);
    if (!accu_dma_pair_prepare(&dma_serial_geometry)) {
        accu_exact(result, 1, 0);
        return;
    }
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    configure_vi();
    vi[9] = 0;
    dma_barrier();

    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n) {
        dma_serial_count = n + 1;
        for (unsigned i = 0; i < SERIAL_ARMS; ++i) {
            unsigned arm = i ^ (n & 1);
            for (unsigned mode = 0; mode < SERIAL_MODES; ++mode) {
                struct dma_serial_trial *t = &dma_serial[n][arm][mode];
                bool complete = dma_serial_trial(t, arm, mode);
                const struct dma_serial_trial *earlier = &dma_serial[n][arm][2];
                if (mode == 3 && !earlier->failed && !t->failed) {
                    int32_t dt_max = (int32_t)(t->probe.hi - earlier->probe.lo);
                    int32_t dt_min = (int32_t)(t->probe.lo - earlier->probe.hi);
                    if ((!accu_timing_at_least(t->first - earlier->last, 8 * dt_max) ||
                         !accu_timing_at_most(t->last - earlier->first, 9 * dt_min)))
                        t->failed |= 128;
                }
                failed |= (t->failed & ~UINT32_C(224)) << (arm * 8);
                if (!complete)
                    goto done;
            }
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_dma_serial(struct text_chunk *chunk, overlap_text_line emit)
{
    for (unsigned n = 0; n < dma_serial_count; ++n)
        for (unsigned arm = 0; arm < SERIAL_ARMS; ++arm)
            for (unsigned mode = 0; mode < SERIAL_MODES; ++mode) {
                const struct dma_serial_trial *t = &dma_serial[n][arm][mode];
                if (!t->beam && !t->failed)
                    continue;
                emit(chunk, "ACCU64/1 DMASERIAL %u %u %u %u %02x %06x %u %08x %08x %u\n",
                     SP_DMA_SERIAL_ID, n, arm, mode, t->failed, dma_serial_geometry.source,
                     t->beam, t->expected, t->short_word, t->done);
                if (mode) {
                    emit_sp(SP_DMA_SERIAL_ID, n, arm, mode, &t->probe, chunk, emit);
                    emit(chunk, "ACCU64/1 DMASERIALPOS %u %u %u %u %u %08x %03x %+d %+d\n",
                         SP_DMA_SERIAL_ID, n, arm, mode, serial_targets[mode - 1], t->len,
                         t->status_after, t->first, t->last);
                } else {
                    if (t->probe.hi)
                        emit_sp(SP_DMA_SERIAL_ID, n, arm, mode, &t->probe, chunk, emit);
                    emit(chunk, "ACCU64/1 DMASERIALEDGE %u %u %u %u %u %03x %u %u %03x\n",
                         SP_DMA_SERIAL_ID, n, arm, t->admit.lo, t->admit.hi, t->admit.status,
                         t->drain.lo, t->drain.hi, t->drain.status);
                }
            }
}

#include "si/si_sp_publication.inc"
#include "si/si_sp_halted.inc"

void accu_overlap_emit(unsigned id, struct text_chunk *chunk, overlap_text_line emit)
{
    if (id == SI_SP_HALTED_ID) {
        emit_si_sp_halted(chunk, emit);
        return;
    }
    if (id == SI_SP_PUBLICATION_ID) {
        emit_si_sp_publication(chunk, emit);
        return;
    }

    if (id == SP_IMEM_BRANCH_ID) {
        accu_rsp_imem_branch_emit(chunk, emit);
        return;
    }
    if (id == SP_IMEM_RETIRE_ID || id == SP_IMEM_RETIRE_BLANK_ID || id == SP_IMEM_RETIRE_SCANOUT_ID) {
        accu_rsp_imem_retire_emit(id, chunk, emit);
        return;
    }
    if (id == SP_IMEM_SLOT_ID) {
        accu_rsp_imem_slot_emit(chunk, emit);
        return;
    }

    if (id == SP_IMEM_CURSOR_ID) {
        accu_rsp_imem_cursor_emit(chunk, emit);
        return;
    }
    if (id == SP_IMEM_OFFER_ID) {
        accu_rsp_imem_offer_emit(chunk, emit);
        return;
    }
    if (id == SP_IMEM_MIXED_ID || id == SP_IMEM_MIRROR_ID) {
        accu_rsp_imem_mixed_emit(id, chunk, emit);
        return;
    }

    if (id == SP_IMEM_QUEUE_ID) {
        accu_rsp_imem_queue_emit(chunk, emit);
        return;
    }
    if (id == SP_DMA_SERIAL_ID) {
        emit_dma_serial(chunk, emit);
        return;
    }
    if (id == SP_DMA_PAIR_ID) {
        emit_dma_pair(chunk, emit);
        return;
    }

    if (id == SP_IMEM_BREAK_ID) {
        emit_imem_break(chunk, emit);
        return;
    }
    if (id == SP_IMEM_VIS_ID) {
        accu_rsp_imem_visibility_emit(chunk, emit);
        return;
    }
    if (id == SP_IMEM_MAX_ID || id == SP_IMEM_COMPACT_ID) {
        accu_rsp_max_imem_emit(id, chunk, emit);
        return;
    }

    if (id == SP_IMEM_DPC_ID) {
        emit_imem_dpc(chunk, emit);
        return;
    }
    if (id == SI_DP_VI_ID) {
        emit_vic(chunk, emit);
        return;
    }
    if (id == PRIOR_DP_SP_ID) {
        emit_prior_release(chunk, emit);
        return;
    }

    if (id == SI_AI_DP_ID) {
        emit_audio_order(chunk, emit);
        return;
    }
    if (id != SI_SP_DP_ID && id != SI_SP_AI_ID)
        return;
    bool audio = id == SI_SP_AI_ID;
    const struct overlap_trace *trace = audio ? &audio_overlap : &overlap;
    if (!trace->count)
        return;

    const struct overlap_sp_geometry *g = &trace->geometry;
    emit(chunk, "ACCU64/1 OVERLAP %u %u %06" PRIx32 " %06" PRIx32 " %06" PRIx32 " %06" PRIx32
                " %03" PRIx32 " %03" PRIx32 "\n",
         id, trace->connected, g->first, g->first_end, g->second, g->second_end, g->launch_pc, g->terminal_pc);
    for (unsigned n = 0; n < trace->count; ++n) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct overlap_trial *t = &trace->trials[n][arm];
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
            if (audio) {
                const struct audio_trial *a = &audio_samples[n][arm];
                emit(chunk, "ACCU64/1 OVERLAPAI %u %u %u %03x %08x %03x %08x %08x %08x %08x\n",
                     id, n, arm, a->launch_len, a->launch_status, a->si_status_after,
                     a->terminal[0], a->terminal[1], a->terminal[2], a->terminal[3]);
                for (unsigned i = 0; i < CHECKPOINTS; ++i) {
                    const struct audio_mark *m = &a->marks[i];
                    emit_sp(id, n, arm, i + 2, &m->sp, chunk, emit);
                    emit(chunk, "ACCU64/1 OVERLAPAIMARK %u %u %u %u %u %03x %03x %08x %+d\n",
                         id, n, arm, i + 2, checkpoints[i], m->status_after,
                         m->ai_len, m->ai_status, m->bytes);
                }
            }
        }

        const struct overlap_trial *a = &trace->trials[n][0], *b = &trace->trials[n][1];
        if (!a->events[EVENT_SI].hi || !b->events[EVENT_SI].hi)
            continue;
        int32_t latency2[2];
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct overlap_trial *t = &trace->trials[n][arm];
            const struct overlap_event *e = &t->events[EVENT_SI];
            latency2[arm] = (int32_t)(e->lo + e->hi - t->trigger_lo - t->trigger_hi);
        }
        emit(chunk, "ACCU64/1 OVERLAPDELTA %u %u %+" PRId32 " %+" PRId32 "\n",
             id, n, latency2[1] - latency2[0],
             a->first_bytes >= 0 && b->first_bytes >= 0 ? b->first_bytes - a->first_bytes : INT32_MIN);

        if (audio && a->events[EVENT_SP].hi && b->events[EVENT_SP].hi) {
            const struct overlap_event *sa = &a->events[EVENT_SP], *sb = &b->events[EVENT_SP];
            const struct overlap_event *ia = &a->events[EVENT_SI], *ib = &b->events[EVENT_SI];
            int32_t sp2 = (int32_t)(sb->lo + sb->hi) - (int32_t)(sa->lo + sa->hi);
            int32_t si2 = (int32_t)(ib->lo + ib->hi) - (int32_t)(ia->lo + ia->hi);
            emit(chunk, "ACCU64/1 OVERLAPAIDELTA %u %u %+d %+d %+d\n", id, n, si2, sp2, sp2 - si2);
        }
    }
    if (audio)
        emit_onset(chunk, emit);
}

void accu_wire_device_overlap_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

const struct accu_test_service service_385 = {
    .order = 5, .reset = accu_dma_pair_reset
};

const struct accu_test_meta accu_meta_385 = {
    .service = &service_385
};

static const struct accu_parameter_range ranges_396[] = {
    {SP_IMEM_TURN_SCOPE, SP_IMEM_TURN_SCOPE, 1, "Incoming IMEM loop"},
};
static const struct accu_parameters parameters_396 = {.ranges=ranges_396, .range_count=1};
extern const struct accu_test_meta accu_meta_1108;
const struct accu_test_meta accu_meta_396 = {.parameters=&parameters_396};
extern const struct accu_test_meta accu_meta_1046;

ACCU_TEST_TABLE(accu_overlap_tests) = {
    {SP_IMEM_DPC_ID, "rdp.rsp-imem-overlay-admission", imem_dpc_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_385},
    ACCU_EXPANSION_TEST(SP_IMEM_MAX_ID, "rsp.imem-maximal-next-fetch", accu_rsp_max_imem,
                        .emit = accu_wire_device_overlap_report),
    {SP_IMEM_COMPACT_ID, "rsp.imem-next-fetch-64-rows", accu_rsp_compact_imem,
     .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1046},
    {SP_IMEM_VIS_ID, "rsp.imem-row-operand-visibility", accu_rsp_imem_visibility,
     .emit = accu_wire_device_overlap_report},
    ACCU_EXPANSION_TEST(SP_IMEM_BREAK_ID, "rsp.imem-dma-break-dp-overlap", imem_break_case,
                        .emit = accu_wire_device_overlap_report),
    ACCU_EXPANSION_TEST(SP_DMA_PAIR_ID, "rdp.sequential-wrapping-dma-gate", dma_pair_case,
                        .emit = accu_wire_device_overlap_report),
    ACCU_ON_DEMAND(SP_DMA_PAIR_ADMISSION_ID, "rsp.sequential-wrapping-read-admission", dma_pair_admission_case,
                   .expansion = true, .emit = accu_pair_admission_report),
    ACCU_EXPANSION_TEST(DMA_PAIR_ADMISSION_SHORT_ID, "rsp.wrapping-read-admission (Count)", dma_pair_admission_short,
                        .flags = ACCU_TEST_QUIET, .emit = accu_pair_admission_report,
                        .meta = &accu_meta_1576),
    ACCU_EXPANSION_TEST(DMA_PAIR_PRESSURE_ID, "rsp.wrapping-read-poll-pressure (Count)", dma_pair_pressure_default,
                        .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(DMA_PAIR_CADENCE_ID, "rsp.wrapping-read-status-cadence (Count)", dma_pair_cadence_default,
                        .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(SP_DMA_SERIAL_ID, "rsp.serial-dma-before-wrapping-read [ppm]", dma_serial_case,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_SLOW),
    ACCU_EXPANSION_TEST(SP_IMEM_QUEUE_ID, "rsp.imem-wrapping-queued-write", accu_rsp_imem_queue,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(SP_IMEM_OFFER_ID, "rsp.imem-fetch-before-queued-dma", accu_rsp_imem_offer,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(SP_DMA_PAIR_TIMING_ID, "rdp.seq-dma.start-to-nop", dma_pair_start_to_nop,
                        .emit = accu_wire_device_overlap_report),
    ACCU_EXPANSION_TEST(SP_IMEM_CURSOR_ID, "rsp.imem-wr-len-offer-cursor", accu_rsp_imem_cursor_select,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta=&accu_meta_396),
    ACCU_EXPANSION_TEST(SP_IMEM_SLOT_ID, "rsp.imem-same-slot-producer", accu_rsp_imem_slot,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(SP_IMEM_RETIRE_ID, "rsp.imem-retirement-under-dma", accu_rsp_imem_retire,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW),
    ACCU_EXPANSION_TEST(SP_IMEM_BRANCH_ID, "rsp.imem-same-address-branch [ppm]", accu_rsp_imem_branch,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW),
    {SI_SP_DP_ID, "si.sp-dma-with-prior-dp [ppm]", overlap_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET},
    {SI_SP_AI_ID, "si.sp-dma-with-ai-fifo [ppm]", audio_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET},
    {SI_AI_DP_ID, "si.audio-prior-dp-order [ppm]", audio_order_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET},
    {PRIOR_DP_SP_ID, "rdp.prior-dp-at-sp-release", prior_release_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET},
    {SI_DP_VI_ID, "si.prior-dp-vi-second-retrace", vic_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    ACCU_EXPANSION_TEST(SP_IMEM_MIXED_ID, "rsp.imem-queued-incoming", accu_rsp_imem_mixed,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW,
                        .meta = &accu_meta_1108),
    ACCU_EXPANSION_TEST(SP_IMEM_MIXED_TIMING_ID, "rsp.imem-mixed-tail (Count)", accu_rsp_imem_mixed_timing,
                        .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(SP_IMEM_MIRROR_ID, "rsp.imem-queued-same-start", accu_rsp_imem_mirror,
                        .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET),
    {SI_SP_PUBLICATION_ID, "si.sp-source-row-publication", si_sp_publication_case,
     .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET},
    {SP_IMEM_RETIRE_BLANK_ID, "rsp.imem-retire.vi-blank", accu_rsp_imem_retire_blank, .observation = true,
     .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {SP_IMEM_RETIRE_SCANOUT_ID, "rsp.imem-retire.vi-scanout", accu_rsp_imem_retire_scanout, .observation = true,
     .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {0},
};
ACCU_TEST_TABLE(accu_si_sp_halted_tests) = {
    {SI_SP_HALTED_ID, "si.sp-halted-source-publication", si_sp_halted_case, .emit = accu_wire_device_overlap_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_wire_device_overlap_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_overlap_emit(id, chunk, line);
}
