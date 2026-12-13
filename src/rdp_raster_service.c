#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_raster_service.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>

#define RASTER_LATE __attribute__((section(".text.accu64.after_timing.raster_service")))
#define RASTER_CONST __attribute__((section(".rodata.accu64.after_timing.raster_service")))

enum {
    MAGIC = 0x52535631, VISITS = 2, FOOTPRINTS = 2, BURSTS = 2, WINDOWS = 2,
    WIDTH = 256, HEIGHT = 128, GUARDS = 16, SCAN_WORDS = 320 * 240 / 2,
    X = 16, Y = 9, GROUP_WORDS = 54, SHORT = 16, LONG = 240, MODE_LO = 0x00552078,
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE_MASK = 0x772,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016, VI_REGS = 14,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DMA = 4, BAD_IRQ = 8, BAD_RENDER = 16, BAD_PAIR = 32,
    BAD_CURSOR_TIME = 64, BAD_IRQ_TIME = 128, BAD_CURSOR_DELTA = 256, BAD_IRQ_DELTA = 512,
    BAD_ORDER = 1024,
    COLOR_OFFSET = 0x3d800, DEPTH_OFFSET = 0x4e000, SCAN_OFFSET = 0x5e800,
    PRIMER_OFFSET = 0x3d000, COMMAND_OFFSET = 0x87800, SAMPLE_OFFSET = 0x3000,
};
static const unsigned counts[BURSTS] RASTER_CONST = {SHORT, LONG};
static const struct footprint { uint32_t width, rows; } footprints[FOOTPRINTS] RASTER_CONST = {
    {RASTER_NARROW_WIDTH, RASTER_NARROW_ROWS}, {RASTER_WIDE_WIDTH, RASTER_WIDE_ROWS},
};

#define SCRATCH_AT(offset) (accu_scratch + (offset))
#define COLOR ((uint16_t *)SCRATCH_AT(COLOR_OFFSET))
#define DEPTH ((uint16_t *)SCRATCH_AT(DEPTH_OFFSET))
#define SCAN ((uint32_t *)SCRATCH_AT(SCAN_OFFSET))
#define PRIMER ((uint32_t *)SCRATCH_AT(PRIMER_OFFSET))
#define COMMANDS ((uint32_t *)SCRATCH_AT(COMMAND_OFFSET))
enum {
    SURFACE_BYTES = (WIDTH * HEIGHT + 2 * GUARDS) * 2,
    COMMAND_BYTES = (LONG * GROUP_WORDS + 2) * 4,
};

_Static_assert((RASTER_CODE - ACCU_SCRATCH_BASE) % 0x4000 == 0 && RASTER_CODE_BYTES % 32 == 0 &&
               RASTER_CODE - ACCU_SCRATCH_BASE + RASTER_CODE_BYTES < PRIMER_OFFSET &&
               PRIMER_OFFSET + 256 <= COLOR_OFFSET && COLOR_OFFSET + SURFACE_BYTES <= DEPTH_OFFSET &&
               DEPTH_OFFSET + SURFACE_BYTES <= SCAN_OFFSET && SCAN_OFFSET + SCAN_WORDS * 4 <= COMMAND_OFFSET &&
               COMMAND_OFFSET + COMMAND_BYTES <= ACCU_PROBE_PACKET_OFFSET,
               "Sampler, primer, surfaces, scanout and commands have disjoint fixed addresses");
_Static_assert((COLOR_OFFSET | DEPTH_OFFSET | SCAN_OFFSET | PRIMER_OFFSET | COMMAND_OFFSET) % 64 == 0,
               "Align all RDP and VI buffers");
_Static_assert(sizeof(struct raster_sample) == RASTER_SAMPLE_BYTES &&
               offsetof(struct raster_sample, last_active) == RASTER_LAST_ACTIVE, "Sampler wire layout");

struct raster_result {
    uint32_t sequence, errors, h_start, groups, width, rows, command_hash, prefix_hash;
    struct raster_sample sample;
    uint32_t final_start, final_end, final_current, status, mi_after_ack, sp, ai_len, ai_status, pi, si;
    uint32_t final_beam, vi_origin, final_h_start, final_v_start;
    uint32_t color_hash, depth_hash, color_touched, depth_touched, color_pixel, depth_pixel, guards;
};
struct raster_report {
    uint32_t magic, ready, errors, completed, mode, color, depth, scan, command, sampler, phase, age, step;
    uint32_t vi[VI_REGS];
    struct raster_result runs[VISITS][FOOTPRINTS][BURSTS][WINDOWS];
};
#define report (*(struct raster_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct raster_result) == 184 && offsetof(struct raster_report, runs) == 108 &&
               sizeof report <= SAMPLE_OFFSET && SAMPLE_OFFSET + RASTER_SAMPLE_BYTES < ACCU_probe_packet_BYTES,
               "Scoped RAW packet and live assembly sample are disjoint");

static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const mi = (void *)0xa4300008, *const sp = (void *)0xa4040010;
static volatile const uint32_t *const ai = (void *)0xa4500000, *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static RASTER_LATE uint32_t hash(const uint32_t *data, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static RASTER_LATE bool video(unsigned horizontal)
{
    const uint32_t mode[VI_REGS] = {
        VI_CONTROL, PhysicalAddr(SCAN), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, horizontal, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], horizontal, V_WINDOW);
}

static RASTER_LATE bool prime(void)
{
    const unsigned right_bottom = ((WIDTH - 1) * 4 << 12) | (HEIGHT - 1) * 4;
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t setup[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), PhysicalAddr(DEPTH + GUARDS),
        0xf7000000, (FAR_Z << 16) | FAR_Z, 0xf6000000 | right_bottom, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), PhysicalAddr(COLOR + GUARDS),
        0xf7000000, (BG << 16) | BG, 0xf6000000 | right_bottom, 0,
        0xe7000000, 0, 0xfe000000, PhysicalAddr(DEPTH + GUARDS), 0xef882c3f, MODE_LO,
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade, 0xe9000000, 0,
    };
    data_cache_hit_writeback_invalidate(COLOR, SURFACE_BYTES);
    data_cache_hit_writeback_invalidate(DEPTH, SURFACE_BYTES);
    volatile uint16_t *const color = UncachedAddr(COLOR), *const depth = UncachedAddr(DEPTH);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        color[i] = color[tail] = depth[i] = depth[tail] = GUARD;
    }
    memcpy(PRIMER, setup, sizeof setup);
    data_cache_hit_writeback(PRIMER, sizeof setup);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof setup;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof setup &&
           !(dp[3] & DPC_IDLE_MASK) && color[GUARDS] == BG && depth[GUARDS] == FAR_Z;
}

static RASTER_LATE void stage(struct raster_result *r)
{
    const unsigned bottom = (Y + r->rows) * 4;
    const unsigned right = (X + r->width) << 16;
    for (unsigned i = 0; i < r->groups; ++i) {
        /* Same 0D shaded-Z and PipeSync/NOP group layout as #1510.
           Descending Z makes every repeated draw pass comparison. */
        const uint32_t group[GROUP_WORDS] = {
            [0] = 0xe7000000,
            [2] = 0x0d800000 | bottom, [3] = (bottom << 16) | (Y << 2),
            [4] = right, [6] = X << 16, [8] = right,
            [10] = 0x00f00000, [11] = 0x000000ff,
            [26] = (0x5900 - i * 0x40) << 16,
        };
        memcpy(COMMANDS + i * GROUP_WORDS, group, sizeof group);
    }
    COMMANDS[r->groups * GROUP_WORDS] = 0xe9000000;
    COMMANDS[r->groups * GROUP_WORDS + 1] = 0;
    const unsigned words = r->groups * GROUP_WORDS + 2;
    data_cache_hit_writeback(COMMANDS, words * 4);
    r->sample.start = PhysicalAddr(COMMANDS);
    r->sample.end = r->sample.start + words * 4;
    r->command_hash = hash(UncachedAddr(COMMANDS), words);
    r->prefix_hash = hash(UncachedAddr(COMMANDS), SHORT * GROUP_WORDS);
    fence();
}

static RASTER_LATE void render(struct raster_result *r)
{
    const volatile uint16_t *const c = UncachedAddr(COLOR), *const z = UncachedAddr(DEPTH);
    const unsigned middle = GUARDS + (Y + r->rows / 2) * WIDTH + X + r->width / 2;
    r->color_pixel = c[middle];
    r->depth_pixel = z[middle];
    r->color_hash = hash(UncachedAddr(COLOR), SURFACE_BYTES / 4);
    r->depth_hash = hash(UncachedAddr(DEPTH), SURFACE_BYTES / 4);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += c[i] != GUARD || c[tail] != GUARD || z[i] != GUARD || z[tail] != GUARD;
    }
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned offset = GUARDS + y * WIDTH + x;
            const bool color = c[offset] != BG, depth = z[offset] != FAR_Z;
            r->color_touched += color;
            r->depth_touched += depth;
            if ((color || depth) && (x < X || x >= X + r->width || y < Y || y >= Y + r->rows))
                ++r->guards;
        }
    if (r->guards || r->color_pixel == BG || r->depth_pixel == FAR_Z ||
        r->color_touched != r->width * r->rows || r->depth_touched != r->width * r->rows)
        r->errors |= BAD_RENDER;
}

static RASTER_LATE bool quiet(void)
{
    return (*sp & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static RASTER_LATE void measure(struct raster_result *r)
{
    if (!quiet() || !video(r->h_start) || !prime()) {
        r->errors |= BAD_SETUP;
        return;
    }
    stage(r);
    struct raster_sample *const live = (void *)(ACCU_SCRATCH(probe_packet) + SAMPLE_OFFSET);
    *live = r->sample;
    ((void (*)(struct raster_sample *))(uintptr_t)RASTER_CODE)(live);
    r->sample = *live;
    struct raster_sample *const s = &r->sample;
    /* A device that finishes before the first poll still has a valid
       left-censored aperture bounded by the END issue. */
    if (s->cursor_hi && !s->cursor_lo)
        s->cursor_lo = s->offer_lo;
    if (s->irq_hi && !s->irq_lo)
        s->irq_lo = s->offer_lo;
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
    r->vi_origin = vi[1];
    r->final_h_start = vi[9];
    r->final_v_start = vi[10];

    if ((s->previous & 0x3fe) != RASTER_PHASE - 2 || (s->line & 0x3fe) != RASTER_PHASE ||
        (s->beam & 0x3fe) != RASTER_PHASE || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || !s->polls ||
        r->vi_origin != report.scan || r->final_h_start != r->h_start || r->final_v_start != V_WINDOW)
        r->errors |= BAD_PHASE;
    if (!s->cursor_hi || s->cursor_hi - s->offer_hi >= RASTER_LIMIT ||
        s->current != s->end || (s->last_active && (s->last_active < s->start || s->last_active >= s->end)) ||
        r->final_start != s->start || r->final_end != s->end || r->final_current != s->end ||
        (r->status & DPC_IDLE_MASK) || !quiet())
        r->errors |= BAD_DMA;
    if (!s->irq_hi || !(s->mi & MI_DP) || r->mi_after_ack & MI_DP ||
        s->irq_hi - s->offer_hi >= RASTER_LIMIT)
        r->errors |= BAD_IRQ;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        render(r);
}

struct count_window { int32_t lo, hi; };
struct raster_times { struct count_window terminal, irq; };

/* Enclose both reciprocal orders from two direct SC64 calibration boots.
   These limits describe the CPU offered fixed lists in this profile. */
static const struct raster_times absolute[FOOTPRINTS][BURSTS][WINDOWS] RASTER_CONST = {
    {
        {{{277000, 279000}, {295500, 297500}}, {{309000, 310500}, {329250, 331250}}},
        {{{4424500, 4426500}, {4443000, 4445000}}, {{4878000, 4881000}, {4898400, 4902000}}},
    },
    {
        {{{575000, 576750}, {613400, 615000}}, {{633750, 635800}, {676750, 678800}}},
        {{{9108000, 9176500}, {9146500, 9215000}}, {{10139500, 10143500}, {10182000, 10186500}}},
    },
};
static const struct raster_times visibility[FOOTPRINTS][BURSTS] RASTER_CONST = {
    {{{30000, 33000}, {32500, 35500}}, {{452000, 456000}, {454000, 458500}}},
    {{{57500, 60500}, {62000, 65500}}, {{965000, 1033000}, {969500, 1038500}}},
};

static bool overlaps(struct count_window a, struct count_window b)
{
    return a.lo <= b.hi && b.lo <= a.hi;
}

static struct count_window since_offer(const struct raster_sample *s, uint32_t lo, uint32_t hi)
{
    const int32_t earliest = (int32_t)(lo - s->offer_hi);
    return (struct count_window){earliest > 0 ? earliest : 0, (int32_t)(hi - s->offer_lo)};
}

static struct count_window subtract(struct count_window a, struct count_window b)
{
    return (struct count_window){a.lo - b.hi, a.hi - b.lo};
}

static RASTER_LATE void score_timing(void)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned f = 0; f < FOOTPRINTS; ++f)
            for (unsigned b = 0; b < BURSTS; ++b) {
                struct raster_times measured[WINDOWS];
                for (unsigned w = 0; w < WINDOWS; ++w) {
                    struct raster_result *const r = &report.runs[v][f][b][w];
                    const struct raster_sample *const s = &r->sample;
                    measured[w].terminal = since_offer(s, s->cursor_lo, s->cursor_hi);
                    measured[w].irq = since_offer(s, s->irq_lo, s->irq_hi);
                    if (!ACCU_TIMING_WINDOW(measured[w].terminal, absolute[f][b][w].terminal))
                        r->errors |= BAD_CURSOR_TIME;
                    if (!ACCU_TIMING_WINDOW(measured[w].irq, absolute[f][b][w].irq))
                        r->errors |= BAD_IRQ_TIME;
                    if ((int32_t)(s->irq_lo - s->cursor_hi) <= 0)
                        r->errors |= BAD_ORDER;
                    report.errors |= r->errors;
                }
                struct raster_result *const open = &report.runs[v][f][b][1];
                if (!ACCU_TIMING_WINDOW(subtract(measured[1].terminal, measured[0].terminal),
                                        visibility[f][b].terminal))
                    open->errors |= BAD_CURSOR_DELTA;
                if (!ACCU_TIMING_WINDOW(subtract(measured[1].irq, measured[0].irq), visibility[f][b].irq))
                    open->errors |= BAD_IRQ_DELTA;
                report.errors |= open->errors;
            }
}

static RASTER_LATE void compare(void)
{
    for (unsigned v = 0; v < VISITS; ++v) {
        uint32_t opening_lo = 0, opening_hi = UINT32_MAX;
        for (unsigned f = 0; f < FOOTPRINTS; ++f)
            for (unsigned b = 0; b < BURSTS; ++b)
                for (unsigned w = 0; w < WINDOWS; ++w) {
                    const struct raster_result *const r = &report.runs[v][f][b][w];
                    const struct raster_result *const control = &report.runs[0][f][b][0];
                    const uint32_t lo = r->sample.offer_lo - r->sample.edge_hi;
                    const uint32_t hi = r->sample.offer_hi - r->sample.edge_lo;
                    opening_lo = lo > opening_lo ? lo : opening_lo;
                    opening_hi = hi < opening_hi ? hi : opening_hi;
                    if (r->command_hash != control->command_hash || r->color_hash != control->color_hash ||
                        r->depth_hash != control->depth_hash ||
                        r->prefix_hash != report.runs[0][f][0][0].prefix_hash)
                        report.errors |= BAD_PAIR;
                    if (b && r->depth_pixel >= report.runs[v][f][0][w].depth_pixel)
                        report.errors |= BAD_RENDER;
                }
        if (opening_lo > opening_hi)
            report.errors |= BAD_PAIR;
    }
}

static RASTER_LATE __attribute__((noinline)) void raster_service(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.mode = MODE_LO;
    report.color = PhysicalAddr(COLOR + GUARDS);
    report.depth = PhysicalAddr(DEPTH + GUARDS);
    report.scan = PhysicalAddr(SCAN);
    report.command = PhysicalAddr(COMMANDS);
    report.sampler = RASTER_CODE;
    report.phase = RASTER_PHASE;
    report.age = RASTER_AGE;
    report.step = RASTER_STEP;
    data_cache_hit_writeback_invalidate(SCAN, SCAN_WORDS * 4);
    volatile uint32_t *const scan = UncachedAddr(SCAN);
    for (unsigned i = 0; i < SCAN_WORDS; ++i)
        scan[i] = (i / 160 & 16) ? 0x6329294bu : 0x20d93defu;

    void *const code = (void *)(uintptr_t)RASTER_CODE;
    data_cache_hit_writeback_invalidate(code, RASTER_CODE_BYTES);
    memcpy(UncachedAddr(code), accu_raster_service_poll, RASTER_CODE_BYTES);
    fence();
    inst_cache_hit_invalidate(code, RASTER_CODE_BYTES);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < FOOTPRINTS * BURSTS * WINDOWS; ++i) {
            const unsigned arm = v ? FOOTPRINTS * BURSTS * WINDOWS - 1 - i : i;
            const unsigned f = arm / (BURSTS * WINDOWS), b = arm / WINDOWS % BURSTS, w = arm % WINDOWS;
            struct raster_result *const r = &report.runs[v][f][b][w];
            r->sequence = v * FOOTPRINTS * BURSTS * WINDOWS + i + 1;
            r->width = footprints[f].width;
            r->rows = footprints[f].rows;
            r->groups = counts[b];
            r->h_start = w ? H_OPEN : 0;
            measure(r);
            report.errors |= r->errors;
            report.completed += !r->errors;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    compare();
    if (!report.errors)
        score_timing();
finished:
    for (unsigned i = 0; i < VI_REGS; ++i)
        report.vi[i] = vi[i];
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, &report, sizeof report);
    accu_exact_scored(result, report.errors, BAD_CURSOR_TIME | BAD_IRQ_TIME | BAD_CURSOR_DELTA | BAD_IRQ_DELTA);
}

extern void accu_rdp_publication_legacy(struct accu_result *);

RASTER_LATE void accu_rdp_publication_select(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_PUBLICATION_RASTER)
        raster_service(result);
    else
        accu_rdp_publication_legacy(result);
}
