#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <string.h>

enum { EMPTY, TAIL, RASTER, DIRECT, ARMS, TAIL_NO_PIPE = ARMS };
enum { PRIOR, ACK, FROZEN, START, EQUAL_END, UNFROZEN, IRQ, SETTLED, IRQ_ACK, RECOVERY, SAMPLES };
enum {
    FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4, CLEAR_DP = 0x800,
    PIPE_BUSY = 0x20, WIDTH = 64, HEIGHT = 32,
    TAIL_BYTES = 0xb00, LIST_BYTES = 0x1800, TAIL_QWORDS = 7, OBSERVE = 4096,
    LIST_ALLOC = LIST_BYTES + 16, SURFACE_WORDS = HEIGHT * WIDTH / 2 + 8,
    PAINT = 0x71377137, PREFILL = 0x19ab19ab, GUARD = 0x512a2f3d,
};
enum {
    BAD_PRIOR = 1, BAD_TAIL = 2, BAD_OFFER = 4, BAD_IRQ = 8,
    BAD_PAINT = 16, BAD_RETIRE = 32, BAD_RECOVERY = 64,
};

#define list ACCU_SCRATCH_ARRAY(rdp_deferred_list, uint32_t)
ACCU_SCRATCH_CHECK(rdp_deferred_list, LIST_ALLOC, 128);
#define surface ACCU_SCRATCH_ARRAY(rdp_deferred_surface, uint32_t)
ACCU_SCRATCH_CHECK(rdp_deferred_surface, SURFACE_WORDS * sizeof(uint32_t), 64);

struct sync_sample {
    uint32_t lo, hi, start, end, current, status, mi, sp, clock, buffer, pipe;
};
struct sync_trial {
    uint32_t valid, from, to, queued, epoch, release_lo, release_hi, irq_lo, irq_hi;
    uint32_t first_pixel, last_pixel, guards, failed;
    struct sync_sample sample[SAMPLES];
};
static struct sync_trial *trials;

static unsigned bus(const void *pointer)
{
    return (uintptr_t)pointer & 0xffffffu;
}

static void observe(struct sync_trial *r, unsigned index)
{
    struct sync_sample *s = &r->sample[index];
    s->lo = TICKS_READ() - r->epoch;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->sp = *sp_status;
    s->clock = dpc[4];
    s->buffer = dpc[5];
    s->pipe = dpc[6];
    s->hi = TICKS_READ() - r->epoch;
    r->valid |= 1u << index;
}

/* Follow the tail past command fetch. Advancing CURRENT to END and raising the
 * FullSync interrupt are separate milestones. */
static void wait_tail(struct sync_trial *r, bool fullsync)
{
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t before = TICKS_READ() - r->epoch;
        if (*mi_interrupt & MI_DP) {
            r->irq_hi = TICKS_READ() - r->epoch;
            observe(r, IRQ);
            break;
        }
        r->irq_lo = before;
    } while (TICKS_READ() - start < OBSERVE);

    while (TICKS_READ() - start < OBSERVE) {}
    observe(r, SETTLED);
    if (!!r->irq_hi != fullsync ||
        (!!(r->sample[SETTLED].mi & MI_DP) != fullsync) ||
        ((r->sample[SETTLED].mi & 1) || (r->sample[SETTLED].sp & 0xf) != 1))
        r->failed |= BAD_IRQ;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    observe(r, IRQ_ACK);

    if (r->sample[IRQ_ACK].mi & MI_DP)
        r->failed |= BAD_IRQ;
}

static void paint_list(unsigned arm)
{
    memset(list, 0, LIST_ALLOC);
    if (arm != DIRECT)
        list[0] = 0xe9000000; /* First FullSync. */
    const uint32_t tail[] = {
        arm == TAIL_NO_PIPE ? 0 : 0xe7000000, 0, /* PipeSync or one NOP. */
        0xff100000u | (WIDTH - 1), bus(surface + 4),
        0xed000000, (WIDTH << 14) | (HEIGHT << 2),
        0xef300000, 0,                       /* FILL. */
        0xf7000000, PAINT,
        0xf6000000u | ((WIDTH - 1) << 14) | ((HEIGHT - 1) << 2), 0,
        0xe9000000, 0,
    };
    _Static_assert(sizeof tail == TAIL_QWORDS * 8, "Use the same tail length in the cursor check");
    memcpy(list + TAIL_BYTES / 4, tail, sizeof tail);
    if (arm == TAIL || arm == TAIL_NO_PIPE)
        list[TAIL_BYTES / 4 + 10] = 0;       /* Equal-width NOP. */
    list[arm == EMPTY ? 2 : LIST_BYTES / 4] = 0xe9000000;       /* Independent recovery command. */
    data_cache_hit_writeback(list, LIST_ALLOC);
    data_cache_hit_writeback_invalidate(surface, SURFACE_WORDS * sizeof *surface);
    volatile uint32_t *const pixel = UncachedAddr(surface);
    for (unsigned word = 0; word < SURFACE_WORDS; ++word)
        pixel[word] = word < 4 || word >= 4 + WIDTH * HEIGHT / 2 ? GUARD : PREFILL;
    dma_barrier();
}

static bool run_trial(struct sync_trial *r, unsigned arm)
{
    paint_list(arm);
    r->from = bus(list);
    r->to = r->from + (arm == EMPTY ? 8 : LIST_BYTES);
    r->queued = r->to;
    r->epoch = TICKS_READ();
    dpc[DPC_START] = r->from;
    r->release_lo = TICKS_READ() - r->epoch;
    dpc[DPC_END] = r->to;
    dma_barrier();
    r->release_hi = TICKS_READ() - r->epoch;

    if (arm != DIRECT) {
        if (!accu_rdp_wait_dp()) {
            observe(r, PRIOR);
            r->failed |= BAD_PRIOR;
            return false;
        }
        dpc[DPC_STATUS] = SET_FREEZE;
        dma_barrier();
        observe(r, PRIOR);

        if (!(r->sample[PRIOR].mi & MI_DP))
            r->failed |= BAD_PRIOR;
        *mi_mode = CLEAR_DP;
        dma_barrier();
        observe(r, ACK);
        uint32_t now = TICKS_READ();
        while (TICKS_READ() - now < 256) {}
        observe(r, FROZEN);
        const struct sync_sample *s = &r->sample[FROZEN];

        if (!(s->status & FREEZE) || s->end != r->to || (s->mi & MI_DP))
            r->failed |= BAD_PRIOR;
        if (arm == EMPTY ? s->current != r->to :
            (s->current <= r->from || s->current >= r->from + TAIL_BYTES ||
             (s->status & DPC_BUSY) != (DMA_BUSY | COMMAND_BUSY)))
            r->failed |= BAD_TAIL;

        dpc[DPC_START] = r->queued;
        dma_barrier();
        observe(r, START);
        dpc[DPC_END] = r->to; /* Reoffer exactly the already readable END. */
        dma_barrier();
        observe(r, EQUAL_END);
        const struct sync_sample *st = &r->sample[START], *en = &r->sample[EQUAL_END];
        const uint32_t pending = START_VALID | END_VALID;
        if (st->start != r->queued || !(st->status & START_VALID) ||
            en->start != r->queued || en->end != r->to || (en->mi & MI_DP) ||
            en->current != s->current ||
            (en->status & pending) != (arm == EMPTY ? 0u : pending) ||
            !(en->status & FREEZE))
            r->failed |= BAD_OFFER;
        r->release_lo = TICKS_READ() - r->epoch;
        dpc[DPC_STATUS] = CLEAR_FREEZE;
        dma_barrier();
        r->release_hi = TICKS_READ() - r->epoch;
        observe(r, UNFROZEN);
    }
    r->irq_lo = r->release_lo;
    wait_tail(r, arm != EMPTY);

    const struct sync_sample *last = &r->sample[SETTLED];
    if (arm == EMPTY) {
        if (last->current != r->to || (last->status & (DPC_BUSY | FREEZE)))
            r->failed |= BAD_RETIRE;
    } else {
        /* FullSync retired, but there are unread NOPs after it. A deferred
         * submission must retain both pending registers and real CMD_BUSY. */
        uint32_t expected_status = DMA_BUSY | COMMAND_BUSY;
        if (arm != DIRECT)
            expected_status |= START_VALID | END_VALID;
        const struct sync_sample *irq = &r->sample[IRQ];
        if (last->start != (arm == DIRECT ? r->from : r->queued) || last->end != r->to ||
            last->current < r->from + TAIL_BYTES + TAIL_QWORDS * 8 || last->current >= r->to ||
            (last->status & (DPC_BUSY | PIPE_BUSY | FREEZE)) != expected_status ||
            irq->current != last->current || r->sample[IRQ_ACK].current != last->current)
            r->failed |= BAD_RETIRE;
    }

    volatile uint32_t *const pixel = UncachedAddr(surface);
    r->first_pixel = pixel[4];
    r->last_pixel = pixel[4 + WIDTH * HEIGHT / 2 - 1];
    r->guards = 1;
    const uint32_t expected = arm == RASTER || arm == DIRECT ? PAINT : PREFILL;
    for (unsigned word = 0; word < SURFACE_WORDS; ++word) {
        if (word < 4 || word >= 4 + WIDTH * HEIGHT / 2)
            r->guards &= pixel[word] == GUARD;
        else if (pixel[word] != expected)
            r->failed |= BAD_PAINT;
    }

    if (!r->guards)
        r->failed |= BAD_PAINT;

    /* Consume the pending START with the known next qword. With no pending
     * range, this is a fresh START at the same private address. */
    if (!(dpc[DPC_STATUS] & START_VALID))
        dpc[DPC_START] = r->queued;
    dpc[DPC_END] = r->queued + 8;
    const bool cleaned = accu_rdp_wait_dp();
    observe(r, RECOVERY);
    if (!cleaned || r->sample[RECOVERY].current != r->queued + 8 ||
        (r->sample[RECOVERY].status & (DPC_BUSY | FREEZE)))
        r->failed |= BAD_RECOVERY;
    *mi_mode = CLEAR_DP;
    dma_barrier();

    if (*mi_interrupt & MI_DP)
        r->failed |= BAD_RECOVERY;
    return cleaned && !(dpc[DPC_STATUS] & DPC_BUSY);
}

#include "rdp_deferred_thaw.inc"

__attribute__((cold)) void accu_rdp_deferred_sync(struct accu_result *result)
{
    static __typeof__(*trials) layout[ARMS] ACCU_TRACE_LAYOUT;
    trials = accu_trace_work(&layout, sizeof layout);
    memset(trials, 0, ARMS * sizeof *trials);
    const unsigned profile = accu_test_argument();
    if (profile == RDP_DEFERRED_THAW_SCOPE || profile == RDP_DEFERRED_PIPE_SCOPE) {
        deferred_thaw_scope(result, profile == RDP_DEFERRED_PIPE_SCOPE);
        return;
    }

    if (!accu_rdp_claim(result))
        return;
    if ((*sp_status & 0xf) != 1 || (*mi_interrupt & 1)) {
        accu_skip(result, 1);
        return;
    }
    static const unsigned order[] = {DIRECT, EMPTY, TAIL, RASTER};
    uint32_t failed = 0;
    for (unsigned i = 0; i < ARMS; ++i) {
        const unsigned arm = order[i];

        const bool complete = run_trial(&trials[arm], arm);
        failed |= trials[arm].failed << (arm * 8);
        if (!complete)
            break;
    }
    data_cache_hit_writeback(trials, ARMS * sizeof *trials);
    data_cache_hit_writeback(&trials, sizeof trials);
    accu_exact(result, failed, 0);
}

__attribute__((cold)) void accu_rdp_deferred_sync_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_DEFERRED_SYNC_ID || !trials)
        return;
    for (unsigned arm = 0; arm < ARMS; ++arm) {
        const struct sync_trial *r = &trials[arm];
        if (!r->valid)
            continue;
        emit(chunk, "ACCU64/1 RDPDEFER %u %u %02x %06x %06x %06x %u %u %u %u %08x %08x %u\n",
             id, arm, r->failed, r->from, r->to, r->queued, r->release_lo, r->release_hi, r->irq_lo, r->irq_hi,
             r->first_pixel, r->last_pixel, r->guards);

        for (unsigned n = 0; n < SAMPLES; ++n) {
            if (!(r->valid & (1u << n)))
                continue;
            const struct sync_sample *s = &r->sample[n];
            emit(chunk, "ACCU64/1 RDPDEFEREDGE %u %u %u %u %u %06x %06x %06x %03x %02x %03x %08x %08x %08x\n",
                 id, arm, n, s->lo, s->hi, s->start, s->end, s->current, s->status, s->mi, s->sp,
                 s->clock, s->buffer, s->pipe);
        }
    }
}
