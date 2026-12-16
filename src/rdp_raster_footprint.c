#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_raster_service.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>

#define FOOTPRINT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.raster_footprint")))
#define FOOTPRINT_CONST __attribute__((section(".rodata.accu64.after_scopes.final.3.raster_footprint")))

enum {
    VISITS = 2, WIDTH = 256, HEIGHT = 128, GUARDS = 16, SCAN_WORDS = 320 * 240 / 2,
    X = 16, Y = 9, GROUP_WORDS = 54, SHORT = 16, LONG = 240,
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE_MASK = 0x772,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DMA = 4, BAD_IRQ = 8, BAD_RENDER = 16, BAD_PAIR = 32,
    BAD_ORDER = 64, BAD_VISIBILITY = 128, BAD_PLACEMENT = 256, BAD_ACCEPTANCE = 512,
    BAD_FOOTPRINT = 1024, BAD_LENGTH = 2048,
    SCAN_OFFSET = 0x5e800, PRIMER_OFFSET = 0x3d000, COMMAND_OFFSET = 0x87800,
    SURFACE_BYTES = (WIDTH * HEIGHT + 2 * GUARDS) * 2,
    VISIBLE = 1 << 0, SPLIT = 1 << 1, REJECT = 1 << 2, INTERPENETRATING = 1 << 3,
    WIDE = 1 << 4, SUSTAINED = 1 << 5, HIGH_COLOR = 1 << 6,
};
static const unsigned counts[] FOOTPRINT_CONST = {SHORT, LONG};
static const struct footprint { uint32_t width, rows; } footprints[] FOOTPRINT_CONST = {
    {RASTER_NARROW_WIDTH, RASTER_NARROW_ROWS}, {RASTER_WIDE_WIDTH, RASTER_WIDE_ROWS},
};
#define SCAN ((uint32_t *)(accu_scratch + SCAN_OFFSET))
#define PRIMER ((uint32_t *)(accu_scratch + PRIMER_OFFSET))
#define COMMANDS ((uint32_t *)(accu_scratch + COMMAND_OFFSET))

static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const mi = (void *)0xa4300008, *const sp = (void *)0xa4040010;
static volatile const uint32_t *const ai = (void *)0xa4500000, *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline __attribute__((always_inline)) uint32_t raster_hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static FOOTPRINT_CODE uint32_t hash(const volatile uint32_t *data, unsigned words)
{
    return raster_hash(data, words);
}

static inline __attribute__((always_inline)) bool raster_devices_idle(void)
{
    return (*sp & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static FOOTPRINT_CODE bool quiet(void)
{
    return raster_devices_idle();
}

static inline __attribute__((always_inline)) bool raster_video(unsigned horizontal)
{
    const uint32_t mode[] = {
        VI_CONTROL, PhysicalAddr(SCAN), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, horizontal, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], horizontal, V_WINDOW);
}

static FOOTPRINT_CODE bool video(unsigned horizontal)
{
    return raster_video(horizontal);
}

struct count_window { int32_t lo, hi; };

static bool overlaps(struct count_window a, struct count_window b)
{
    return a.lo <= b.hi && b.lo <= a.hi;
}

enum {
    FOOTPRINT_MAGIC = 0x545a4631, /* TZF1 */
    FOOTPRINT_ARMS = 128, FOOTPRINT_DEPTH_CLEAR = 0, FOOTPRINT_RI = 0xa4700010,
    FOOTPRINT_COLOR = 0x580000, FOOTPRINT_DEPTH = 0x590800, FOOTPRINT_REGION = 0x200000,
    FOOTPRINT_TEXELS = 0x57f000, FOOTPRINT_LIVE_OFFSET = 0x12000,
    FOOTPRINT_FILL_COMMANDS = 24,
};
static const uint32_t footprint_modes[] FOOTPRINT_CONST = {0x00552078, 0x00442478};

struct footprint_result {
    uint32_t sequence, visit, arm, errors, color, depth, mode, clear;
    uint32_t width, rows, groups, h_start, command_hash, prefix_hash, texture_hash;
    uint32_t ri_before, ri_after;
    struct footprint_sample sample;
    uint32_t final_start, final_end, final_current, status, mi_after_ack, sp, ai_len, ai_status, pi, si;
    uint32_t final_beam, vi_control, vi_origin, final_h_start, final_v_start;
    uint32_t color_hash, depth_hash, color_touched, depth_touched, color_pixel, depth_pixel, guards;
};

struct footprint_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct footprint_result runs[VISITS][FOOTPRINT_ARMS];
};

#define footprint_report (*(struct footprint_packet *)ACCU_SCRATCH(probe_packet))
#define footprint_live (*(struct footprint_sample *)(ACCU_SCRATCH(probe_packet) + FOOTPRINT_LIVE_OFFSET))

_Static_assert(sizeof(struct footprint_result) == 264 && offsetof(struct footprint_packet, runs) == 60 &&
               sizeof(struct footprint_sample) == FOOTPRINT_SAMPLE_BYTES &&
               offsetof(struct footprint_sample, cuts[1]) == FOOTPRINT_CUT2 &&
               sizeof footprint_report <= FOOTPRINT_LIVE_OFFSET &&
               FOOTPRINT_LIVE_OFFSET + sizeof footprint_live <= ACCU_probe_packet_BYTES,
               "TZF1 packet and assembly sample layout");
_Static_assert(ACCU_raster_footprint_code_OFFSET + ACCU_raster_footprint_code_BYTES <= PRIMER_OFFSET &&
               PRIMER_OFFSET + FOOTPRINT_FILL_COMMANDS * 8 <= SCAN_OFFSET &&
               SCAN_OFFSET + SCAN_WORDS * 4 <= COMMAND_OFFSET &&
               COMMAND_OFFSET + (LONG * GROUP_WORDS + 2) * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "TZF1 uses disjoint sampler, primer and scan buffers");
_Static_assert(ACCU_EXPANSION_FIXTURE_BASE <= FOOTPRINT_TEXELS &&
               FOOTPRINT_TEXELS + 16 <= FOOTPRINT_COLOR && FOOTPRINT_COLOR + SURFACE_BYTES <= FOOTPRINT_DEPTH &&
               FOOTPRINT_DEPTH + SURFACE_BYTES < FOOTPRINT_COLOR + FOOTPRINT_REGION &&
               FOOTPRINT_DEPTH + FOOTPRINT_REGION + SURFACE_BYTES <= 0x7e0000,
               "Both reciprocal color and depth planes lie inside reserved Expansion Pak RAM");

static uint16_t *footprint_surface(uint32_t address)
{
    return (uint16_t *)(uintptr_t)(0x80000000u | (address - 2 * GUARDS));
}

static FOOTPRINT_CODE bool footprint_prime(const struct footprint_result *r)
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t fill = r->clear * 0x10001u;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), r->depth,
        0xf7000000, fill, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), r->color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, r->depth, 0xef882c3f, r->mode,
        0xfd100007, FOOTPRINT_TEXELS, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= FOOTPRINT_FILL_COMMANDS * 8, "TZF1 primer size");
    uint16_t *const color = footprint_surface(r->color), *const depth = footprint_surface(r->depth);
    data_cache_hit_writeback_invalidate(color, SURFACE_BYTES);
    data_cache_hit_writeback_invalidate(depth, SURFACE_BYTES);
    volatile uint16_t *const c = UncachedAddr(color), *const z = UncachedAddr(depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        c[i] = c[tail] = z[i] = z[tail] = GUARD;
    }
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof commands &&
           !(dp[3] & DPC_IDLE_MASK) && c[GUARDS] == BG && z[GUARDS] == r->clear;
}

static FOOTPRINT_CODE void footprint_stage(struct footprint_result *r)
{
    const unsigned bottom = (Y + r->rows) * 4;
    const unsigned right = (X + r->width) << 16;
    for (unsigned i = 0; i < r->groups; ++i) {
        /* Match RSV1's rectangle edges and group size. The 0F texture coefficients
           use S=T=0 and fixed W, as in the independent Z-mode fixture. */
        uint32_t group[GROUP_WORDS] = {
            [0] = 0xe7000000,
            [2] = 0x0f800000 | bottom, [3] = (bottom << 16) | (Y << 2),
            [4] = right, [6] = X << 16, [8] = right,
            [10] = 0x00f00000, [11] = 0x000000ff,
            [27] = 0x40000000,
        };
        group[42] = (0x5900 - i * 0x40) << 16;
        memcpy(COMMANDS + i * GROUP_WORDS, group, sizeof group);
    }
    COMMANDS[r->groups * GROUP_WORDS] = 0xe9000000;
    COMMANDS[r->groups * GROUP_WORDS + 1] = 0;
    const unsigned words = r->groups * GROUP_WORDS + 2;
    data_cache_hit_writeback(COMMANDS, words * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = r->sample.endpoints.start + words * 4;
    r->command_hash = hash(UncachedAddr(COMMANDS), words);
    r->prefix_hash = hash(UncachedAddr(COMMANDS), SHORT * GROUP_WORDS);
    fence();
}

static FOOTPRINT_CODE void footprint_render(struct footprint_result *r)
{
    const volatile uint16_t *const c = UncachedAddr(footprint_surface(r->color));
    const volatile uint16_t *const z = UncachedAddr(footprint_surface(r->depth));
    const unsigned middle = GUARDS + (Y + r->rows / 2) * WIDTH + X + r->width / 2;
    r->color_pixel = c[middle];
    r->depth_pixel = z[middle];
    r->color_hash = hash((const volatile uint32_t *)c, SURFACE_BYTES / 4);
    r->depth_hash = hash((const volatile uint32_t *)z, SURFACE_BYTES / 4);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += c[i] != GUARD || c[tail] != GUARD || z[i] != GUARD || z[tail] != GUARD;
    }
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned offset = GUARDS + y * WIDTH + x;
            const bool color = c[offset] != BG, depth = z[offset] != r->clear;
            r->color_touched += color;
            r->depth_touched += depth;
            if (!(color || depth))
                continue;
            if (x < X || x >= X + r->width || y < Y || y >= Y + r->rows ||
                z[offset] != r->depth_pixel)
                ++r->guards;
        }
    const unsigned touched = r->clear == FAR_Z ? r->rows * r->width : 0;
    if (r->guards || r->color_touched != touched || r->depth_touched != touched)
        r->errors |= BAD_RENDER;
}

static FOOTPRINT_CODE void footprint_measure(struct footprint_result *r)
{
    if (!quiet() || !video(r->h_start) || !footprint_prime(r)) {
        r->errors |= BAD_SETUP;
        return;
    }
    footprint_stage(r);
    volatile const uint32_t *const ri = (void *)FOOTPRINT_RI;
    r->ri_before = *ri;
    footprint_live = r->sample;
    ((void (*)(struct footprint_sample *))(uintptr_t)RASTER_CODE)(&footprint_live);
    r->sample = footprint_live;
    struct raster_sample *const s = &r->sample.endpoints;
    if (s->cursor_hi && !s->cursor_lo)
        s->cursor_lo = s->offer_lo;
    if (s->irq_hi && !s->irq_lo)
        s->irq_lo = s->offer_lo;
    r->ri_after = *ri;

    r->final_start = dp[0];
    r->final_end = dp[1];
    r->final_current = dp[2];
    r->status = dp[3];
    *mi_mode = 0x800;
    fence();
    r->mi_after_ack = *mi;
    r->sp = *sp;
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi = *pi;
    r->si = *si;
    r->final_beam = vi[4];
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->final_h_start = vi[9];
    r->final_v_start = vi[10];
    r->texture_hash = hash((const uint32_t *)(0xa0000000u | FOOTPRINT_TEXELS), 4);

    if ((s->previous & 0x3fe) != RASTER_PHASE - 2 || (s->line & 0x3fe) != RASTER_PHASE ||
        (s->beam & 0x3fe) != RASTER_PHASE || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || s->polls < FOOTPRINT_CUT_2_POLL ||
        r->vi_control != VI_CONTROL || r->vi_origin != footprint_report.scan ||
        r->final_h_start != r->h_start || r->final_v_start != V_WINDOW ||
        !(r->ri_before & r->ri_after & 0x20000))
        r->errors |= BAD_PHASE;
    for (unsigned i = 0; i < 2; ++i) {
        const struct footprint_cut *const cut = &r->sample.cuts[i];
        const unsigned age = (i ? FOOTPRINT_CUT_2_POLL : FOOTPRINT_CUT_1_POLL) * RASTER_STEP;
        if (cut->lo - s->offer_hi < age || cut->lo - s->offer_hi >= age + 64 ||
            cut->hi - cut->lo >= RASTER_STEP || cut->mi_hi - cut->hi >= RASTER_STEP)
            r->errors |= BAD_PHASE;
        if (cut->current < s->start || cut->current > s->end || cut->current & 7 ||
            (i && cut->current < r->sample.cuts[i - 1].current))
            r->errors |= BAD_DMA;
    }
    if (!s->cursor_hi || s->cursor_hi - s->offer_hi >= FOOTPRINT_LIMIT || s->current != s->end ||
        r->final_start != s->start || r->final_end != s->end || r->final_current != s->end ||
        (r->status & DPC_IDLE_MASK) || !quiet())
        r->errors |= BAD_DMA;
    if (!s->irq_hi || !(s->mi & MI_DP) || r->mi_after_ack & MI_DP ||
        s->irq_hi - s->offer_hi >= FOOTPRINT_LIMIT)
        r->errors |= BAD_IRQ;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        footprint_render(r);
}

static FOOTPRINT_CODE void footprint_compare(void)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned a = 0; a < FOOTPRINT_ARMS; ++a) {
            struct footprint_result *const r = &footprint_report.runs[v][a];
            const struct footprint_result *const command = &footprint_report.runs[0][a & (WIDE | SUSTAINED)];
            const struct footprint_result *const witness = &footprint_report.runs[0][a & (WIDE | SUSTAINED | REJECT | INTERPENETRATING)];
            const struct raster_sample *const s = &r->sample.endpoints, *const w = &witness->sample.endpoints;
            const struct count_window opening = {s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
            const struct count_window paired = {w->offer_lo - w->edge_hi, w->offer_hi - w->edge_lo};
            if (r->command_hash != command->command_hash || r->prefix_hash != command->prefix_hash ||
                r->prefix_hash != footprint_report.runs[0][a & WIDE].prefix_hash ||
                r->color_hash != witness->color_hash || r->depth_hash != witness->depth_hash ||
                r->texture_hash != witness->texture_hash || !overlaps(opening, paired))
                r->errors |= BAD_PAIR;
            if ((a & SUSTAINED) && r->clear == FAR_Z &&
                r->depth_pixel >= footprint_report.runs[v][a ^ SUSTAINED].depth_pixel)
                r->errors |= BAD_RENDER;
            footprint_report.errors |= r->errors;
        }
}

static struct count_window from_offer(const struct raster_sample *s, uint32_t lo, uint32_t hi)
{
    const int32_t earliest = (int32_t)(lo - s->offer_hi);
    return (struct count_window){earliest > 0 ? earliest : 0, (int32_t)(hi - s->offer_lo)};
}

static FOOTPRINT_CODE bool footprint_slower(const struct footprint_result *slow, const struct footprint_result *fast)
{
    const struct raster_sample *const s = &slow->sample.endpoints, *const f = &fast->sample.endpoints;
    const struct count_window rs = {s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
    const struct count_window rf = {f->offer_lo - f->edge_hi, f->offer_hi - f->edge_lo};
    return overlaps(rs, rf) &&
           accu_timing_at_least(
               from_offer(s, s->cursor_lo, s->cursor_hi).lo - from_offer(f, f->cursor_lo, f->cursor_hi).hi, 1) &&
           accu_timing_at_least(from_offer(s, s->irq_lo, s->irq_hi).lo - from_offer(f, f->irq_lo, f->irq_hi).hi, 1);
}

static FOOTPRINT_CODE void footprint_score_timing(void)
{
    /* Each comparison fixes the other six axes and uses the measured launch
       brackets. The initial console scout resolved every direction. */
    static const struct direction { uint32_t axis, slower, failure; } directions[] FOOTPRINT_CONST = {
        {VISIBLE, VISIBLE, BAD_VISIBILITY},
        {SPLIT, 0, BAD_PLACEMENT},
        {REJECT, 0, BAD_ACCEPTANCE},
        {WIDE, WIDE, BAD_FOOTPRINT},
        {SUSTAINED, SUSTAINED, BAD_LENGTH},
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned a = 0; a < FOOTPRINT_ARMS; ++a) {
            struct footprint_result *const r = &footprint_report.runs[v][a];
            const struct raster_sample *const s = &r->sample.endpoints;
            if ((int32_t)(s->irq_lo - s->cursor_hi) <= 0)
                r->errors |= BAD_ORDER;
            for (unsigned i = 0; i < sizeof directions / sizeof *directions; ++i) {
                const struct direction *const d = &directions[i];
                if ((a & d->axis) != d->slower)
                    continue;
                if (!footprint_slower(r, &footprint_report.runs[v][a ^ d->axis]))
                    r->errors |= d->failure;
            }
            footprint_report.errors |= r->errors;
        }
}

static FOOTPRINT_CODE void raster_footprint(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&footprint_report, 0, sizeof footprint_report);
    footprint_report.magic = FOOTPRINT_MAGIC;
    footprint_report.version = 1;
    footprint_report.count = FOOTPRINT_ARMS * VISITS;
    footprint_report.stride = sizeof(struct footprint_result);
    footprint_report.command = PhysicalAddr(COMMANDS);
    footprint_report.scan = PhysicalAddr(SCAN);
    footprint_report.texture = FOOTPRINT_TEXELS;
    footprint_report.sampler = RASTER_CODE;
    footprint_report.phase = RASTER_PHASE;
    footprint_report.age = RASTER_AGE;
    footprint_report.step = RASTER_STEP;
    footprint_report.cut1 = FOOTPRINT_CUT_1_POLL * RASTER_STEP;
    footprint_report.cut2 = FOOTPRINT_CUT_2_POLL * RASTER_STEP;

    const uint32_t tile[] = {0xc63f2953, 0xf0595617, 0x0c7f7ba9, 0xe1b1855d};
    uint32_t *const texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    memcpy(texture, tile, sizeof tile);
    data_cache_hit_writeback(texture, sizeof tile);
    data_cache_hit_writeback_invalidate(SCAN, SCAN_WORDS * 4);
    volatile uint32_t *const scan = UncachedAddr(SCAN);
    for (unsigned i = 0; i < SCAN_WORDS; ++i)
        scan[i] = (i / 160 & 16) ? 0x6329294bu : 0x20d93defu;
    accu_install_code(ACCU_SCRATCH(raster_footprint_code), accu_raster_footprint_poll, FOOTPRINT_CODE_BYTES);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < FOOTPRINT_ARMS; ++i) {
            const unsigned a = v ? FOOTPRINT_ARMS - 1 - i : i;
            struct footprint_result *const r = &footprint_report.runs[v][a];
            const unsigned color = !!(a & HIGH_COLOR);
            const unsigned depth = color ^ !!(a & SPLIT);
            const struct footprint *const f = &footprints[!!(a & WIDE)];
            *r = (struct footprint_result){
                .sequence = v * FOOTPRINT_ARMS + i + 1, .visit = v, .arm = a,
                .color = FOOTPRINT_COLOR + color * FOOTPRINT_REGION + 2 * GUARDS,
                .depth = FOOTPRINT_DEPTH + depth * FOOTPRINT_REGION + 2 * GUARDS,
                .mode = footprint_modes[!!(a & INTERPENETRATING)], .clear = a & REJECT ? FOOTPRINT_DEPTH_CLEAR : FAR_Z,
                .width = f->width, .rows = f->rows, .groups = counts[!!(a & SUSTAINED)],
                .h_start = a & VISIBLE ? H_OPEN : 0,
            };
            footprint_measure(r);
            footprint_report.errors |= r->errors;
            ++footprint_report.completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    footprint_compare();
    if (!footprint_report.errors)
        footprint_score_timing();
finished:
    data_cache_hit_writeback(&footprint_report, sizeof footprint_report);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, &footprint_report, sizeof footprint_report);
    accu_exact_scored(result, footprint_report.errors,
                      BAD_VISIBILITY | BAD_PLACEMENT | BAD_ACCEPTANCE | BAD_FOOTPRINT | BAD_LENGTH);
}

#include "rdp_raster_narrow.inc"
#include "rdp_raster_edge.inc"

extern void accu_rdp_publication_select(struct accu_result *);

#include "rdp_raster_edge_coverage.inc"
#include "rdp_raster_edge_alignment.inc"
#include "rdp_raster_right_edge.inc"
#include "rdp_raster_edge_height.inc"
#include "rdp_mapped_texture_composition.inc"
#include "rdp_mapped_texture_scanout.inc"
#include "rdp_mapped_texture_empty.inc"
#include "rdp_loadblock_clock.inc"
#include "rdp_loadblock_live_beam.inc"
#include "rdp_loadblock_intake.inc"
#include "rdp_cpu_coverage_restore.inc"
#include "rdp_no_z_contention.inc"
#include "rdp_narrow_mixed_z.inc"
#include "rdp_cache_pressure.inc"
#include "rdp_triangle_pipeline.inc"
#include "rdp_isolated_fill.inc"
#include "rdp_mixed_refills.inc"
#include "rdp_terminal_burst.inc"
#include "rdp_short_depth.inc"
#include "rdp_dense_fill.inc"
#include "rdp_depth_width.inc"
#include "rdp_horizontal_refill.inc"
#include "rdp_populated_tile_pairs.inc"
#include "rdp_no_z_credit.inc"
#include "rdp_no_z_tall_credit.inc"
#include "rdp_no_z_horizontal_credit.inc"
#include "rdp_loadblock_page_offsets.inc"
#include "rdp_loadblock_recurrence.inc"
#include "rdp_sustained_rsp.inc"
#include "rsp_descriptor_contention.inc"
#include "rsp_write_drain.inc"
#include "sp_parcel_refill.inc"
#include "rdp_no_z_freeze.inc"
#include "rdp_span_buffer_coherency.inc"
#include "rdp_fixed_span_length.inc"
#include "rdp_mixed_tile_pairs.inc"
#include "rdp_sp_cpu_pressure.inc"
#include "sp_row_width.inc"
#include "sp_visible_write_phase.inc"
#include "rsp_write_full_local.inc"
#include "rsp_write_third_offer.inc"
#include "sp_instruction_miss.inc"
#include "sp_row_edge.inc"
#include "rsp_write_third_address.inc"

FOOTPRINT_CODE void accu_rdp_publication_dispatch(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile == ACCU_RDP_PUBLICATION_FOOTPRINT)
        raster_footprint(result);
    else if (profile == ACCU_RDP_PUBLICATION_NARROW)
        raster_narrow(result);
    else if (profile == ACCU_RDP_PUBLICATION_EDGE)
        raster_edge(result);
    else if (profile == ACCU_RDP_PUBLICATION_EDGE_ALIGNMENT)
        raster_edge_alignment(result);
    else if (profile == ACCU_RDP_PUBLICATION_RIGHT_EDGE)
        raster_right_edge(result);
    else if (profile == ACCU_RDP_PUBLICATION_EDGE_HEIGHT)
        raster_edge_height(result);
    else if (profile == ACCU_RDP_PUBLICATION_TEXTURE_COMPOSITION)
        raster_texture_composition(result);
    else if (profile == ACCU_RDP_PUBLICATION_TEXTURE_SCANOUT)
        raster_texture_scanout(result);
    else if (profile == ACCU_RDP_PUBLICATION_TEXTURE_EMPTY)
        raster_texture_empty(result);
    else if (profile == ACCU_RDP_PUBLICATION_LOADBLOCK_CLOCK)
        raster_loadblock_clock(result);
    else if (profile == ACCU_RDP_PUBLICATION_LOADBLOCK_LIVE_BEAM)
        raster_loadblock_live_beam(result);
    else if (profile == ACCU_RDP_PUBLICATION_LOADBLOCK_INTAKE)
        raster_loadblock_intake(result, false);
    else if (profile == ACCU_RDP_PUBLICATION_IA16_INTAKE)
        raster_loadblock_intake(result, true);
    else if (profile == ACCU_RDP_PUBLICATION_NO_Z_CONTENTION || profile == ACCU_RDP_PUBLICATION_NO_Z_PAGES)
        raster_no_z_contention(result, profile == ACCU_RDP_PUBLICATION_NO_Z_PAGES);
    else if (profile == ACCU_RDP_PUBLICATION_NO_Z_WIDTH)
        raster_no_z_width(result);
    else if (profile == ACCU_RDP_PUBLICATION_CPU_COVERAGE_RESTORE)
        raster_cpu_coverage_restore(result);
    else if (profile == ACCU_RDP_PUBLICATION_MIXED_Z)
        raster_mixed_z(result);
    else if (profile == ACCU_RDP_PUBLICATION_CACHE_PRESSURE)
        raster_cache_pressure(result);
    else if (profile == ACCU_RDP_PUBLICATION_TRIANGLE_PIPELINE)
        raster_triangle_pipeline(result);
    else if (profile == ACCU_RDP_PUBLICATION_ISOLATED_FILL)
        raster_isolated_fill(result);
    else if (profile == ACCU_RDP_PUBLICATION_TERMINAL_BURST)
        raster_terminal_burst(result);
    else if (profile == ACCU_RDP_PUBLICATION_SHORT_DEPTH)
        raster_short_depth(result);
    else if (profile == ACCU_RDP_PUBLICATION_DENSE_FILL)
        raster_dense_fill(result);
    else if (profile == ACCU_RDP_PUBLICATION_DEPTH_WIDTH)
        raster_depth_width(result);
    else if (profile == ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL || profile == ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW ||
             profile == ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX)
        raster_horizontal_refill(result, profile);
    else if (profile == ACCU_RDP_PUBLICATION_POPULATED_TILE_PAIRS)
        raster_populated_tile_pairs(result);
    else if (profile == ACCU_RDP_PUBLICATION_LOADBLOCK_PAGE_OFFSETS)
        raster_loadblock_page_offsets(result);
    else if (profile == ACCU_RDP_PUBLICATION_LOADBLOCK_RECURRENCE)
        raster_loadblock_recurrence(result, false);
    else if (profile == ACCU_RDP_PUBLICATION_LOADSYNC_SERVICE)
        raster_loadblock_recurrence(result, true);
    else if (profile == ACCU_RDP_PUBLICATION_SUSTAINED_RSP)
        raster_sustained_rsp(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_DESCRIPTORS)
        raster_sp_descriptors(result, false);
    else if (profile == ACCU_RDP_PUBLICATION_SP_WRITE_DRAIN)
        raster_sp_descriptors(result, true);
    else if (profile == ACCU_RDP_PUBLICATION_SP_VISIBLE_WRITE_PHASE)
        raster_sp_visible_write_phase(result);
    else if (profile == ACCU_RDP_PUBLICATION_NO_Z_CREDIT)
        raster_no_z_credit(result);
    else if (profile == ACCU_RDP_PUBLICATION_NO_Z_TALL_CREDIT)
        raster_no_z_tall_credit(result);
    else if (profile == ACCU_RDP_PUBLICATION_NO_Z_HORIZONTAL_CREDIT)
        raster_no_z_horizontal_credit(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_DRAIN_CURSOR)
        raster_sp_drain_cursor(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_PARCEL_REFILL)
        raster_sp_parcel_refill(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_PARCEL_HORIZONTAL)
        raster_sp_parcel_horizontal(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_WRITE_LOAD_WIDTH)
        raster_sp_write_load_width(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_PARCEL_LENGTH)
        raster_sp_parcel_length(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_WRITE_QUEUE_ADMISSION)
        raster_sp_write_queue_admission(result);
    else if (profile == ACCU_RDP_PUBLICATION_NO_Z_FREEZE)
        raster_no_z_freeze(result);
    else if (profile == ACCU_RDP_PUBLICATION_SPAN_BUFFER_COHERENCY)
        raster_span_buffer_coherency(result);
    else if (profile == ACCU_RDP_PUBLICATION_FIXED_SPAN_LENGTH)
        raster_fixed_span_length(result);
    else if (profile == ACCU_RDP_PUBLICATION_MIXED_TILE_PAIRS)
        raster_mixed_tile_pairs(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_CPU_PRESSURE)
        raster_sp_cpu_pressure(result);
    else if (profile == ACCU_RDP_PUBLICATION_SP_ROW_WIDTH || profile == ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER ||
             profile == ACCU_RDP_PUBLICATION_SP_CLEAN_REFILL_PREFIX ||
             profile == ACCU_RDP_PUBLICATION_SP_FIRST_REFILL_HANDOFF || profile == ACCU_RDP_PUBLICATION_SP_REFILL_REGION)
        raster_sp_row_width(result, profile);
    else if (profile == ACCU_RDP_PUBLICATION_SP_WRITE_FULL_LOCAL ||
             profile == ACCU_RDP_PUBLICATION_SP_OUTGOING_ADDRESS_ISSUE ||
             profile == ACCU_RDP_PUBLICATION_SP_WRITE_LAST_GROUP ||
             profile == ACCU_RDP_PUBLICATION_SP_WRITE_ISSUE_APERTURE ||
             profile == ACCU_RDP_PUBLICATION_SP_WRITE_SUCCESSOR_LENGTH)
        raster_sp_write_full_local(result, profile);
    else if (profile == ACCU_RDP_PUBLICATION_SP_WRITE_THIRD_OFFER || profile == ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR ||
             profile == ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END || profile == ACCU_RDP_PUBLICATION_SP_SECOND_ADDRESS_PHASE)
        raster_sp_write_third_offer(result, profile);
    else if (profile == ACCU_RDP_PUBLICATION_SP_INSTRUCTION_MISS || profile == ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE)
        raster_sp_instruction_miss(result, profile == ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE);
    else if (profile == ACCU_RDP_PUBLICATION_UNCACHED_PRIOR_ROW || profile == ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES)
        raster_uncached_prior_row(result, profile == ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES);
    else if (profile == ACCU_RDP_PUBLICATION_SP_LINE_EDGE || profile == ACCU_RDP_PUBLICATION_SP_LOCAL_TAP ||
             profile == ACCU_RDP_PUBLICATION_SP_TAP_EDGES || profile == ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE)
        raster_sp_row_edge(result, profile);
    else if (profile == ACCU_RDP_PUBLICATION_SP_THIRD_ADDRESS)
        raster_sp_write_third_address(result);
    else
        edge_coverage_dispatch(result);
}
