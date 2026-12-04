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
enum { BAD_COMPLETION = 1, BAD_SURFACES = 2, BAD_CURRENT = 4, BAD_IRQ_TIME = 8, BAD_GUARDS = 16 };
enum { IMAGE_READ = 0x40, DEPTH_COMPARE_UPDATE = 0x30, OPAQUE_MODE = 0x00552078 };
static const uint32_t clear_color = 0x22232223, clear_depth = 0xfffcfffc;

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

static uint32_t list(unsigned rows, bool interleave, uint32_t cleared)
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
    CMD(0xf7000000, clear_depth);
    CMD(0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    CMD(0xe7000000, 0);
    CMD(0xff100000 | (WIDTH - 1), bus(COLOR));
    CMD(0xf7000000, clear_color);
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
    CMD(0xef882c3f, OPAQUE_MODE & ~cleared);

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

static bool draw_matches(struct opaque_trial *r, uint32_t cleared)
{
    static const uint32_t expected[2][4] = {
        {0xef3ff465, 0x219d4445, 0x96ebacf5, 0x84650e05},
        {0x07e04bc5, 0x7747fa45, 0xcf8a30c5, 0xaaeb6f05},
    };
    static const uint32_t read_without_z[2][2] = {
        {0xf23f0345, 0x24c10885}, {0xe33f4905, 0x4be2d425},
    };
    static const uint32_t clear_footprint_depth[] = {0x05629dc5, 0x72449dc5};
    static const unsigned y[2] = {Y_A, Y_B};
    const unsigned geometry = r->rows == 16;
    const uint32_t *want = expected[geometry];
    const bool z_enabled = !(cleared & DEPTH_COMPARE_UPDATE);
    const bool read_no_z = !z_enabled && !(cleared & IMAGE_READ);
    const uint32_t color = read_no_z ? read_without_z[geometry][0] : want[0];
    const uint32_t depth = z_enabled ? want[1] : 0x19349dc5;
    const uint32_t footprint_color = read_no_z ? read_without_z[geometry][1] : want[2];
    const uint32_t footprint_depth = z_enabled ? want[3] : clear_footprint_depth[geometry];
    r->color = image_hash(COLOR, 0, HEIGHT);
    r->depth = image_hash(DEPTH, 0, HEIGHT);
    bool same = r->color == color && r->depth == depth;
    for (unsigned i = 0; i < 2; ++i) {
        r->footprint_color[i] = image_hash(COLOR, y[i], r->rows);
        r->footprint_depth[i] = image_hash(DEPTH, y[i], r->rows);
        const unsigned top = (y[i] * WIDTH + X + 8) * 2;
        r->interior_color[i] = *ram(COLOR + top);
        r->interior_depth[i] = *ram(DEPTH + top);
        same &= r->footprint_color[i] == footprint_color && r->footprint_depth[i] == footprint_depth &&
                r->interior_color[i] == 0x07c107c1 &&
                (z_enabled ? (r->interior_depth[i] & 0xfffcfffcu) == 0x10801080 :
                             r->interior_depth[i] == clear_depth);
    }
    return same;
}

static bool trial(struct opaque_trial *r, unsigned rows, bool interleave, uint32_t cleared)
{
    r->rows = rows;
    r->interleaved = interleave;
    const uint32_t base = bus(COMMANDS), end = list(rows, interleave, cleared);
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
    if (!draw_matches(r, cleared))
        r->failed |= BAD_SURFACES;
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

static bool prepare_opaque(struct accu_result *result)
{
    if ((*sp_status & 0xf) != 1 || ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 1);
        return false;
    }
    if (!accu_rdp_claim(result))
        return false;
    accu_on_cleanup(restore_opaque);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    data_cache_hit_writeback_invalidate(accu_opaque_workspace, ARENA_BYTES);
    for (unsigned i = 0; i < 4; ++i)
        ram(TEXTURE)[i] = 0x07c107c1;
    return true;
}

__attribute__((cold)) void accu_rdp_opaque_triangle(struct accu_result *result)
{
    if (!opaque_trace)
        opaque_trace = malloc(TRIALS * sizeof *opaque_trace);
    if (!opaque_trace) {
        accu_skip(result, 2);
        return;
    }
    memset(opaque_trace, 0, TRIALS * sizeof *opaque_trace);
    if (!prepare_opaque(result))
        return;

    uint32_t failure = 0;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const unsigned arm = i < 4 ? i : (TRIALS - 1 - i);
        struct opaque_trial *r = &opaque_trace[i];
        const unsigned geometry = (arm & 2) != 0;
        const bool complete = trial(r, geometry ? 16 : 4, arm & 1, 0);
        if (complete) {
            if (r->current_at_end.lo < current_limits[geometry].lo ||
                r->current_at_end.hi > current_limits[geometry].hi)
                r->failed |= BAD_CURRENT;
            if (r->raw_dp.lo < dp_limits[geometry].lo || r->raw_dp.hi > dp_limits[geometry].hi)
                r->failed |= BAD_IRQ_TIME;
        }
        failure |= r->failed << (arm & 2 ? 4 : 0);
        if (!complete)
            break;
    }
    data_cache_hit_writeback(opaque_trace, TRIALS * sizeof *opaque_trace);
    data_cache_hit_writeback(&opaque_trace, sizeof opaque_trace);
    accu_exact(result, failure, 0);
}

static void emit_trial(unsigned id, unsigned i, unsigned selector, const struct opaque_trial *r,
                       struct text_chunk *chunk, rdp_text_line emit)
{
    emit(chunk, "ACCU64/1 RDPTRI %u %u %u %u %x %u %u %u %u\n", id, i, r->rows,
         selector, r->failed, r->current_at_end.lo, r->current_at_end.hi,
         r->raw_dp.lo, r->raw_dp.hi);
    emit(chunk, "ACCU64/1 RDPTRISTATE %u %u %06x %06x %06x %06x %06x %06x %02x %02x %02x %03x %03x\n",
         id, i, r->base, r->end, r->accepted, r->final_end, r->cursor, r->final_cursor,
         r->mi_before, r->mi, r->ack, r->status, r->sp);
    emit(chunk, "ACCU64/1 RDPTRIHASH %u %u %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n",
         id, i, r->color, r->depth, r->footprint_color[0], r->footprint_color[1],
         r->footprint_depth[0], r->footprint_depth[1], r->interior_color[0], r->interior_color[1],
         r->interior_depth[0], r->interior_depth[1]);
}

static void emit_modes(struct text_chunk *, rdp_text_line);

__attribute__((cold)) void accu_rdp_opaque_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == RDP_OPAQUE_MODE_ID)
        emit_modes(chunk, emit);
    if (id != RDP_OPAQUE_TRIANGLE_ID || !opaque_trace)
        return;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const struct opaque_trial *r = &opaque_trace[i];
        if (!r->rows)
            break;
        emit_trial(id, i, r->interleaved, r, chunk, emit);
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

enum { MODE_VISITS = 2, MODES = 4, GEOMETRIES = 2, MODE_TRIALS = MODE_VISITS * GEOMETRIES * MODES };
enum { ALL_ENABLED, NO_READ, NO_DEPTH, NEITHER };
static const uint32_t mode_masks[MODES] = {0, IMAGE_READ, DEPTH_COMPARE_UPDATE, IMAGE_READ | DEPTH_COMPARE_UPDATE};

struct mode_trial {
    struct opaque_trial draw;
    uint32_t cleared, guards[4];
};
struct mode_delta { int32_t current_lo, current_hi, dp_lo, dp_hi; };
static struct mode_trial *opaque_modes;

static unsigned mode_index(unsigned visit, unsigned geometry, unsigned mode)
{
    const unsigned i = geometry * MODES + mode;
    return visit ? MODE_TRIALS - 1 - i : i;
}

static bool mode_trial(struct mode_trial *r, unsigned rows, unsigned mode)
{
    r->cleared = mode_masks[mode];
    if (!trial(&r->draw, rows, false, r->cleared))
        return false;
    const unsigned above = ((Y_A - 1) * WIDTH + X + 8) * 2;
    const unsigned below = ((Y_B + rows) * WIDTH + X + 8) * 2;
    r->guards[0] = *ram(COLOR + above);
    r->guards[1] = *ram(COLOR + below);
    r->guards[2] = *ram(DEPTH + above);
    r->guards[3] = *ram(DEPTH + below);
    if (r->guards[0] != clear_color || r->guards[1] != clear_color ||
        r->guards[2] != clear_depth || r->guards[3] != clear_depth)
        r->draw.failed |= BAD_GUARDS;
    return true;
}

static struct mode_delta mode_delta(const struct opaque_trial *a, const struct opaque_trial *b)
{
    return (struct mode_delta){
        (int32_t)a->current_at_end.lo - (int32_t)b->current_at_end.hi,
        (int32_t)a->current_at_end.hi - (int32_t)b->current_at_end.lo,
        (int32_t)a->raw_dp.lo - (int32_t)b->raw_dp.hi,
        (int32_t)a->raw_dp.hi - (int32_t)b->raw_dp.lo,
    };
}

static uint32_t mode_timing_failures(void)
{
    /* Allow the measured console spread for each signed pair independently.
       The index order is height, Z enabled/disabled, then CURRENT and DP. */
    static const struct mode_delta limits[GEOMETRIES][2] = {
        {{10800, 11800, 11150, 12250}, {8800, 9800, 9000, 10100}},
        {{40700, 42300, 42000, 43700}, {36500, 38100, 37700, 39200}},
    };
    uint32_t failed = 0;
    for (unsigned visit = 0; visit < MODE_VISITS; ++visit)
        for (unsigned h = 0; h < GEOMETRIES; ++h)
            for (unsigned no_z = 0; no_z < 2; ++no_z) {
                const unsigned read = no_z ? NO_DEPTH : ALL_ENABLED;
                const unsigned off = no_z ? NEITHER : NO_READ;
                const struct mode_delta d = mode_delta(&opaque_modes[mode_index(visit, h, read)].draw,
                                                       &opaque_modes[mode_index(visit, h, off)].draw);
                const struct mode_delta band = limits[h][no_z];
                const unsigned bit = 8 + 4 * h + 2 * no_z;
                if (d.current_lo < band.current_lo || d.current_hi > band.current_hi)
                    failed |= 1u << bit;
                if (d.dp_lo < band.dp_lo || d.dp_hi > band.dp_hi)
                    failed |= 1u << (bit + 1);
            }
    return failed;
}

__attribute__((cold)) void accu_rdp_opaque_mode(struct accu_result *result)
{
    if (!opaque_modes)
        opaque_modes = malloc(MODE_TRIALS * sizeof *opaque_modes);
    if (!opaque_modes) {
        accu_skip(result, 2);
        return;
    }
    memset(opaque_modes, 0, MODE_TRIALS * sizeof *opaque_modes);
    if (!prepare_opaque(result))
        return;

    uint32_t failure = 0;
    for (unsigned i = 0; i < MODE_TRIALS; ++i) {
        const unsigned arm = i < MODE_TRIALS / 2 ? i : MODE_TRIALS - 1 - i;
        struct mode_trial *r = &opaque_modes[i];
        const bool complete = mode_trial(r, arm < MODES ? 4 : 16, arm % MODES);
        failure |= r->draw.failed;
        if (!complete)
            break;
    }
    data_cache_hit_writeback(opaque_modes, MODE_TRIALS * sizeof *opaque_modes);
    data_cache_hit_writeback(&opaque_modes, sizeof opaque_modes);
    if (!failure)
        failure = mode_timing_failures();
    accu_exact(result, failure, 0);
}

static void emit_modes(struct text_chunk *chunk, rdp_text_line emit)
{
    if (!opaque_modes)
        return;
    const unsigned id = RDP_OPAQUE_MODE_ID;
    for (unsigned i = 0; i < MODE_TRIALS; ++i) {
        const struct mode_trial *r = &opaque_modes[i];
        if (!r->draw.rows)
            break;
        emit_trial(id, i, r->cleared, &r->draw, chunk, emit);
        emit(chunk, "ACCU64/1 RDPMODEGUARD %u %u %08x %08x %08x %08x %08x\n",
             id, i, OPAQUE_MODE & ~r->cleared, r->guards[0], r->guards[1], r->guards[2], r->guards[3]);
    }

    static const unsigned pairs[][2] = {
        {ALL_ENABLED, NO_READ}, {NO_DEPTH, NEITHER},
        {ALL_ENABLED, NO_DEPTH}, {NO_READ, NEITHER},
    };
    for (unsigned visit = 0; visit < MODE_VISITS; ++visit)
        for (unsigned h = 0; h < GEOMETRIES; ++h)
            for (unsigned pair = 0; pair < sizeof pairs / sizeof *pairs; ++pair) {
                const struct opaque_trial *a = &opaque_modes[mode_index(visit, h, pairs[pair][0])].draw;
                const struct opaque_trial *b = &opaque_modes[mode_index(visit, h, pairs[pair][1])].draw;
                if (!a->current_at_end.hi || !b->current_at_end.hi || !(a->mi & b->mi & MI_DP))
                    continue;
                const struct mode_delta d = mode_delta(a, b);
                emit(chunk, "ACCU64/1 RDPMODEDELTA %u %u %u %u %d %d %d %d\n", id, visit,
                     a->rows, pair, d.current_lo, d.current_hi, d.dp_lo, d.dp_hi);
            }
}
