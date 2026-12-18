#include "rdp_test.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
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
   observational. See Repeated opaque triangles in
   docs/qualification/rdp-raster.md. */
static const struct opaque_span current_limits[] = {{71500, 74500}, {189500, 194500}};
static const struct opaque_span dp_limits[] = {{73000, 75900}, {194500, 200000}};
#define accu_opaque_workspace ACCU_SCRATCH_ARRAY(opaque_workspace, uint8_t)
ACCU_SCRATCH_CHECK(opaque_workspace, (ACCU_OPAQUE_BYTES) * sizeof(uint8_t), ACCU_OPAQUE_ALIGN);
#define accu_opaque_low_workspace ACCU_SCRATCH_ARRAY(opaque_low_workspace, uint8_t)
ACCU_SCRATCH_CHECK(opaque_low_workspace, (ACCU_OPAQUE_BYTES) * sizeof(uint8_t), ACCU_OPAQUE_ALIGN);

enum {
    SHIFTED_WORKSPACE = ACCU_SCRATCH_BASE + ACCU_opaque_low_workspace_OFFSET +
                        ACCU_OPAQUE_DEVICE_BYTES,
};
_Static_assert((SHIFTED_WORKSPACE & 0x1fffffffu) >= ACCU_EXPANSION_FIXTURE_BASE &&
               (SHIFTED_WORKSPACE & 0x1fffffffu) + ARENA_BYTES <= 0x3f0000,
               "Shifted workspace must fit between the heap and base-RDRAM stack");
#define accu_opaque_shifted_workspace ((uint8_t *)(uintptr_t)SHIFTED_WORKSPACE)

enum { REGION_LIST, REGION_TEXTURE, REGION_COLOR, REGION_Z, REGIONS };
struct opaque_layout { uint8_t *region[REGIONS]; };
#define OPAQUE_LAYOUT(base) {{base + COMMANDS, base + TEXTURE, base + COLOR, base + DEPTH}}
static const struct opaque_layout upper = OPAQUE_LAYOUT(accu_opaque_workspace);
static const struct opaque_layout lower = OPAQUE_LAYOUT(accu_opaque_low_workspace);
static const struct opaque_layout original = OPAQUE_LAYOUT(accu_original_opaque);
static const struct opaque_layout cross = OPAQUE_LAYOUT(ACCU_SCRATCH(opaque_cross_workspace));
static const struct opaque_layout shifted = OPAQUE_LAYOUT(accu_opaque_shifted_workspace);
#undef OPAQUE_LAYOUT
_Static_assert(ARENA_BYTES == (int)ACCU_OPAQUE_BYTES, "Keep the timed workspace size in sync");
static struct opaque_trial *opaque_trace;
static volatile uint32_t *const ai = (void *)0xa4500000;

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0xffffffu;
}

static uint32_t list(const struct opaque_layout *layout, unsigned rows, bool interleave,
                     uint32_t cleared)
{
    volatile uint32_t *p = UncachedAddr(layout->region[REGION_LIST]);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
#define CMD(hi, lo) do { *p++ = (hi); *p++ = (lo); } while (0)
    /* Identical color and far-Z fills. At this stride, the four-row
       footprints each occupy one 2 KiB page, 16 pages apart. */
    CMD(0xe7000000, 0);
    CMD(0xed000000, (WIDTH * 4 << 12) | (HEIGHT * 4));
    CMD(0xef300000, 0);
    CMD(0xfe000000, bus(layout->region[REGION_Z]));
    CMD(0xff100000 | (WIDTH - 1), bus(layout->region[REGION_Z]));
    CMD(0xf7000000, clear_depth);
    CMD(0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    CMD(0xe7000000, 0);
    CMD(0xff100000 | (WIDTH - 1), bus(layout->region[REGION_COLOR]));
    CMD(0xf7000000, clear_color);
    CMD(0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    CMD(0xe7000000, 0);

    CMD(0xfd100007, bus(layout->region[REGION_TEXTURE]));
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
    return bus((const void *)p);
}

static uint32_t image_hash(const uint8_t *base, unsigned row, unsigned rows)
{
    const volatile uint32_t *p = UncachedAddr(base + row * WIDTH * 2);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < rows * WIDTH / 2; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static bool draw_matches(struct opaque_trial *r, const struct opaque_layout *layout, uint32_t cleared)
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
    r->color = image_hash(layout->region[REGION_COLOR], 0, HEIGHT);
    r->depth = image_hash(layout->region[REGION_Z], 0, HEIGHT);
    bool same = r->color == color && r->depth == depth;
    for (unsigned i = 0; i < 2; ++i) {
        r->footprint_color[i] = image_hash(layout->region[REGION_COLOR], y[i], r->rows);
        r->footprint_depth[i] = image_hash(layout->region[REGION_Z], y[i], r->rows);
        const unsigned top = (y[i] * WIDTH + X + 8) * 2;
        r->interior_color[i] = *(volatile uint32_t *)UncachedAddr(layout->region[REGION_COLOR] + top);
        r->interior_depth[i] = *(volatile uint32_t *)UncachedAddr(layout->region[REGION_Z] + top);
        same &= r->footprint_color[i] == footprint_color && r->footprint_depth[i] == footprint_depth &&
                r->interior_color[i] == 0x07c107c1 &&
                (z_enabled ? (r->interior_depth[i] & 0xfffcfffcu) == 0x10801080 :
                             r->interior_depth[i] == clear_depth);
    }
    return same;
}

static bool trial(struct opaque_trial *r, const struct opaque_layout *layout,
                  unsigned rows, bool interleave, uint32_t cleared)
{
    r->rows = rows;
    r->interleaved = interleave;
    const uint32_t base = bus(layout->region[REGION_LIST]), end = list(layout, rows, interleave, cleared);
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
    if (!draw_matches(r, layout, cleared))
        r->failed |= BAD_SURFACES;
    return true;
}

static void stop_opaque(void)
{
    if (dpc[DPC_STATUS] & (DPC_BUSY | 0x20)) {
        /* Stop test-owned command fetch on an incomplete run. */
        dpc[DPC_STATUS] = 0x20;
        dma_barrier();
    }
}

static void restore_opaque(void)
{
    stop_opaque();
    accu_rdp_restore();
}

static void restore_boundary_opaque(void)
{
    restore_opaque();
    accu_probe_restore_video();
}

static void prepare_workspace(uint8_t *workspace)
{
    data_cache_hit_writeback_invalidate(workspace, ARENA_BYTES);
    volatile uint32_t *const texture = UncachedAddr(workspace + TEXTURE);
    for (unsigned i = 0; i < 4; ++i)
        texture[i] = 0x07c107c1;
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
    prepare_workspace(accu_opaque_workspace);
    return true;
}

__attribute__((cold)) void accu_rdp_opaque_triangle(struct accu_result *result)
{
    static __typeof__(*opaque_trace) layout[TRIALS] ACCU_TRACE_LAYOUT;
    opaque_trace = accu_trace_work(&layout, sizeof layout);
    memset(opaque_trace, 0, TRIALS * sizeof *opaque_trace);
    if (!prepare_opaque(result))
        return;

    uint32_t failure = 0;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const unsigned arm = i < 4 ? i : (TRIALS - 1 - i);
        struct opaque_trial *r = &opaque_trace[i];
        const unsigned geometry = (arm & 2) != 0;
        const bool complete = trial(r, &upper, geometry ? 16 : 4, arm & 1, 0);
        if (complete) {
            if (!accu_timing_in_range(r->current_at_end.lo, current_limits[geometry].lo, current_limits[geometry].hi) ||
                !accu_timing_in_range(r->current_at_end.hi, current_limits[geometry].lo, current_limits[geometry].hi))
                r->failed |= BAD_CURRENT;
            if (!accu_timing_in_range(r->raw_dp.lo, dp_limits[geometry].lo, dp_limits[geometry].hi) ||
                !accu_timing_in_range(r->raw_dp.hi, dp_limits[geometry].lo, dp_limits[geometry].hi))
                r->failed |= BAD_IRQ_TIME;
        }
        failure |= r->failed << (arm & 2 ? 4 : 0);
        if (!complete)
            break;
    }
    data_cache_hit_writeback(opaque_trace, TRIALS * sizeof *opaque_trace);
    data_cache_hit_writeback(&opaque_trace, sizeof opaque_trace);
    accu_exact_scored(result, failure, BAD_CURRENT | BAD_IRQ_TIME | ((BAD_CURRENT | BAD_IRQ_TIME) << 4));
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
static void emit_placements(unsigned, struct text_chunk *, rdp_text_line);
static void emit_device_placements(struct text_chunk *, rdp_text_line);

__attribute__((cold)) void accu_rdp_opaque_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == RDP_OPAQUE_MODE_ID)
        emit_modes(chunk, emit);
    if (id == RDP_OPAQUE_PLACEMENT_ID || id == RDP_OPAQUE_CROSS_PLACEMENT_ID)
        emit_placements(id, chunk, emit);
    if (id == RDP_OPAQUE_DEVICE_PLACEMENT_ID)
        emit_device_placements(chunk, emit);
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

static bool mode_trial(struct mode_trial *r, const struct opaque_layout *layout,
                       unsigned rows, uint32_t cleared)
{
    r->cleared = cleared;
    if (!trial(&r->draw, layout, rows, false, cleared))
        return false;
    const unsigned above = ((Y_A - 1) * WIDTH + X + 8) * 2;
    const unsigned below = ((Y_B + rows) * WIDTH + X + 8) * 2;
    r->guards[0] = *(volatile uint32_t *)UncachedAddr(layout->region[REGION_COLOR] + above);
    r->guards[1] = *(volatile uint32_t *)UncachedAddr(layout->region[REGION_COLOR] + below);
    r->guards[2] = *(volatile uint32_t *)UncachedAddr(layout->region[REGION_Z] + above);
    r->guards[3] = *(volatile uint32_t *)UncachedAddr(layout->region[REGION_Z] + below);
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
                if ((!accu_timing_at_least(d.current_lo, band.current_lo) ||
                     !accu_timing_at_most(d.current_hi, band.current_hi)))
                    failed |= 1u << bit;
                if ((!accu_timing_at_least(d.dp_lo, band.dp_lo) || !accu_timing_at_most(d.dp_hi, band.dp_hi)))
                    failed |= 1u << (bit + 1);
            }
    return failed;
}

__attribute__((cold)) void accu_rdp_opaque_mode(struct accu_result *result)
{
    static __typeof__(*opaque_modes) layout[MODE_TRIALS] ACCU_TRACE_LAYOUT;
    opaque_modes = accu_trace_work(&layout, sizeof layout);
    memset(opaque_modes, 0, MODE_TRIALS * sizeof *opaque_modes);
    if (!prepare_opaque(result))
        return;

    uint32_t failure = 0;
    for (unsigned i = 0; i < MODE_TRIALS; ++i) {
        const unsigned arm = i < MODE_TRIALS / 2 ? i : MODE_TRIALS - 1 - i;
        struct mode_trial *r = &opaque_modes[i];
        const bool complete = mode_trial(r, &upper, arm < MODES ? 4 : 16, mode_masks[arm % MODES]);
        failure |= r->draw.failed;
        if (!complete)
            break;
    }
    data_cache_hit_writeback(opaque_modes, MODE_TRIALS * sizeof *opaque_modes);
    data_cache_hit_writeback(&opaque_modes, sizeof opaque_modes);
    if (!failure)
        failure = mode_timing_failures();
    accu_exact_scored(result, failure, UINT32_C(0xffffff00));
}

static void emit_guards(unsigned id, unsigned i, const struct mode_trial *r,
                        struct text_chunk *chunk, rdp_text_line emit)
{
    emit(chunk, "ACCU64/1 RDPMODEGUARD %u %u %08x %08x %08x %08x %08x\n",
         id, i, OPAQUE_MODE & ~r->cleared, r->guards[0], r->guards[1], r->guards[2], r->guards[3]);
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
        emit_guards(id, i, r, chunk, emit);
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

enum {
    MOVE_LIST = 1 << REGION_LIST, MOVE_TEXTURE = 1 << REGION_TEXTURE,
    MOVE_COLOR = 1 << REGION_COLOR, MOVE_Z = 1 << REGION_Z,
    MOVE_ALL = (1 << REGIONS) - 1, SHIFT_ALL = 1 << REGIONS, FULL_MODE_ARMS = 6,
};
struct placement_arm { unsigned moved, cleared, control; };
static const struct placement_arm placement_arms[] = {
    {0, 0, 0}, {MOVE_LIST, 0, 0}, {MOVE_TEXTURE, 0, 0},
    {MOVE_COLOR, 0, 0}, {MOVE_Z, 0, 0}, {MOVE_ALL, 0, 0},
    {0, IMAGE_READ, 6}, {MOVE_COLOR, IMAGE_READ, 6}, {MOVE_Z, IMAGE_READ, 6},
    {0, DEPTH_COMPARE_UPDATE, 9}, {MOVE_COLOR, DEPTH_COMPARE_UPDATE, 9}, {MOVE_Z, DEPTH_COMPARE_UPDATE, 9},
    {0, IMAGE_READ | DEPTH_COMPARE_UPDATE, 12},
    {MOVE_COLOR, IMAGE_READ | DEPTH_COMPARE_UPDATE, 12},
    {MOVE_Z, IMAGE_READ | DEPTH_COMPARE_UPDATE, 12},
};
enum {
    PLACEMENTS = sizeof placement_arms / sizeof *placement_arms,
    PLACEMENT_VISIT = GEOMETRIES * PLACEMENTS, PLACEMENT_TRIALS = 2 * PLACEMENT_VISIT,
};
struct placement_trial {
    struct mode_trial mode;
    uint32_t moved, address[REGIONS];
};
static struct placement_trial *placement_traces[2];

static unsigned placement_index(unsigned visit, unsigned geometry, unsigned arm)
{
    const unsigned i = geometry * PLACEMENTS + arm;
    return visit ? PLACEMENT_TRIALS - 1 - i : i;
}

static bool placement_trial(struct placement_trial *r, unsigned rows, unsigned moved, unsigned cleared,
                            const struct opaque_layout *base)
{
    struct opaque_layout layout;
    r->moved = moved;
    for (unsigned i = 0; i < REGIONS; ++i) {
        const struct opaque_layout *source = moved == SHIFT_ALL ? &shifted :
                                            (moved & (1u << i) ? &upper : base);
        layout.region[i] = source->region[i];
        r->address[i] = bus(layout.region[i]);
    }
    return mode_trial(&r->mode, &layout, rows, cleared);
}

/* A #1160 completion bracket can straddle a calibrated bound. Keep
   the first cut and repeat only the affected pair, in its original order. */
#define CROSS_LIST_CURRENT_MIN (-700)
#define CROSS_LIST_CURRENT_MAX (-50)
#define CROSS_LIST_DP_MIN (-650)
#define CROSS_LIST_DP_MAX (-50)

enum { CROSS_LIST_RETRY, CROSS_COLOR_RETRY, CROSS_RETRIES };
struct placement_retry {
    struct opaque_span current[2], dp[2];
    uint32_t failures;
    bool attempted;
};
static struct placement_retry cross_retry_layout[CROSS_RETRIES] ACCU_TRACE_LAYOUT;
static struct placement_retry *cross_retries;

__attribute__((noinline, section(".text.accu64.after_timing.opaque_list_retry")))
static uint32_t retry_cross_placement(unsigned retry, struct mode_delta band, unsigned bit)
{
    struct placement_trial pair[2] = {0};
    struct placement_retry *const trace = &cross_retries[retry];
    const bool color = retry == CROSS_COLOR_RETRY;
    trace->attempted = true;
    for (unsigned turn = 0; turn < 2; ++turn) {
        const unsigned arm = turn ^ color;
        const bool complete = placement_trial(&pair[arm], color ? 16 : 4,
                                              arm ? (color ? MOVE_COLOR : MOVE_LIST) : 0, 0, &cross);
        const struct opaque_trial *const draw = &pair[arm].mode.draw;
        trace->current[arm] = draw->current_at_end;
        trace->dp[arm] = draw->raw_dp;
        trace->failures |= draw->failed;
        if (!complete || draw->failed)
            return trace->failures;
    }
    const struct mode_delta d = mode_delta(&pair[1].mode.draw, &pair[0].mode.draw);
    if (!accu_timing_in_range(d.current_lo, band.current_lo, band.current_hi) ||
        !accu_timing_in_range(d.current_hi, band.current_lo, band.current_hi))
        trace->failures |= 1u << bit;
    if (!accu_timing_in_range(d.dp_lo, band.dp_lo, band.dp_hi) ||
        !accu_timing_in_range(d.dp_hi, band.dp_lo, band.dp_hi))
        trace->failures |= 1u << (bit + 1);
    return trace->failures;
}

static uint32_t placement_timing_failures(const struct placement_trial *placement_trace, bool crossing)
{
    /* The full-mode timing contrast depends on where the lower surfaces sit.
     * The additional image-read, Z and post-CURRENT controls are observations. */
    static const struct mode_delta limits[GEOMETRIES][FULL_MODE_ARMS - 1] = {
        {{-1150, -200, -1150, -250}, {-450, 450, -450, 450},
         {-6900, -5400, -6900, -5400}, {-6300, -4700, -6300, -4700},
         {4400, 6000, 4700, 6300}},
        {{-900, 150, -900, 150}, {-450, 450, -450, 450},
         {-19400, -17400, -19400, -17400}, {-19100, -17000, -19100, -17000},
         {16000, 17800, 17100, 19000}},
    };
    static const struct mode_delta cross_limits[GEOMETRIES][FULL_MODE_ARMS - 1] = {
        {{CROSS_LIST_CURRENT_MIN, CROSS_LIST_CURRENT_MAX, CROSS_LIST_DP_MIN, CROSS_LIST_DP_MAX},
         {-450, 450, -450, 450},
         {-1100, -275, -650, 25}, {-6300, -4700, -6300, -4700},
         {4400, 6000, 4700, 6300}},
        {{-650, 100, -650, 100}, {-450, 450, -450, 450},
         {-1800, -1000, -600, 125}, {-19100, -17000, -19100, -17000},
         {16000, 17800, 17100, 19000}},
    };
    uint32_t failed = 0;
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned h = 0; h < GEOMETRIES; ++h) {
            const struct opaque_trial *base = &placement_trace[placement_index(visit, h, 0)].mode.draw;
            for (unsigned arm = 1; arm < FULL_MODE_ARMS; ++arm) {
                const struct opaque_trial *moved = &placement_trace[placement_index(visit, h, arm)].mode.draw;
                const struct mode_delta d = mode_delta(moved, base);
                const struct mode_delta band = crossing ? cross_limits[h][arm - 1] : limits[h][arm - 1];
                const unsigned bit = 8 + 2 * (h * (FULL_MODE_ARMS - 1) + arm - 1);
                const bool current_in_band = d.current_lo >= band.current_lo && d.current_hi <= band.current_hi;
                const bool dp_in_band = d.dp_lo >= band.dp_lo && d.dp_hi <= band.dp_hi;
                const bool retry_list = crossing && !visit && !h && arm == 1 && dp_in_band &&
                                        d.current_lo >= band.current_lo && d.current_lo <= band.current_hi &&
                                        d.current_hi > band.current_hi;
                const bool retry_color = crossing && visit == 1 && h == 1 && arm == 3 && current_in_band &&
                                         d.dp_lo < band.dp_lo && d.dp_hi >= band.dp_lo && d.dp_hi <= band.dp_hi;
                if (retry_list || retry_color) {
                    failed |= retry_cross_placement(retry_color ? CROSS_COLOR_RETRY : CROSS_LIST_RETRY,
                                                    band, bit);
                    continue;
                }
                accu_timing_in_range(d.current_lo, band.current_lo, band.current_hi);
                accu_timing_in_range(d.current_hi, band.current_lo, band.current_hi);
                accu_timing_in_range(d.dp_lo, band.dp_lo, band.dp_hi);
                accu_timing_in_range(d.dp_hi, band.dp_lo, band.dp_hi);
                if (!current_in_band)
                    failed |= 1u << bit;
                if (!dp_in_band)
                    failed |= 1u << (bit + 1);
            }
        }
    return failed;
}

__attribute__((cold)) static void opaque_placement(struct accu_result *result, bool crossing)
{
    static struct placement_trial layout[2][PLACEMENT_TRIALS] ACCU_TRACE_LAYOUT;
    struct placement_trial *const placement_trace = accu_trace_work(layout[crossing], sizeof layout[0]);
    placement_traces[crossing] = placement_trace;
    memset(placement_trace, 0, PLACEMENT_TRIALS * sizeof *placement_trace);
    if (crossing) {
        cross_retries = accu_trace_work(cross_retry_layout, sizeof cross_retry_layout);
        memset(cross_retries, 0, sizeof cross_retry_layout);
    }
    if (!prepare_opaque(result))
        return;
    if (crossing) {
        accu_probe_save_video();
        accu_on_cleanup(restore_boundary_opaque);
        if (!accu_probe_quiet_ntsc_video()) {
            accu_exact(result, BAD_COMPLETION, 0);
            return;
        }
    }
    prepare_workspace(crossing ? ACCU_SCRATCH(opaque_cross_workspace) : accu_original_opaque);
    const struct opaque_layout *base = crossing ? &cross : &original;

    uint32_t failure = 0;
    for (unsigned i = 0; i < PLACEMENT_TRIALS; ++i) {
        const unsigned arm = i < PLACEMENT_VISIT ? i : PLACEMENT_TRIALS - 1 - i;
        struct placement_trial *r = &placement_trace[i];
        const struct placement_arm *config = &placement_arms[arm % PLACEMENTS];
        const bool complete = placement_trial(r, arm < PLACEMENTS ? 4 : 16, config->moved, config->cleared, base);
        failure |= r->mode.draw.failed;
        if (!complete)
            break;
    }
    data_cache_hit_writeback(placement_trace, PLACEMENT_TRIALS * sizeof *placement_trace);
    data_cache_hit_writeback(placement_traces, sizeof placement_traces);
    if (crossing)
        accu_timing_relative();
    if (!failure)
        failure = placement_timing_failures(placement_trace, crossing);
    if (crossing)
        data_cache_hit_writeback(cross_retries, sizeof cross_retries);
    accu_exact_scored(result, failure, UINT32_C(0xffffff00));
}

void accu_rdp_opaque_placement(struct accu_result *result)
{
    opaque_placement(result, false);
}

void accu_rdp_opaque_cross_placement(struct accu_result *result)
{
    opaque_placement(result, true);
}

static void emit_placement_trial(unsigned id, unsigned i, const struct placement_trial *r,
                                 struct text_chunk *chunk, rdp_text_line emit)
{
    emit_trial(id, i, r->mode.cleared, &r->mode.draw, chunk, emit);
    emit_guards(id, i, &r->mode, chunk, emit);
    emit(chunk, "ACCU64/1 RDPPLACE %u %u %u %06x %06x %06x %06x\n",
         id, i, r->moved, r->address[REGION_LIST], r->address[REGION_TEXTURE],
         r->address[REGION_COLOR], r->address[REGION_Z]);
}

static void emit_placement_delta(unsigned id, unsigned visit, const struct placement_trial *placement,
                                 const struct placement_trial *control, struct text_chunk *chunk,
                                 rdp_text_line emit)
{
    const struct opaque_trial *a = &placement->mode.draw, *b = &control->mode.draw;
    if (!a->current_at_end.hi || !b->current_at_end.hi || !(a->mi & b->mi & MI_DP))
        return;
    const struct mode_delta d = mode_delta(a, b);
    emit(chunk, "ACCU64/1 RDPPLACEDELTA %u %u %u %u %u %d %d %d %d %d %d\n",
         id, visit, a->rows, placement->moved, placement->mode.cleared, d.current_lo, d.current_hi,
         d.dp_lo, d.dp_hi, d.dp_lo - d.current_hi, d.dp_hi - d.current_lo);
}

static void emit_placements(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    const struct placement_trial *placement_trace = placement_traces[id == RDP_OPAQUE_CROSS_PLACEMENT_ID];
    if (!placement_trace)
        return;
    for (unsigned i = 0; i < PLACEMENT_TRIALS; ++i) {
        const struct placement_trial *r = &placement_trace[i];
        if (!r->mode.draw.rows)
            break;
        emit_placement_trial(id, i, r, chunk, emit);
    }
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned h = 0; h < GEOMETRIES; ++h)
            for (unsigned arm = 0; arm < PLACEMENTS; ++arm) {
                const struct placement_arm *config = &placement_arms[arm];
                if (!config->moved)
                    continue;
                const struct placement_trial *a = &placement_trace[placement_index(visit, h, arm)];
                const struct placement_trial *b = &placement_trace[placement_index(visit, h, config->control)];
                emit_placement_delta(id, visit, a, b, chunk, emit);
            }
    if (id == RDP_OPAQUE_CROSS_PLACEMENT_ID)
        for (unsigned retry = 0; retry < CROSS_RETRIES; ++retry) {
            const struct placement_retry *const r = &cross_retries[retry];
            if (!r->attempted)
                continue;
            const char *const type = retry == CROSS_COLOR_RETRY ? "RDPPLACERETRYCOLOR" : "RDPPLACERETRY";
            emit(chunk, "ACCU64/1 %s %u %x %u %u %u %u %u %u %u %u\n", type, id, r->failures,
                 r->current[0].lo, r->current[0].hi, r->dp[0].lo, r->dp[0].hi,
                 r->current[1].lo, r->current[1].hi, r->dp[1].lo, r->dp[1].hi);
        }
}

static const unsigned device_placements[] = {0, MOVE_COLOR | MOVE_Z, MOVE_ALL, SHIFT_ALL};
enum {
    DEVICE_PLACEMENTS = sizeof device_placements / sizeof *device_placements,
    DEVICE_VISIT = GEOMETRIES * MODES * DEVICE_PLACEMENTS,
    DEVICE_TRIALS = MODE_VISITS * DEVICE_VISIT,
};
static struct placement_trial *device_placement_trace;

__attribute__((cold)) void accu_rdp_opaque_device_placement(struct accu_result *result)
{
    static __typeof__(*device_placement_trace) layout[DEVICE_TRIALS] ACCU_TRACE_LAYOUT;
    device_placement_trace = accu_trace_work(&layout, sizeof layout);
    memset(device_placement_trace, 0, DEVICE_TRIALS * sizeof *device_placement_trace);
    if (!prepare_opaque(result))
        return;

    /* Test the same device-relative address on both base RDRAM devices. */
    prepare_workspace(accu_opaque_low_workspace);
    prepare_workspace(accu_opaque_shifted_workspace);

    uint32_t failure = 0;
    for (unsigned i = 0; i < DEVICE_TRIALS; ++i) {
        const unsigned arm = i < DEVICE_VISIT ? i : DEVICE_TRIALS - 1 - i;
        const unsigned rows = arm < MODES * DEVICE_PLACEMENTS ? 4 : 16;
        const unsigned cleared = mode_masks[arm / DEVICE_PLACEMENTS % MODES];
        const unsigned moved = device_placements[arm % DEVICE_PLACEMENTS];
        struct placement_trial *r = &device_placement_trace[i];
        const bool complete = placement_trial(r, rows, moved, cleared, &lower);
        failure |= r->mode.draw.failed;
        if (!complete)
            break;
    }
    data_cache_hit_writeback(device_placement_trace, DEVICE_TRIALS * sizeof *device_placement_trace);
    data_cache_hit_writeback(&device_placement_trace, sizeof device_placement_trace);
    accu_exact(result, failure, 0);
}

static void emit_device_placements(struct text_chunk *chunk, rdp_text_line emit)
{
    if (!device_placement_trace)
        return;
    const unsigned id = RDP_OPAQUE_DEVICE_PLACEMENT_ID;
    for (unsigned i = 0; i < DEVICE_TRIALS; ++i) {
        const struct placement_trial *r = &device_placement_trace[i];
        if (!r->mode.draw.rows)
            break;
        emit_placement_trial(id, i, r, chunk, emit);
    }
    for (unsigned visit = 0; visit < MODE_VISITS; ++visit)
        for (unsigned base = 0; base < DEVICE_VISIT; base += DEVICE_PLACEMENTS) {
            const unsigned control = visit ? DEVICE_TRIALS - 1 - base : base;
            for (unsigned arm = 1; arm < DEVICE_PLACEMENTS; ++arm) {
                const unsigned i = visit ? control - arm : control + arm;
                emit_placement_delta(id, visit, &device_placement_trace[i], &device_placement_trace[control],
                                     chunk, emit);
            }
        }
}
