#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <malloc.h>
#include <string.h>

enum {
    SETUP = 0x100, STREAM = 0x7b0, COLOR = 0x4000, WIDTH = 32, HEIGHT = 32,
    OLD_X = 8, NEXT_X = 20, Y = 8, ROWS = 8, DRAW_WIDTH = 8,
    LEADING_NOPS = 10, TRIANGLE_WORDS = 28,
    INITIAL_BYTES = (LEADING_NOPS + TRIANGLE_WORDS / 2 + 1) * 8,
    SUCCESSOR_BYTES = TRIANGLE_WORDS * 4, FINAL_BYTES = INITIAL_BYTES + SUCCESSOR_BYTES + 8,
    SUCCESSOR_AT = 384, FULL_SYNC_AT = 2048, LIMIT = 24000,
    DRAW = 1, PIPE_SYNC = 2, EARLY_SUCCESSOR = 4, ARMS = 8, LANES = 2,
    GREY = 0x2223, OLD_COLOR = 0xf801, NEXT_COLOR = 0x003f, GUARD = 0x716d,
    CLEAR_DP = 0x800,
};
enum { BAD_PRIME = 1, BAD_SCHEDULE = 2, BAD_FETCH = 4, BAD_EARLY_IRQ = 8,
       BAD_READBACK = 16, BAD_DRAIN = 32, BAD_OUTPUT = 64,
       EARLY_PUBLICATION = 128, LATE_PUBLICATION = 256 };
static const uint32_t cutoffs[] = {64, 128, 192, 272, 448, 640, 1024};
enum { CUTS = sizeof cutoffs / sizeof *cutoffs, TRIALS = ARMS * LANES * CUTS };
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500000;
extern _Alignas(ACCU_OPAQUE_ALIGN) uint8_t accu_opaque_workspace[ACCU_OPAQUE_BYTES];

struct bracket { uint32_t lo, hi; };
struct state {
    struct bracket ticks;
    uint32_t end, current, status, mi;
};
struct triangle_visibility_trial {
    uint32_t arm, target, lane, failed;
    uint32_t color, first, last, successor, guard, ack;
    struct bracket initial, offered, read, full_sync, dp;
    struct state at_read, before_sync, final;
};
static struct triangle_visibility_trial *visibility_trials;
static unsigned visibility_count;
static bool inflight;

static uint32_t bus(unsigned offset)
{
    return ((uintptr_t)accu_opaque_workspace & 0xffffffu) + offset;
}

static uint32_t *command_words(unsigned offset)
{
    return (void *)(accu_opaque_workspace + offset);
}

static volatile uint16_t *pixel(unsigned x, unsigned y)
{
    return UncachedAddr((uint16_t *)(accu_opaque_workspace + COLOR) + y * WIDTH + x);
}

static void ack_dp(void)
{
    *mi_mode = CLEAR_DP;
    dma_barrier();
}

static void restore_visibility(void)
{
    if (inflight && (dpc[DPC_STATUS] & (DPC_BUSY | 0x20))) {
        dpc[DPC_STATUS] = 0x20;
        dma_barrier();
    }
    accu_rdp_restore();
}

static void prepare_commands(void)
{
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t setup[] = {
        0xe7000000, 0,                             /* PipeSync. */
        0xff100000 | (WIDTH - 1), bus(COLOR),       /* RGBA16 framebuffer. */
        0xed000000, ((WIDTH * 4) << 12) | HEIGHT * 4,
        0xef300000, 0,                             /* Fill cycle. */
        0xf7000000, (GREY << 16) | GREY,
        0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0,
        0xe7000000, 0,
        0xef000000, 0,                             /* One-cycle shade with Z off. */
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade,
        0xe9000000, 0,                             /* Untimed setup FullSync. */
    };
    memcpy(command_words(SETUP), setup, sizeof setup);
    data_cache_hit_writeback(command_words(SETUP), sizeof setup);
}

static bool prime(void)
{
    enum { SETUP_BYTES = 10 * 8 };
    dpc[DPC_START] = bus(SETUP);
    dma_barrier();
    inflight = true;
    dpc[DPC_END] = bus(SETUP + SETUP_BYTES);
    dma_barrier();
    if (!accu_rdp_wait_dp())
        return false;
    inflight = false;
    ack_dp();
    if (dpc[DPC_CURRENT] != bus(SETUP + SETUP_BYTES) || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (*mi_interrupt & MI_DP) || *pixel(OLD_X + 2, Y) != GREY ||
        *pixel(OLD_X + 2, Y + ROWS - 1) != GREY || *pixel(NEXT_X + 2, Y) != GREY)
        return false;
    *pixel(4, Y) = GUARD;
    dma_barrier();
    return true;
}

static void triangle(uint32_t *p, unsigned x, bool next)
{
    const unsigned top = Y * 4, bottom = (Y + ROWS) * 4;
    const uint32_t words[TRIANGLE_WORDS] = {
        [0] = 0x0d800000 | bottom, [1] = (bottom << 16) | top,
        [2] = (x + DRAW_WIDTH) << 16, [4] = x << 16, [6] = (x + DRAW_WIDTH) << 16,
        [8] = next ? 0 : 0x00ff0000,                /* Constant red, or blue. */
        [9] = next ? 0x00ff00ff : 0x000000ff,
        [24] = 0x40000000,                         /* Z coefficients for opcode 0D. */
    };
    memcpy(p, words, sizeof words);
}

static void build_stream(unsigned arm)
{
    uint32_t *const words = command_words(STREAM);
    memset(words, 0, FINAL_BYTES);
    if (arm & DRAW) {
        triangle(words + 2 * LEADING_NOPS, OLD_X, false);
        triangle(words + INITIAL_BYTES / 4, NEXT_X, true);
    }
    if (arm & PIPE_SYNC)
        words[INITIAL_BYTES / 4 - 2] = 0xe7000000;
    words[FINAL_BYTES / 4 - 2] = 0xe9000000;
    data_cache_hit_writeback(words, FINAL_BYTES);
    _Static_assert((STREAM + LEADING_NOPS * 8) % 2048 == 0,
                   "Keep the first triangle at the RDRAM page boundary");
    _Static_assert(STREAM + FINAL_BYTES < COLOR && COLOR + WIDTH * HEIGHT * 2 < ACCU_OPAQUE_BYTES,
                   "Lists and surface occupy separate parts of the arena");
}

static void wait_until(uint32_t epoch, uint32_t target)
{
    while (TICKS_READ() - epoch < target) {}
}

static struct bracket offer(uint32_t epoch, uint32_t target, unsigned offset)
{
    wait_until(epoch, target);
    struct bracket time;
    time.lo = TICKS_READ() - epoch;
    dpc[DPC_END] = bus(STREAM + offset);
    dma_barrier();
    time.hi = TICKS_READ() - epoch;
    return time;
}

static void snapshot(struct state *s, uint32_t epoch)
{
    s->ticks.lo = TICKS_READ() - epoch;
    s->end = dpc[DPC_END];
    s->current = dpc[DPC_CURRENT];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->ticks.hi = TICKS_READ() - epoch;
}

static void read_pixel(struct triangle_visibility_trial *r, uint32_t epoch, volatile const uint16_t *address)
{
    wait_until(epoch, r->target);
    r->read.lo = TICKS_READ() - epoch;
    r->color = *address;
    r->read.hi = TICKS_READ() - epoch;
    snapshot(&r->at_read, epoch);
}

static void wait_dp(struct triangle_visibility_trial *r, uint32_t epoch)
{
    r->dp.lo = r->full_sync.lo;
    do {
        uint32_t before = TICKS_READ() - epoch;
        if (*mi_interrupt & MI_DP) {
            r->dp.hi = TICKS_READ() - epoch;
            break;
        }
        r->dp.lo = before;
    } while (TICKS_READ() - epoch < LIMIT);
    snapshot(&r->final, epoch);
    if (r->dp.hi)
        ack_dp();
    r->ack = *mi_interrupt;
}

static bool measure(struct triangle_visibility_trial *r)
{
    if (!prime()) {
        r->failed = BAD_PRIME;
        return false;
    }
    build_stream(r->arm);

    volatile const uint16_t *const address = pixel(OLD_X + 2, Y + (r->lane ? ROWS - 1 : 0));
    const unsigned next = INITIAL_BYTES + ((r->arm & EARLY_SUCCESSOR) ? SUCCESSOR_BYTES : 0);
    dpc[DPC_START] = bus(STREAM);
    dma_barrier();
    inflight = true;
    const uint32_t epoch = TICKS_READ();
    r->initial = offer(epoch, 0, INITIAL_BYTES);
    if (r->target < SUCCESSOR_AT)
        read_pixel(r, epoch, address);
    r->offered = offer(epoch, SUCCESSOR_AT, next);
    if (r->target >= SUCCESSOR_AT)
        read_pixel(r, epoch, address);
    wait_until(epoch, FULL_SYNC_AT - 256);
    snapshot(&r->before_sync, epoch);
    r->full_sync = offer(epoch, FULL_SYNC_AT, FINAL_BYTES);
    wait_dp(r, epoch);

    if (r->read.lo < r->target ||
        (r->target < SUCCESSOR_AT ? r->read.hi >= r->offered.lo : r->read.lo < r->offered.hi) ||
        r->offered.lo < SUCCESSOR_AT || r->offered.hi > SUCCESSOR_AT + 160 ||
        r->full_sync.lo < FULL_SYNC_AT || r->full_sync.hi > FULL_SYNC_AT + 96 ||
        r->at_read.ticks.hi >= r->full_sync.lo)
        r->failed |= BAD_SCHEDULE;
    const uint32_t sampled_end = bus(STREAM + (r->target < SUCCESSOR_AT ? INITIAL_BYTES : next));
    if (r->at_read.end != sampled_end || r->at_read.current < bus(STREAM) ||
        r->at_read.current > sampled_end || r->before_sync.end != bus(STREAM + next) ||
        r->before_sync.current != r->before_sync.end ||
        ((r->at_read.status | r->before_sync.status) & 7u))
        r->failed |= BAD_FETCH;
    if ((r->at_read.mi | r->before_sync.mi) & MI_DP)
        r->failed |= BAD_EARLY_IRQ;

    const bool drawn = r->arm & DRAW;
    if (r->color != GREY && (!drawn || r->color != OLD_COLOR))
        r->failed |= BAD_READBACK;
    if (drawn) {
        /* Score whole brackets outside the transition measured on the calibration ROM. */
        static const uint32_t clear_max[] = {96, 224};
        static const uint32_t visible_min[] = {192, 320};
        if (r->read.hi - r->initial.lo <= clear_max[r->lane] && r->color != GREY)
            r->failed |= EARLY_PUBLICATION;
        if (r->read.lo - r->initial.hi >= visible_min[r->lane] && r->color != OLD_COLOR)
            r->failed |= LATE_PUBLICATION;
    }
    if (!r->dp.hi || r->final.end != bus(STREAM + FINAL_BYTES) ||
        r->final.current != r->final.end || (r->final.status & DPC_BUSY) ||
        !(r->final.mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= BAD_DRAIN;
        return false;
    }
    inflight = false;
    r->first = *pixel(OLD_X + 2, Y);
    r->last = *pixel(OLD_X + 2, Y + ROWS - 1);
    r->successor = *pixel(NEXT_X + 2, Y);
    r->guard = *pixel(4, Y);
    const uint32_t expected = drawn ? OLD_COLOR : GREY;
    if (r->first != expected || r->last != expected ||
        r->successor != (drawn ? NEXT_COLOR : GREY) || r->guard != GUARD)
        r->failed |= BAD_OUTPUT;
    return true;
}

__attribute__((cold)) void accu_rdp_triangle_visibility(struct accu_result *result)
{
    visibility_count = 0;
    if ((*sp_status & 0xf) != 1 || (vi[0] & 3u) || ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!visibility_trials)
        visibility_trials = malloc(TRIALS * sizeof *visibility_trials);
    if (!visibility_trials) {
        accu_skip(result, 2);
        return;
    }
    if (!accu_rdp_claim(result))
        return;
    inflight = false;
    accu_on_cleanup(restore_visibility);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    data_cache_hit_writeback_invalidate(accu_opaque_workspace, COLOR + WIDTH * HEIGHT * 2);
    prepare_commands();

    uint32_t failed = 0;
    for (unsigned cut = 0; cut < CUTS; ++cut) {
        for (unsigned i = 0; i < ARMS * LANES; ++i) {
            const unsigned order = cut & 1 ? ARMS * LANES - 1 - i : i;
            struct triangle_visibility_trial *r = &visibility_trials[visibility_count++];
            *r = (struct triangle_visibility_trial){.arm = order / LANES, .target = cutoffs[cut], .lane = order % LANES};
            const bool complete = measure(r);
            failed |= r->failed;
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact(result, failed, 0);
}

__attribute__((cold)) void accu_rdp_triangle_visibility_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_TRIANGLE_VISIBILITY_ID || !visibility_count)
        return;
    emit(chunk, "ACCU64/1 RDPVISBASE %u %06x %06x %06x %06x %u\n",
         id, bus(STREAM), bus(STREAM + INITIAL_BYTES), bus(STREAM + INITIAL_BYTES + SUCCESSOR_BYTES),
         bus(STREAM + FINAL_BYTES), visibility_count);
    for (unsigned i = 0; i < visibility_count; ++i) {
        const struct triangle_visibility_trial *r = &visibility_trials[i];
        emit(chunk, "ACCU64/1 RDPVIS %u %u %u %u %02x %04x %04x %04x %04x %04x %02x\n",
             i, r->arm, r->target, r->lane, r->failed, r->color, r->first, r->last,
             r->successor, r->guard, r->ack);
        emit(chunk, "ACCU64/1 RDPVISTIME %u %u %u %u %u %u %u %u %u %u %u\n",
             i, r->initial.lo, r->initial.hi, r->offered.lo, r->offered.hi, r->read.lo, r->read.hi,
             r->full_sync.lo, r->full_sync.hi, r->dp.lo, r->dp.hi);
        const struct state *const states[] = {&r->at_read, &r->before_sync, &r->final};
        for (unsigned j = 0; j < sizeof states / sizeof *states; ++j) {
            const struct state *s = states[j];
            emit(chunk, "ACCU64/1 RDPVISSTATE %u %u %u %u %06x %06x %03x %02x\n",
                 i, j, s->ticks.lo, s->ticks.hi, s->end, s->current, s->status, s->mi);
        }
    }
}
