#include "rdp_test.h"
#include "dmem_bandwidth.h"
#include "rdp_vi.h"

#include <inttypes.h>
#include <libdragon.h>

enum {
    PACED_WIDTH = 320, PACED_HEIGHT = 240, PACED_FILL_COUNT = 8,
    PACED_COMMAND_WORDS = 8 + PACED_FILL_COUNT * 6 + 2,
    PACED_VI_H = 0x006c02ec, PACED_VI_CONTROL = 0x13016,
    PACED_STEP = 2048, PACED_PIXEL = 0xbde7bde7,
};
enum {
    RETRACE_REPEATS = 3, ACTIVE_PRIOR = 0, DRAINED_PRIOR, CPU_ONLY,
    RETRACE_MODES = 3, MI_VI = 8, RETRACE_LINE = 2,
    BUILD_COMMANDS = 256, BUILD_CHUNK = 32, PRIOR_WORDS = 12,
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

static uint32_t frame_commands[PRIOR_WORDS + 2 * BUILD_COMMANDS + 6] __attribute__((aligned(16)));
static struct retrace_run frames[RETRACE_REPEATS][RETRACE_MODES][2];
static unsigned frame_count;
static uint32_t saved_vi_mask;

static const unsigned offer_words[RDP_VI_OFFERS] = {20, 32, 44, PACED_COMMAND_WORDS};
static uint32_t paced_commands[PACED_COMMAND_WORDS] __attribute__((aligned(16)));
static uint32_t paced_pixels[PACED_WIDTH * PACED_HEIGHT / 2] __attribute__((aligned(64)));
static uint16_t paced_scanout[PACED_WIDTH * PACED_HEIGHT] __attribute__((aligned(64)));
static volatile uint32_t *const paced_vi = (void *)0xa4400000;
static volatile uint32_t *const paced_ai = (void *)0xa4500000;
static uint32_t paced_saved_vi[14], paced_saved_sr;
static bool paced_inflight;
static struct rdp_vi_trace paced_traces[2];
static bool display_started;

void accu_rdp_vi_display_started(void)
{
    display_started = true;
}


static const struct rdp_vi_trace *paced_trace(unsigned id)
{
    if (id < RDP_VI_FIRST || id > RDP_VI_SECOND)
        return NULL;
    const struct rdp_vi_trace *trace = &paced_traces[id - RDP_VI_FIRST];
    return trace->count ? trace : NULL;
}

static void restore_paced(void)
{
    paced_vi[0] = 0;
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

static void setup_paced_list(void)
{
    uint32_t *w = paced_commands;
    *w++ = 0xff100000u | (PACED_WIDTH - 1); /* RGBA16 color image. */
    *w++ = (uintptr_t)paced_pixels & 0x1fffffffu;
    *w++ = 0xed000000; /* Scissor. */
    *w++ = ((PACED_WIDTH * 4) << 12) | (PACED_HEIGHT * 4);
    *w++ = 0xef300000; /* Fill cycle. */
    *w++ = 0;
    *w++ = 0xe7000000; /* PipeSync. */
    *w++ = 0;
    for (unsigned i = 0; i < PACED_FILL_COUNT; ++i) {
        *w++ = 0xf7000000; /* Fill color. */
        *w++ = i == PACED_FILL_COUNT - 1 ? PACED_PIXEL : (i & 1 ? 0x24a324a3 : 0x9c679c67);
        *w++ = 0xf6000000u | ((PACED_WIDTH - 1) << 14) | ((PACED_HEIGHT - 1) << 2);
        *w++ = 0;
        *w++ = 0xe7000000;
        *w++ = 0;
    }
    *w++ = 0xe9000000; /* Sole FullSync. */
    *w = 0;
    data_cache_hit_writeback(paced_commands, sizeof paced_commands);
    data_cache_hit_writeback_invalidate(paced_pixels, sizeof paced_pixels);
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
    volatile uint32_t *const pixels = UncachedAddr(paced_pixels);
    const unsigned corner = sizeof paced_pixels / sizeof *paced_pixels - 1;
    pixels[0] = pixels[corner] = 0;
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
            s->failed |= 1u << 6;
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
        0x0c150c15, PACED_VI_H, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    struct rdp_vi_trace *trace = &paced_traces[phase];
    *trace = (struct rdp_vi_trace){
        .halfline = phase ? 416 : 192,
        .source = (uintptr_t)paced_commands & 0x1fffffffu,
    };
    trace->end = trace->source + sizeof paced_commands;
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
    accu_on_cleanup(restore_paced);
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr & ~1u) : "memory");
    paced_vi[0] = 0;
    setup_paced_list();
    for (unsigned i = 0; i < sizeof paced_scanout / sizeof *paced_scanout; ++i)
        paced_scanout[i] = 1;
    data_cache_hit_writeback(paced_scanout, sizeof paced_scanout);
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = mode[i];
    paced_vi[1] = (uintptr_t)paced_scanout & 0x1fffffffu;
    paced_vi[0] = mode[0];
    dma_barrier();

    /* The first blank draw after entering the VI mode can be faster.
     * Exercise both modes before collecting paired measurements. */
    for (unsigned arm = 0; arm < 2; ++arm) {
        struct rdp_vi_sample warm = {0};
        paced_trial(trace, &warm, arm);
        if (warm.failed) {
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
        static const int32_t center[] = {-11800, -8350};
        const int32_t margin = 1000;
        int32_t contrast = accu_twice_median(values, RDP_VI_REPEATS) - BIAS * 2;
        /* The reference was established before the application starts display
         * services. Keep later measurements for diagnosis of VI history. */
        if (display_started)
            accu_observe(result, (uint32_t)contrast);
        else
            accu_timing(result, contrast, 4 * (center[phase] - margin), 4 * (center[phase] + margin));
    }
}

static void paced_192(struct accu_result *r) { paced_case(r, 0); }
static void paced_416(struct accu_result *r) { paced_case(r, 1); }

static void emit_retrace(struct text_chunk *, rdp_vi_text_line);

void accu_rdp_vi_emit(unsigned id, struct text_chunk *chunk, rdp_vi_text_line emit)
{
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
    uint32_t *next = frame_commands + PRIOR_WORDS;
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
    data_cache_hit_writeback(next, sizeof frame_commands - 4 * PRIOR_WORDS);
    poll->run->build_hi = elapsed(poll);
}

static bool delay_within(struct rdp_vi_bracket start, struct rdp_vi_bracket end,
                         uint32_t minimum, uint32_t maximum)
{
    return end.lo >= start.hi + minimum && end.hi <= start.lo + maximum;
}

static void retrace_trial(struct retrace_run *run, unsigned mode, bool late)
{
    const unsigned middle = PACED_WIDTH * BAND_HEIGHT / 2;
    volatile uint32_t *const pixels = UncachedAddr(paced_pixels);
    const uint32_t base = (uintptr_t)frame_commands & 0x1fffffffu;
    const uint32_t end = base + sizeof frame_commands;
    const bool draw = mode != CPU_ONLY;
    const unsigned phase = late ? 522 : 506;
    pixels[0] = pixels[middle] = pixels[2 * middle] = 0;
    data_cache_hit_writeback_invalidate(frame_commands + PRIOR_WORDS,
                                        sizeof frame_commands - 4 * PRIOR_WORDS);
    if (!paced_wait_line(190) || !paced_wait_line(192)) {
        run->failed = 1;
        return;
    }
    paced_vi[4] = 0;
    dma_barrier();
    struct frame_poll poll = {.run = run, .start = TICKS_READ()};
    run->launch_vi = paced_vi[4];
    if (!frame_wait(&poll, MI_VI)) {
        run->failed = 2;
        return;
    }
    ack_retrace(&poll);
    if (mode == DRAINED_PRIOR) {
        dpc[DPC_START] = base;
        paced_inflight = true;
        run->prior_end = frame_offer(&poll, base + 4 * PRIOR_WORDS);
        if (!frame_wait(&poll, MI_DP)) {
            run->failed = 4;
            return;
        }
        paced_inflight = false;
    }
    if (!paced_wait_line(phase - 2) || !paced_wait_line(phase)) {
        run->failed = 8;
        return;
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
            return;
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
        return;
    }
    run->selected_vi = poll.vi_index;
    ack_retrace(&poll);
    poll.vi_index = 3; /* Later DP draining is outside the retrace waits. */
    if (draw && poll.dp_index < 2 && !frame_wait(&poll, MI_DP)) {
        run->failed = 64;
        return;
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
    if (first.lo < 490000 || first.hi > 510000 ||
        !delay_within(first, deadline, 780000, 787000) ||
        (missed && !delay_within(deadline, run->vi[2].tick, 780000, 787000)))
        run->failed |= 2048;
    const uint32_t work = run->build_hi - run->build_lo;
    if (work < 4000 || work > 8000 ||
        (draw && (!delay_within(run->prior_end, run->dp[0].tick, 8000, 12000) ||
                  !delay_within(run->next_end, run->dp[1].tick, 8500, 11000))))
        run->failed |= 4096;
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

__attribute__((cold, noinline)) static void queue_trial(struct retrace_queue_trace *trace, bool drained)
{
    const uint32_t base = (uintptr_t)frame_commands & 0x1fffffffu;
    const uint32_t end = base + 4 * PRIOR_WORDS;
    volatile uint32_t *const pixel = UncachedAddr(paced_pixels);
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

    if ((trace->launch_vi & 0x3feu) != 192 || (trace->wait_vi & 0x3feu) != 524 ||
        trace->before != 1 || trace->after != 1 || trace->taken != 1 ||
        received != 1 || (trace->wait_mi & MI_DP) || !(trace->dp_mi & MI_DP) ||
        (trace->after_ack & MI_DP) || trace->dp_current != end || *pixel != OLD_PIXEL ||
        trace->dp.hi > trace->ack || trace->ack > trace->post || trace->post > trace->receive.lo ||
        !delay_within(trace->first_vi, trace->next_vi, 780000, 787000) ||
        !delay_within(trace->end, trace->dp, 7000, 12500))
        trace->failed |= 2;
    if (drained) {
        if ((trace->wait_dpc & DPC_BUSY) || trace->dp_before != 1 || trace->post >= trace->entry ||
            trace->receive.hi - trace->entry > 512 || trace->next_vi.lo < trace->receive.hi ||
            trace->drop || trace->next_message != 2)
            trace->failed |= 4;
    } else {
        if (!(trace->wait_dpc & DPC_BUSY) || trace->dp_before || trace->post <= trace->entry ||
            !trace->next_vi.hi || trace->next_vi.lo < trace->entry ||
            trace->next_vi.hi > trace->drop || trace->drop >= trace->receive.lo ||
            trace->receive.hi - trace->entry < 6500 || trace->receive.hi - trace->entry > 13000)
            trace->failed |= 4;
    }
    return;

timeout:
    trace->failed = 1;
}

static void restore_retrace(void)
{
    paced_vi[4] = 0;
    restore_paced();
    *(volatile uint32_t *)0xa430000c = saved_vi_mask & MI_VI ? 0x80 : 0x40;
}

static void retrace_case(struct accu_result *result)
{
    static const uint32_t mode[14] = {
        PACED_VI_CONTROL, 0, PACED_WIDTH, RETRACE_LINE, 0, 0x03e52239, 0x20d, 0xc15,
        0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    static volatile uint32_t *const mask = (void *)0xa430000c;
    frame_count = queue_count = 0;
    memset(queues, 0, sizeof queues);
    memset(frames, 0, sizeof frames);
    if ((*sp_status & 0xfu) != 1 || paced_ai[2] || (paced_ai[3] & 0xc0000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        paced_saved_vi[i] = paced_vi[i];
    __asm__ volatile("mfc0 %0,$12" : "=r"(paced_saved_sr));
    saved_vi_mask = *mask;
    paced_inflight = false;
    accu_on_cleanup(restore_retrace);
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(paced_saved_sr & ~1u) : "memory");
    *mask = 0x40;
    paced_vi[0] = 0;
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            paced_vi[i] = mode[i];
    paced_vi[1] = (uintptr_t)paced_scanout & 0x1fffffffu;
    paced_vi[0] = mode[0];
    uint32_t prior[] = {
        0xff100000 | (PACED_WIDTH - 1), (uintptr_t)paced_pixels & 0x1fffffffu,
        0xed000000, (PACED_WIDTH * 4 << 12) | (PACED_HEIGHT * 4),
        0xef300000, 0, 0xf7000000, OLD_PIXEL,
        frame_rect(BAND_HEIGHT), 0, 0xe9000000, 0,
    };
    memcpy(frame_commands, prior, sizeof prior);
    data_cache_hit_writeback(frame_commands, sizeof prior);
    data_cache_hit_writeback_invalidate(paced_pixels, sizeof paced_pixels);
    dma_barrier();

    uint32_t failed = 0;
    for (unsigned n = 0; n < RETRACE_REPEATS; ++n) {
        frame_count = n + 1;
        for (unsigned mode_id = 0; mode_id < RETRACE_MODES; ++mode_id) {
            for (unsigned i = 0; i < 2; ++i) {
                bool late = i ^ (n & 1);
                struct retrace_run *r = &frames[n][mode_id][late];
                retrace_trial(r, mode_id, late);
                if (r->failed) {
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
            struct retrace_queue_trace *q = &queues[n][drained];
            queue_trial(q, drained);
            if (q->failed) {
                failed |= 1u << (6 + drained);
                if (paced_inflight)
                    goto done;
            }
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_retrace(struct text_chunk *chunk, rdp_vi_text_line emit)
{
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
}

const struct accu_test accu_rdp_vi_tests[] = {
    {RDP_VI_FIRST, "rdp.vi-paced-fullsync.192", paced_192},
    {RDP_VI_SECOND, "rdp.vi-paced-fullsync.416", paced_416},
    {RDP_VI_RETRACE, "rdp.vi-second-retrace-deadline", retrace_case},
    {0},
};
