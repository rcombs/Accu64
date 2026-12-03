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

void accu_rdp_vi_emit(unsigned id, struct text_chunk *chunk, rdp_vi_text_line emit)
{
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

const struct accu_test accu_rdp_vi_tests[] = {
    {RDP_VI_FIRST, "rdp.vi-paced-fullsync.192", paced_192},
    {RDP_VI_SECOND, "rdp.vi-paced-fullsync.416", paced_416},
    {0},
};
