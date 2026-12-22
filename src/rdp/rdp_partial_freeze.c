#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <string.h>

enum {
    FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4, CLEAR_DP = 0x800,
    SETUP = 0x100, OLD = 0x7b0, TRIANGLE = 0x800,
    TRIANGLE_END = TRIANGLE + 14 * 8, OLD_END = TRIANGLE_END + 8,
    NEXT = 0x2000, NEXT_END = NEXT + 7 * 8, OLD_PIXELS = 0x4000, NEXT_PIXELS = 0x6000,
    OLD_MARK = OLD_PIXELS + 2 * (8 * 32 + 8), OLD_GUARD = OLD_MARK - 8,
    ARENA_BYTES = 0x6010, HOLD_COUNT = 1024, LIMIT = 8192,
};
enum {
    GREY = 0x22232223, RED = 0xf801f801, BLUE = 0xc7fdc7fd, GUARD = 0x6c416c41,
};
enum {
    RSP_DONE, NEXT_START, NEXT_OFFER, HELD, THAW, FIRST_IRQ, AFTER_ACK,
    END_ONLY, SECOND_IRQ, SETTLED, STAGES,
};
enum {
    BAD_SETUP = 1, BAD_FETCH = 2, EARLY_DRAW = 4, EARLY_IRQ = 8,
    BAD_FIRST = 16, BAD_SECOND = 32, BAD_FINAL = 64, BAD_PARTIAL = 128,
};

struct freeze_sample {
    uint32_t lo, hi, start, end, current, status, mi, old, next;
};

struct freeze_trial {
    uint32_t valid, failure, rsp[3];
    uint32_t irq_lo[2], irq_hi[2], old_guard, next_guard;
    struct freeze_sample sample[STAGES];
};

static const unsigned delays[] = {26, 34, 40, 42, 44, 46, 48, 50};
enum { ARMS = 2, TRIALS = sizeof delays / sizeof *delays * ARMS };
#define arena ACCU_SCRATCH_ARRAY(rdp_freeze_arena, uint32_t)
ACCU_SCRATCH_CHECK(rdp_freeze_arena, ARENA_BYTES, 4096);
static struct freeze_trial *trials;

static uint32_t address(unsigned offset)
{
    return ((uintptr_t)arena & 0xffffff) + offset;
}

static volatile uint32_t *words_at(unsigned offset)
{
    return UncachedAddr(arena + offset / 4);
}

static void prepare_lists(void)
{
    /* Primitive-color one-cycle draw, with every shaded-Z parameter qword
       present. The leading ten NOPs end at a 2 KiB RDRAM page boundary. */
    const uint32_t setup[] = {
        0xe7000000, 0, 0xff10001f, address(OLD_PIXELS), 0xed000000, 0x080080,
        0xef000000, 0, 0xfa000000, 0xff0000ff, 0xfcffffff, 0xfffdf6fb,
        0xe9000000, 0,
    };
    static const uint32_t triangle[30] = {
        0x0d800040, 0x00400020, 16 << 16, 0, 8 << 16, 0, 16 << 16, 0,
        [28] = 0xe9000000,
    };

    const uint32_t successor[] = {
        0xe7000000, 0, 0xff100003, address(NEXT_PIXELS), 0xed000000, 0x010004,
        0xef300000, 0, 0xf7000000, BLUE, 0xf6004000, 0, 0xe9000000, 0,
    };
    memset(arena, 0, ARENA_BYTES);
    memcpy(arena + SETUP / 4, setup, sizeof setup);
    memcpy(arena + TRIANGLE / 4, triangle, sizeof triangle);
    memcpy(arena + NEXT / 4, successor, sizeof successor);
    data_cache_hit_writeback_invalidate(arena, ARENA_BYTES);
}

static void snapshot(struct freeze_trial *r, unsigned index, uint32_t launch)
{
    struct freeze_sample *s = &r->sample[index];
    s->lo = TICKS_READ() - launch;
    s->start = dpc[DPC_START];
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->old = *words_at(OLD_MARK);
    s->next = *words_at(NEXT_PIXELS);
    s->hi = TICKS_READ() - launch;
    r->valid |= 1u << index;
}

static bool wait_dp(uint32_t launch, uint32_t *lo, uint32_t *hi)
{
    const uint32_t start = TICKS_READ();
    do {
        const uint32_t before = TICKS_READ();
        if (*mi_interrupt & MI_DP) {
            *hi = TICKS_READ() - launch;
            return true;
        }
        *lo = before - launch;
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static void ack_dp(void)
{
    *mi_mode = CLEAR_DP;
    dma_barrier();
}

/* The first offer ends inside a triangle. Establish that partial command before
 * varying how the remaining words are supplied. */
static bool prime(void)
{
    dpc[DPC_STATUS] = 0x15; /* Clear XBUS, FREEZE and FLUSH. */
    ack_dp();
    for (unsigned i = 0; i < 32 * 32 / 2; ++i)
        words_at(OLD_PIXELS)[i] = GREY;
    *words_at(OLD_GUARD) = GUARD;
    words_at(NEXT_PIXELS)[0] = GREY;
    words_at(NEXT_PIXELS)[1] = GREY;
    words_at(NEXT_PIXELS)[2] = GUARD;
    dpc[DPC_START] = address(SETUP);
    dma_barrier();
    dpc[DPC_END] = address(SETUP + 7 * 8);

    uint32_t lo = 0, hi = 0;
    if (!wait_dp(TICKS_READ(), &lo, &hi) || dpc[DPC_CURRENT] != address(SETUP + 7 * 8))
        return false;
    ack_dp();
    return !(*mi_interrupt & MI_DP);
}

static bool trial(struct freeze_trial *r, unsigned slots, bool freeze)
{
    uint32_t launch;
    if (!prime() || !accu_rdp_partial_rsp_run(address(OLD), address(OLD_END), slots,
                                             freeze ? SET_FREEZE : 0, &launch, r->rsp)) {
        r->failure |= BAD_SETUP;
        return false;
    }
    snapshot(r, RSP_DONE, launch);

    if (r->sample[RSP_DONE].mi & MI_DP)
        ack_dp();

    dpc[DPC_START] = address(NEXT);
    dma_barrier();
    snapshot(r, NEXT_START, launch);
    dpc[DPC_END] = address(NEXT_END);
    dma_barrier();
    snapshot(r, NEXT_OFFER, launch);
    const uint32_t hold = TICKS_READ();
    while (TICKS_READ() - hold < HOLD_COUNT) {}
    snapshot(r, HELD, launch);

    if (r->sample[HELD].mi & MI_DP)
        ack_dp();

    dpc[DPC_STATUS] = freeze ? CLEAR_FREEZE : 0;
    dma_barrier();
    snapshot(r, THAW, launch);
    r->irq_lo[0] = r->sample[HELD].lo;
    const bool first = wait_dp(launch, &r->irq_lo[0], &r->irq_hi[0]);
    snapshot(r, FIRST_IRQ, launch);
    if (first)
        ack_dp();
    snapshot(r, AFTER_ACK, launch);

    /* Repeat only END. An extra START would hide how the original offer
       survives the first FullSync. The sham can draw the successor already. */
    if (freeze || r->sample[FIRST_IRQ].next == GREY) {
        dpc[DPC_END] = address(NEXT_END);
        dma_barrier();
    }
    snapshot(r, END_ONLY, launch);
    if (freeze || r->sample[END_ONLY].next == GREY) {
        r->irq_lo[1] = r->sample[AFTER_ACK].lo;
        wait_dp(launch, &r->irq_lo[1], &r->irq_hi[1]);
    }
    snapshot(r, SECOND_IRQ, launch);

    if (r->sample[SECOND_IRQ].mi & MI_DP)
        ack_dp();

    /* CMD_BUSY can persist through either interrupt. Allow retirement
       after the raw IRQ sample, and keep the two states in the trace. */
    const uint32_t settle = TICKS_READ();
    while ((dpc[DPC_STATUS] & DPC_BUSY) && TICKS_READ() - settle < LIMIT) {}
    snapshot(r, SETTLED, launch);
    r->old_guard = *words_at(OLD_GUARD);
    r->next_guard = words_at(NEXT_PIXELS)[2];

    const struct freeze_sample *done = &r->sample[RSP_DONE], *held = &r->sample[HELD];
    const struct freeze_sample *first_irq = &r->sample[FIRST_IRQ], *second_irq = &r->sample[SECOND_IRQ];
    const struct freeze_sample *final = &r->sample[SETTLED];
    if (freeze) {
        if (!(r->rsp[2] & FREEZE) || done->end != address(OLD_END) ||
            held->start != address(NEXT) || held->end != address(NEXT_END) ||
            held->current != address(NEXT_END) ||
            (held->status & (FREEZE | START_VALID | END_VALID)) != FREEZE)
            r->failure |= BAD_FETCH;

        if (done->old != GREY || done->next != GREY || held->old != GREY || held->next != GREY)
            r->failure |= EARLY_DRAW;
        if ((done->mi | r->sample[NEXT_START].mi | r->sample[NEXT_OFFER].mi | held->mi) & MI_DP)
            r->failure |= EARLY_IRQ;
        if (!first || first_irq->old != RED || first_irq->next != GREY ||
            (r->sample[AFTER_ACK].mi & MI_DP))
            r->failure |= BAD_FIRST;
        if (!r->irq_hi[1] || second_irq->old != RED || second_irq->next != BLUE ||
            !(second_irq->mi & MI_DP))
            r->failure |= BAD_SECOND;
    }

    if (final->current != address(NEXT_END) || final->end != address(NEXT_END) ||
        (final->status & (DPC_BUSY | FREEZE)) || (final->mi & MI_DP) ||
        final->old != RED || final->next != BLUE || r->old_guard != GUARD || r->next_guard != GUARD)
        r->failure |= BAD_FINAL;
    return !(final->status & (DPC_BUSY | FREEZE));
}

__attribute__((cold)) void accu_rdp_partial_freeze(struct accu_result *result)
{
    static __typeof__(*trials) layout[TRIALS] ACCU_TRACE_LAYOUT;
    trials = accu_trace_work(&layout, sizeof layout);
    memset(trials, 0, TRIALS * sizeof *trials);
    if (!accu_rdp_partial_rsp_prepare(result))
        return;

    prepare_lists();
    uint32_t failed = 0;
    bool partial = false;
    for (unsigned i = 0; i < TRIALS; ++i) {
        struct freeze_trial *r = &trials[i];
        const bool freeze = i % ARMS;
        const bool retired = trial(r, delays[i / ARMS], freeze);
        failed |= r->failure;
        /* Keep exact qword positions observational. At least one freeze
           should advance CURRENT within the body of the same triangle. */
        partial |= freeze && (r->rsp[2] & (DMA_BUSY | FREEZE)) == (DMA_BUSY | FREEZE) &&
                   r->rsp[0] >= address(TRIANGLE) && r->rsp[1] > r->rsp[0] &&
                   r->rsp[1] < address(TRIANGLE_END);
        if (!retired)
            break;
    }
    if (!partial)
        failed |= BAD_PARTIAL;
    accu_exact(result, failed, 0);
}

__attribute__((cold)) void accu_rdp_partial_freeze_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_PARTIAL_FREEZE_ID || !trials)
        return;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const struct freeze_trial *r = &trials[i];
        if (!r->valid && !r->failure)
            break;
        emit(chunk, "ACCU64/1 RDPPARTIAL %u %u %u %u %02x %06x %06x %06x %03x %u %u %u %u %08x %08x\n",
             id, i, delays[i / ARMS], i % ARMS, r->failure, address(TRIANGLE), r->rsp[0], r->rsp[1], r->rsp[2],
             r->irq_lo[0], r->irq_hi[0], r->irq_lo[1], r->irq_hi[1], r->old_guard, r->next_guard);

        for (unsigned n = 0; n < STAGES; ++n) {
            if (!(r->valid & (1u << n)))
                continue;
            const struct freeze_sample *s = &r->sample[n];
            emit(chunk, "ACCU64/1 RDPPARTIALEDGE %u %u %u %u %u %06x %06x %06x %03x %02x %08x %08x\n",
                 id, i, n, s->lo, s->hi, s->start, s->end, s->current, s->status, s->mi, s->old, s->next);
        }
    }
}
