#include "test_policy.h"
#include "rdp_test.h"
#include "dmem_bandwidth.h"
#include "rdp_vi_retrace.h"
#include "ai_setup.h"
#include "device_overlap.h"
#include "rdram_fixtures.h"

#include <inttypes.h>
#include <libdragon.h>

enum {
    PACED_WIDTH = 320, PACED_HEIGHT = 240, PACED_FILL_COUNT = 8,
    PACED_COMMAND_WORDS = 8 + PACED_FILL_COUNT * 6 + 2,
    PACED_VI_H = 0x006c02ec, PACED_VI_CONTROL = 0x13016,
    PACED_STEP = 2048, PACED_PIXEL = 0xbde7bde7,
    PACED_OFFER_LATE = 1u << 6,
};
enum {
    ACTIVE_PRIOR = 0, DRAINED_PRIOR, CPU_ONLY,
    RETRACE_MODES = 3, MI_VI = 8, RETRACE_LINE = 2,
    BUILD_COMMANDS = 256, BUILD_CHUNK = 32, PRIOR_WORDS = 12,
    BUILD_PRIME_LINES = 16, CACHE_LINE_WORDS = 4,
    BAND_HEIGHT = 64, OLD_PIXEL = 0x42314231, NEW_PIXEL = 0x79c379c3,
};

struct retrace_edge {
    struct rdp_vi_bracket tick;
    struct rdp_vi_snapshot device;
};

struct retrace_run {
    struct retrace_edge vi[3], dp[2];
    struct rdp_vi_snapshot ready;
    struct rdp_vi_bracket prior_end, next_end, arm;
    uint32_t launch_vi, build_vi, build_lo, build_hi, vi_before_ack, vi_after_ack;
    uint32_t dp_ack[2], dp_after_ack[2], pixel[3];
    uint32_t selected_vi, failed;
};

struct retrace_queue_trace {
    struct rdp_vi_bracket first_vi, next_vi, end, dp, receive;
    uint32_t entry, launch_vi, wait_vi, wait_dpc, wait_mi, dp_mi, dp_status, dp_current;
    uint32_t ack, after_ack, post, drop, before, dp_before, after, taken, next_message, failed;
};

static struct retrace_queue_trace queues[RETRACE_REPEATS][2];
static unsigned queue_count;

#define frame_commands ACCU_SCRATCH_ARRAY(frame_commands, uint32_t)
ACCU_SCRATCH_CHECK(frame_commands, (PRIOR_WORDS + 2 * BUILD_COMMANDS + 6) * sizeof(uint32_t), 16);
static struct retrace_run frames[RETRACE_REPEATS][RETRACE_MODES][2];
static unsigned frame_count;
static uint32_t saved_vi_mask;

enum { YIELD_REPEATS = 3, YIELD_ARMS = 3, YIELD_EVENTS = 5, MI_SP = 1, YIELD_PHASE = 192 };
struct yield_edge {
    struct rdp_vi_bracket tick;
    uint32_t mi, status, pc, end, current, dpc, service_lo, ack, after_ack;
};
struct yield_run {
    uint32_t beam, ai_launch, ai_final, ai_dp, segments, failed;
    struct rdp_vi_bracket release[YIELD_EVENTS], accepted, current;
    struct rdp_vi_snapshot acceptance;
    struct yield_edge sp[YIELD_EVENTS], dp;
};
static struct yield_run yields[YIELD_REPEATS][YIELD_ARMS];
enum { PREEMPT_ARMS = 2, AUDIO_FIRST = 8500, GRAPHICS_RESUME = 12500,
       AUDIO_REQUEST = 20000, AUDIO_SECOND = 36000, GRAPHICS_FINAL = 40500 };
struct preempt_run {
    struct yield_run trace;
    struct rdp_vi_bracket request, command;
    uint32_t request_start, request_status, post_command;
    struct rdp_vi_snapshot at_request;
};
static struct preempt_run preempts[YIELD_REPEATS][PREEMPT_ARMS];
enum { PRODUCER_LENGTHS = 2, PRODUCER_MODES = 2 };
static const unsigned producer_loops[PRODUCER_LENGTHS] = {2048, 8192};
struct producer_run {
    struct rdp_vi_bracket release, work, sp, dp, accepted, current;
    uint32_t beam, failed, sp_status, sp_pc, sp_dpc, sp_mi, dp_ack, sp_ack;
};
static struct producer_run producers[YIELD_REPEATS][PRODUCER_LENGTHS][PRODUCER_MODES];
enum census_mode { CENSUS_MI, CENSUS_CACHED, CENSUS_MI_MASK, CENSUS_SP, CENSUS_MODES };
enum census_context { CENSUS_IDLE, CENSUS_RUN, CENSUS_WAIT, CENSUS_CONTEXTS };
enum { CENSUS_SLOTS = 576, CENSUS_STEP = 240 };
struct census_run {
    struct rdp_vi_bracket release, sp, dp;
    uint32_t beam, failed, slots, max_late, cost_min, cost_max;
    uint32_t running, pc_changed, dma, pending, sp_ack, dp_ack;
};
/* Retained diagnostics; the live census uses the fixed scratch workspace. */
static struct census_run census[YIELD_REPEATS][CENSUS_CONTEXTS][CENSUS_MODES]
    __attribute__((section(".gnu.linkonce.b.accu64_sp_census")));
static unsigned yield_count, preempt_count, producer_count, census_count;
static uint32_t yield_end;
static bool yield_ai_owned;

static const unsigned offer_words[RDP_VI_OFFERS] = {20, 32, 44, PACED_COMMAND_WORDS};
#define paced_commands ACCU_SCRATCH_ARRAY(paced_commands, uint32_t)
ACCU_SCRATCH_CHECK(paced_commands, (PACED_COMMAND_WORDS) * sizeof(uint32_t), 16);
#define paced_pixels ACCU_SCRATCH_ARRAY(paced_pixels, uint32_t)
ACCU_SCRATCH_CHECK(paced_pixels, (PACED_WIDTH * PACED_HEIGHT / 2) * sizeof(uint32_t), 64);
#define paced_scanout ACCU_SCRATCH_ARRAY(paced_scanout, uint16_t)
ACCU_SCRATCH_CHECK(paced_scanout, (PACED_WIDTH * PACED_HEIGHT) * sizeof(uint16_t), 128);
#define timed_commands ACCU_SCRATCH_ARRAY(timed_commands, uint32_t)
#define timed_pixels ACCU_SCRATCH_ARRAY(timed_pixels, uint32_t)
#define timed_scanout ACCU_SCRATCH_ARRAY(timed_scanout, uint16_t)
#define retrace_commands ACCU_SCRATCH_ARRAY(retrace_commands, uint32_t)
ACCU_SCRATCH_CHECK(timed_commands, sizeof paced_commands, 16);
ACCU_SCRATCH_CHECK(timed_pixels, sizeof paced_pixels, 64);
ACCU_SCRATCH_CHECK(timed_scanout, sizeof paced_scanout, 128);
ACCU_SCRATCH_CHECK(retrace_commands, sizeof frame_commands, 16);
static volatile uint32_t *const paced_vi = (void *)0xa4400000;
static volatile uint32_t *const paced_ai = (void *)0xa4500000;
static uint32_t paced_saved_vi[14], paced_saved_sr;
static bool paced_inflight;
/* Keep the capture log after the timed bus buffers. */
static struct rdp_vi_trace paced_traces[2]
    __attribute__((section(".gnu.linkonce.b.accu64_paced_traces")));
static const struct rdp_vi_trace *paced_trace(unsigned id)
{
    if (id < RDP_VI_FIRST || id > RDP_VI_SECOND)
        return NULL;
    const struct rdp_vi_trace *trace = &paced_traces[id - RDP_VI_FIRST];
    return trace->count ? trace : NULL;
}

static void restore_paced(void)
{
    accu_vi_stop_scanout();
    if (paced_inflight && !accu_rdp_wait_dp()) {
        dpc[DPC_STATUS] = 0x20; /* Flush an incomplete test-owned list. */
        dma_barrier();
    }
    accu_rdp_restore();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = paced_saved_vi[i];
    paced_vi[0] = paced_saved_vi[0];
    dma_barrier();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr) : "memory");
}

static uint32_t setup_fill_list(uint32_t *commands, uint32_t *pixels,
                                unsigned fills, unsigned height, bool tiled)
{
    uint32_t *w = commands;
    *w++ = 0xff100000u | (PACED_WIDTH - 1); /* RGBA16 color image. */
    *w++ = (uintptr_t)pixels & 0x1fffffffu;
    *w++ = 0xed000000; /* Scissor. */
    *w++ = ((PACED_WIDTH * 4) << 12) | (PACED_HEIGHT * 4);
    *w++ = 0xef300000; /* Fill cycle. */
    *w++ = 0;
    *w++ = 0xe7000000; /* PipeSync. */
    *w++ = 0;
    for (unsigned i = 0; i < fills; ++i) {
        *w++ = 0xf7000000; /* Fill color. */
        if (tiled)
            *w++ = i >= 4 ? PACED_PIXEL : 0x9c679c67;
        else
            *w++ = i + 1 == fills ? PACED_PIXEL : (i & 1 ? 0x24a324a3 : 0x9c679c67);
        const unsigned top = tiled ? (i % 4) * height : 0;
        *w++ = 0xf6000000u | ((PACED_WIDTH - 1) << 14) | ((top + height - 1) << 2);
        *w++ = top << 2;
        *w++ = 0xe7000000;
        *w++ = 0;
    }
    *w++ = 0xe9000000; /* Sole FullSync. */
    *w++ = 0;
    data_cache_hit_writeback(commands, sizeof paced_commands);
    data_cache_hit_writeback_invalidate(pixels, sizeof paced_pixels);
    return (uintptr_t)w & 0x1fffffffu;
}

static void setup_paced_list(void)
{
    setup_fill_list(paced_commands, paced_pixels, PACED_FILL_COUNT, PACED_HEIGHT, false);
}

void accu_dmem_bw_video(struct dmem_bw_video *v, bool scanout, bool draw)
{
    v->scanout = (uintptr_t)paced_scanout & 0x1fffffffu;
    v->start = (uintptr_t)paced_commands & 0x1fffffffu;
    v->end = v->start + sizeof paced_commands;
    if (scanout) {
        for (unsigned i = 0; i < sizeof paced_scanout / sizeof *paced_scanout; ++i)
            paced_scanout[i] = 1;
        data_cache_hit_writeback(paced_scanout, sizeof paced_scanout);
    }
    if (draw)
        setup_paced_list();
}

void accu_dmem_bw_dp_reset(void)
{
    volatile uint32_t *const pixels = UncachedAddr(paced_pixels);
    pixels[0] = pixels[sizeof paced_pixels / sizeof *paced_pixels - 1] = 0;
}

bool accu_dmem_bw_dp_payload(void)
{
    volatile const uint32_t *const pixels = UncachedAddr(paced_pixels);
    return pixels[0] == PACED_PIXEL && pixels[sizeof paced_pixels / sizeof *paced_pixels - 1] == PACED_PIXEL;
}

static bool paced_wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((paced_vi[4] & 0x3feu) == line)
            return true;
    } while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(40));
    return false;
}

static struct rdp_vi_snapshot paced_snapshot(void)
{
    struct rdp_vi_snapshot s;
    s.end = dpc[DPC_END];
    s.current = dpc[DPC_CURRENT];
    s.status = dpc[DPC_STATUS];
    s.mi = *mi_interrupt;
    s.vi = paced_vi[4];
    return s;
}

static void paced_trial(const struct rdp_vi_trace *trace, struct rdp_vi_sample *s, bool active)
{
    const unsigned last = RDP_VI_OFFERS - 1;
    volatile uint32_t *const pixels = UncachedAddr(timed_pixels);
    const unsigned corner = sizeof timed_pixels / sizeof *timed_pixels - 1;
    pixels[0] = pixels[corner] = 0;
    /* Changing H_VIDEO during active scanout can wedge VI fetching. */
    if (!paced_wait_line(522)) {
        s->failed = 1;
        return;
    }
    paced_vi[9] = active ? PACED_VI_H : 0;
    dma_barrier();
    /* Let H_START govern a full field before measuring either arm. */
    if (!paced_wait_line(2) || !paced_wait_line(0) ||
        !paced_wait_line(2) || !paced_wait_line(0) ||
        !paced_wait_line(trace->halfline - 2) || !paced_wait_line(trace->halfline)) {
        s->failed = 1;
        return;
    }
    s->control = paced_vi[0];
    s->h_start = paced_vi[9];
    s->sp = *sp_status;
    dpc[DPC_START] = trace->source;
    paced_inflight = true;
    uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < RDP_VI_OFFERS; ++i) {
        if (i == last) {
            while ((uint32_t)(TICKS_READ() - start) < PACED_STEP * i - 512) {}
            s->snapshots[0] = paced_snapshot();
        }
        while ((uint32_t)(TICKS_READ() - start) < PACED_STEP * i) {}
        s->offers[i].lo = TICKS_READ() - start;
        dpc[DPC_END] = trace->source + offer_words[i] * 4;
        dma_barrier();
        s->offers[i].hi = TICKS_READ() - start;
    }
    s->snapshots[1] = paced_snapshot();

    uint32_t before = s->offers[last].lo;
    do {
        uint32_t probe = TICKS_READ() - start;
        if (*mi_interrupt & MI_DP) {
            s->dp = (struct rdp_vi_bracket){before, TICKS_READ() - start};
            break;
        }
        before = probe;
    } while (before < TICKS_FROM_MS(25));
    s->snapshots[2] = paced_snapshot();
    if (!s->dp.hi) {
        s->failed = 2;
        return;
    }
    paced_inflight = false;
    *mi_mode = 0x800;
    dma_barrier();
    s->after_ack = *mi_interrupt;
    s->first_pixel = pixels[0];
    s->last_pixel = pixels[corner];

    if ((s->snapshots[0].mi & MI_DP) || !(s->snapshots[2].mi & MI_DP) || (s->after_ack & MI_DP))
        s->failed |= 1u << 2;
    if (s->snapshots[2].end != trace->end || s->snapshots[2].current != trace->end ||
        (s->snapshots[2].status & DPC_BUSY))
        s->failed |= 1u << 3;
    if (s->first_pixel != PACED_PIXEL || s->last_pixel != PACED_PIXEL)
        s->failed |= 1u << 4;
    unsigned beam = s->snapshots[0].vi & 0x3feu;
    if (s->control != PACED_VI_CONTROL || s->h_start != (active ? PACED_VI_H : 0) ||
        (s->sp & 0xfu) != 1 || beam < trace->halfline || beam > trace->halfline + 4)
        s->failed |= 1u << 5;
    for (unsigned i = 0; i < RDP_VI_OFFERS; ++i)
        if (s->offers[i].lo < PACED_STEP * i || s->offers[i].hi > PACED_STEP * i + 128)
            s->failed |= PACED_OFFER_LATE;
}

static int32_t paced_latency2(const struct rdp_vi_sample *s)
{
    const struct rdp_vi_bracket *end = &s->offers[RDP_VI_OFFERS - 1];
    return (int32_t)(s->dp.lo + s->dp.hi) - (int32_t)(end->lo + end->hi);
}

static void paced_case(struct accu_result *result, unsigned phase)
{
    static const uint32_t mode[14] = {
        PACED_VI_CONTROL, 0, PACED_WIDTH, 1023, 0, 0x03e52239, 0x20d, 0xc15,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    struct rdp_vi_trace *trace = &paced_traces[phase];
    *trace = (struct rdp_vi_trace){
        .halfline = phase ? 416 : 192,
        .source = (uintptr_t)timed_commands & 0x1fffffffu,
    };
    trace->end = trace->source + sizeof timed_commands;
    if ((*sp_status & 0xfu) != 1 || paced_ai[2] || (paced_ai[3] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    __asm__ volatile("mfc0 %0,$12" : "=r"(paced_saved_sr));
    paced_inflight = false;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr & ~1u) : "memory");
    if ((paced_saved_vi[0] & 3) && !paced_wait_line(2)) {
        accu_exact(result, 1, 0);
        return;
    }
    accu_on_cleanup(restore_paced);
    paced_vi[0] = 0;
    setup_fill_list(timed_commands, timed_pixels, PACED_FILL_COUNT, PACED_HEIGHT, false);
    for (unsigned i = 0; i < sizeof timed_scanout / sizeof *timed_scanout; ++i)
        timed_scanout[i] = 1;
    data_cache_hit_writeback(timed_scanout, sizeof timed_scanout);
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = mode[i];
    paced_vi[1] = (uintptr_t)timed_scanout & 0x1fffffffu;
    if (!accu_vi_start_scanout(mode[0], mode[9], mode[10])) {
        accu_exact(result, 1, 0);
        return;
    }

    /* The first blank draw after entering the VI mode can be faster.
     * Exercise both modes before collecting paired measurements. */
    for (unsigned arm = 0; arm < 2; ++arm) {
        struct rdp_vi_sample warm = {0};
        paced_trial(trace, &warm, arm);
        /* The warmup establishes device state and primes the first offer's
         * CPU path. Only measured offers need the pacing witness. */
        if (warm.failed & ~PACED_OFFER_LATE) {
            trace->trials[0][arm] = warm;
            trace->count = 1;
            accu_exact(result, warm.failed << (arm * 8), 0);
            return;
        }
    }

    enum { BIAS = 1 << 25 };
    uint32_t failed = 0, values[RDP_VI_REPEATS] = {0};
    for (unsigned trial = 0; trial < RDP_VI_REPEATS; ++trial) {
        struct rdp_vi_sample *pair = trace->trials[trial];
        for (unsigned i = 0; i < 2; ++i) {
            unsigned arm = i ^ (trial & 1);
            paced_trial(trace, &pair[arm], arm);
            trace->count = trial + 1;
            failed |= pair[arm].failed << (arm * 8);
            if (failed)
                break;
        }
        if (failed)
            break;
        values[trial] = BIAS + paced_latency2(&pair[1]) - paced_latency2(&pair[0]);
    }
    if (failed)
        accu_exact(result, failed, 0);
    else {
        /* TAS-Mini steady-state references in Count. */
        struct rdp_vi_bounds bounds = accu_rdp_vi_bounds(phase);
        int32_t contrast = accu_twice_median(values, RDP_VI_REPEATS) - BIAS * 2;
        accu_timing(result, contrast, bounds.lower, bounds.upper);
    }
}

static void paced_192(struct accu_result *r) { paced_case(r, 0); }
static void paced_416(struct accu_result *r) { paced_case(r, 1); }

static void emit_retrace(struct text_chunk *, rdp_vi_text_line);
static void emit_yield(struct text_chunk *, rdp_vi_text_line);
static void emit_preempt(struct text_chunk *, rdp_vi_text_line);
static void emit_live_wrap(struct text_chunk *, rdp_vi_text_line);
static void emit_visible_resume(struct text_chunk *, rdp_vi_text_line);
static void emit_renderer_tail(struct text_chunk *, rdp_vi_text_line);
static void emit_producer(struct text_chunk *, rdp_vi_text_line);
static void emit_census(struct text_chunk *, rdp_vi_text_line);
static void emit_fill_cost(struct text_chunk *, rdp_vi_text_line);

void accu_rdp_vi_emit(unsigned id, struct text_chunk *chunk, rdp_vi_text_line emit)
{
    if (id == RDP_VI_VISIBLE_RESUME) {
        emit_visible_resume(chunk, emit);
        return;
    }
    if (id == RDP_VI_YIELD_WRAP) {
        emit_live_wrap(chunk, emit);
        return;
    }
    if (id == RDP_VI_RENDERER_TAIL) {
        emit_renderer_tail(chunk, emit);
        return;
    }
    if (id == RDP_FILL_COST) {
        emit_fill_cost(chunk, emit);
        return;
    }
    if (id == RDP_VI_CENSUS) {
        emit_census(chunk, emit);
        return;
    }
    if (id == RDP_VI_PRODUCER) {
        emit_producer(chunk, emit);
        return;
    }
    if (id == RDP_VI_PREEMPT) {
        emit_preempt(chunk, emit);
        return;
    }
    if (id == RDP_VI_YIELD) {
        emit_yield(chunk, emit);
        return;
    }
    if (id == RDP_VI_RETRACE) {
        emit_retrace(chunk, emit);
        return;
    }
    const struct rdp_vi_trace *paced = paced_trace(id);
    if (paced) {
        emit(chunk, "ACCU64/1 RDPVI %u %" PRIu32 " %06" PRIx32 " %06" PRIx32 "\n",
                  id, paced->halfline, paced->source, paced->end);
        for (unsigned j = 0; j < paced->count; ++j) for (unsigned arm = 0; arm < 2; ++arm) {
            const struct rdp_vi_sample *s = &paced->trials[j][arm];
            if (!s->dp.hi && !s->failed)
                continue;
            emit(chunk, "ACCU64/1 RDPVIROW %u %u %u %" PRIu32 " %" PRIu32
                      " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                      " %08" PRIx32 " %08" PRIx32 " %02" PRIx32 "\n",
                      id, j, arm, s->dp.lo, s->dp.hi, s->control, s->h_start, s->sp,
                      s->first_pixel, s->last_pixel, s->after_ack, s->failed);
            for (unsigned i = 0; i < RDP_VI_OFFERS; ++i)
                emit(chunk, "ACCU64/1 RDPVIEND %u %u %u %u %" PRIu32 " %" PRIu32 "\n",
                          id, j, arm, i, s->offers[i].lo, s->offers[i].hi);
            for (unsigned i = 0; i < RDP_VI_SNAPSHOTS; ++i) {
                const struct rdp_vi_snapshot *p = &s->snapshots[i];
                emit(chunk, "ACCU64/1 RDPVISNAP %u %u %u %u %06" PRIx32
                          " %06" PRIx32 " %03" PRIx32 " %02" PRIx32 " %" PRIu32 "\n",
                          id, j, arm, i, p->end, p->current, p->status, p->mi, p->vi);
            }
        }
    }
}

struct frame_poll {
    struct retrace_run *run;
    uint32_t start, last_vi_clear, last_dp_clear;
    unsigned vi_index, dp_index;
};

static uint32_t elapsed(const struct frame_poll *poll)
{
    return TICKS_READ() - poll->start;
}

static uint32_t frame_poll(struct frame_poll *poll)
{
    struct retrace_run *run = poll->run;
    uint32_t before = elapsed(poll);
    uint32_t mi = *mi_interrupt;
    uint32_t after = elapsed(poll);
    if (mi & MI_VI) {
        if (poll->vi_index < 3 && !run->vi[poll->vi_index].tick.hi) {
            struct retrace_edge *edge = &run->vi[poll->vi_index];
            edge->tick = (struct rdp_vi_bracket){poll->last_vi_clear, after};
            edge->device = paced_snapshot();
            edge->device.mi = mi;
        }
    } else {
        poll->last_vi_clear = before;
    }
    if (mi & MI_DP) {
        if (poll->dp_index < 2) {
            unsigned i = poll->dp_index++;
            run->dp[i].tick = (struct rdp_vi_bracket){poll->last_dp_clear, after};
            run->dp[i].device = paced_snapshot();
            run->dp[i].device.mi = mi;
            *mi_mode = 0x800;
            dma_barrier();
            run->dp_ack[i] = elapsed(poll);
            run->dp_after_ack[i] = *mi_interrupt;
            poll->last_dp_clear = run->dp_ack[i];
        }
    } else {
        poll->last_dp_clear = before;
    }
    return mi;
}

static bool frame_wait(struct frame_poll *poll, unsigned bit)
{
    uint32_t begin = elapsed(poll);
    do {
        if (frame_poll(poll) & bit)
            return true;
    } while (elapsed(poll) - begin < TICKS_FROM_MS(25));
    return false;
}

static void ack_retrace(struct frame_poll *poll)
{
    paced_vi[4] = 0;
    dma_barrier();
    ++poll->vi_index;
    poll->last_vi_clear = elapsed(poll);
}

/* Bracket the END that submits each separate list. */
static struct rdp_vi_bracket frame_offer(struct frame_poll *poll, uint32_t end)
{
    uint32_t before = elapsed(poll);
    dpc[DPC_END] = end;
    dma_barrier();
    return (struct rdp_vi_bracket){before, elapsed(poll)};
}

static uint32_t frame_rect(unsigned bottom)
{
    return 0xf6000000 | ((PACED_WIDTH - 1) << 14) | ((bottom - 1) << 2);
}

static void build_next(struct frame_poll *poll)
{
    uint32_t *next = retrace_commands + PRIOR_WORDS;
    poll->run->build_lo = elapsed(poll);
    for (unsigned i = 0; i < BUILD_COMMANDS; i += BUILD_CHUNK) {
        for (unsigned j = i; j < i + BUILD_CHUNK; ++j) {
            next[2 * j] = 0xf7000000;
            next[2 * j + 1] = 0x00010001u | (j << 17) | (j << 1);
        }
        frame_poll(poll);
    }
    next[2 * BUILD_COMMANDS] = 0xf7000000;
    next[2 * BUILD_COMMANDS + 1] = NEW_PIXEL;
    next[2 * BUILD_COMMANDS + 2] = frame_rect(2 * BAND_HEIGHT);
    next[2 * BUILD_COMMANDS + 3] = BAND_HEIGHT << 2;
    next[2 * BUILD_COMMANDS + 4] = 0xe9000000;
    next[2 * BUILD_COMMANDS + 5] = 0;
    data_cache_hit_writeback(next, sizeof retrace_commands - 4 * PRIOR_WORDS);
    poll->run->build_hi = elapsed(poll);
}

static bool delay_within(struct rdp_vi_bracket start, struct rdp_vi_bracket end,
                         uint32_t minimum, uint32_t maximum)
{
    return accu_timing_at_least((int32_t)(end.lo - start.hi), minimum) &&
           accu_timing_at_most((int32_t)(end.hi - start.lo), maximum);
}

static bool retrace_field_within(struct rdp_vi_bracket start, struct rdp_vi_bracket end)
{
    /* Both regions run the 525-halfline fixture. PAL clocks those same VI
     * registers at 49.6565 MHz instead of 48.6818 MHz. */
    return get_tv_type() == TV_PAL ? delay_within(start, end, 764689, 771553) :
                                     delay_within(start, end, 780000, 787000);
}

static uint32_t retrace_trial(struct retrace_run *run, unsigned mode, bool late)
{
    uint32_t behavior = 0;
    const unsigned middle = PACED_WIDTH * BAND_HEIGHT / 2;
    volatile uint32_t *const pixels = UncachedAddr(timed_pixels);
    const uint32_t base = (uintptr_t)retrace_commands & 0x1fffffffu;
    const uint32_t end = base + sizeof retrace_commands;
    const bool draw = mode != CPU_ONLY;
    const unsigned phase = late ? 522 : 506;
    pixels[0] = pixels[middle] = pixels[2 * middle] = 0;
    data_cache_hit_writeback_invalidate(retrace_commands + PRIOR_WORDS,
                                        sizeof retrace_commands - 4 * PRIOR_WORDS);
    /* Seed a bounded clean prefix before any prior draw can contend with
       allocation. The timed builder still writes and publishes every word. */
    volatile const uint32_t *const next = retrace_commands + PRIOR_WORDS;
    for (unsigned i = 0; i < BUILD_PRIME_LINES; ++i)
        (void)next[i * CACHE_LINE_WORDS];
    if (!paced_wait_line(190) || !paced_wait_line(192)) {
        run->failed = 1;
        return run->failed & ~(6144u & ~behavior);
    }
    paced_vi[4] = 0;
    dma_barrier();
    struct frame_poll poll = {.run = run, .start = TICKS_READ()};
    run->launch_vi = paced_vi[4];
    if (!frame_wait(&poll, MI_VI)) {
        run->failed = 2;
        return run->failed & ~(6144u & ~behavior);
    }
    ack_retrace(&poll);
    if (mode == DRAINED_PRIOR) {
        dpc[DPC_START] = base;
        paced_inflight = true;
        run->prior_end = frame_offer(&poll, base + 4 * PRIOR_WORDS);
        if (!frame_wait(&poll, MI_DP)) {
            run->failed = 4;
            return run->failed & ~(6144u & ~behavior);
        }
        paced_inflight = false;
    }
    if (!paced_wait_line(phase - 2) || !paced_wait_line(phase)) {
        run->failed = 8;
        return run->failed & ~(6144u & ~behavior);
    }
    run->build_vi = paced_vi[4];
    frame_poll(&poll);
    if (mode == ACTIVE_PRIOR) {
        dpc[DPC_START] = base;
        paced_inflight = true;
        run->prior_end = frame_offer(&poll, base + 4 * PRIOR_WORDS);
    }
    build_next(&poll);
    run->ready = paced_snapshot();
    if (draw) {
        if (poll.dp_index == 0 && !frame_wait(&poll, MI_DP)) {
            run->failed = 16;
            return run->failed & ~(6144u & ~behavior);
        }
        dpc[DPC_START] = base + 4 * PRIOR_WORDS;
        paced_inflight = true;
        run->next_end = frame_offer(&poll, end);
    }

    /* A newly armed wait consumes a fresh VI edge. Preserve the raw
     * pending observation before ACKing a missed deadline at entry. */
    run->arm.lo = elapsed(&poll);
    run->vi_before_ack = frame_poll(&poll);
    if (run->vi_before_ack & MI_VI)
        ack_retrace(&poll);
    run->vi_after_ack = *mi_interrupt;
    run->arm.hi = elapsed(&poll);
    if (!frame_wait(&poll, MI_VI)) {
        run->failed = 32;
        return run->failed & ~(6144u & ~behavior);
    }
    run->selected_vi = poll.vi_index;
    ack_retrace(&poll);
    poll.vi_index = 3; /* Later DP draining is outside the retrace waits. */
    if (draw && poll.dp_index < 2 && !frame_wait(&poll, MI_DP)) {
        run->failed = 64;
        return run->failed & ~(6144u & ~behavior);
    }
    paced_inflight = false;

    run->pixel[0] = pixels[0];
    run->pixel[1] = pixels[middle];
    run->pixel[2] = pixels[2 * middle];
    if ((run->launch_vi & 0x3feu) != 192 || (run->build_vi & 0x3feu) != phase ||
        (run->vi_after_ack & MI_VI) || run->pixel[2] ||
        run->pixel[0] != (draw ? OLD_PIXEL : 0) || run->pixel[1] != (draw ? NEW_PIXEL : 0))
        run->failed |= 128;
    if (draw && (run->dp_after_ack[0] & MI_DP || run->dp_after_ack[1] & MI_DP ||
                 run->dp[1].device.current != end || dpc[DPC_CURRENT] != end))
        run->failed |= 256;
    if (mode == ACTIVE_PRIOR && (!(run->ready.status & DPC_BUSY) ||
                                  run->ready.mi & MI_DP ||
                                  run->dp[0].tick.hi <= run->build_hi ||
                                  run->dp_ack[0] > run->next_end.lo))
        run->failed |= 512;
    if (mode == DRAINED_PRIOR && (run->ready.status & DPC_BUSY ||
                                   run->dp[0].tick.hi >= run->build_lo))
        run->failed |= 512;
    if (!draw && (poll.dp_index || run->next_end.hi || (run->ready.status & DPC_BUSY)))
        run->failed |= 512;

    const bool missed = mode == ACTIVE_PRIOR && late;
    const struct rdp_vi_bracket first = run->vi[0].tick;
    const struct rdp_vi_bracket deadline = run->vi[1].tick;
    if (run->selected_vi != 1 + missed || !!(run->vi_before_ack & MI_VI) != missed ||
        run->build_hi >= deadline.lo ||
        (missed ? deadline.hi >= run->arm.lo : run->arm.hi >= deadline.lo))
        run->failed |= 1024;
    const bool pal = get_tv_type() == TV_PAL;
    if ((!accu_timing_at_least(first.lo, (pal ? 480381 : 490000)) ||
         !accu_timing_at_most(first.hi, (pal ? 499990 : 510000)) || !retrace_field_within(first, deadline) ||
         (missed && !retrace_field_within(deadline, run->vi[2].tick)))) {
        run->failed |= 2048;
    }
    const uint32_t work = run->build_hi - run->build_lo;
    if (!accu_timing_in_range(work, 4000, 8000) ||
        (draw && (!delay_within(run->prior_end, run->dp[0].tick, 8000, 12000) ||
                  !delay_within(run->next_end, run->dp[1].tick, 8500, 11600))))
        run->failed |= 4096;

    return run->failed & ~(6144u & ~behavior);
}

struct notification_slots {
    unsigned vi, dp;
};

static void service_notifications(struct frame_poll *poll, struct notification_slots *slots,
                                  struct retrace_queue_trace *trace)
{
    uint32_t mi = frame_poll(poll);
    if (mi & MI_VI) {
        unsigned message = poll->vi_index + 1;
        ack_retrace(poll);
        if (slots->vi)
            trace->drop = elapsed(poll);
        else
            slots->vi = message;
    }
    if (mi & MI_DP) {
        slots->dp = 1;
        trace->post = elapsed(poll);
    }
}

__attribute__((cold, noinline)) static uint32_t queue_trial(struct retrace_queue_trace *trace, bool drained)
{
    uint32_t behavior = 0;
    const uint32_t base = (uintptr_t)retrace_commands & 0x1fffffffu;
    const uint32_t end = base + 4 * PRIOR_WORDS;
    volatile uint32_t *const pixel = UncachedAddr(timed_pixels);
    struct retrace_run edges = {0};
    struct notification_slots slots = {0};
    *pixel = 0;
    if (!paced_wait_line(190) || !paced_wait_line(192))
        goto timeout;
    paced_vi[4] = 0;
    dma_barrier();
    struct frame_poll poll = {.run = &edges, .start = TICKS_READ()};
    trace->launch_vi = paced_vi[4];

    do {
        service_notifications(&poll, &slots, trace);
        if (elapsed(&poll) >= TICKS_FROM_MS(25))
            goto timeout;
    } while (!slots.vi);
    trace->first_vi = edges.vi[0].tick;

    if (drained) {
        dpc[DPC_START] = base;
        paced_inflight = true;
        trace->end = frame_offer(&poll, end);
        while (!slots.dp) {
            service_notifications(&poll, &slots, trace);
            if (elapsed(&poll) - trace->end.hi >= TICKS_FROM_MS(15))
                goto timeout;
        }
        paced_inflight = false;
    }
    if (!paced_wait_line(522) || !paced_wait_line(524))
        goto timeout;
    if (!drained) {
        dpc[DPC_START] = base;
        paced_inflight = true;
        trace->end = frame_offer(&poll, end);
    }

    trace->wait_vi = paced_vi[4];
    trace->wait_dpc = dpc[DPC_STATUS];
    trace->wait_mi = *mi_interrupt;
    trace->before = slots.vi;
    trace->dp_before = slots.dp;
    trace->entry = elapsed(&poll);
    while (!slots.dp) {
        service_notifications(&poll, &slots, trace);
        if (elapsed(&poll) - trace->entry >= TICKS_FROM_MS(15))
            goto timeout;
    }
    trace->receive.lo = elapsed(&poll);
    const unsigned received = slots.dp;
    slots.dp = 0;
    trace->receive.hi = elapsed(&poll);
    trace->after = slots.vi;
    trace->taken = slots.vi;
    slots.vi = 0;
    paced_inflight = false;
    if (drained) {
        /* Observe the same deadline after software has freed the slot. */
        while (!slots.vi) {
            service_notifications(&poll, &slots, trace);
            if (elapsed(&poll) - trace->receive.hi >= TICKS_FROM_MS(15))
                goto timeout;
        }
        trace->next_message = slots.vi;
    }

    trace->next_vi = edges.vi[1].tick;
    trace->dp = edges.dp[0].tick;
    trace->dp_mi = edges.dp[0].device.mi;
    trace->dp_status = edges.dp[0].device.status;
    trace->dp_current = edges.dp[0].device.current;
    trace->ack = edges.dp_ack[0];
    trace->after_ack = edges.dp_after_ack[0];

    if ((trace->launch_vi & 0x3feu) != 192 || (trace->wait_vi & 0x3feu) != 524 || trace->before != 1 ||
        trace->after != 1 || trace->taken != 1 || received != 1 || (trace->wait_mi & MI_DP) ||
        !(trace->dp_mi & MI_DP) || (trace->after_ack & MI_DP) || trace->dp_current != end || *pixel != OLD_PIXEL ||
        trace->dp.hi > trace->ack || trace->ack > trace->post || trace->post > trace->receive.lo ||
        !retrace_field_within(trace->first_vi, trace->next_vi) || !delay_within(trace->end, trace->dp, 7000, 12500)) {
        trace->failed |= 2;
        if (((trace->launch_vi & 0x3feu) != 192 || (trace->wait_vi & 0x3feu) != 524 || trace->before != 1 ||
             trace->after != 1 || trace->taken != 1 || received != 1 || trace->wait_mi & MI_DP ||
             !(trace->dp_mi & MI_DP) || trace->after_ack & MI_DP || trace->dp_current != end || *pixel != OLD_PIXEL ||
             trace->dp.hi > trace->ack || trace->ack > trace->post || trace->post > trace->receive.lo))
            behavior |= 2;
    }
    if (drained) {
        if ((trace->wait_dpc & DPC_BUSY) || trace->dp_before != 1 || trace->post >= trace->entry ||
            !accu_timing_at_most(trace->receive.hi - trace->entry, 512) || trace->next_vi.lo < trace->receive.hi ||
            trace->drop || trace->next_message != 2) {
            trace->failed |= 4;
            if ((trace->wait_dpc & DPC_BUSY || trace->dp_before != 1 || trace->post >= trace->entry ||
                 trace->next_vi.lo < trace->receive.hi || trace->drop || trace->next_message != 2))
                behavior |= 4;
        }
    } else {
        if (!(trace->wait_dpc & DPC_BUSY) || trace->dp_before || trace->post <= trace->entry || !trace->next_vi.hi ||
            trace->next_vi.lo < trace->entry || trace->next_vi.hi > trace->drop || trace->drop >= trace->receive.lo ||
            !accu_timing_in_range(trace->receive.hi - trace->entry, 6500, 13000)) {
            trace->failed |= 4;
            if ((!(trace->wait_dpc & DPC_BUSY) || trace->dp_before || trace->post <= trace->entry ||
                 !trace->next_vi.hi || trace->next_vi.lo < trace->entry || trace->next_vi.hi > trace->drop ||
                 trace->drop >= trace->receive.lo))
                behavior |= 4;
        }
    }
    return trace->failed & ~(6u & ~behavior);

timeout:
    trace->failed = 1;

    return trace->failed & ~(6u & ~behavior);
}

/* The one-entry mailbox contains token 1 when the graphics receive begins. */
enum { RECEIVE_EARLY, RECEIVE_INSIDE, RECEIVE_BOUNDARY, RECEIVE_ARMS };
enum { RECEIVE_OFFER_PHASE = 518, RECEIVE_WORK = 3100, RECEIVE_BOUNDARY_WORK = 3600 };
static const unsigned receive_offsets[RECEIVE_ARMS] = {0, 9000, 2750};

static struct receive_queue_trace receive_queues[RETRACE_REPEATS][RECEIVE_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_receive_queues")));

/* Preserve the qualified cache indices during the retrace and receive polls. */
#define frames_work (*(__typeof__(frames) *)ACCU_SCRATCH(retrace_frames_work))
#define queues_work (*(__typeof__(queues) *)ACCU_SCRATCH(retrace_queues_work))
#define receive_work (*(__typeof__(receive_queues) *)ACCU_SCRATCH(retrace_receive_work))
#define title_trace_work (*(__typeof__(accu_retrace_title_queues) *)ACCU_SCRATCH(retrace_title_work))
ACCU_SCRATCH_CHECK(retrace_frames_work, sizeof frames_work, 8);
ACCU_SCRATCH_CHECK(retrace_queues_work, sizeof queues_work, 8);
ACCU_SCRATCH_CHECK(retrace_receive_work, sizeof receive_work, 8);
ACCU_SCRATCH_CHECK(retrace_title_work, sizeof title_trace_work, 8);

__attribute__((cold, noinline)) static void service_receive_queue(struct frame_poll *poll,
                                                                 struct notification_slots *slots,
                                                                 struct receive_queue_trace *t)
{
    uint32_t mi = frame_poll(poll);
    if ((mi & MI_VI) && poll->vi_index < 3) {
        unsigned index = poll->vi_index;
        struct receive_vi_event *event = &t->vi[index];
        const struct retrace_edge *edge = &poll->run->vi[index];
        event->raw = edge->tick;
        event->mi = mi;
        event->beam = edge->device.vi;
        event->handler.lo = elapsed(poll);
        event->before = slots->vi;
        ack_retrace(poll);
        if (slots->vi)
            event->dropped = index + 1;
        else
            slots->vi = event->posted = index + 1;
        event->after = slots->vi;
        event->handler.hi = elapsed(poll);
    }
    if (mi & MI_DP) {
        slots->dp = 1;
        t->post = elapsed(poll);
    }
}

__attribute__((cold, noinline)) static void title_work(struct frame_poll *poll,
                                                      struct notification_slots *slots,
                                                      struct title_queue_trace *title,
                                                      unsigned phase, unsigned passes)
{
    struct rdp_vi_bracket *const work = &title->work[phase];
    retrace_commands[PRIOR_WORDS + 1] = 0;
    work->lo = elapsed(poll);
    for (unsigned i = 0; i < passes; ++i) {
        build_next(poll);
        title->build_count[phase] += poll->run->build_hi - poll->run->build_lo;
        service_receive_queue(poll, slots, &title->queue);
    }
    const uint32_t *const next = UncachedAddr(retrace_commands + PRIOR_WORDS);
    title->built[phase] = next[1] == 0x00010001u &&
                         next[2 * BUILD_COMMANDS + 1] == NEW_PIXEL &&
                         next[2 * BUILD_COMMANDS + 4] == 0xe9000000u;
    work->hi = elapsed(poll);
}

__attribute__((cold, noinline)) static uint32_t receive_queue_trial(struct receive_queue_trace *t, unsigned arm,
                                                                    struct title_queue_trace *title)
{
    uint32_t behavior = 0;
    const uint32_t base = (uintptr_t)retrace_commands & 0x1fffffffu;
    const uint32_t end = base + 4 * PRIOR_WORDS;
    volatile uint32_t *const pixel = UncachedAddr(timed_pixels);
    struct retrace_run edges = {0};
    struct notification_slots slots = {0};
    *pixel = 0;
    if (title)
        data_cache_hit_writeback_invalidate(retrace_commands + PRIOR_WORDS,
                                            sizeof retrace_commands - 4 * PRIOR_WORDS);
    if (!paced_wait_line(190) || !paced_wait_line(192))
        goto timeout;
    paced_vi[4] = 0;
    dma_barrier();
    struct frame_poll poll = {.run = &edges, .start = TICKS_READ()};
    t->launch_vi = paced_vi[4];
    do {
        service_receive_queue(&poll, &slots, t);
        if (elapsed(&poll) >= TICKS_FROM_MS(25))
            goto timeout;
    } while (!slots.vi);

    if (!title) {
        /* Leave the early arm enough time to consume VI before the
         * next retrace even on the cold renderer path. */
        const unsigned phase = arm == RECEIVE_EARLY ? RECEIVE_OFFER_PHASE - 2 : RECEIVE_OFFER_PHASE;
        if (!paced_wait_line(phase - 2) || !paced_wait_line(phase))
            goto timeout;
        t->phase = elapsed(&poll);
        const unsigned offset = receive_offsets[arm];
        while (elapsed(&poll) - t->phase < offset) {}
    }
    t->offer_vi = paced_vi[4];
    dpc[DPC_START] = base;
    paced_inflight = true;
    t->end = frame_offer(&poll, end);

    if (title) {
        while (!slots.dp) {
            service_receive_queue(&poll, &slots, t);
            if (elapsed(&poll) - t->end.hi >= TICKS_FROM_MS(15))
                goto timeout;
        }
        paced_inflight = false;
        if (!paced_wait_line(TITLE_START_PHASE - 2) || !paced_wait_line(TITLE_START_PHASE))
            goto timeout;
        t->phase = elapsed(&poll);
        title_work(&poll, &slots, title, TITLE_BEFORE, arm & 1 ? TITLE_LONG : TITLE_SHORT);
        title->ready = slots.dp;
    }

    t->entry_vi = paced_vi[4];
    t->entry_mi = *mi_interrupt;
    t->entry_status = dpc[DPC_STATUS];
    t->before = slots.vi;
    t->entry = elapsed(&poll);
    while (!slots.dp) {
        service_receive_queue(&poll, &slots, t);
        if (elapsed(&poll) - t->entry >= TICKS_FROM_MS(15))
            goto timeout;
    }

    t->receive.lo = elapsed(&poll);
    slots.dp = 0;
    t->receive.hi = elapsed(&poll);
    t->receive_vi = paced_vi[4];
    t->after = slots.vi;
    paced_inflight = false;
    t->dp = edges.dp[0].tick;
    t->dp_mi = edges.dp[0].device.mi;
    t->dp_status = edges.dp[0].device.status;
    t->dp_current = edges.dp[0].device.current;
    t->dp_ack = edges.dp_ack[0];
    t->dp_after_ack = edges.dp_after_ack[0];

    if (title) {
        title_work(&poll, &slots, title, TITLE_AFTER, arm & 2 ? TITLE_LONG : TITLE_SHORT);
    } else {
        /* In the boundary arm, leave room for the entire VI observation
         * between graphics receipt and consumption of the old token. */
        const unsigned work = arm == RECEIVE_BOUNDARY ? RECEIVE_BOUNDARY_WORK : RECEIVE_WORK;
        while (elapsed(&poll) - t->receive.hi < work)
            service_receive_queue(&poll, &slots, t);
    }
    t->consume.lo = elapsed(&poll);
    t->taken = slots.vi;
    slots.vi = 0;
    t->consume.hi = elapsed(&poll);
    if (title)
        title->second_receive.lo = elapsed(&poll);
    while (!slots.vi) {
        service_receive_queue(&poll, &slots, t);
        if (elapsed(&poll) - t->consume.hi >= TICKS_FROM_MS(25))
            goto timeout;
    }
    t->next_token = slots.vi;
    if (title) {
        slots.vi = 0;
        title->second_receive.hi = elapsed(&poll);
    }

    const struct receive_vi_event *first = &t->vi[0], *second = &t->vi[1], *third = &t->vi[2];
    if ((t->launch_vi & 0x3feu) != 192 || t->before != 1 || t->after != 1 || t->taken != 1 ||
        !!(t->entry_status & DPC_BUSY) != !title || t->entry_mi & (MI_DP | MI_VI) || !(t->dp_mi & MI_DP) ||
        t->dp_after_ack & MI_DP || t->dp_current != end || *pixel != OLD_PIXEL || poll.dp_index != 1 ||
        t->dp.hi > t->dp_ack || t->dp_ack > t->post || t->post > t->receive.lo ||
        !delay_within(t->end, t->dp, 7000, 12500)) {
        t->failed |= 2;
        if (((t->launch_vi & 0x3feu) != 192 || t->before != 1 || t->after != 1 || t->taken != 1 ||
             !!(t->entry_status & DPC_BUSY) != !title || t->entry_mi & (MI_DP | MI_VI) || !(t->dp_mi & MI_DP) ||
             t->dp_after_ack & MI_DP || t->dp_current != end || *pixel != OLD_PIXEL || poll.dp_index != 1 ||
             t->dp.hi > t->dp_ack || t->dp_ack > t->post || t->post > t->receive.lo))
            behavior |= 2;
    }
    if (title) {
        if (title->ready != 1 || t->post >= t->phase || !accu_timing_at_most(t->receive.hi - t->entry, 512) ||
            title->work[TITLE_BEFORE].hi > t->receive.lo || title->work[TITLE_AFTER].lo < t->receive.hi ||
            !title->built[TITLE_BEFORE] || !title->built[TITLE_AFTER]) {
            t->failed |= 2;
            if ((title->ready != 1 || t->post >= t->phase || title->work[TITLE_BEFORE].hi > t->receive.lo ||
                 title->work[TITLE_AFTER].lo < t->receive.hi || !title->built[TITLE_BEFORE] ||
                 !title->built[TITLE_AFTER]))
                behavior |= 2;
        }
    } else if (t->post <= t->entry) {
        t->failed |= (behavior |= 2);
    }
    if (!retrace_field_within(first->raw, second->raw) || !(second->mi & MI_VI) ||
        second->raw.hi > second->handler.lo || first->before || first->posted != 1 || first->after != 1) {
        t->failed |= 4;
        if ((!(second->mi & MI_VI) || second->raw.hi > second->handler.lo || first->before || first->posted != 1 ||
             first->after != 1))
            behavior |= 4;
    }
    const bool drop = title ? arm == TITLE_ARMS - 1 : arm != RECEIVE_EARLY;
    if (!drop) {
        if (t->consume.hi >= second->raw.lo || second->posted != 2 || second->before ||
            second->dropped || t->next_token != 2)
            t->failed |= (behavior |= 8);
    } else {
        if (second->dropped != 2 || second->posted || second->before != 1 || second->after != 1 ||
            second->handler.hi >= t->consume.lo || t->next_token != 3 || third->posted != 3 ||
            !retrace_field_within(second->raw, third->raw)) {
            t->failed |= 8;
            if ((second->dropped != 2 || second->posted || second->before != 1 || second->after != 1 ||
                 second->handler.hi >= t->consume.lo || t->next_token != 3 || third->posted != 3))
                behavior |= 8;
        }
        if (!title && arm == RECEIVE_INSIDE) {
            if (t->entry >= second->raw.lo || second->handler.hi >= t->receive.lo)
                t->failed |= 16;
        } else if (t->receive.hi >= second->raw.lo || second->handler.hi >= t->consume.lo) {
            t->failed |= 16;
        }
    }
    return t->failed & ~(14u & ~behavior);

timeout:
    t->failed |= 1;

    return t->failed & ~(14u & ~behavior);
}

__attribute__((cold, noinline)) static void emit_receive_queue(const struct receive_queue_trace *t,
                                                               unsigned n, unsigned arm,
                                                               struct text_chunk *chunk, rdp_vi_text_line emit)
{
    if (!t->entry && !t->failed)
        return;
    emit(chunk, "ACCU64/1 RETRACERECV %u %u %u %u %u %u %u %u %u %03x %02x %u %u %u %u %u %u %u %u %x\n",
         RDP_VI_RETRACE,n,arm,t->launch_vi,t->phase,t->offer_vi,t->entry,t->entry_vi,t->receive_vi,
         t->entry_status,t->entry_mi,t->receive.lo,t->receive.hi,t->consume.lo,t->consume.hi,
         t->before,t->after,t->taken,t->next_token,t->failed);
    emit(chunk, "ACCU64/1 RETRACERECVDP %u %u %u %u %u %u %u %02x %03x %06x %u %02x %u\n",
         RDP_VI_RETRACE,n,arm,t->end.lo,t->end.hi,t->dp.lo,t->dp.hi,
         t->dp_mi,t->dp_status,t->dp_current,t->dp_ack,t->dp_after_ack,t->post);
    for (unsigned i = 0; i < 3; ++i) {
        const struct receive_vi_event *e = &t->vi[i];
        if (e->handler.hi)
            emit(chunk, "ACCU64/1 RETRACERECVVI %u %u %u %u %u %u %u %u %02x %u %u %u %u %u\n",
                 RDP_VI_RETRACE,n,arm,i,e->raw.lo,e->raw.hi,e->handler.lo,e->handler.hi,e->mi,e->beam,
                 e->before,e->after,e->posted,e->dropped);
    }
    const struct receive_vi_event *v = &t->vi[1];
    if (v->handler.hi && t->consume.hi)
        emit(chunk, "ACCU64/1 RETRACERECVSLACK %u %u %u %+d %+d %+d %+d %+d %+d\n",
             RDP_VI_RETRACE,n,arm,(int32_t)v->raw.lo - (int32_t)t->receive.hi,
             (int32_t)v->raw.hi - (int32_t)t->receive.lo,
             (int32_t)v->handler.lo - (int32_t)t->receive.hi,
             (int32_t)v->handler.hi - (int32_t)t->receive.lo,
             (int32_t)v->raw.lo - (int32_t)t->consume.hi,
             (int32_t)v->raw.hi - (int32_t)t->consume.lo);
}

static void restore_retrace(void)
{
    paced_vi[4] = 0;
    restore_paced();
    *(volatile uint32_t *)0xa430000c = saved_vi_mask & MI_VI ? 0x80 : 0x40;
}

static void retain_retrace(struct accu_result *result)
{
    (void)result;
    memcpy(frames, frames_work, sizeof frames);
    memcpy(queues, queues_work, sizeof queues);
    memcpy(receive_queues, receive_work, sizeof receive_queues);
    memcpy(accu_retrace_title_queues, title_trace_work, sizeof accu_retrace_title_queues);
}

static void retrace_case(struct accu_result *result)
{
    static const uint32_t mode[14] = {
        PACED_VI_CONTROL, 0, PACED_WIDTH, RETRACE_LINE, 0, 0x03e52239, 0x20d, 0xc15,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    static volatile uint32_t *const mask = (void *)0xa430000c;
    frame_count = queue_count = 0;
    memset(queues_work, 0, sizeof queues_work);
    memset(receive_work, 0, sizeof receive_work);
    memset(title_trace_work, 0, sizeof title_trace_work);
    memset(frames_work, 0, sizeof frames_work);
    accu_after_cleanup(retain_retrace);
    __asm__ volatile("mfc0 %0,$12" : "=r"(paced_saved_sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr & ~1u) : "memory");
    if (!accu_ai_retrace_ready(result, *sp_status))
        return;
    if (!accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    saved_vi_mask = *mask;
    paced_inflight = false;
    accu_on_cleanup(restore_retrace);
    *mask = 0x40;
    paced_vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = mode[i];
    paced_vi[1] = (uintptr_t)timed_scanout & 0x1fffffffu;
    paced_vi[0] = mode[0];
    uint32_t prior[] = {
        0xff100000 | (PACED_WIDTH - 1), (uintptr_t)timed_pixels & 0x1fffffffu,
        0xed000000, (PACED_WIDTH * 4 << 12) | (PACED_HEIGHT * 4),
        0xef300000, 0, 0xf7000000, OLD_PIXEL,
        frame_rect(BAND_HEIGHT), 0, 0xe9000000, 0,
    };
    memcpy(retrace_commands, prior, sizeof prior);
    data_cache_hit_writeback(retrace_commands, sizeof prior);
    data_cache_hit_writeback_invalidate(timed_pixels, sizeof timed_pixels);
    dma_barrier();

    uint32_t failed = 0;
    for (unsigned n = 0; n < RETRACE_REPEATS; ++n) {
        frame_count = n + 1;
        for (unsigned mode_id = 0; mode_id < RETRACE_MODES; ++mode_id) {
            for (unsigned i = 0; i < 2; ++i) {
                bool late = i ^ (n & 1);
                struct retrace_run *r = &frames_work[n][mode_id][late];
                const uint32_t frame_behavior = retrace_trial(r, mode_id, late);
                if (frame_behavior) {
                    failed |= 1u << (2 * mode_id + late);
                    if (paced_inflight)
                        goto done;
                }
            }
        }
    }
    for (unsigned n = 0; n < RETRACE_REPEATS; ++n) {
        queue_count = n + 1;
        for (unsigned i = 0; i < 2; ++i) {
            const bool drained = i ^ (n & 1);
            struct retrace_queue_trace *q = &queues_work[n][drained];
            const uint32_t queue_behavior = queue_trial(q, drained);
            if (queue_behavior) {
                failed |= 1u << (6 + drained);
                if (paced_inflight)
                    goto done;
            }
        }
    }
    for (unsigned n = 0; n < RETRACE_REPEATS; ++n)
        for (unsigned i = 0; i < RECEIVE_ARMS; ++i) {
            const unsigned arm = (n + i) % RECEIVE_ARMS;
            struct receive_queue_trace *t = &receive_work[n][arm];
            const uint32_t receive_behavior = receive_queue_trial(t, arm, NULL);
            if (receive_behavior) {
                failed |= 1u << (8 + arm);
                if (paced_inflight)
                    goto done;
            }
        }

    for (unsigned n = 0; n < RETRACE_REPEATS; ++n)
        for (unsigned i = 0; i < TITLE_ARMS; ++i) {
            const unsigned arm = (n + i) % TITLE_ARMS;
            struct title_queue_trace *t = &title_trace_work[n][arm];
            const uint32_t title_behavior = receive_queue_trial(&t->queue, arm, t);
            if (title_behavior) {
                failed |= 1u << (8 + RECEIVE_ARMS + arm);
                if (paced_inflight)
                    goto done;
            }
        }

done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_retrace(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    accu_ai_setup_emit(chunk, emit);
    for (unsigned n = 0; n < frame_count; ++n) {
        for (unsigned mode = 0; mode < RETRACE_MODES; ++mode) {
            for (unsigned late = 0; late < 2; ++late) {
                const struct retrace_run *r = &frames[n][mode][late];
                if (!r->launch_vi && !r->failed)
                    continue;
                emit(chunk, "ACCU64/1 RETRACE %u %u %u %u %u %u %u %u %u %u %u %u %u %u %02x %02x %u %04x\n",
                     RDP_VI_RETRACE,n,mode,late,r->launch_vi,r->build_vi,r->build_lo,r->build_hi,
                     r->prior_end.lo,r->prior_end.hi,r->next_end.lo,r->next_end.hi,r->arm.lo,r->arm.hi,
                     r->vi_before_ack,r->vi_after_ack,r->selected_vi,r->failed);
                emit(chunk, "ACCU64/1 RETRACEREADY %u %u %u %u %06x %06x %03x %02x %u %08x %08x %08x\n",
                     RDP_VI_RETRACE,n,mode,late,r->ready.end,r->ready.current,r->ready.status,
                     r->ready.mi,r->ready.vi,r->pixel[0],r->pixel[1],r->pixel[2]);
                if (r->vi[1].tick.hi && r->arm.hi)
                    emit(chunk, "ACCU64/1 RETRACESLACK %u %u %u %u %+d %+d %u %u\n",
                         RDP_VI_RETRACE, n, mode, late,
                         (int32_t)(r->vi[1].tick.lo - r->arm.hi),
                         (int32_t)(r->vi[1].tick.hi - r->arm.lo),
                         r->build_hi - r->build_lo,
                         r->next_end.hi ? r->next_end.lo - r->build_hi : 0);
                for (unsigned i = 0; i < 5; ++i) {
                    const struct retrace_edge *e = i < 3 ? &r->vi[i] : &r->dp[i - 3];
                    if (!e->tick.hi)
                        continue;
                    emit(chunk, "ACCU64/1 RETRACEEDGE %u %u %u %u %u %u %u %06x %06x %03x %02x %u %u %02x\n",
                         RDP_VI_RETRACE,n,mode,late,i,e->tick.lo,e->tick.hi,e->device.end,
                         e->device.current,e->device.status,e->device.mi,e->device.vi,
                         i < 3 ? 0 : r->dp_ack[i - 3], i < 3 ? 0 : r->dp_after_ack[i - 3]);
                }
            }
        }
    }
    for (unsigned n = 0; n < queue_count; ++n) {
        for (unsigned drained = 0; drained < 2; ++drained) {
            const struct retrace_queue_trace *q = &queues[n][drained];
            if (!q->entry && !q->failed)
                continue;
            emit(chunk, "ACCU64/1 RETRACEQUEUE %u %u %u %u %u %u %03x %02x %u %u %u %u %u %u %u %u %x\n",
                 RDP_VI_RETRACE,n,drained,q->launch_vi,q->wait_vi,q->entry,q->wait_dpc,q->wait_mi,
                 q->receive.lo,q->receive.hi,q->before,q->dp_before,q->after,q->taken,
                 q->drop,q->next_message,q->failed);
            emit(chunk, "ACCU64/1 RETRACEQUEUEDP %u %u %u %u %u %u %u %02x %03x %06x %u %02x %u\n",
                 RDP_VI_RETRACE,n,drained,q->end.lo,q->end.hi,q->dp.lo,q->dp.hi,
                 q->dp_mi,q->dp_status,q->dp_current,q->ack,q->after_ack,q->post);
            emit(chunk, "ACCU64/1 RETRACEQUEUEVI %u %u %u %u %u %u %u\n",
                 RDP_VI_RETRACE,n,drained,q->first_vi.lo,q->first_vi.hi,q->next_vi.lo,q->next_vi.hi);
        }
    }
    for (unsigned n = 0; n < RETRACE_REPEATS; ++n)
        for (unsigned arm = 0; arm < RECEIVE_ARMS; ++arm)
            emit_receive_queue(&receive_queues[n][arm], n, arm, chunk, emit);
    for (unsigned n = 0; n < RETRACE_REPEATS; ++n)
        for (unsigned arm = 0; arm < TITLE_ARMS; ++arm) {
            const struct title_queue_trace *t = &accu_retrace_title_queues[n][arm];
            if (!t->queue.entry && !t->queue.failed)
                continue;
            const unsigned id = RECEIVE_ARMS + arm;
            emit_receive_queue(&t->queue, n, id, chunk, emit);
            emit(chunk, "ACCU64/1 RETRACETITLEWORK %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
                 RDP_VI_RETRACE,n,id,arm & 1 ? TITLE_LONG : TITLE_SHORT,arm & 2 ? TITLE_LONG : TITLE_SHORT,
                 t->work[TITLE_BEFORE].lo,t->work[TITLE_BEFORE].hi,t->build_count[TITLE_BEFORE],t->built[TITLE_BEFORE],
                 t->work[TITLE_AFTER].lo,t->work[TITLE_AFTER].hi,t->build_count[TITLE_AFTER],t->built[TITLE_AFTER],
                 t->ready,t->second_receive.lo,t->second_receive.hi);
        }
}

enum {
    YIELD_V_START = 0x03ff0000,
    YIELD_NTSC_RENDER_MIN = 265900, YIELD_NTSC_RENDER_MAX = 266500,
    YIELD_RENDER_MIN = 260000, YIELD_RENDER_MAX = 350000,
};

struct yield_poll {
    struct yield_run *out;
    uint32_t start, last_dp_clear, last_end_clear, last_current_short;
    struct rdp_vi_bracket *work;
    uint32_t end; /* Fixed poll-local endpoint, independent of resident globals. */
};

struct yield_workspace {
    struct yield_run runs[YIELD_REPEATS][YIELD_ARMS];
    _Alignas(16) struct yield_poll poll;
};

#define yield_work (*(struct yield_workspace *)ACCU_SCRATCH(paced_yield_work))
ACCU_SCRATCH_CHECK(paced_yield_work, sizeof yield_work, 16);
/* Keep the live traces and poll state on distinct VR4300 data cache indices. */
_Static_assert(((ACCU_SCRATCH_BASE + ACCU_paced_yield_work_OFFSET) & 0x1fff) + sizeof yield_work <= 0x2000,
               "Graphics yield workspace crosses a data cache span");

/* Reuse the yield slot in the census's separate lifetime. Keep every live
 * result, the event ledger, poll state and cached LW control on distinct
 * D-cache indices, independently of the caller's stack frame. */
struct census_workspace {
    struct census_run runs[YIELD_REPEATS][CENSUS_CONTEXTS][CENSUS_MODES];
    _Alignas(16) struct yield_run events;
    _Alignas(16) struct yield_poll poll;
    _Alignas(16) uint32_t cached[2];
};
#define census_work (*(struct census_workspace *)ACCU_SCRATCH(paced_yield_work))
_Static_assert(sizeof census_work <= ACCU_paced_yield_work_BYTES &&
                   (ACCU_SCRATCH_BASE + ACCU_paced_yield_work_OFFSET) % _Alignof(struct census_workspace) == 0,
               "Census live state fits the shared yield slot");
_Static_assert(((ACCU_SCRATCH_BASE + ACCU_paced_yield_work_OFFSET) & 0x1fff) + sizeof census_work <= 0x2000,
               "Census live state crosses a data cache span");

static inline __attribute__((always_inline)) void yield_read_snapshot(struct yield_edge *e, uint32_t mi)
{
    e->mi = mi;
    e->status = *sp_status;
    e->pc = *(volatile uint32_t *)0xa4080000;
    e->end = dpc[DPC_END];
    e->current = dpc[DPC_CURRENT];
    e->dpc = dpc[DPC_STATUS];
}

static void yield_snapshot(struct yield_edge *e, uint32_t mi)
{
    /* Keep the shared observer's call graph separate from the final SP
     * path. Sharing this out-of-line call shifts the retrace polling code. */
    yield_read_snapshot(e, mi);
}

static bool wait_yield(struct yield_poll *p, struct yield_edge *sp, uint32_t release_lo, uint32_t limit)
{
    struct yield_run *r = p->out;
    uint32_t last_sp_clear = release_lo;
    for (;;) {
        const uint32_t lo = TICKS_READ() - p->start;
        const uint32_t mi = *mi_interrupt;
        const uint32_t hi = TICKS_READ() - p->start;
        if (p->work && !p->work->hi) {
            if (*sp_status & SP_STATUS_SIG1)
                p->work->hi = TICKS_READ() - p->start;
            else
                p->work->lo = hi;
        }
        if (!r->accepted.hi) {
            if (dpc[DPC_END] == p->end && !(dpc[DPC_STATUS] & (START_VALID | END_VALID))) {
                r->accepted = (struct rdp_vi_bracket){p->last_end_clear, TICKS_READ() - p->start};
                volatile struct rdp_vi_snapshot *a = &r->acceptance;
                a->end = dpc[DPC_END];
                a->current = dpc[DPC_CURRENT];
                a->status = dpc[DPC_STATUS];
                a->mi = *mi_interrupt;
                a->vi = paced_vi[4];
            } else {
                p->last_end_clear = hi;
            }
        }
        if (!r->current.hi) {
            const uint32_t before_cursor = TICKS_READ() - p->start;
            if (dpc[DPC_CURRENT] == p->end)
                r->current = (struct rdp_vi_bracket){p->last_current_short, TICKS_READ() - p->start};
            else
                p->last_current_short = before_cursor;
        }
        if (!(mi & MI_DP)) {
            p->last_dp_clear = lo;
        } else if (!r->dp.tick.hi) {
            r->dp.tick = (struct rdp_vi_bracket){p->last_dp_clear, hi};
            yield_snapshot(&r->dp, mi);
            r->ai_dp = paced_ai[2];
            r->dp.service_lo = TICKS_READ() - p->start;
            *mi_mode = 0x800;
            dma_barrier();
            r->dp.ack = TICKS_READ() - p->start;
            r->dp.after_ack = *mi_interrupt;
            paced_inflight = false;
        }
        if (sp && (mi & MI_SP)) {
            sp->tick = (struct rdp_vi_bracket){last_sp_clear, hi};
            yield_snapshot(sp, mi);
            sp->service_lo = TICKS_READ() - p->start;
            *sp_status = 8;
            dma_barrier();
            sp->ack = TICKS_READ() - p->start;
            sp->after_ack = *mi_interrupt;
            return true;
        }
        if (!sp && r->dp.tick.hi)
            return true;
        last_sp_clear = lo;
        if (lo >= limit)
            return false;
    }
}

extern const uint8_t accu_wrap_observer_start[], accu_wrap_observer_end[];
static bool prepare_wrap_observer;

static bool begin_yield(struct yield_poll *poll, uint32_t start_bus, bool with_ai)
{
    struct yield_run *r = poll->out;
    poll->end = yield_end;
    accu_dmem_bw_dp_reset();
    /* Give the END observer a distinct idle cursor in every repeat. */
    dpc[DPC_START] = start_bus;
    dma_barrier();
    dpc[DPC_END] = start_bus;
    dma_barrier();
    if (prepare_wrap_observer) {
        /* Fill the entire launch/poll/drain path before field alignment and
         * the epoch. Its linked 4 KiB range has distinct I-cache indices. */
        for (const uint8_t *p = accu_wrap_observer_start; p < accu_wrap_observer_end; p += 32)
            __asm__ volatile("cache 0x14,0(%0)" :: "r"(p) : "memory");
    }
    if (!paced_wait_line(YIELD_PHASE - 2) || !paced_wait_line(YIELD_PHASE) ||
        dpc[DPC_END] != start_bus || (dpc[DPC_STATUS] & DPC_BUSY)) {
        r->failed = 1;
        return false;
    }
    accu_overlap_ai_start(with_ai);
    poll->start = TICKS_READ();
    r->beam = paced_vi[4];
    r->ai_launch = paced_ai[2];
    paced_inflight = true;
    return true;
}

/* Keep DPC reads and snapshots out of the final SP polling interval. */
static inline __attribute__((always_inline)) uint32_t wait_final_mi(uint32_t start, uint32_t limit, struct rdp_vi_bracket *tick)
{
    uint32_t last_clear = tick->lo;
    for (;;) {
        const uint32_t before = TICKS_READ() - start;
        const uint32_t mi = *mi_interrupt;
        if (mi & (MI_SP | MI_DP)) {
            *tick = (struct rdp_vi_bracket){last_clear, TICKS_READ() - start};
            return mi;
        }
        if (before >= limit)
            return 0;
        last_clear = before;
    }
}

static bool yield_trial(struct yield_run *r, unsigned count, uint32_t start_bus)
{
    struct yield_poll *const poll = &yield_work.poll;
    *poll = (struct yield_poll){.out = r};
    const uint32_t limit = TICKS_FROM_MS(30);
    if (!begin_yield(poll, start_bus, true))
        return false;
    for (unsigned i = 0; i <= 2 * count; ++i) {
        const bool audio = i & 1, final = i == 2 * count;
        /* Establish the negative DPC witnesses before releasing the code
         * that submits the final list. Observe both transitions after SP. */
        if (final && (r->accepted.hi || r->current.hi ||
                      dpc[DPC_END] != start_bus || dpc[DPC_CURRENT] != start_bus)) {
            r->failed |= 32;
            return false;
        }
        r->release[i].lo = TICKS_READ() - poll->start;
        const unsigned entry = audio ? RSP_AUDIO_ENTRY : i ? RSP_GFX_RESUME : RSP_GFX_ENTRY;
        accu_rsp_yield_start(entry, !audio && !final);
        r->release[i].hi = TICKS_READ() - poll->start;
        struct yield_edge *e = &r->sp[i];
        bool observed;
        if (final) {
            poll->last_end_clear = r->release[i].lo;
            poll->last_current_short = r->release[i].lo;
            e->tick.lo = r->release[i].lo;
            const uint32_t mi = wait_final_mi(poll->start, limit, &e->tick);
            poll->last_dp_clear = e->tick.lo;
            if (mi & MI_DP) {
                const uint32_t last_clear = e->tick.lo;
                e->tick = (struct rdp_vi_bracket){0};
                observed = wait_yield(poll, e, last_clear, limit);
            } else {
                observed = (mi & MI_SP) != 0;
                if (observed) {
                    yield_read_snapshot(e, mi);
                    e->service_lo = TICKS_READ() - poll->start;
                    *sp_status = 8;
                    dma_barrier();
                    e->ack = TICKS_READ() - poll->start;
                    e->after_ack = *mi_interrupt;
                }
            }
        } else {
            observed = wait_yield(poll, e, r->release[i].lo, limit);
        }
        if (!observed) {
            r->failed |= 2;
            return false;
        }
        const unsigned status = audio ? 0x43 : final ? 0x243 : 0x3c3;
        const unsigned next_pc = audio ? RSP_AUDIO_HALT : final ? RSP_GFX_HALT : RSP_GFX_RESUME;
        if ((e->status & 0x3cf) != status || e->pc != next_pc ||
            (!final && e->end != start_bus) || (e->after_ack & MI_SP))
            r->failed |= 4;
        const unsigned segments = final ? RSP_GFX_SEGMENTS - count : 1;
        const int32_t earliest = (int32_t)(e->tick.lo - r->release[i].hi);
        const int32_t latest = (int32_t)(e->tick.hi - r->release[i].lo);
        if (earliest < (audio ? 2900 : 6000 * (int)segments) ||
            latest > (audio ? 3400 : 6500 * (int)segments + 300))
            r->failed |= 128;
    }
    r->ai_final = paced_ai[2];
    r->segments = accu_rsp_yield_segments();
    if (!wait_yield(poll, NULL, 0, limit)) {
        r->failed |= 8;
        return false;
    }
    const struct yield_edge *final = &r->sp[2 * count];
    if ((r->beam & 0x3feu) != YIELD_PHASE || !r->ai_launch || !r->ai_final ||
        r->segments != RSP_GFX_SEGMENTS)
        r->failed |= 16;
    if (!r->accepted.hi || r->accepted.lo < r->release[2 * count].lo ||
        r->accepted.hi >= r->dp.tick.lo || final->tick.hi >= r->dp.tick.lo ||
        !r->current.hi || r->current.lo < r->release[2 * count].lo ||
        r->dp.end != yield_end || r->dp.current != yield_end || (r->dp.dpc & DPC_BUSY) ||
        (r->dp.after_ack & MI_DP) || !accu_dmem_bw_dp_payload())
        r->failed |= 32;
    if (!accu_overlap_ai_drain())
        r->failed |= 64;
    return !r->failed;
}

static void restore_yield(void)
{
    accu_overlap_sp_restore();
    if (yield_ai_owned)
        accu_overlap_ai_restore();
    restore_paced();
}

enum graphics_program { GRAPHICS_YIELD, GRAPHICS_PRODUCER, GRAPHICS_CENSUS, GRAPHICS_WRAP };

__attribute__((cold)) static bool setup_yield(struct accu_result *result, uint32_t base,
                                             enum graphics_program program)
{
    prepare_wrap_observer = false;
    static const uint32_t mode[14] = {
        PACED_VI_CONTROL, 0, PACED_WIDTH, 1023, 0, 0x03e52239, 0x20d, 0xc15,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    yield_ai_owned = false;
    if (paced_ai[2] || (paced_ai[3] & 0xc0000000u)) {
        accu_skip(result, 1);
        return false;
    }
    if (!accu_rdp_claim(result))
        return false;
    if (!accu_overlap_sp_claim(result)) {
        accu_rdp_restore();
        return false;
    }
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    __asm__ volatile("mfc0 %0,$12" : "=r"(paced_saved_sr));
    paced_inflight = false;
    accu_on_cleanup(restore_yield);
    if (!accu_overlap_ai_claim(result))
        return false;
    yield_ai_owned = true;
    accu_on_cleanup(restore_yield);
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr & ~1u) : "memory");
    paced_vi[0] = 0;
    setup_paced_list();
    yield_end = base + sizeof paced_commands;
    if (!(program == GRAPHICS_YIELD ? accu_rsp_yield_prepare(base, yield_end) :
          program == GRAPHICS_WRAP ? accu_rsp_yield_paced_prepare() :
                                     accu_rsp_producer_prepare(base, yield_end, program == GRAPHICS_CENSUS ?
                                                               base + offer_words[1] * 4 : 0))) {
        accu_exact(result, 1, 0);
        return false;
    }
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = mode[i];
    paced_vi[1] = (uintptr_t)paced_scanout & 0x1fffffffu;
    paced_vi[0] = mode[0];
    dma_barrier();

    return true;
}

static void retain_yield_runs(struct accu_result *result)
{
    (void)result;
    memcpy(yields, yield_work.runs, sizeof yields);
}

__attribute__((cold)) static void yield_case(struct accu_result *result)
{
    yield_count = 0;
    const uint32_t base = (uintptr_t)paced_commands & 0x1fffffffu;
    if (!setup_yield(result, base, GRAPHICS_YIELD))
        return;
    memset(yield_work.runs, 0, sizeof yield_work.runs);
    accu_after_cleanup(retain_yield_runs);
    paced_vi[10] = YIELD_V_START;
    dma_barrier();
    /* Cross a field boundary before the first launch to clear inherited
     * vertical fetch state, including after a USB or menu rerun. */
    if (paced_vi[9] || paced_vi[10] != YIELD_V_START ||
        !paced_wait_line(2) || !paced_wait_line(0) || !paced_wait_line(2)) {
        accu_exact(result, 0x100, 0);
        return;
    }
    /* Exercise the same code, list and AI path before scoring the first arm. */
    struct yield_run *warmup = &yield_work.runs[0][0];
    if (!yield_trial(warmup, 0, base)) {
        yield_count = 1;
        accu_exact(result, 1, 0);
        return;
    }
    memset(warmup, 0, sizeof *warmup);

    const bool ntsc = get_tv_type() == TV_NTSC;
    const int32_t minimum = ntsc ? YIELD_NTSC_RENDER_MIN : YIELD_RENDER_MIN;
    const int32_t maximum = ntsc ? YIELD_NTSC_RENDER_MAX : YIELD_RENDER_MAX;
    uint32_t failed = 0;
    for (unsigned rep = 0; rep < YIELD_REPEATS; ++rep) {
        yield_count = rep + 1;
        for (unsigned i = 0; i < YIELD_ARMS; ++i) {
            unsigned arm = (i + rep) % YIELD_ARMS;
            struct yield_run *run = &yield_work.runs[rep][arm];
            if (!yield_trial(run, arm, base)) {
                failed |= 1u << arm;
                if (paced_inflight || !run->dp.tick.hi)
                    goto done;
                continue;
            }
            const struct yield_edge *final = &run->sp[2 * arm];
            if (!accu_timing_in_range((int32_t)(run->dp.tick.lo - final->tick.hi), minimum, maximum) ||
                !accu_timing_in_range((int32_t)(run->dp.tick.hi - final->tick.lo), minimum, maximum)) {
                run->failed |= 256;
            }
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_yield(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned n = 0; n < yield_count; ++n)
        for (unsigned arm = 0; arm < YIELD_ARMS; ++arm) {
            const struct yield_run *r = &yields[n][arm];
            if (!r->beam && !r->failed)
                continue;
            emit(chunk, "ACCU64/1 GFXYIELD %u %u %u %u %03x %03x %03x %u %x %u %u %06x %06x %03x %02x %u %u\n",
                 RDP_VI_YIELD,n,arm,r->beam,r->ai_launch,r->ai_final,r->ai_dp,r->segments,r->failed,
                 r->accepted.lo,r->accepted.hi,r->acceptance.end,r->acceptance.current,
                 r->acceptance.status,r->acceptance.mi,r->current.lo,r->current.hi);
            const struct yield_edge *final = &r->sp[2 * arm], *dp = &r->dp;
            if (final->tick.hi && dp->tick.hi)
                emit(chunk, "ACCU64/1 GFXYIELDTAIL %u %u %u %d %d %d %d\n",
                     RDP_VI_YIELD, n, arm, (int32_t)(dp->tick.lo - final->tick.hi),
                     (int32_t)(dp->tick.hi - final->tick.lo), (int32_t)(dp->service_lo - final->ack),
                     (int32_t)(dp->ack - final->service_lo));
            for (unsigned i = 0; i < YIELD_EVENTS + 1; ++i) {
                const struct yield_edge *e = i < YIELD_EVENTS ? &r->sp[i] : &r->dp;
                if (!e->tick.hi)
                    continue;
                const struct rdp_vi_bracket release = i < YIELD_EVENTS ? r->release[i] : (struct rdp_vi_bracket){0};
                emit(chunk, "ACCU64/1 GFXYIELDEDGE %u %u %u %u %u %u %u %u %02x %03x %03x %06x %06x %03x %u %u %02x\n",
                     RDP_VI_YIELD,n,arm,i,release.lo,release.hi,e->tick.lo,e->tick.hi,e->mi,
                     e->status,e->pc,e->end,e->current,e->dpc,e->service_lo,e->ack,e->after_ack);
            }
        }
}

static void preempt_at(const struct yield_poll *p, uint32_t count)
{
    while ((uint32_t)(TICKS_READ() - p->start) < count)
        ;
}

static void preempt_release(struct yield_poll *p, unsigned index, unsigned entry, bool request)
{
    struct rdp_vi_bracket *release = &p->out->release[index];
    release->lo = TICKS_READ() - p->start;
    accu_rsp_yield_start(entry, request);
    release->hi = TICKS_READ() - p->start;
}

static bool preempt_sp(struct yield_poll *p, unsigned index, uint32_t limit)
{
    return wait_yield(p, &p->out->sp[index], p->out->release[index].lo, limit);
}

static bool preempt_edge(const struct yield_edge *e, unsigned status, unsigned pc)
{
    return (e->status & 0x3cf) == status && e->pc == pc && !(e->after_ack & MI_SP);
}

enum {
    WRAP_ARMS = 2, WRAP_PAD = 72, WRAP_HEAD_WORDS = 8 + 3 * 6,
    WRAP_MID_WORDS = 2 * 6, WRAP_HIGH_OFFSET = 256,
    WRAP_FIRST_COLOR = 0x9c679c67, WRAP_TAIL_ROW = 16,
    WRAP_FLAGS = START_VALID | END_VALID,
    WRAP_FREEZE = 2, WRAP_AUDIO_SECOND = 21000, WRAP_GRAPHICS_FINAL = 25000,
    WRAP_SETUP = 1, WRAP_SP = 2, WRAP_BACKLOG = 4, WRAP_PENDING = 8,
    WRAP_HANDOFF = 16, WRAP_DP = 32, WRAP_SURFACE = 64, WRAP_AI = 128,
};

struct wrap_snapshot {
    struct rdp_vi_bracket tick;
    uint32_t start, end, current, status, mi;
};

struct wrap_sp {
    struct rdp_vi_bracket release, irq;
    uint32_t pc, status, mi, after_ack;
};

struct live_wrap_run {
    struct wrap_snapshot edge[YIELD_EVENTS], handoff, terminal;
    struct wrap_sp sp[YIELD_EVENTS];
    struct rdp_vi_bracket dp, ack, current;
    uint32_t ai[2], beam, after_ack, failed, pixels[4];
};

/* Keep the live drain snapshot and renderer-tail trial at fixed cache indices. */
struct wrap_workspace {
    struct wrap_snapshot snapshot;
    _Alignas(16) struct live_wrap_run trial;
};
#define wrap_work (*(struct wrap_workspace *)ACCU_SCRATCH(paced_wrap_work))
ACCU_SCRATCH_CHECK(paced_wrap_work, sizeof wrap_work, 16);

/* Uses the gap below the RI timing workspace. */
static struct live_wrap_run live_wrap[YIELD_REPEATS][WRAP_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_live_wrap")));
static unsigned live_wrap_count;
static uint32_t wrap_base, wrap_low;

static inline __attribute__((always_inline)) void read_wrap_snapshot(struct wrap_snapshot *s, uint32_t start)
{
    s->tick.lo = TICKS_READ() - start;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->tick.hi = TICKS_READ() - start;
}

__attribute__((cold)) static struct wrap_snapshot wrap_snapshot(uint32_t start)
{
    struct wrap_snapshot s;
    read_wrap_snapshot(&s, start);
    return s;
}

static inline __attribute__((always_inline)) void copy_wrap_snapshot(
    volatile struct wrap_snapshot *out, const volatile struct wrap_snapshot *in)
{
    out->tick.lo = in->tick.lo;
    out->tick.hi = in->tick.hi;
    out->start = in->start;
    out->end = in->end;
    out->current = in->current;
    out->status = in->status;
    out->mi = in->mi;
}

__attribute__((cold, noinline)) static void wrap_drain_snapshot(uint32_t start)
{
    read_wrap_snapshot(&wrap_work.snapshot, start);
}

__attribute__((cold)) static void wrap_commands(void)
{
    _Static_assert(WRAP_HIGH_OFFSET + PACED_COMMAND_WORDS + 2 * WRAP_PAD <=
                   sizeof frame_commands / sizeof *frame_commands, "Both lobes fit the inactive command buffer");
    _Static_assert(PACED_COMMAND_WORDS - WRAP_HEAD_WORDS <= WRAP_HIGH_OFFSET,
                   "Wrapped tail must not overwrite the old range");
    uint32_t *const high = frame_commands + WRAP_HIGH_OFFSET;
    uint32_t *const suffix = high + WRAP_HEAD_WORDS + 2 * WRAP_PAD;
    memcpy(high, paced_commands, WRAP_HEAD_WORDS * sizeof(uint32_t));
    memset(high + WRAP_HEAD_WORDS, 0, 2 * WRAP_PAD * sizeof(uint32_t));
    memcpy(suffix, paced_commands + WRAP_HEAD_WORDS,
           (PACED_COMMAND_WORDS - WRAP_HEAD_WORDS) * sizeof(uint32_t));
    /* Keep the first lobe's color visible above the successor's draw band. */
    for (unsigned i = 0; i < PACED_FILL_COUNT - 3; ++i)
        suffix[6 * i + 3] = WRAP_TAIL_ROW * 4;
    memcpy(frame_commands, suffix, (PACED_COMMAND_WORDS - WRAP_HEAD_WORDS) * sizeof(uint32_t));
    data_cache_hit_writeback(frame_commands, sizeof frame_commands);
}

__attribute__((cold)) static void wrap_drain(struct live_wrap_run *out, struct yield_poll *p,
                                             uint32_t next, uint32_t end)
{
    /* Read the clock rate and poll epoch before entering the timed loop. */
    const uint32_t limit = TICKS_FROM_MS(30);
    const uint32_t start = p->start;
    const struct wrap_snapshot *const s = &wrap_work.snapshot;
    uint32_t last_dp_clear = p->last_dp_clear, last_short = p->last_current_short;
    if (p->out->current.hi)
        out->current = p->out->current;
    while (TICKS_READ() - start < limit) {
        if (out->handoff.tick.hi && out->current.hi) {
            /* Once both DPC edges have been captured, poll only the DP
             * interrupt so DPC reads do not contend with the renderer. */
            const uint32_t before = TICKS_READ() - start;
            if (!(*mi_interrupt & MI_DP)) {
                last_dp_clear = before;
                continue;
            }
            out->dp = (struct rdp_vi_bracket){last_dp_clear, TICKS_READ() - start};
            wrap_drain_snapshot(start);
            break;
        }
        wrap_drain_snapshot(start);
        if (!out->handoff.tick.hi && s->end == end &&
            s->current >= next && s->current <= end && !(s->status & WRAP_FLAGS))
            copy_wrap_snapshot(&out->handoff, s);
        if (!out->current.hi) {
            if (s->current == end)
                out->current = (struct rdp_vi_bracket){last_short, s->tick.hi};
            else
                last_short = s->tick.lo;
        }
        if (s->mi & MI_DP) {
            out->dp = (struct rdp_vi_bracket){last_dp_clear, s->tick.hi};
            break;
        }
        last_dp_clear = s->tick.lo;
    }
    if (!out->dp.hi)
        return;
    copy_wrap_snapshot(&out->terminal, s);
    out->ack.lo = TICKS_READ() - start;
    *mi_mode = 0x800;
    dma_barrier();
    out->ack.hi = TICKS_READ() - start;
    out->after_ack = *mi_interrupt;
    paced_inflight = false;
}

__attribute__((cold)) static bool wrap_trial(struct live_wrap_run *out, bool wrapped)
{
    static const uint32_t schedule[] = {0, AUDIO_FIRST, GRAPHICS_RESUME,
                                        WRAP_AUDIO_SECOND, WRAP_GRAPHICS_FINAL};
    static const unsigned entry[] = {RSP_GFX_ENTRY, RSP_AUDIO_ENTRY, RSP_GFX_PACED_RESUME,
                                     RSP_AUDIO_ENTRY, RSP_GFX_PACED_RESUME};
    const uint32_t old_end = wrap_base + 4 * (WRAP_HEAD_WORDS + 2 * WRAP_PAD);
    const uint32_t next = wrapped ? wrap_low : old_end;
    const uint32_t starts[] = {wrap_base, wrapped ? next : 0, 0};
    const uint32_t ends[] = {old_end, next + 4 * WRAP_MID_WORDS,
                             next + 4 * (PACED_COMMAND_WORDS - WRAP_HEAD_WORDS)};
    yield_end = ends[2];
    accu_rsp_yield_paced_offers(starts, ends);
    /* Reuse the fixed yield workspace for the producer and interrupt
     * observer until the renderer drain has finished. */
    struct yield_run *const r = &yield_work.runs[0][0];
    struct yield_poll *const p = &yield_work.poll;
    memset(r, 0, sizeof *r);
    *p = (struct yield_poll){.out = r};
    if (!begin_yield(p, wrap_base - 8, true)) {
        out->failed |= WRAP_SETUP;
        return false;
    }
    out->beam = r->beam;
    out->ai[0] = r->ai_launch;
    for (unsigned i = 0; i < YIELD_EVENTS; ++i) {
        const bool audio = i & 1, final = i == YIELD_EVENTS - 1;
        preempt_at(p, schedule[i]);
        preempt_release(p, i, entry[i], !audio && !final);
        const uint32_t limit = final ? TICKS_FROM_MS(30) : schedule[i + 1] - 400;
        if (!preempt_sp(p, i, limit)) {
            out->sp[i].release = r->release[i];
            out->failed |= WRAP_SP;
            return false;
        }
        const struct yield_edge *e = &r->sp[i];
        out->sp[i].release = r->release[i];
        out->sp[i].irq = e->tick;
        out->sp[i].pc = e->pc;
        out->sp[i].status = e->status;
        out->sp[i].mi = e->mi;
        out->sp[i].after_ack = e->after_ack;
        read_wrap_snapshot(&out->edge[i], p->start);
        if (!preempt_edge(e, audio ? 0x043 : final ? 0x243 : 0x3c3,
                          audio ? RSP_AUDIO_HALT : final ? RSP_GFX_PACED_HALT : RSP_GFX_PACED_RESUME))
            out->failed |= WRAP_SP;
    }
    out->ai[1] = paced_ai[2];
    if ((out->beam & 0x3feu) != YIELD_PHASE || accu_rsp_yield_segments() != RSP_GFX_SEGMENTS)
        out->failed |= WRAP_SP;
    if (!out->ai[0] || !out->ai[1])
        out->failed |= WRAP_AI;

    const struct wrap_snapshot *first = &out->edge[0];
    if (first->start != wrap_base || first->end != old_end ||
        first->current < wrap_base || first->current >= old_end ||
        (first->status & (DMA_BUSY | WRAP_FREEZE | WRAP_FLAGS)) != DMA_BUSY)
        out->failed |= WRAP_BACKLOG;
    for (unsigned i = 2; i < YIELD_EVENTS; ++i) {
        const struct wrap_snapshot *s = &out->edge[i];
        const uint32_t expected = ends[i / 2];
        if (s->end != expected || (s->status & WRAP_FREEZE) ||
            (wrapped && (s->start != next || (s->status & WRAP_FLAGS) != WRAP_FLAGS ||
                         s->current < wrap_base || s->current >= old_end)) ||
            (!wrapped && (s->start != wrap_base || (s->status & START_VALID))))
            out->failed |= WRAP_PENDING;
    }
    if (r->dp.tick.hi) {
        out->dp = r->dp.tick;
        out->ack = (struct rdp_vi_bracket){r->dp.service_lo, r->dp.ack};
        out->after_ack = r->dp.after_ack;
        out->failed |= WRAP_DP;
    } else {
        wrap_drain(out, p, next, ends[2]);
    }
    if (!out->handoff.tick.hi || out->handoff.start != (wrapped ? next : wrap_base))
        out->failed |= WRAP_HANDOFF;
    const struct wrap_snapshot *terminal = &out->terminal;
    if (!out->dp.hi || !out->current.hi || out->dp.lo <= out->sp[4].irq.hi ||
        terminal->end != ends[2] || terminal->current != ends[2] ||
        (terminal->status & (DPC_BUSY | WRAP_FREEZE)) || (out->after_ack & MI_DP))
        out->failed |= WRAP_DP;
    if (paced_inflight)
        return false;
    volatile const uint32_t *const pixels = UncachedAddr(paced_pixels);
    out->pixels[0] = pixels[0];
    out->pixels[1] = pixels[WRAP_TAIL_ROW * (PACED_WIDTH / 2) - 1];
    out->pixels[2] = pixels[WRAP_TAIL_ROW * (PACED_WIDTH / 2)];
    out->pixels[3] = pixels[sizeof paced_pixels / sizeof *paced_pixels - 1];
    if (out->pixels[0] != WRAP_FIRST_COLOR || out->pixels[1] != WRAP_FIRST_COLOR ||
        out->pixels[2] != PACED_PIXEL || out->pixels[3] != PACED_PIXEL)
        out->failed |= WRAP_SURFACE;
    if (!accu_overlap_ai_drain()) {
        out->failed |= WRAP_AI;
        return false;
    }
    return true;
}

__attribute__((cold)) static bool setup_live_wrap(struct accu_result *result)
{
    wrap_base = PhysicalAddr(frame_commands + WRAP_HIGH_OFFSET);
    wrap_low = PhysicalAddr(frame_commands);
    if (!setup_yield(result, wrap_base, GRAPHICS_WRAP))
        return false;
    prepare_wrap_observer = true;
    wrap_commands();
    paced_vi[10] = YIELD_V_START;
    dma_barrier();
    if (!paced_wait_line(2) || !paced_wait_line(0) || !paced_wait_line(2)) {
        accu_exact(result, WRAP_SETUP, 0);
        return false;
    }
    return true;
}

__attribute__((cold)) static void live_wrap_case(struct accu_result *result)
{
    live_wrap_count = 0;
    if (!setup_live_wrap(result))
        return;

    uint32_t failed = 0;
    for (unsigned i = 0; i < YIELD_REPEATS * WRAP_ARMS; ++i) {
        const bool wrapped = (i + i / WRAP_ARMS) & 1;
        struct live_wrap_run *out = &live_wrap[i / WRAP_ARMS][wrapped];
        *out = (struct live_wrap_run){0};
        ++live_wrap_count;
        const bool complete = wrap_trial(out, wrapped);
        failed |= out->failed << (8 * wrapped);
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_live_wrap(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned i = 0; i < live_wrap_count; ++i) {
        const unsigned arm = (i + i / WRAP_ARMS) & 1;
        const struct live_wrap_run *r = &live_wrap[i / WRAP_ARMS][arm];
        emit(chunk, "ACCU64/1 GFXWRAP %u %u %u %06x %06x %u %03x %03x %02x %08x %08x %08x %08x\n",
             RDP_VI_YIELD_WRAP, i, arm, wrap_base, wrap_low, r->beam, r->ai[0], r->ai[1],
             r->failed, r->pixels[0], r->pixels[1], r->pixels[2], r->pixels[3]);
        for (unsigned j = 0; j < YIELD_EVENTS; ++j) {
            const struct wrap_sp *e = &r->sp[j];
            if (e->release.hi)
                emit(chunk, "ACCU64/1 GFXWRAPSP %u %u %u %u %u %u %03x %03x %02x %02x\n",
                     i, j, e->release.lo, e->release.hi, e->irq.lo, e->irq.hi,
                     e->pc, e->status, e->mi, e->after_ack);
        }
        const struct wrap_snapshot *const snapshots[] = {
            &r->edge[0], &r->edge[1], &r->edge[2], &r->edge[3], &r->edge[4],
            &r->handoff, &r->terminal,
        };
        for (unsigned j = 0; j < sizeof snapshots / sizeof *snapshots; ++j) {
            const struct wrap_snapshot *s = snapshots[j];
            if (s->tick.hi)
                emit(chunk, "ACCU64/1 GFXWRAPSTATE %u %u %u %u %06x %06x %06x %03x %02x\n",
                     i, j, s->tick.lo, s->tick.hi, s->start, s->end, s->current, s->status, s->mi);
        }
        if (r->dp.hi)
            emit(chunk, "ACCU64/1 GFXWRAPDP %u %u %u %u %u %u %u %02x %d %d\n",
                 i, r->current.lo, r->current.hi, r->dp.lo, r->dp.hi, r->ack.lo, r->ack.hi,
                 r->after_ack, (int32_t)(r->dp.lo - r->sp[4].irq.hi), (int32_t)(r->dp.hi - r->sp[4].irq.lo));
    }
}

enum { RENDERER_TAIL_TRIALS = YIELD_REPEATS * WRAP_ARMS };
struct renderer_tail_run {
    struct rdp_vi_bracket sp, successor, current, dp;
    uint32_t ownership;
};
static struct renderer_tail_run renderer_tail[RENDERER_TAIL_TRIALS];
static unsigned renderer_tail_count;

static struct rdp_vi_bounds renderer_interval(struct rdp_vi_bracket after, struct rdp_vi_bracket before)
{
    if (!after.hi || !before.hi)
        return (struct rdp_vi_bounds){INT32_MIN, INT32_MIN};
    return (struct rdp_vi_bounds){(int32_t)(after.lo - before.hi), (int32_t)(after.hi - before.lo)};
}

__attribute__((cold)) static void renderer_tail_case(struct accu_result *result)
{
    renderer_tail_count = 0;
    if (!setup_live_wrap(result))
        return;

    /* The original three cold boots and their reruns measured these
     * apertures in both layouts. Score each component independently. */
    uint32_t failed = 0;
    struct live_wrap_run *const trial = &wrap_work.trial;
    for (unsigned i = 0; i < RENDERER_TAIL_TRIALS; ++i) {
        const unsigned arm = (i + i / WRAP_ARMS) & 1;
        memset(trial, 0, sizeof *trial);
        const bool complete = wrap_trial(trial, arm);
        const struct renderer_tail_run r = {
            .sp = trial->sp[YIELD_EVENTS - 1].irq, .successor = trial->handoff.tick,
            .current = trial->current, .dp = trial->dp, .ownership = trial->failed,
        };
        renderer_tail[renderer_tail_count++] = r;
        failed |= trial->failed << (8 * arm);
        const struct rdp_vi_bounds successor = renderer_interval(r.successor, r.sp);
        const struct rdp_vi_bounds drain = renderer_interval(r.dp, r.current);
        if (!accu_timing_in_range(successor.lower, 74000, 77500) ||
            !accu_timing_in_range(successor.upper, 74000, 77500))
            failed |= 1u << (16 + 2 * arm);
        if (!accu_timing_in_range(drain.lower, 154000, 157500) || !accu_timing_in_range(drain.upper, 154000, 157500))
            failed |= 1u << (17 + 2 * arm);
        if (!complete)
            break;
    }
    accu_exact_scored(result, failed, UINT32_C(0xffff0000));
}

__attribute__((cold)) static void emit_renderer_tail(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned i = 0; i < renderer_tail_count; ++i) {
        const struct renderer_tail_run *const r = &renderer_tail[i];
        const unsigned arm = (i + i / WRAP_ARMS) & 1;
        const struct rdp_vi_bounds successor = renderer_interval(r->successor, r->sp);
        const struct rdp_vi_bounds drain = renderer_interval(r->dp, r->current);
        const struct rdp_vi_bounds full = renderer_interval(r->dp, r->sp);
        emit(chunk, "ACCU64/1 GFXWRAPTAIL %u %u %u %02x %u %u %u %u %u %u %u %u %d %d %d %d %d %d\n",
             RDP_VI_RENDERER_TAIL, i, arm, r->ownership, r->sp.lo, r->sp.hi, r->successor.lo, r->successor.hi,
             r->current.lo, r->current.hi, r->dp.lo, r->dp.hi, successor.lower, successor.upper,
             drain.lower, drain.upper, full.lower, full.upper);
    }
}

enum {
    RESUME_LIVE, RESUME_NO_YIELD, RESUME_DRAINED, RESUME_ARMS,
    RESUME_REQUEST_AT = 3000, RESUME_AT = 12500, RESUME_AUDIO_AT = 30000,
};

enum resume_sample {
    RESUME_YIELD_STATE, RESUME_BEFORE, RESUME_AFTER, RESUME_MIDDLE,
    RESUME_FINAL, RESUME_AUDIO, RESUME_TERMINAL, RESUME_SAMPLES,
};

struct resume_run {
    struct wrap_snapshot state[RESUME_SAMPLES];
    struct wrap_sp first, final, audio;
    struct rdp_vi_bracket request, prefix, current, dp;
    uint32_t beam[RESUME_SAMPLES], launch_vi, h_start, origin, ai[2];
    uint32_t segments, pixels[6], after_dp_ack, failed;
};

static struct resume_run resume_runs[YIELD_REPEATS][RESUME_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_yield_resume")));
static unsigned resume_count;

__attribute__((cold)) static void resume_sample(struct resume_run *r, unsigned sample,
                                                 uint32_t start)
{
    r->state[sample] = wrap_snapshot(start);
    r->beam[sample] = paced_vi[4];
    r->state[sample].tick.hi = TICKS_READ() - start;
}

__attribute__((cold)) static bool resume_irq(struct resume_run *r, struct yield_poll *p,
                                             struct wrap_sp *sp, unsigned launch,
                                             unsigned sample, uint32_t middle, uint32_t limit)
{
    sp->release = p->out->release[launch];
    uint32_t last_clear = sp->release.lo;
    while (TICKS_READ() - p->start < limit) {
        const uint32_t lo = TICKS_READ() - p->start;
        const uint32_t mi = *mi_interrupt;
        const uint32_t hi = TICKS_READ() - p->start;
        if (!(mi & MI_DP))
            p->last_dp_clear = lo;
        if (mi & MI_SP) {
            sp->irq = (struct rdp_vi_bracket){last_clear, hi};
            sp->mi = mi;
            sp->status = *sp_status;
            sp->pc = *(volatile uint32_t *)0xa4080000;
            if (sample < RESUME_SAMPLES)
                resume_sample(r, sample, p->start);
            *sp_status = SP_WSTATUS_CLEAR_INTR;
            dma_barrier();
            sp->after_ack = *mi_interrupt;
            return true;
        }
        if (middle && !r->state[RESUME_MIDDLE].tick.hi && dpc[DPC_END] == middle)
            resume_sample(r, RESUME_MIDDLE, p->start);
        last_clear = lo;
    }
    return false;
}

static bool resume_sp_matches(const struct wrap_sp *s, unsigned status, unsigned pc)
{
    return s->irq.hi && (s->mi & MI_SP) && (s->status & 0x3cf) == status &&
           s->pc == pc && !(s->after_ack & MI_SP);
}

static bool resume_range(const struct wrap_snapshot *s, uint32_t end)
{
    return s->tick.hi && s->start == wrap_base && s->end == end &&
           s->current >= wrap_base && s->current <= end &&
           !(s->status & (WRAP_FREEZE | WRAP_FLAGS));
}

/* Keep this observer independent of the already qualified #1151 polling
 * loop. Reusing wrap_drain changes its compiled MMIO cadence. */
__attribute__((cold)) static bool resume_drain(struct resume_run *r, struct yield_poll *p,
                                               uint32_t end)
{
    uint32_t last_dp_clear = p->last_dp_clear;
    const struct wrap_snapshot *final = &r->state[RESUME_FINAL];
    uint32_t last_short = final->current < end ? final->tick.lo : 0;
    while (TICKS_READ() - p->start < TICKS_FROM_MS(30)) {
        const struct wrap_snapshot s = wrap_snapshot(p->start);
        if (!r->current.hi) {
            if (s.current == end)
                r->current = (struct rdp_vi_bracket){last_short, s.tick.hi};
            else
                last_short = s.tick.lo;
        }
        if (s.mi & MI_DP) {
            r->dp = (struct rdp_vi_bracket){last_dp_clear, s.tick.hi};
            r->state[RESUME_TERMINAL] = s;
            r->beam[RESUME_TERMINAL] = paced_vi[4];
            *mi_mode = 0x800;
            dma_barrier();
            r->after_dp_ack = *mi_interrupt;
            paced_inflight = false;
            return true;
        }
        last_dp_clear = s.tick.lo;
    }
    return false;
}

#define RESUME_TRIAL_CODE __attribute__((cold))
#define RESUME_TRIAL_NAME resume_trial
#define RESUME_TRIAL_EXTRA
#define RESUME_TRIAL_DRAIN(r, p, end) resume_drain(r, p, end)
#include "rdp_visible_resume_trial.inc"
#undef RESUME_TRIAL_DRAIN
#undef RESUME_TRIAL_EXTRA
#undef RESUME_TRIAL_NAME
#undef RESUME_TRIAL_CODE

__attribute__((cold, noipa)) static void visible_resume_case(struct accu_result *result)
{
    resume_count = 0;
#include "rdp_visible_resume_setup.inc"

    uint32_t failed = 0;
    for (unsigned rep = 0; rep < YIELD_REPEATS; ++rep)
        for (unsigned slot = 0; slot < RESUME_ARMS; ++slot) {
            const unsigned arm = rep & 1 ? RESUME_ARMS - 1 - slot : slot;
            struct resume_run *r = &resume_runs[rep][arm];
            *r = (struct resume_run){0};
            ++resume_count;
            const bool complete = resume_trial(r, arm);
            failed |= r->failed << (8 * arm);
            if (!complete)
                goto done;
        }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_visible_resume(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned i = 0; i < resume_count; ++i) {
        const unsigned rep = i / RESUME_ARMS, slot = i % RESUME_ARMS;
        const unsigned arm = rep & 1 ? RESUME_ARMS - 1 - slot : slot;
        const struct resume_run *r = &resume_runs[rep][arm];
        emit(chunk, "ACCU64/1 GFXRESUME %u %u %u %02x %u %03x %08x %06x %03x %03x %u %u %u %u\n",
             RDP_VI_VISIBLE_RESUME, rep, arm, r->failed, r->segments, r->launch_vi, r->h_start,
             r->origin, r->ai[0], r->ai[1], r->request.lo, r->request.hi, r->prefix.lo, r->prefix.hi);
        const struct wrap_sp *const edges[] = {&r->first, &r->final, &r->audio};
        for (unsigned j = 0; j < 3; ++j) {
            const struct wrap_sp *s = edges[j];
            if (!s->release.hi)
                continue;
            const struct rdp_vi_bounds rel = renderer_interval(s->irq, r->audio.release);
            emit(chunk, "ACCU64/1 GFXRESUMESP %u %u %u %u %u %u %u %u %03x %03x %02x %02x %d %d\n",
                 RDP_VI_VISIBLE_RESUME, rep, arm, j, s->release.lo, s->release.hi, s->irq.lo, s->irq.hi,
                 s->pc, s->status, s->mi, s->after_ack, rel.lower, rel.upper);
        }
        for (unsigned j = 0; j < RESUME_SAMPLES; ++j) {
            const struct wrap_snapshot *s = &r->state[j];
            if (!s->tick.hi)
                continue;
            const struct rdp_vi_bounds rel = renderer_interval(s->tick, r->audio.release);
            emit(chunk, "ACCU64/1 GFXRESUMEDPC %u %u %u %u %u %u %06x %06x %06x %03x %02x %03x %d %d %d\n",
                 RDP_VI_VISIBLE_RESUME, rep, arm, j, s->tick.lo, s->tick.hi, s->start, s->end,
                 s->current, s->status, s->mi, r->beam[j], (int32_t)(s->end - s->current),
                 rel.lower, rel.upper);
        }
        const struct rdp_vi_bounds dp = renderer_interval(r->dp, r->audio.release);
        emit(chunk, "ACCU64/1 GFXRESUMEDP %u %u %u %u %u %u %u %02x %d %d %08x %08x %08x %08x %08x %08x\n",
             RDP_VI_VISIBLE_RESUME, rep, arm, r->current.lo, r->current.hi, r->dp.lo, r->dp.hi,
             r->after_dp_ack, dp.lower, dp.upper, r->pixels[0], r->pixels[1], r->pixels[2],
             r->pixels[3], r->pixels[4], r->pixels[5]);
    }
}

static bool preempt_trial(struct preempt_run *run, bool longer, uint32_t start_bus)
{
    struct yield_run *r = &run->trace;
    struct yield_poll poll = {.out = r};
    accu_rsp_yield_loops(RSP_GFX_LOOPS);
    if (!begin_yield(&poll, start_bus, true))
        return false;
    preempt_release(&poll, 0, RSP_GFX_ENTRY, true);
    if (!preempt_sp(&poll, 0, AUDIO_FIRST - 400) ||
        (r->sp[0].status & 3) != 3 || r->sp[0].pc != RSP_GFX_RESUME)
        goto stopped;
    if (!preempt_edge(&r->sp[0], 0x3c3, RSP_GFX_RESUME))
        r->failed |= 4;
    preempt_at(&poll, AUDIO_FIRST);
    preempt_release(&poll, 1, RSP_AUDIO_ENTRY, false);
    if (!preempt_sp(&poll, 1, GRAPHICS_RESUME - 400) ||
        (r->sp[1].status & 3) != 3 || r->sp[1].pc != RSP_AUDIO_HALT)
        goto stopped;

    accu_rsp_yield_loops(longer ? 6144 : 1024);
    preempt_at(&poll, GRAPHICS_RESUME);
    preempt_release(&poll, 2, RSP_GFX_RESUME, false);
    /* The last poll can still take several MMIO reads. Leave room to reach
     * the request deadline after polling for the early completion. */
    const bool early = preempt_sp(&poll, 2, AUDIO_REQUEST - 512);
    preempt_at(&poll, AUDIO_REQUEST);

    run->request.lo = TICKS_READ() - poll.start;
    run->request_status = *sp_status;
    if (!(run->request_status & SP_STATUS_HALTED) && !early) {
        run->command.lo = TICKS_READ() - poll.start;
        *sp_status = SP_WSTATUS_SET_SIG0;
        dma_barrier();
        run->command.hi = TICKS_READ() - poll.start;
        run->post_command = *sp_status;
    }
    run->request.hi = TICKS_READ() - poll.start;
    run->request_start = dpc[DPC_START];
    run->at_request = paced_snapshot();
    if (!early && !preempt_sp(&poll, 2, AUDIO_SECOND - 400))
        goto stopped;
    const struct yield_edge *after_request = &r->sp[2];
    const bool yielded = after_request->pc == RSP_GFX_RESUME;
    if ((after_request->status & 3) != 3 || (!yielded && after_request->pc != RSP_GFX_HALT))
        goto stopped;
    if (!preempt_edge(after_request, yielded ? 0x3c3 : 0x243, after_request->pc))
        r->failed |= 4;

    if (!yielded)
        r->ai_final = paced_ai[2];
    preempt_at(&poll, AUDIO_SECOND);
    preempt_release(&poll, 3, RSP_AUDIO_ENTRY, false);
    if (!preempt_sp(&poll, 3, GRAPHICS_FINAL - 400) ||
        (r->sp[3].status & 3) != 3 || r->sp[3].pc != RSP_AUDIO_HALT)
        goto stopped;
    if (yielded) {
        accu_rsp_yield_loops(RSP_GFX_LOOPS);
        preempt_at(&poll, GRAPHICS_FINAL);
        preempt_release(&poll, 4, RSP_GFX_RESUME, false);
        if (!preempt_sp(&poll, 4, TICKS_FROM_MS(30)))
            goto stopped;
        r->ai_final = paced_ai[2];
    }

    const struct yield_edge *final = &r->sp[yielded ? 4 : 2];
    r->segments = accu_rsp_yield_segments();
    if (early == longer || yielded != longer || !!run->command.hi != longer ||
        (longer && !(run->post_command & SP_STATUS_SIG0)) ||
        !preempt_edge(final, 0x243, RSP_GFX_HALT) || r->segments != RSP_GFX_SEGMENTS ||
        (longer ? final->tick.lo <= r->release[3].hi : final->tick.hi >= run->request.lo))
        r->failed |= 4;
    if (!preempt_edge(&r->sp[1], 0x043, RSP_AUDIO_HALT) ||
        !preempt_edge(&r->sp[3], 0x043, RSP_AUDIO_HALT) ||
        !r->ai_launch || !r->ai_final ||
        r->release[1].hi > AUDIO_FIRST + 256 || r->release[3].hi > AUDIO_SECOND + 256 ||
        run->request.lo > AUDIO_REQUEST + 256 || run->request.hi > AUDIO_REQUEST + 512)
        r->failed |= 8;
    if (!wait_yield(&poll, NULL, 0, TICKS_FROM_MS(30)) ||
        !r->accepted.hi || r->dp.end != yield_end || r->dp.current != yield_end ||
        (r->dp.dpc & DPC_BUSY) || (r->dp.after_ack & MI_DP) || !accu_dmem_bw_dp_payload())
        r->failed |= 16;
    if (!accu_overlap_ai_drain())
        r->failed |= 32;
    const int32_t audio_minus_sp_lo = (int32_t)(r->release[3].lo - final->tick.hi);
    const int32_t audio_minus_sp_hi = (int32_t)(r->release[3].hi - final->tick.lo);
    if (audio_minus_sp_lo < (longer ? -11500 : 16500) ||
        audio_minus_sp_hi > (longer ? -9900 : 18000))
        r->failed |= 64;
    return !r->failed;

stopped:
    r->failed |= 2;
    return false;
}

__attribute__((cold)) static void preempt_case(struct accu_result *result)
{
    preempt_count = 0;
    memset(preempts, 0, sizeof preempts);
    const uint32_t base = (uintptr_t)paced_commands & 0x1fffffffu;
    if (!setup_yield(result, base, GRAPHICS_YIELD))
        return;
    unsigned failed = 0;
    for (unsigned rep = 0; rep < YIELD_REPEATS; ++rep) {
        preempt_count = rep + 1;
        for (unsigned i = 0; i < PREEMPT_ARMS; ++i) {
            const unsigned arm = (rep + i) % PREEMPT_ARMS;
            if (!preempt_trial(&preempts[rep][arm], arm != 0, base)) {
                if (preempts[rep][arm].trace.failed & ~UINT32_C(64))
                    failed |= 1u << arm;
                if (paced_inflight || !preempts[rep][arm].trace.dp.tick.hi)
                    goto done;
            }
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_preempt(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned rep = 0; rep < preempt_count; ++rep)
        for (unsigned arm = 0; arm < PREEMPT_ARMS; ++arm) {
            const struct preempt_run *run = &preempts[rep][arm];
            const struct yield_run *r = &run->trace;
            if (!r->beam && !r->failed)
                continue;
            emit(chunk, "ACCU64/1 PREEMPT %u %u %u %u %x %u %03x %u %u %u %u %u %03x %06x %06x %06x %03x %02x\n",
                 RDP_VI_PREEMPT, rep, arm, r->beam, r->failed, r->segments, run->post_command,
                 run->request.lo, run->request.hi, run->command.lo, run->command.hi,
                 run->at_request.vi, run->request_status, run->request_start, run->at_request.end,
                 run->at_request.current, run->at_request.status, run->at_request.mi);
            emit(chunk, "ACCU64/1 PREEMPTDP %u %u %u %u %u %u %u %u %u %u %u\n",
                 RDP_VI_PREEMPT, rep, arm, r->accepted.lo, r->accepted.hi, r->current.lo, r->current.hi,
                 r->dp.tick.lo, r->dp.tick.hi, r->dp.service_lo, r->dp.ack);
            for (unsigned i = 0; i < YIELD_EVENTS; ++i) {
                const struct yield_edge *e = &r->sp[i];
                if (r->release[i].hi)
                    emit(chunk, "ACCU64/1 PREEMPTSP %u %u %u %u %u %u %u %u %03x %03x %02x %02x\n",
                         RDP_VI_PREEMPT, rep, arm, i, r->release[i].lo, r->release[i].hi,
                         e->tick.lo, e->tick.hi, e->status, e->pc, e->mi, e->after_ack);
            }
            const struct yield_edge *final = r->sp[4].tick.hi ? &r->sp[4] : &r->sp[2];
            if (r->release[3].hi && final->tick.hi && final->pc == RSP_GFX_HALT)
                emit(chunk, "ACCU64/1 PREEMPTDELTA %u %u %u %d %d\n", RDP_VI_PREEMPT, rep, arm,
                     (int32_t)(r->release[3].lo - final->tick.hi),
                     (int32_t)(r->release[3].hi - final->tick.lo));
        }
}

/* The polled clock, trace and poll state stay in one fixed, disjoint
 * set of cache lines. Copy into the report array after the aperture. */
struct producer_workspace {
    struct yield_run run;
    _Alignas(16) struct yield_poll poll;
    _Alignas(16) struct rdp_vi_bracket clock;
};
_Static_assert(sizeof(struct producer_workspace) <= ACCU_paced_yield_work_BYTES,
               "Graphics producer workspace fits the shared graphics slot");
_Static_assert(((ACCU_SCRATCH_BASE + ACCU_paced_yield_work_OFFSET) & 0x1fff) +
                   sizeof(struct producer_workspace) <= 0x2000,
               "Graphics producer workspace crosses a data cache span");

__attribute__((cold)) static uint32_t producer_trial(struct producer_run *out, unsigned loops, bool wait, uint32_t base)
{
    uint32_t behavior = 0;
    struct producer_workspace *const workspace = (void *)ACCU_SCRATCH(paced_yield_work);
    struct yield_run *const r = &workspace->run;
    struct yield_poll *const poll = &workspace->poll;
    memset(workspace, 0, sizeof *workspace);
    *poll = (struct yield_poll){.out = r, .work = &workspace->clock};
    accu_rsp_producer_configure(loops, wait);
    if (!begin_yield(poll, base, false)) {
        out->failed = 1;
        return out->failed;
    }
    preempt_release(poll, 0, RSP_GFX_ENTRY, false);
    const bool saw_sp = preempt_sp(poll, 0, TICKS_FROM_MS(30));
    const bool saw_dp = saw_sp && wait_yield(poll, NULL, 0, TICKS_FROM_MS(30));
    const struct yield_edge *sp = &r->sp[0], *dp = &r->dp;
    out->beam = r->beam;
    out->release = r->release[0];
    out->work = workspace->clock;
    out->sp = sp->tick;
    out->dp = dp->tick;
    out->accepted = r->accepted;
    out->current = r->current;
    out->sp_status = sp->status;
    out->sp_pc = sp->pc;
    out->sp_dpc = sp->dpc;
    out->sp_mi = sp->mi;
    out->sp_ack = sp->ack;
    out->dp_ack = dp->ack;

    if ((r->beam & 0x3feu) != YIELD_PHASE || r->ai_launch || !saw_sp ||
        !preempt_edge(sp, 0x143, RSP_PRODUCER_HALT))
        out->failed |= 2;
    const int32_t body_lo = (int32_t)(out->work.lo - out->release.hi);
    const int32_t body_hi = (int32_t)(out->work.hi - out->release.lo);
    const int32_t loop_count = 3 * (int32_t)loops;
    if (!out->work.hi || !accu_timing_in_range(body_lo, loop_count - 256, loop_count + 768) ||
        !accu_timing_in_range(body_hi, loop_count - 256, loop_count + 768)) {
        out->failed |= 4;
        if (!out->work.hi)
            behavior |= 4;
    }
    if (!saw_dp || !r->accepted.hi || !r->current.hi || dp->end != yield_end ||
        dp->current != yield_end || (dp->dpc & DPC_BUSY) || (dp->after_ack & MI_DP) ||
        !accu_dmem_bw_dp_payload())
        out->failed |= 8;
    const int32_t completion_lo = (int32_t)(sp->tick.lo - out->work.hi);
    const int32_t completion_hi = (int32_t)(sp->tick.hi - out->work.lo);
    if (wait ? !accu_timing_in_range(completion_lo, 260000, 275000) ||
                   !accu_timing_in_range(completion_hi, 260000, 275000) || (sp->dpc & DPC_BUSY) ||
                   sp->end != yield_end || sp->current != yield_end ||
                   !accu_timing_at_most((int32_t)(dp->tick.hi - sp->tick.lo), 1024) ||
                   !accu_timing_at_most((int32_t)(sp->tick.hi - dp->tick.lo), 1024)
             : !accu_timing_at_most(completion_hi, 1024) || sp->tick.hi >= dp->tick.lo) {
        out->failed |= 16;
        if ((wait ? (sp->dpc & DPC_BUSY || sp->end != yield_end || sp->current != yield_end)
                  : sp->tick.hi >= dp->tick.lo))
            behavior |= 16;
    }
    return out->failed & ~(20u & ~behavior);
}

__attribute__((cold)) static void producer_case(struct accu_result *result)
{
    producer_count = 0;
    memset(producers, 0, sizeof producers);
    const uint32_t base = (uintptr_t)paced_commands & 0x1fffffffu;
    if (!setup_yield(result, base, GRAPHICS_PRODUCER))
        return;
    unsigned failed = 0;
    for (unsigned rep = 0; rep < YIELD_REPEATS; ++rep) {
        producer_count = rep + 1;
        for (unsigned len = 0; len < PRODUCER_LENGTHS; ++len)
            for (unsigned i = 0; i < PRODUCER_MODES; ++i) {
                const unsigned wait = (i + rep) % PRODUCER_MODES;
                struct producer_run *r = &producers[rep][len][wait];
                if (producer_trial(r, producer_loops[len], wait, base)) {
                    failed |= 1u << (2 * len + wait);
                    if (paced_inflight || !r->dp.hi)
                        goto done;
                }
            }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_producer(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned rep = 0; rep < producer_count; ++rep)
        for (unsigned len = 0; len < PRODUCER_LENGTHS; ++len)
            for (unsigned wait = 0; wait < PRODUCER_MODES; ++wait) {
                const struct producer_run *r = &producers[rep][len][wait];
                if (!r->beam && !r->failed)
                    continue;
                emit(chunk, "ACCU64/1 GFXWORK %u %u %u %u %u %x %u %u %u %u %u %u %03x %03x %03x %02x\n",
                     RDP_VI_PRODUCER, rep, producer_loops[len], wait, r->beam, r->failed,
                     r->release.lo, r->release.hi, r->work.lo, r->work.hi, r->sp.lo, r->sp.hi,
                     r->sp_status, r->sp_pc, r->sp_dpc, r->sp_mi);
                emit(chunk, "ACCU64/1 GFXWORKDP %u %u %u %u %u %u %u %u %u %u %u %u\n",
                     RDP_VI_PRODUCER, rep, producer_loops[len], wait, r->accepted.lo, r->accepted.hi,
                     r->current.lo, r->current.hi, r->dp.lo, r->dp.hi, r->sp_ack, r->dp_ack);
            }
}

/* Cache-resident data gives the load control the same retired LW body. */
static volatile const uint32_t census_cached[2] = {0x520, 0};

static uint32_t census_poll(struct census_run *r, struct yield_poll *poll, enum census_mode mode)
{
    volatile const uint32_t *first = census_work.cached;
    volatile const uint32_t *middle = census_work.cached + 1;
    if (mode == CENSUS_MI_MASK)
        first = middle = (void *)0xa430000c;
    if (mode == CENSUS_SP) {
        first = (void *)0xa4080000;
        middle = sp_status;
    }
    r->cost_min = UINT32_MAX;
    uint32_t target = 512, last_sp_clear = 0;
    for (unsigned slot = 0; slot < CENSUS_SLOTS; ++slot) {
        preempt_at(poll, target);
        const uint32_t before = TICKS_READ() - poll->start;
        const uint32_t mi = *mi_interrupt;
        const uint32_t observed = TICKS_READ() - poll->start;
        uint32_t pc, status, next_pc;
        if (mode == CENSUS_MI) {
            __asm__ volatile("or %0,%3,$0; or %1,%4,$0; or %2,%3,$0"
                             : "=&r"(pc), "=&r"(status), "=&r"(next_pc)
                             : "r"(first), "r"(middle));
        } else {
            __asm__ volatile("lw %0,0(%3); lw %1,0(%4); lw %2,0(%3)"
                             : "=&r"(pc), "=&r"(status), "=&r"(next_pc)
                             : "r"(first), "r"(middle) : "memory");
        }
        const uint32_t elapsed = (uint32_t)(TICKS_READ() - poll->start) - before;
        const uint32_t late = before - target;
        if (late > r->max_late)
            r->max_late = late;
        if (elapsed < r->cost_min)
            r->cost_min = elapsed;
        if (elapsed > r->cost_max)
            r->cost_max = elapsed;
        if (mode == CENSUS_SP) {
            r->running += !(status & SP_STATUS_HALTED);
            r->pc_changed += pc != next_pc;
            r->dma += !!(status & 0xcu);
        }
        if (!r->sp.hi && (mi & MI_SP))
            r->sp = (struct rdp_vi_bracket){last_sp_clear, observed};
        if (!(mi & MI_SP))
            last_sp_clear = before;
        if (!r->dp.hi && (mi & MI_DP))
            r->dp = (struct rdp_vi_bracket){poll->last_dp_clear, observed};
        if (!(mi & MI_DP))
            poll->last_dp_clear = before;
        target += CENSUS_STEP + ((slot * 29u) & 63u);
        ++r->slots;
    }
    return last_sp_clear;
}

__attribute__((cold)) static bool census_trial(struct census_run *out, enum census_context context,
                                               enum census_mode mode, uint32_t base)
{
    struct yield_run *const r = &census_work.events;
    struct yield_poll *const poll = &census_work.poll;
    *r = (struct yield_run){0};
    *poll = (struct yield_poll){.out = r};
    const bool active = context != CENSUS_IDLE;
    accu_rsp_census_wait(context == CENSUS_WAIT);
    if (!begin_yield(poll, base, false)) {
        out->failed = 1;
        return false;
    }
    out->beam = r->beam;
    paced_inflight = active;
    if (active)
        preempt_release(poll, 0, RSP_GFX_ENTRY, false);
    out->release = r->release[0];
    const uint32_t last_sp_clear = census_poll(out, poll, mode);
    out->pending = *mi_interrupt;
    if (out->slots != CENSUS_SLOTS || (out->beam & 0x3feu) != YIELD_PHASE ||
        out->max_late > 64 || out->dma)
        out->failed |= 2;
    if (!active) {
        if (out->sp.hi || out->dp.hi || (out->pending & (MI_SP | MI_DP)) ||
            out->running || out->pc_changed || dpc[DPC_CURRENT] != base)
            out->failed |= 4;
        return !out->failed;
    }

    /* Pending edges stay latched through the fixed census window. */
    const bool saw_sp = wait_yield(poll, &r->sp[0], last_sp_clear, TICKS_FROM_MS(30));
    const bool saw_dp = saw_sp && wait_yield(poll, NULL, 0, TICKS_FROM_MS(30));
    if (!out->sp.hi)
        out->sp = r->sp[0].tick;
    if (!out->dp.hi)
        out->dp = r->dp.tick;
    out->sp_ack = r->sp[0].ack;
    out->dp_ack = r->dp.ack;
    if (!saw_sp || !preempt_edge(&r->sp[0], 0x143, RSP_CENSUS_HALT) || (mode == CENSUS_SP && !out->running))
        out->failed |= 8;
    if (!saw_dp || r->dp.end != yield_end || r->dp.current != yield_end || (r->dp.dpc & DPC_BUSY) ||
        (r->dp.after_ack & MI_DP) || !accu_dmem_bw_dp_payload())
        out->failed |= 16;
    if (context == CENSUS_RUN
            ? out->sp.hi >= out->dp.lo
            : (r->sp[0].dpc & DPC_BUSY) || r->sp[0].current != yield_end || (int32_t)(out->dp.hi - out->sp.lo) > 1024 ||
                  (int32_t)(out->sp.hi - out->dp.lo) > 1024)
        out->failed |= 32;
    return !out->failed;
}

struct census_delta { int32_t lo, hi; };

static struct census_delta census_interval(struct rdp_vi_bracket edge, struct rdp_vi_bracket release,
                                          struct rdp_vi_bracket control, struct rdp_vi_bracket origin)
{
    return (struct census_delta){
        (int32_t)((edge.lo - release.hi) - (control.hi - origin.lo)),
        (int32_t)((edge.hi - release.lo) - (control.lo - origin.hi)),
    };
}

static void retain_census(struct accu_result *result)
{
    (void)result;
    memcpy(census, census_work.runs, sizeof census);
}

__attribute__((cold)) static void census_case(struct accu_result *result)
{
    census_count = 0;
    memset(&census_work, 0, sizeof census_work);
    const uint32_t base = (uintptr_t)paced_commands & 0x1fffffffu;
    if (!setup_yield(result, base, GRAPHICS_CENSUS))
        return;
    census_work.cached[0] = census_cached[0];
    census_work.cached[1] = census_cached[1];
    accu_after_cleanup(retain_census);
    unsigned failed = 0, measured = 0;
    struct accu_result timing[YIELD_REPEATS] = {0};
    for (unsigned rep = 0; rep < YIELD_REPEATS; ++rep) {
        census_count = rep + 1;
        for (unsigned active = 0; active < CENSUS_CONTEXTS; ++active)
            for (unsigned i = 0; i < CENSUS_MODES; ++i) {
                const enum census_mode mode = (i + rep) % CENSUS_MODES;
                struct census_run *r = &census_work.runs[rep][active][mode];
                if (!census_trial(r, active, mode, base)) {
                    failed |= 1u << (CENSUS_MODES * active + mode);
                    if (paced_inflight)
                        goto done;
                }
            }
        struct census_run *sampled = &census_work.runs[rep][CENSUS_RUN][CENSUS_SP];
        const struct census_run *control = &census_work.runs[rep][CENSUS_RUN][CENSUS_MI_MASK];
        const struct census_delta sp = census_interval(sampled->sp, sampled->release,
                                                        control->sp, control->release);
        const struct census_delta dp = census_interval(sampled->dp, sampled->release,
                                                        control->dp, control->release);
        /* Keep the original small per-repetition diagnostic comparison.
           Reporting helpers run only after every measurement is retained. */
        if (!(sp.lo >= -256 && sp.hi <= 256 && dp.lo >= 128 && dp.hi <= 1024))
            sampled->failed |= 64;
        ++measured;
    }
done:
    for (unsigned rep = 0; rep < measured; ++rep) {
        const struct census_run *const sampled = &census_work.runs[rep][CENSUS_RUN][CENSUS_SP];
        const struct census_run *const control = &census_work.runs[rep][CENSUS_RUN][CENSUS_MI_MASK];
        const struct census_delta sp = census_interval(sampled->sp, sampled->release, control->sp, control->release);
        const struct census_delta dp = census_interval(sampled->dp, sampled->release, control->dp, control->release);
        const struct accu_result previous = accu_timing_checkpoint();
        accu_timing_restore((struct accu_result){0});
        (void)(accu_timing_in_range(sp.lo, -256, 256) && accu_timing_in_range(sp.hi, -256, 256) &&
               accu_timing_in_range(dp.lo, 128, 1024) && accu_timing_in_range(dp.hi, 128, 1024));
        timing[rep] = accu_timing_checkpoint();
        accu_timing_restore(previous);
    }
    if (measured < 2)
        failed |= 1u << (CENSUS_MODES * CENSUS_RUN + CENSUS_SP);
    else
        (void)accu_timing_require(timing, measured, 2);
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_census(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned rep = 0; rep < census_count; ++rep)
        for (unsigned active = 0; active < CENSUS_CONTEXTS; ++active)
            for (unsigned mode = 0; mode < CENSUS_MODES; ++mode) {
                const struct census_run *r = &census[rep][active][mode];
                if (!r->beam && !r->failed)
                    continue;
                emit(chunk, "ACCU64/1 SPCENSUS %u %u %u %u %u %x %u %u %u %u %u %u %u %02x\n",
                     RDP_VI_CENSUS, rep, active, mode, r->beam, r->failed, r->slots, r->max_late,
                     r->cost_min, r->cost_max, r->running, r->pc_changed, r->dma, r->pending);
                emit(chunk, "ACCU64/1 SPCENSUSEDGE %u %u %u %u %u %u %u %u %u %u %u %u\n",
                     RDP_VI_CENSUS, rep, active, mode, r->release.lo, r->release.hi,
                     r->sp.lo, r->sp.hi, r->dp.lo, r->dp.hi, r->sp_ack, r->dp_ack);
                if (mode != CENSUS_SP || !r->sp.hi || !r->dp.hi)
                    continue;
                for (unsigned ref = CENSUS_MI; ref <= CENSUS_MI_MASK; ref += 2) {
                    const struct census_run *control = &census[rep][active][ref];
                    if (!control->sp.hi || !control->dp.hi)
                        continue;
                    const struct census_delta sp = census_interval(r->sp, r->release,
                                                                    control->sp, control->release);
                    const struct census_delta dp = census_interval(r->dp, r->release,
                                                                    control->dp, control->release);
                    emit(chunk, "ACCU64/1 SPCENSUSDELTA %u %u %u %u %d %d %d %d\n",
                         RDP_VI_CENSUS, rep, active, ref, sp.lo, sp.hi, dp.lo, dp.hi);
                }
            }
}

enum { FILL_FULL_PAIR = 2, FILL_STRIPS = 4, FILL_ARMS, FILL_REPEATS = 3, FILL_PHASE = 192 };
struct fill_run {
    struct rdp_vi_bracket offer, current, dp;
    uint32_t status, mi, end, terminal, first, last, guard, failed;
};
static struct fill_run fill_cost[FILL_REPEATS][FILL_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_fill_cost")));
static unsigned fill_count;
static const unsigned fill_rectangles[FILL_ARMS] = {2, 8, 2, 8, 8};
static const unsigned fill_heights[FILL_ARMS] = {60, 60, 240, 240, 60};
static const uint32_t fill_min[FILL_ARMS] = {16000, 65000, 64500, 263000, 65000};
static const uint32_t fill_max[FILL_ARMS] = {17800, 69000, 68500, 272000, 69000};

__attribute__((cold)) static bool fill_trial(struct fill_run *r, uint32_t end, unsigned height)
{
    volatile uint32_t *const pixels = UncachedAddr(paced_pixels);
    const unsigned last = PACED_WIDTH * height / 2 - 1;
    const bool has_guard = height != PACED_HEIGHT;
    pixels[0] = pixels[last] = 0;
    if (has_guard)
        pixels[last + 1] = 0;
    dma_barrier();
    if (!paced_wait_line(FILL_PHASE - 2) || !paced_wait_line(FILL_PHASE)) {
        r->failed = 1;
        return false;
    }
    const uint32_t start = (uintptr_t)paced_commands & 0x1fffffffu;
    /* Give the CURRENT observer a distinct prior cursor even after warmup. */
    dpc[DPC_START] = start;
    dma_barrier();
    dpc[DPC_END] = start;
    dma_barrier();
    const uint32_t prime = TICKS_READ();
    while (dpc[DPC_CURRENT] != start || (dpc[DPC_STATUS] & DPC_BUSY)) {
        if (TICKS_READ() - prime >= TICKS_FROM_MS(10)) {
            r->failed = 1;
            return false;
        }
    }
    dpc[DPC_START] = start;
    dma_barrier();
    const uint32_t origin = TICKS_READ();
    dpc[DPC_END] = end;
    dma_barrier();
    r->offer.hi = TICKS_READ() - origin;
    paced_inflight = true;
    uint32_t last_current = 0, last_dp = 0;
    do {
        const uint32_t lo = TICKS_READ() - origin;
        if (!r->current.hi) {
            if (dpc[DPC_CURRENT] == end)
                r->current = (struct rdp_vi_bracket){last_current, TICKS_READ() - origin};
            else
                last_current = lo;
        }
        const uint32_t before_mi = TICKS_READ() - origin;
        uint32_t mi = *mi_interrupt;
        if (mi & MI_DP) {
            r->dp = (struct rdp_vi_bracket){last_dp, TICKS_READ() - origin};
            r->mi = mi;
            break;
        }
        last_dp = before_mi;
    } while (last_dp < TICKS_FROM_MS(20));
    if (!r->dp.hi) {
        r->failed = 2;
        return false;
    }
    r->status = dpc[DPC_STATUS];
    r->end = dpc[DPC_END];
    r->terminal = dpc[DPC_CURRENT];
    *mi_mode = 0x800;
    dma_barrier();
    paced_inflight = false;
    r->first = pixels[0];
    r->last = pixels[last];
    r->guard = has_guard ? pixels[last + 1] : 0;
    if (!r->current.hi || r->end != end || r->terminal != end || (r->status & DPC_BUSY) ||
        (*mi_interrupt & MI_DP))
        r->failed |= 4;
    if (r->first != PACED_PIXEL || r->last != PACED_PIXEL || r->guard)
        r->failed |= 8;
    return !r->failed;
}

__attribute__((cold)) static void fill_cost_case(struct accu_result *result)
{
    fill_count = 0;
    memset(fill_cost, 0, sizeof fill_cost);
    if ((*sp_status & 0xfu) != 1 || paced_ai[2] || (paced_ai[3] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    __asm__ volatile("mfc0 %0,$12" : "=r"(paced_saved_sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr & ~1u) : "memory");
    paced_inflight = false;
    accu_on_cleanup(restore_paced);

    const uint32_t mode[14] = {
        PACED_VI_CONTROL, (uintptr_t)paced_scanout & 0x1fffffffu, PACED_WIDTH, 1023, 0,
        0x03e52239, 0x20d, 0xc15, 0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    paced_vi[0] = 0;
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = mode[i];
    paced_vi[0] = mode[0];
    dma_barrier();

    unsigned failure = 0;
    for (unsigned rep = 0; rep < FILL_REPEATS; ++rep) {
        fill_count = rep + 1;
        for (unsigned i = 0; i < FILL_ARMS; ++i) {
            const unsigned arm = (i + rep) % FILL_ARMS;
            const bool tiled = arm == FILL_STRIPS;
            const unsigned height = tiled ? PACED_HEIGHT : fill_heights[arm];
            const uint32_t end = setup_fill_list(paced_commands, paced_pixels, fill_rectangles[arm], fill_heights[arm], tiled);
            struct fill_run warmup = {0};
            struct fill_run *r = &fill_cost[rep][arm];
            if (!fill_trial(&warmup, end, height)) {
                r->failed = warmup.failed | 16;
                failure |= 1u << arm;
                goto done;
            }
            if (!fill_trial(r, end, height)) {
                failure |= 1u << arm;
                if (paced_inflight)
                    goto done;
            }
            if (!accu_timing_at_least((int32_t)(r->dp.lo - r->offer.hi), fill_min[arm]) ||
                !accu_timing_at_most(r->dp.hi, fill_max[arm])) {
                r->failed |= 32;
            }
        }
        struct fill_run *strips = &fill_cost[rep][FILL_STRIPS];
        const struct fill_run *full = &fill_cost[rep][FILL_FULL_PAIR];
        const int32_t lo = (int32_t)(strips->dp.lo - strips->offer.hi - full->dp.hi);
        const int32_t hi = (int32_t)(strips->dp.hi - full->dp.lo + full->offer.hi);
        if (!accu_timing_in_range(lo, 32, 512) || !accu_timing_in_range(hi, 32, 512)) {
            strips->failed |= 64;
        }
    }
done:
    accu_exact(result, failure, 0);
}

__attribute__((cold)) static void emit_fill_cost(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned rep = 0; rep < fill_count; ++rep)
        for (unsigned arm = 0; arm < FILL_ARMS; ++arm) {
            const struct fill_run *r = &fill_cost[rep][arm];
            if (r->offer.hi || r->failed)
                emit(chunk, "ACCU64/1 FILLCOST %u %u %u %u %u %u %u %u %u %u %03x %02x %06x %06x %08x %08x %08x %x\n",
                     RDP_FILL_COST, rep, arm, fill_rectangles[arm], fill_heights[arm],
                     r->offer.hi, r->current.lo, r->current.hi, r->dp.lo, r->dp.hi, r->status, r->mi,
                     r->end, r->terminal, r->first, r->last, r->guard, r->failed);
        }
}

__attribute__((noinline)) bool accu_vi_start_scanout(uint32_t control, uint32_t horizontal,
                                                   uint32_t vertical)
{
    paced_vi[0] = 0;
    paced_vi[9] = 0;
    paced_vi[10] = 0x03ff0000;
    paced_vi[0] = control;
    dma_barrier();
    if (!paced_wait_line(0) || !paced_wait_line(2) || !paced_wait_line(0))
        return false;
    paced_vi[9] = horizontal;
    paced_vi[10] = vertical;
    dma_barrier();
    return true;
}

void accu_vi_stop_scanout(void)
{
    /* Finish the visible field before stopping fetch or restoring geometry.
     * Keep cleanup bounded if a fixture left the beam stopped. */
    if ((paced_vi[0] & 3) && paced_vi[9])
        (void)paced_wait_line(2);
    paced_vi[0] = 0;
    dma_barrier();
}

#include "rdp_visible_resume_edges.inc"
#include "rdp_fill_end_pacing.inc"
#include "rdp_fill_service_geometry.inc"
#include "rdp_fill_pipe_sync.inc"

void accu_vi_paced_rdp_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_378[] = {
    {0x1, 0x3, 1, "Fill pacing"},
};

static const struct accu_parameters parameters_378 = {
    .ranges = ranges_378,
    .range_count = 1
};

static const struct accu_parameter_range ranges_1158[] = {
    {0x1, 0x1, 1, "Resume edges"},
};

static const struct accu_parameters parameters_1158 = {
    .ranges = ranges_1158,
    .range_count = 1
};

static const struct accu_trace_action retained_383 = {.name="last", .label="Last", .kind=ACCU_TRACE_RETAINED};

const struct accu_test_meta accu_meta_378 = {
    .parameters = &parameters_378
};

const struct accu_test_meta accu_meta_383 = {
    .trace = &retained_383
};

const struct accu_test_meta accu_meta_1158 = {
    .parameters = &parameters_1158
};

/* Keep every instruction and constant used from the prepared launch through
 * the drain return together. The linker checks the complete range, rather
 * than just the small inner sampler. */
static const struct accu_link_placement wrap_observer_placement[] = {
    {.rank = 1, .alignment = 0x4000, .start_symbol = "accu_wrap_observer_start"},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.preempt_at", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.preempt_edge", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.wrap_drain_snapshot", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.preempt_release", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.wrap_drain", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.wait_yield", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.preempt_sp", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.begin_yield", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.wrap_trial", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".rodata.schedule.", .rank = 1},
    {.object = "vi_paced_rdp.o", .section = ".rodata.entry.", .rank = 1},
    {.rank = 2, .end_symbol = "accu_wrap_observer_end"},
    {.object = "vi_paced_rdp.o", .section = ".text.unlikely.renderer_tail_case", .rank = 2},
};
const struct accu_test_meta accu_meta_wrap_observer = {
    .placements = wrap_observer_placement,
    .placement_count = sizeof wrap_observer_placement / sizeof *wrap_observer_placement,
};

ACCU_TEST_TABLE(accu_rdp_vi_tests) = {
    {RDP_VI_FIRST, "rdp.vi-paced-fullsync.192", select_fill_pipe_sync, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_SLOW, .meta = &accu_meta_378},
    {RDP_VI_SECOND, "rdp.vi-paced-fullsync.416", paced_416, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_SLOW},
    {RDP_VI_RETRACE, "rdp.vi-second-retrace-deadline", retrace_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RDP_VI_YIELD, "rdp.rsp-graphics-yield-drain", yield_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_VI_PREEMPT, "rdp.rsp-graphics-audio-deadline", preempt_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_VI_PRODUCER, "rdp.rsp-graphics-producer-clock", producer_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_RETAINED_TRACE | ACCU_TEST_AUTO_TRACE(1), .meta = &accu_meta_383},
    {RDP_VI_CENSUS, "rdp.rsp-cpu-sampling", census_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RDP_FILL_COST, "rdp.fill-rectangle-completion", fill_cost_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET},
    {RDP_VI_YIELD_WRAP, "rdp.rsp-graphics-yield-wrap", live_wrap_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_wrap_observer},
    {RDP_VI_RENDERER_TAIL, "rdp.rsp-graphics-renderer-tail", renderer_tail_case, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_wrap_observer},
    {RDP_VI_VISIBLE_RESUME, "rdp.rsp-visible-yield-resume", select_visible_resume, .emit = accu_vi_paced_rdp_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1158},
    {0},
};

void accu_vi_paced_rdp_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_rdp_vi_emit(id, chunk, line);
}
