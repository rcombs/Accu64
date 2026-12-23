#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_paired_plane_probe.h"
#include "rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 1683, FORWARD = 1, REVERSE = 2, MAGIC = 0x50504c31, /* PPL1 */
    BASE_COLOR = 0x260000, BASE_DEPTH = 0x280000, DEVICE_BYTES = 0x200000,
    LIST = 0x270000, PRIMER = 0x270800, TEXTURE = 0x274000, REPORT = 0x4a0000,
    WIDTH = 256, HEIGHT = 104, PLANE_BYTES = WIDTH * HEIGHT * 2, GUARD = 0x716d9bc3,
    X = 8, Y = 16, DRAW_ROWS = 24, SLOPE = 2, DRAW_WIDTH = DRAW_ROWS * SLOPE,
    CROP_X = X - 2, CROP_Y = Y - 1, CROP_W = DRAW_WIDTH + 4, CROP_H = DRAW_ROWS + 2,
    BACKGROUND = 0x2223, GREEN = 0x07c1, FAR_DEPTH = 0xfffc,
    NEW_DEPTH = 0x2000, DEPTH_MASK = 0xfffc, TEXTURE_WORDS = 32,
    TRIANGLE_WORDS = 44, MODE_LO = 0x00552078, Z_UPDATE = 0x20,
    LIST_WORDS = 2 + TRIANGLE_WORDS + 2, LAYOUTS = 4, POINTS = 3,
    DRAIN_AGE = 16384, MAX_ROWS = 1440, SURFACES = 10,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_RETIRE = 4, BAD_COLOR = 8,
    BAD_DEPTH = 16, BAD_GUARD = 32, BAD_COMMANDS = 64,
};
enum { COLOR, DEPTH, CURRENT, STATUS, IRQ, OBSERVERS };
enum { DRY, DRAINED, Z_OFF, RUNNING, KINDS };

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile const uint32_t *const ri = (void *)0xa4700010;

static const uint8_t points[POINTS][2] = {{16, 18}, {32, 18}, {16, 19}};
/* The scout placed each interior crossing inside these age sweeps.
 * The first and last visits confirm the old and settled words. */
static const uint16_t first_pixel_age[LAYOUTS][POINTS] = {
    {480, 608, 736}, {416, 416, 608}, {416, 416, 608}, {480, 608, 736},
};
enum { PIXEL_AGES = 29, PIXEL_STEP = 8 };
static const uint16_t device_ages[] = {
    64, 192, 384, 640, 896, 1280, 1792, 2304, 2560, 2688, 2816, 2944,
    3072, 3200, 3328, 4096, 6144, DRAIN_AGE,
};

struct ppl_row {
    uint8_t layout, point, observer, kind;
    uint16_t flags, surface;
    struct ppl_sample sample;
    uint32_t beam_before, beam_after, ri_after, final_current, final_status, pending, ack;
    uint32_t list_hash, image_hash[2], guards[2][2];
    uint16_t final[2][POINTS];
};
struct ppl_surface {
    uint32_t hash[2];
    uint16_t plane[2][CROP_H][CROP_W];
};
struct ppl_header {
    uint32_t magic, version, reverse, flags, complete, row_stride, rows_offset;
    uint32_t surfaces, surface_stride, surfaces_offset, start, end, pitch, height;
    uint32_t crop_x, crop_y, crop_width, crop_height, device_bytes, tex_hash;
    uint32_t color, depth, sample_pc, time_guard, calibration_count;
    uint8_t xy[POINTS][2];
};
struct ppl_packet {
    struct ppl_header header;
    struct ppl_row rows[MAX_ROWS];
    struct ppl_surface surfaces[SURFACES];
};

#define LIVE (*(struct ppl_sample *)ACCU_SCRATCH(rdp_short_tmem_plan))
#define COUNT(a) (sizeof(a) / sizeof *(a))

enum {
    PER_LAYOUT = RUNNING * POINTS * 2 +
                 POINTS * 2 * PIXEL_AGES + (OBSERVERS - 2) * COUNT(device_ages),
    SCOPED_COUNT = PER_LAYOUT * LAYOUTS, COMPACT_COUNT = LAYOUTS * RUNNING,
};

_Static_assert(sizeof(struct ppl_packet) <= ACCU_probe_packet_BYTES &&
               REPORT >= BASE_DEPTH + DEVICE_BYTES + PLANE_BYTES + sizeof(uint32_t) &&
               REPORT + sizeof(struct ppl_packet) <= ACCU_EXPANSION_FIXTURE_END &&
               BASE_COLOR + PLANE_BYTES + 4 < LIST && LIST + LIST_WORDS * 4 < PRIMER &&
               PRIMER + 0x200 < TEXTURE && TEXTURE + TEXTURE_WORDS * 4 < BASE_DEPTH &&
               SCOPED_COUNT <= (unsigned)MAX_ROWS, "Paired plane report and MCP1 image placement");
_Static_assert(sizeof LIVE == PPL_LIVE_BYTES &&
               sizeof LIVE <= ACCU_rdp_short_tmem_plan_BYTES &&
               offsetof(struct ppl_sample, ri_prior) == PPL_RI_PRIOR &&
               offsetof(struct ppl_sample, end_lo) == PPL_END_LO &&
               offsetof(struct ppl_sample, value) == PPL_VALUE,
               "Paired plane sampler ABI");
ACCU_SCRATCH_BEFORE(rdp_short_tmem_code, rdp_short_tmem_plan);

static inline volatile uint32_t *uncached_word(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | physical);
}

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool quiet(void)
{
    return (*sp_status & 0xf) == 1 && !ai[1] && !(ai[3] & 0xc0000000) && !((*pi | *si) & 3);
}

static uint32_t hash(const volatile uint32_t *words, unsigned n)
{
    uint32_t value = 2166136261u;
    for (unsigned i = 0; i < n; ++i)
        value = (value ^ words[i]) * 16777619u;
    return value;
}

static bool prime(uint32_t color, uint32_t depth)
{
    const uint32_t image = 0xff100000 | (WIDTH - 1);
    const uint32_t end_fill = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t setup[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xfe000000, depth, image, depth,
        0xf7000000, FAR_DEPTH * 0x10001u, 0xf6000000 | end_fill, 0,
        0xe7000000, 0, image, color, 0xf7000000, BACKGROUND * 0x10001u,
        0xf6000000 | end_fill, 0, 0xe7000000, 0, 0xef882c3f, MODE_LO,
        0xfd10001f, TEXTURE, 0xf5100000, 0x07000000, 0xe6000000, 0,
        0xf3000000, 0x07000000 | (63 << 12) | 256, 0xe7000000, 0,
        0xf5101000, 0x00080200, 0xf2000000, (31 * 4 << 12) | 4,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    uint32_t *const commands = (void *)(uintptr_t)(0x80000000u | PRIMER);
    for (unsigned address = 0; address < 2; ++address) {
        const uint32_t base = address ? depth : color;
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(0x80000000u | (base - 4)), PLANE_BYTES + 8);
        *uncached_word(base - 4) = GUARD;
        *uncached_word(base + PLANE_BYTES) = GUARD;
    }

    memcpy(commands, setup, sizeof setup);
    data_cache_hit_writeback(commands, sizeof setup);
    fence();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof setup;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return dpc[DPC_CURRENT] == PRIMER + sizeof setup && !(*mi_interrupt & MI_DP) &&
           !(dpc[DPC_STATUS] & DPC_BUSY);
}

static uint32_t stage(unsigned kind)
{
    const unsigned bottom = (Y + DRAW_ROWS) * 4;
    /* The same full 0F format as MCP1, with constant STW/shade/Z and
       an integer minor-edge slope. Texture and image state are resident. */
    uint32_t list[LIST_WORDS] = {
        [0] = 0xef882c3f, [1] = MODE_LO,
        [2] = 0x0f800000 | bottom, [3] = (bottom << 16) | (Y * 4),
        [4] = X << 16, [6] = X << 16, [8] = (X + DRAW_WIDTH) << 16,
        [9] = (uint32_t)(-SLOPE * 65536),
        [10] = 0x00ff00ff, [11] = 0x00ff00ff,
        [27] = 0x40000000, [42] = 0x20000u << 13, [LIST_WORDS - 2] = 0xe9000000,
    };
    if (kind == DRY)
        memset(list + 2, 0, TRIANGLE_WORDS * sizeof *list);
    if (kind == Z_OFF)
        list[1] &= ~Z_UPDATE;
    uint32_t *const commands = (void *)(uintptr_t)(0x80000000u | LIST);
    commands[-1] = commands[LIST_WORDS] = GUARD;
    memcpy(commands, list, sizeof list);
    data_cache_hit_writeback(commands - 1, sizeof list + 8);
    return hash(uncached_word(LIST), LIST_WORDS);
}

static bool phase(const struct ppl_sample *s)
{
    return (s->ri_prior & 0x30000) == 0x20000 && (s->ri_edge & 0x30000) == 0x30000 &&
           s->ri_hi - s->ri_lo <= 192 && s->end_lo - s->ri_hi >= PPL_END_AGE &&
           s->end_lo - s->ri_hi <= PPL_END_AGE + 32 && s->end_hi - s->end_lo <= 128 &&
           s->tap_lo - s->end_hi >= s->age && s->tap_lo - s->end_hi <= s->age + 32 &&
           s->tap_hi - s->tap_lo <= 192;
}

static void retain_surface(struct ppl_packet *p, struct ppl_row *r, const uint16_t *const plane[2])
{
    /* Keep the exact rectangular paint aperture. The visit separately
       checks untouched pixels outside the triangle and both allocation guards. */
    for (unsigned i = 0; i <= p->header.surfaces && i < SURFACES; ++i) {
        struct ppl_surface *const surface = &p->surfaces[i];
        const bool fresh = i == p->header.surfaces;
        if (!fresh && (surface->hash[0] != r->image_hash[0] || surface->hash[1] != r->image_hash[1]))
            continue;
        bool equal = true;
        for (unsigned k = 0; k < 2; ++k)
            for (unsigned y = 0; y < CROP_H; ++y)
                for (unsigned x = 0; x < CROP_W; ++x) {
                    const uint16_t value = plane[k][(CROP_Y + y) * WIDTH + CROP_X + x];
                    if (fresh)
                        surface->plane[k][y][x] = value;
                    else
                        equal &= surface->plane[k][y][x] == value;
                }
        if (equal) {
            if (fresh) {
                ++p->header.surfaces;
                surface->hash[0] = r->image_hash[0];
                surface->hash[1] = r->image_hash[1];
            }
            r->surface = i;
            return;
        }
    }
}

static void inspect(struct ppl_packet *p, struct ppl_row *r, const uint32_t physical[2])
{
    const bool painted = r->kind != DRY;
    const bool written_z = painted && r->kind != Z_OFF;
    const uint16_t *const plane[2] = {
        (void *)(uintptr_t)(0x80000000u | physical[COLOR]),
        (void *)(uintptr_t)(0x80000000u | physical[DEPTH]),
    };
    for (unsigned k = 0; k < 2; ++k) {
        r->guards[k][0] = *uncached_word(physical[k] - 4);
        r->guards[k][1] = *uncached_word(physical[k] + PLANE_BYTES);
        if (r->guards[k][0] != GUARD || r->guards[k][1] != GUARD)
            r->flags |= BAD_GUARD;
        r->image_hash[k] = hash((const uint32_t *)plane[k], PLANE_BYTES / 4);
        for (unsigned i = 0; i < POINTS; ++i)
            r->final[k][i] = plane[k][points[i][1] * WIDTH + points[i][0]];
    }

    bool color_ok = true, depth_ok = true;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned dy = y - Y;
            const bool raster_row = dy < DRAW_ROWS;
            const unsigned right = raster_row ? X + (DRAW_ROWS - dy) * SLOPE : X;
            const bool outside = !raster_row || x < X || x >= right;
            const bool interior = raster_row && x >= X + 1 && x + 2 < right;
            const unsigned index = y * WIDTH + x;
            const uint16_t c = plane[COLOR][index];
            const uint16_t z = plane[DEPTH][index] & DEPTH_MASK;
            if (outside || !painted)
                color_ok &= c == BACKGROUND;
            else if (interior)
                color_ok &= c == GREEN;
            if (outside || !written_z)
                depth_ok &= z == FAR_DEPTH;
            else if (interior)
                depth_ok &= z == NEW_DEPTH;
        }
    for (unsigned i = 0; i < POINTS; ++i) {
        color_ok &= r->final[COLOR][i] == (painted ? GREEN : BACKGROUND);
        depth_ok &= (r->final[DEPTH][i] & DEPTH_MASK) == (written_z ? NEW_DEPTH : FAR_DEPTH);
    }
    if (r->observer <= DEPTH && r->kind != RUNNING) {
        const uint16_t value = r->sample.value;
        if (r->observer == COLOR)
            color_ok &= value == r->final[COLOR][r->point];
        else
            depth_ok &= (value & DEPTH_MASK) == (r->final[DEPTH][r->point] & DEPTH_MASK);
    }
    if (!color_ok)
        r->flags |= BAD_COLOR;
    if (!depth_ok)
        r->flags |= BAD_DEPTH;
    retain_surface(p, r, plane);
}

static bool visit(struct ppl_packet *p, unsigned layout, unsigned point, unsigned observer,
                  unsigned kind, unsigned age)
{
    struct ppl_header *const h = &p->header;
    struct ppl_row *const r = &p->rows[h->complete++];
    *r = (struct ppl_row){.layout = layout, .point = point, .observer = observer,
                          .kind = kind, .surface = UINT16_MAX};
    const uint32_t physical[2] = {
        BASE_COLOR + ((layout & 1) ? DEVICE_BYTES : 0),
        BASE_DEPTH + ((layout & 2) ? DEVICE_BYTES : 0),
    };
    if (!quiet() || !prime(physical[COLOR], physical[DEPTH])) {
        h->flags |= r->flags = BAD_SETUP;
        return false;
    }
    r->list_hash = stage(kind);
    const unsigned offset = 2 * (points[point][1] * WIDTH + points[point][0]);
    const uintptr_t registers[] = {(uintptr_t)&dpc[DPC_CURRENT], (uintptr_t)&dpc[DPC_STATUS], (uintptr_t)mi_interrupt};
    LIVE = (struct ppl_sample){
        .port = observer <= DEPTH ? (uintptr_t)uncached_word(physical[observer] + offset) : registers[observer - CURRENT],
        .age = age, .halfword = observer <= DEPTH,
    };
    dpc[DPC_START] = LIST;
    fence();
    r->beam_before = vi[4];
    void *const code = ACCU_SCRATCH(rdp_short_tmem_code);
    if (!((bool (*)(struct ppl_sample *, uint32_t))code)(&LIVE, h->end)) {
        h->flags |= r->flags = BAD_PHASE;
        return false;
    }

    r->sample = LIVE;
    r->beam_after = vi[4];
    r->ri_after = *ri;
    r->pending = *mi_interrupt;
    r->final_current = dpc[DPC_CURRENT];
    r->final_status = dpc[DPC_STATUS];
    *mi_mode = 0x800;
    fence();
    r->ack = *mi_interrupt;
    if (!phase(&r->sample) || r->beam_before || r->beam_after || vi[0] || vi[9] ||
        vi[10] != 0x03ff0000 || !(r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;
    if (r->final_current != h->end || (r->final_status & (DPC_BUSY | 0x32u)) ||
        dpc[DPC_START] != LIST || dpc[DPC_END] != h->end ||
        !(r->pending & MI_DP) || (r->ack & MI_DP) || !quiet())
        r->flags |= BAD_RETIRE;
    if (observer == CURRENT &&
        (r->sample.value < LIST || r->sample.value > h->end || (r->sample.value & 7)))
        r->flags |= BAD_RETIRE;
    const volatile uint32_t *const list = uncached_word(LIST);
    if (hash(list, LIST_WORDS) != r->list_hash || list[-1] != GUARD || list[LIST_WORDS] != GUARD ||
        hash(uncached_word(TEXTURE), TEXTURE_WORDS) != h->tex_hash)
        r->flags |= BAD_COMMANDS;
    if (!(r->flags & BAD_RETIRE))
        inspect(p, r, physical);
    h->flags |= r->flags;
    return !(r->flags & BAD_RETIRE);
}

static void paired_planes(struct accu_result *result)
{
    /* MCP1's two physical offsets remain fixed. Shifting either plane
       by 2 MiB crosses devices without changing its low address bits. */
    struct ppl_packet *const p = accu_expansion_workspace(REPORT, sizeof *p);
    if (!p || get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE;
    struct ppl_header *const h = &p->header;
    *h = (struct ppl_header){
        .magic = MAGIC, .version = 1, .reverse = reverse, .row_stride = sizeof(struct ppl_row),
        .rows_offset = offsetof(struct ppl_packet, rows), .surface_stride = sizeof(struct ppl_surface),
        .start = LIST, .end = LIST + LIST_WORDS * 4, .pitch = WIDTH, .height = HEIGHT,
        .crop_x = CROP_X, .crop_y = CROP_Y, .crop_width = CROP_W, .crop_height = CROP_H,
        .device_bytes = DEVICE_BYTES, .color = BASE_COLOR, .depth = BASE_DEPTH,
        .sample_pc = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code) +
                     4 * (accu_paired_plane_read - accu_paired_plane_code), .time_guard = PPL_SETTLE,
    };
    memcpy(h->xy, points, sizeof points);

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    const size_t code_size = 4 * (accu_paired_plane_end - accu_paired_plane_code);
    /* Pass through a full empty vertical field, align at its boundary
       and stop VI. Every launch then uses the same parked beam. */
    if (code_size > ACCU_rdp_short_tmem_code_BYTES || !accu_probe_quiet_ntsc_video() || !quiet()) {
        h->flags |= BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(rdp_short_tmem_code), accu_paired_plane_code, code_size);
    uint32_t *const texture = (void *)(uintptr_t)(0x80000000u | TEXTURE);
    for (unsigned i = 0; i < TEXTURE_WORDS; ++i)
        texture[i] = GREEN * 0x10001u;
    data_cache_hit_writeback(texture, TEXTURE_WORDS * 4);
    h->tex_hash = hash(uncached_word(TEXTURE), TEXTURE_WORDS);

    const unsigned controls = profile ? RUNNING * POINTS * 2 : RUNNING;
    for (unsigned i = 0; i < LAYOUTS * controls; ++i) {
        const unsigned index = reverse ? LAYOUTS * controls - 1 - i : i;
        const unsigned within = index % controls;
        const unsigned kind = profile ? within / (POINTS * 2) : within;
        const unsigned point = profile ? within / 2 % POINTS : 0;
        const unsigned observer = profile ? (within & 1) : (kind == Z_OFF ? DEPTH : COLOR);
        if (!visit(p, index / controls, point, observer, kind, DRAIN_AGE))
            goto export;
    }
    h->calibration_count = h->complete;
    if (!profile)
        goto export;

    const unsigned plane_visits = POINTS * 2 * PIXEL_AGES;
    const unsigned cases = plane_visits + (OBSERVERS - 2) * COUNT(device_ages);
    for (unsigned i = 0; i < LAYOUTS * cases; ++i) {
        const unsigned index = reverse ? LAYOUTS * cases - 1 - i : i;
        const unsigned within = index % cases;
        const unsigned layout = index / cases;
        if (within < plane_visits) {
            const unsigned point = within / (2 * PIXEL_AGES);
            const unsigned observer = within & 1, cut = within / 2 % PIXEL_AGES;
            const unsigned age = cut == 0 ? 64 : cut == PIXEL_AGES - 1 ? 6144 :
                                 first_pixel_age[layout][point] + (cut - 1) * PIXEL_STEP;
            if (!visit(p, layout, point, observer, RUNNING, age))
                goto export;
        } else {
            const unsigned reg = within - plane_visits;
            if (!visit(p, layout, 0, CURRENT + reg / COUNT(device_ages), RUNNING,
                       device_ages[reg % COUNT(device_ages)]))
                goto export;
        }
    }

export:
    C0_WRITE_STATUS(status);
    h->surfaces_offset = h->rows_offset + h->complete * h->row_stride;
    memmove((uint8_t *)p + h->surfaces_offset, p->surfaces, h->surfaces * h->surface_stride);
    accu_probe_capture(ID, p, h->surfaces_offset + h->surfaces * h->surface_stride);
    accu_exact(result, h->flags, 0);
    if (!h->flags)
        accu_exact(result, h->complete, profile ? SCOPED_COUNT : COMPACT_COUNT);
}

static const struct accu_parameter_range ranges[] = {
    {FORWARD, FORWARD, 1, "Forward color/depth apertures"},
    {REVERSE, REVERSE, 1, "Reverse color/depth apertures"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = COUNT(ranges)};
const struct accu_test_meta accu_meta_1683 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_paired_plane_tests) = {
    ACCU_EXPANSION_TEST(ID, "rdp.paired-color-depth-publication", paired_planes,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1683),
    {0},
};
