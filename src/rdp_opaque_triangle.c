#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <malloc.h>
#include <string.h>

/* The authored geometry and command setup come from the standalone
   opaque-locality probe. Fixed scratch keeps the same surface pages. */
enum {
    COLOR = 0x00000, COMMANDS = 0x10000, TEXTURE = 0x14000, DEPTH = 0x20000,
    WIDTH = 256, HEIGHT = 112, ARENA_BYTES = DEPTH + WIDTH * HEIGHT * 2,
    X = 8, Y_A = 16, Y_B = 80, DRAW_WIDTH = 64, DRAWS_PER_FOOTPRINT = 32,
    TRIALS = 8, LIMIT = 2000000, CLEAR_DP = 0x800,
};
enum { BAD_COMPLETION = 1, BAD_SURFACES = 2, BAD_CURRENT = 4, BAD_IRQ_TIME = 8 };

struct opaque_span { uint32_t lo, hi; };
struct opaque_trial {
    uint32_t failed, rows, interleaved;
    uint32_t base, end, accepted, final_end, cursor, final_cursor;
    uint32_t mi_before, mi, ack, status, sp;
    struct opaque_span current_at_end, raw_dp;
    uint32_t color, depth, footprint_color[2], footprint_depth[2];
    uint32_t interior_color[2], interior_depth[2];
};

/* Absolute timing bands for this base-RDRAM placement. Order deltas remain
   observational. See the repeated console ranges in docs/qualification.md. */
static const struct opaque_span current_limits[] = {{71500, 74500}, {189500, 194500}};
static const struct opaque_span dp_limits[] = {{73000, 75900}, {194500, 200000}};
extern _Alignas(ACCU_OPAQUE_ALIGN) uint8_t accu_opaque_workspace[ACCU_OPAQUE_BYTES];
_Static_assert(ARENA_BYTES == ACCU_OPAQUE_BYTES, "Keep the timed workspace size in sync");
static struct opaque_trial *opaque_trace;
static volatile uint32_t *const ai = (void *)0xa4500000;

static uint32_t bus(unsigned offset)
{
    return ((uintptr_t)accu_opaque_workspace & 0xffffffu) + offset;
}

static volatile uint32_t *ram(unsigned offset)
{
    return UncachedAddr(accu_opaque_workspace + offset);
}

static uint32_t list(unsigned rows, bool interleave)
{
    volatile uint32_t *p = ram(COMMANDS);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
#define CMD(hi, lo) do { *p++ = (hi); *p++ = (lo); } while (0)
    /* Identical color and far-Z fills. At this stride, the four-row
       footprints each occupy one 2 KiB page, 16 pages apart. */
    CMD(0xe7000000, 0);
    CMD(0xed000000, (WIDTH * 4 << 12) | (HEIGHT * 4));
    CMD(0xef300000, 0);
    CMD(0xfe000000, bus(DEPTH));
    CMD(0xff100000 | (WIDTH - 1), bus(DEPTH));
    CMD(0xf7000000, 0xfffcfffc);
    CMD(0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    CMD(0xe7000000, 0);
    CMD(0xff100000 | (WIDTH - 1), bus(COLOR));
    CMD(0xf7000000, 0x22232223);
    CMD(0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    CMD(0xe7000000, 0);

    CMD(0xfd100007, bus(TEXTURE));
    CMD(0xf5100000, 0x07000000);
    CMD(0xe6000000, 0);
    CMD(0xf3000000, 0x07007000);
    CMD(0xe7000000, 0);
    CMD(0xf5100400, 0x00080200);
    CMD(0xf2000000, 0x0001c000);
    CMD(0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    CMD(0xef882c3f, 0x00552078); /* One cycle, image read, Z compare and update. */

    for (unsigned i = 0; i < 2 * DRAWS_PER_FOOTPRINT; ++i) {
        const unsigned footprint = interleave ? i % 2 : i / DRAWS_PER_FOOTPRINT;
        const unsigned step = interleave ? i / 2 : i % DRAWS_PER_FOOTPRINT;
        const unsigned y = footprint ? Y_B : Y_A;
        const unsigned bottom = (y + rows) * 4;
        const uint32_t triangle[44] = {
            [0] = 0x0f800000 | bottom,
            [1] = (bottom << 16) | (y * 4),
            [2] = X << 16,
            [4] = X << 16,
            [6] = (X + DRAW_WIDTH) << 16,
            [7] = 0u - (DRAW_WIDTH << 16) / rows,
            [8] = 0x00ff00ff, [9] = 0x00ff00ff, /* White RGBA shade. */
            [25] = 0x40000000, /* Constant W, S and T select one texel. */
            [40] = (0x20000u - step * 0x800u) << 13, /* Descending Z. */
        };
        for (unsigned word = 0; word < sizeof triangle / sizeof *triangle; ++word)
            *p++ = triangle[word];
    }
    CMD(0xe9000000, 0);
#undef CMD
    _Static_assert(22 * 8 + 2 * DRAWS_PER_FOOTPRINT * 44 * 4 <= TEXTURE - COMMANDS,
                   "Reserve the full triangle list before the texture");
    return bus(COMMANDS) + (p - ram(COMMANDS)) * sizeof *p;
}

static uint32_t image_hash(unsigned offset, unsigned row, unsigned rows)
{
    const volatile uint32_t *p = ram(offset + row * WIDTH * 2);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < rows * WIDTH / 2; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static bool draw_matches(struct opaque_trial *r)
{
    static const uint32_t expected[2][4] = {
        {0xef3ff465, 0x219d4445, 0x96ebacf5, 0x84650e05},
        {0x07e04bc5, 0x7747fa45, 0xcf8a30c5, 0xaaeb6f05},
    };
    static const unsigned y[2] = {Y_A, Y_B};
    const uint32_t *want = expected[r->rows == 16];
    r->color = image_hash(COLOR, 0, HEIGHT);
    r->depth = image_hash(DEPTH, 0, HEIGHT);
    bool same = r->color == want[0] && r->depth == want[1];
    for (unsigned i = 0; i < 2; ++i) {
        r->footprint_color[i] = image_hash(COLOR, y[i], r->rows);
        r->footprint_depth[i] = image_hash(DEPTH, y[i], r->rows);
        const unsigned top = (y[i] * WIDTH + X + 8) * 2;
        r->interior_color[i] = *ram(COLOR + top);
        r->interior_depth[i] = *ram(DEPTH + top);
        same &= r->footprint_color[i] == want[2] && r->footprint_depth[i] == want[3] &&
                r->interior_color[i] == 0x07c107c1 &&
                (r->interior_depth[i] & 0xfffcfffcu) == 0x10801080;
    }
    return same;
}

static bool trial(struct opaque_trial *r, unsigned rows, bool interleave)
{
    r->rows = rows;
    r->interleaved = interleave;
    const uint32_t base = bus(COMMANDS), end = list(rows, interleave);
    r->base = base;
    r->end = end;
    r->mi_before = *mi_interrupt;
    dpc[DPC_START] = base;
    dma_barrier();
    const uint32_t start = TICKS_READ();
    dpc[DPC_END] = end;
    dma_barrier();
    r->accepted = dpc[DPC_END];

    uint32_t current_lo = 0, current_hi = 0, dp_lo = 0, dp_hi = 0, cursor = 0, pending = 0;
    do {
        if (!current_hi) {
            const uint32_t before = TICKS_READ() - start;
            cursor = dpc[DPC_CURRENT];
            if (cursor == end)
                current_hi = TICKS_READ() - start;
            else
                current_lo = before;
        }
        if (!dp_hi) {
            const uint32_t before = TICKS_READ() - start;
            pending = *mi_interrupt;
            if (pending & MI_DP)
                dp_hi = TICKS_READ() - start;
            else
                dp_lo = before;
        }
    } while ((!current_hi || !dp_hi) && TICKS_READ() - start < LIMIT);

    r->current_at_end = (struct opaque_span){current_lo, current_hi};
    r->raw_dp = (struct opaque_span){dp_lo, dp_hi};
    r->cursor = cursor;
    r->final_cursor = dpc[DPC_CURRENT];
    r->final_end = dpc[DPC_END];
    r->mi = pending;
    r->status = dpc[DPC_STATUS];
    r->sp = *sp_status;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!current_hi || !dp_hi || !(pending & MI_DP) || ((r->mi_before | r->ack) & MI_DP) ||
        r->accepted != end || r->final_cursor != end || r->final_end != end ||
        (r->status & DPC_BUSY) || (r->sp & 0xf) != 1) {
        r->failed |= BAD_COMPLETION;
        return false;
    }
    if (!draw_matches(r))
        r->failed |= BAD_SURFACES;
    const unsigned geometry = rows == 16;
    if (current_lo < current_limits[geometry].lo || current_hi > current_limits[geometry].hi)
        r->failed |= BAD_CURRENT;
    if (dp_lo < dp_limits[geometry].lo || dp_hi > dp_limits[geometry].hi)
        r->failed |= BAD_IRQ_TIME;
    return true;
}

static void restore_opaque(void)
{
    if (dpc[DPC_STATUS] & (DPC_BUSY | 0x20)) {
        /* Stop test-owned command fetch on an incomplete run. */
        dpc[DPC_STATUS] = 0x20;
        dma_barrier();
    }
    accu_rdp_restore();
}

__attribute__((cold)) void accu_rdp_opaque_triangle(struct accu_result *result)
{
    if ((*sp_status & 0xf) != 1 || ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 1);
        return;
    }
    if (!opaque_trace)
        opaque_trace = malloc(TRIALS * sizeof *opaque_trace);
    if (!opaque_trace) {
        accu_skip(result, 2);
        return;
    }
    memset(opaque_trace, 0, TRIALS * sizeof *opaque_trace);
    if (!accu_rdp_claim(result))
        return;
    accu_on_cleanup(restore_opaque);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    data_cache_hit_writeback_invalidate(accu_opaque_workspace, ARENA_BYTES);
    for (unsigned i = 0; i < 4; ++i)
        ram(TEXTURE)[i] = 0x07c107c1;

    uint32_t failure = 0;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const unsigned arm = i < 4 ? i : (TRIALS - 1 - i);
        struct opaque_trial *r = &opaque_trace[i];
        bool complete = trial(r, arm & 2 ? 16 : 4, arm & 1);
        failure |= r->failed << (arm & 2 ? 4 : 0);
        if (!complete)
            break;
    }
    data_cache_hit_writeback(opaque_trace, TRIALS * sizeof *opaque_trace);
    data_cache_hit_writeback(&opaque_trace, sizeof opaque_trace);
    accu_exact(result, failure, 0);
}

__attribute__((cold)) void accu_rdp_opaque_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id != RDP_OPAQUE_TRIANGLE_ID || !opaque_trace)
        return;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const struct opaque_trial *r = &opaque_trace[i];
        if (!r->rows)
            break;
        emit(chunk, "ACCU64/1 RDPTRI %u %u %u %u %x %u %u %u %u\n", id, i, r->rows,
             r->interleaved, r->failed, r->current_at_end.lo, r->current_at_end.hi,
             r->raw_dp.lo, r->raw_dp.hi);
        emit(chunk, "ACCU64/1 RDPTRISTATE %u %u %06x %06x %06x %06x %06x %06x %02x %02x %02x %03x %03x\n",
             id, i, r->base, r->end, r->accepted, r->final_end, r->cursor, r->final_cursor,
             r->mi_before, r->mi, r->ack, r->status, r->sp);
        emit(chunk, "ACCU64/1 RDPTRIHASH %u %u %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n",
             id, i, r->color, r->depth, r->footprint_color[0], r->footprint_color[1],
             r->footprint_depth[0], r->footprint_depth[1], r->interior_color[0], r->interior_color[1],
             r->interior_depth[0], r->interior_depth[1]);
    }
    for (unsigned i = 0; i < TRIALS; i += 2) {
        const struct opaque_trial *group = &opaque_trace[i < 4 ? i : i + 1];
        const struct opaque_trial *alternate = &opaque_trace[i < 4 ? i + 1 : i];
        if (!group->current_at_end.hi || !alternate->current_at_end.hi ||
            !(group->mi & alternate->mi & MI_DP))
            continue;
        emit(chunk, "ACCU64/1 RDPTRIDELTA %u %u %u %d %d %d %d\n", id, i / 2, group->rows,
             (int32_t)alternate->current_at_end.lo - (int32_t)group->current_at_end.hi,
             (int32_t)alternate->current_at_end.hi - (int32_t)group->current_at_end.lo,
             (int32_t)alternate->raw_dp.lo - (int32_t)group->raw_dp.hi,
             (int32_t)alternate->raw_dp.hi - (int32_t)group->raw_dp.lo);
    }
}
