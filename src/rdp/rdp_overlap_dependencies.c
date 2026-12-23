#include "rdp_raster_footprint_base.inc"
#include "rdp_resident_raster_layout.h"
#include "rdp_overlap_probe.h"
#include "test_policy.h"

#include <string.h>

#define OVL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.129.overlap_dependencies")))
#define OVL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.129.overlap_dependencies")))

enum {
    OVL_ID = 1682, OVL_FORWARD = 1, OVL_REVERSE = 2,
};

#define PTP_CODE OVL_CODE
#define NCC_CODE OVL_CODE
#include "rdp_resident_texture_primer.inc"
#include "rdp_resident_no_z_triangle.inc"
#undef NCC_CODE
#undef PTP_CODE

enum {
    OVL_EXACT, OVL_PARTIAL, OVL_DISJOINT, OVL_GEOMETRIES,
};
enum { OVL_COLOR, OVL_CURRENT, OVL_IRQ, OVL_TAGGED, OVL_NO_STORE, OVL_OBSERVERS };
enum { OVL_RED, OVL_GREEN, OVL_DRAINED, OVL_PRESEED, OVL_EARLY_TAG, OVL_CONTROLS, OVL_PAIR = OVL_CONTROLS };
enum {
    OVL_MAGIC = 0x4f564c31, /* OVL1 */
    OVL_CROP_X = SBC_PAIR_X - 2, OVL_CROP_Y = SBC_PAIR_Y - 1, OVL_WIDTH = 56, OVL_HEIGHT = 22,
    OVL_WATCH_X = SBC_PAIR_X + 2, OVL_WATCH_Y = SBC_PAIR_Y + 9,
    OVL_DISPLACE = 8, OVL_SEPARATE = 28,
    OVL_SLOT = SBC_DRAW_OFFSET / 4 + PTP_TRIANGLE_WORDS,
    OVL_SURFACES = 46, OVL_NO_SURFACE = UINT16_MAX, OVL_EMPTY_V = 0x03ff0000,
    OVL_TAG = 0x003f003f, OVL_MAX_ROWS = 960, OVL_LIVE_BYTES = 80,
};

struct ovl_arm { uint8_t gap, single, sync; };
static const struct ovl_arm ovl_arms[] OVL_DATA = {
    {0, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 1, 1}, {4, 0, 0}, {24, 0, 0},
};
static const uint16_t ovl_color_ages[] OVL_DATA = {
    64, 384, 608, 656, 704, 752, 800, 848, 896, 944, 992, 1024,
    1088, 1152, 1280, 1344, 1376, 1408, 1440, 1472, 1504, 1536, 1600, 1792, 6144,
};
static const uint16_t ovl_tag_ages[] OVL_DATA = {
    64, 384, 480, 520, 560, 600, 620, 640, 656, 672, 688, 704, 720, 736, 752,
    768, 784, 800, 816, 832, 848, 864, 880, 896, 912, 944, 992, 1152, 6144,
};
static const uint16_t ovl_current_ages[] OVL_DATA = {
    64, 384, 640, 896, 1152, 1536, 2048, 2560, 2944, 3200, 3456, 3840, 6144,
};
static const uint16_t ovl_irq_ages[] OVL_DATA = {
    64, 1536, 2048, 2560, 2816, 3072, 3328, 3584, 3840, 4096, 6144,
};

struct ovl_row {
    uint16_t flags, surface;
    uint8_t geometry, arm, kind, observer;
    struct overlap_sample tap;
    uint32_t command_hash, surface_hash, word, predecessor, successor, edge;
    uint32_t current, status, pending, ack, ri_after, vi_after;
    uint32_t split_current, split_status, split_pending, split_ack, split_word;
};
struct ovl_surface {
    uint32_t hash;
    uint16_t pixels[OVL_HEIGHT][OVL_WIDTH];
};
struct ovl_header {
    uint32_t magic, version, flags, reverse, complete, row_bytes, rows_offset, surfaces;
    uint32_t surfaces_offset, surface_bytes, start, end, color, pitch, watch, tag;
    uint32_t crop_x, crop_y, width, height, primer_hash, source_hash;
    uint16_t control[OVL_GEOMETRIES][OVL_CONTROLS];
    uint32_t calibration_count;
    struct overlap_sample split[OVL_GEOMETRIES + 2];
};
struct ovl_packet {
    struct ovl_header header;
    struct ovl_row rows[OVL_MAX_ROWS];
    struct ovl_surface surfaces[OVL_SURFACES];
};
#define ovl_report (*(struct ovl_packet *)ACCU_SCRATCH(probe_packet))
#define ovl_live (*(struct overlap_sample *)(ACCU_SCRATCH(probe_packet) + ACCU_probe_packet_BYTES - OVL_LIVE_BYTES))
#define OVL_LEN(a) (sizeof(a) / sizeof *(a))

/* Scope data is serialized as one object. Leave the final five cache lines
 * exclusively for the sampler and keep command, surface and code arenas apart. */
_Static_assert(sizeof(struct ovl_packet) <= ACCU_probe_packet_BYTES - OVL_LIVE_BYTES &&
               sizeof ovl_live == OVERLAP_STOP_HI + 4 &&
               offsetof(struct overlap_sample, beam) == OVERLAP_BEAM &&
               offsetof(struct overlap_sample, ri_before) == OVERLAP_RI_BEFORE &&
               offsetof(struct overlap_sample, end_lo) == OVERLAP_END_LO &&
               offsetof(struct overlap_sample, value) == OVERLAP_VALUE &&
               OVL_SLOT + 2 + 24 * 2 + PTP_TRIANGLE_WORDS < NCC_LIST_BYTES / 4 - 2 &&
               OVL_GEOMETRIES * OVL_LEN(ovl_arms) *
                   (OVL_LEN(ovl_color_ages) + OVL_LEN(ovl_current_ages) + OVL_LEN(ovl_irq_ages)) +
                   2 * OVL_LEN(ovl_tag_ages) + 3 * OVL_GEOMETRIES + 2 <= OVL_MAX_ROWS,
               "Overlap scope arenas, sampler ABI and trial plan");

static inline unsigned ovl_top_x(unsigned geometry)
{
    return SBC_PAIR_X + (geometry == OVL_DISJOINT ? OVL_SEPARATE : 0);
}

static inline unsigned ovl_top_y(unsigned geometry)
{
    return SBC_PAIR_Y + (geometry == OVL_EXACT ? 0 : OVL_DISPLACE);
}

static inline bool ovl_covered(unsigned x, unsigned y, unsigned left, unsigned top)
{
    const unsigned dy = y - top;
    return dy < SBC_ROWS && x - left < (SBC_ROWS - dy) * NCC_SLOPE;
}

static inline bool ovl_split(unsigned kind)
{
    return kind == OVL_DRAINED || kind == OVL_PRESEED || kind == OVL_EARLY_TAG;
}

static OVL_CODE uint32_t ovl_list(const struct ovl_row *r)
{
    const struct ovl_arm arm = ovl_arms[r->arm];
    memset(COMMANDS, 0, NCC_LIST_BYTES);
    COMMANDS[SBC_MODE_SLOT * 2] = SBC_MULTI | (arm.single ? SBC_COHERENT_BIT : 0);
    COMMANDS[SBC_MODE_SLOT * 2 + 1] = SBC_BLEND;
    uint32_t *const red = COMMANDS + SBC_DRAW_OFFSET / 4;
    uint32_t *const green = COMMANDS + OVL_SLOT + 2 + 2 * arm.gap;
    if (r->kind != OVL_GREEN) {
        ncc_draw(red, SBC_PAIR_X, SBC_PAIR_Y, SBC_ROWS, 0);
        red[9] = 0x80;
    }
    if (r->kind != OVL_RED) {
        ncc_draw(green, ovl_top_x(r->geometry), ovl_top_y(r->geometry), SBC_ROWS, 1);
        green[9] = 0x80;
    }
    COMMANDS[OVL_SLOT] = ovl_split(r->kind) ? 0xe9000000 :
                         arm.sync ? 0xe7000000 : 0;
    COMMANDS[NCC_LIST_BYTES / 4 - 2] = 0xe9000000;
    COMMANDS[-1] = COMMANDS[NCC_LIST_BYTES / 4] = NCC_LIST_GUARD;
    data_cache_hit_writeback(COMMANDS - 1, NCC_LIST_BYTES + 8);
    return hash(UncachedAddr(COMMANDS), NCC_LIST_BYTES / 4);
}

static OVL_CODE bool ovl_offer(struct overlap_sample *tap, uint32_t end)
{
    ovl_live = *tap;
    vi[0] = VI_CONTROL;
    fence();
    if (!((bool (*)(struct overlap_sample *, uint32_t))(uintptr_t)RASTER_CODE)(&ovl_live, end))
        return false;
    *tap = ovl_live;
    return true;
}

static OVL_CODE bool ovl_phase(const struct overlap_sample *s)
{
    return (s->beam & 0x3fe) == OVERLAP_LINE && s->beam_hi - s->beam_lo <= 128 &&
           s->ri_before == 0x20000 && s->ri_edge == 0x30000 && s->ri_hi - s->ri_lo <= 192 &&
           s->end_lo - s->ri_hi >= OVERLAP_END_AGE && s->end_lo - s->ri_hi <= OVERLAP_END_AGE + 32 &&
           s->end_hi - s->end_lo <= 128 && s->tap_lo - s->end_hi >= s->age &&
           s->tap_lo - s->end_hi <= s->age + 32 && s->tap_hi - s->tap_lo <= 192;
}

static OVL_CODE bool ovl_ack(uint32_t end, uint32_t *current, uint32_t *status,
                            uint32_t *pending, uint32_t *ack)
{
    *current = dp[2];
    *status = dp[3];
    *pending = *mi;
    *mi_mode = 0x800;
    fence();
    *ack = *mi;
    return *current == end && !(*status & DPC_IDLE_MASK) && (*pending & MI_DP) && !(*ack & MI_DP);
}

static inline uint32_t ovl_word(const volatile uint16_t *pixels, unsigned x, unsigned y)
{
    return *(const volatile uint32_t *)(pixels + y * PTP_PITCH + x);
}

static OVL_CODE void ovl_surface(struct ovl_header *p, struct ovl_row *r)
{
    const volatile uint16_t *const backing = footprint_surface(PTP_COLOR);
    const volatile uint16_t *const pixels = backing + GUARDS;
    bool valid = true;
    for (unsigned i = 0; i < GUARDS; ++i)
        valid &= backing[i] == GUARD && backing[PTP_PIXELS + GUARDS + i] == GUARD;

    const bool control = r->kind < OVL_CONTROLS;
    const bool chained = ovl_arms[r->arm].sync || ovl_arms[r->arm].single;
    const unsigned top_x = ovl_top_x(r->geometry), top_y = ovl_top_y(r->geometry);
    const struct ovl_surface *calibration[3] = {0};
    if (!control)
        for (unsigned i = 0; i < 3; ++i)
            calibration[i] = &ovl_report.surfaces[p->control[r->geometry][i]];

    for (unsigned y = 0; y < PTP_HEIGHT; ++y)
        for (unsigned x = 0; x < PTP_PITCH; ++x) {
            const bool red = r->kind != OVL_GREEN && ovl_covered(x, y, SBC_PAIR_X, SBC_PAIR_Y);
            const bool green = r->kind != OVL_RED && ovl_covered(x, y, top_x, top_y);
            const uint16_t value = pixels[y * PTP_PITCH + x];
            if (!red && !green)
                valid &= value == BG;
            else if (control)
                valid &= value != BG;
            else {
                const unsigned row = y - OVL_CROP_Y, col = x - OVL_CROP_X;
                if (red != green)
                    valid &= value == calibration[red ? OVL_RED : OVL_GREEN]->pixels[row][col];
                else if (chained)
                    valid &= value == calibration[OVL_DRAINED]->pixels[row][col];
            }
        }

    r->word = ovl_word(pixels, OVL_WATCH_X, OVL_WATCH_Y);
    r->predecessor = ovl_word(pixels, SBC_PAIR_X + 2, SBC_PAIR_Y + 2);
    r->successor = ovl_word(pixels, top_x + 10, top_y + 1);
    r->edge = ovl_word(pixels, SBC_PAIR_X + 4, OVL_WATCH_Y);
    r->surface_hash = hash((const volatile uint32_t *)backing, PTP_BYTES / 4);
    if (!valid)
        r->flags |= BAD_RENDER;

    /* Retain one exact crop for each distinct settled surface. The entire
       outside area is checked above, including both allocation guards. */
    for (unsigned i = 0; i <= p->surfaces && i < OVL_SURFACES; ++i) {
        struct ovl_surface *const surface = &ovl_report.surfaces[i];
        const bool fresh = i == p->surfaces;
        if (!fresh && surface->hash != r->surface_hash)
            continue;
        bool equal = true;
        for (unsigned y = 0; y < OVL_HEIGHT; ++y)
            for (unsigned x = 0; x < OVL_WIDTH; ++x) {
                const uint16_t value = pixels[(y + OVL_CROP_Y) * PTP_PITCH + x + OVL_CROP_X];
                if (fresh)
                    surface->pixels[y][x] = value;
                else
                    equal &= surface->pixels[y][x] == value;
            }
        if (equal) {
            if (fresh) {
                ++p->surfaces;
                surface->hash = r->surface_hash;
            }
            r->surface = i;
            return;
        }
    }
    /* Diagnostic capacity is separate from the hardware verdict. */
}

static OVL_CODE bool ovl_visit(struct ovl_header *p, struct ovl_row *r, unsigned age)
{
    uint32_t primer_hash;
    if (!quiet() || !ptp_prime_height(&primer_hash, PTP_HEIGHT)) {
        r->flags |= BAD_SETUP;
        return false;
    }
    if (p->primer_hash && p->primer_hash != primer_hash)
        r->flags |= BAD_PAIR;
    p->primer_hash = primer_hash;
    r->command_hash = ovl_list(r);

    volatile uint32_t *const word = (void *)(uintptr_t)(0xa0000000u | p->watch);
    if (*word != NCC_CLEAR || (*mi & MI_DP))
        r->flags |= BAD_SETUP;
    if (r->kind == OVL_EARLY_TAG) {
        *word = OVL_TAG;
        fence();
    }
    dp[0] = p->start;
    fence();
    if (ovl_split(r->kind)) {
        const uint32_t cut = p->start + (OVL_SLOT + 2) * 4;
        struct overlap_sample opening = {.operation = OVERLAP_DRY};
        if (!ovl_offer(&opening, cut) ||
            !ovl_ack(cut, &r->split_current, &r->split_status, &r->split_pending, &r->split_ack)) {
            r->flags |= BAD_DMA | BAD_IRQ;
            return false;
        }
        p->split[r->kind == OVL_DRAINED ? r->geometry : OVL_GEOMETRIES + r->kind - OVL_PRESEED] = opening;
        if (!ovl_phase(&opening))
            r->flags |= BAD_PHASE;
        /* Waited for red and cleared DP. Leave RDP-written hidden coverage
           intact while extending END. Only the dedicated tag control writes. */
        r->split_word = *word;
        if (r->kind == OVL_PRESEED) {
            *word = OVL_TAG;
            fence();
        }
    }

    r->tap = (struct overlap_sample){
        .port = r->observer == OVL_CURRENT ? NCC_CURSOR : r->observer == OVL_IRQ ? (uintptr_t)mi : (uintptr_t)word,
        .age = age, .tag = OVL_TAG,
        .operation = r->observer == OVL_TAGGED ? OVERLAP_STORE :
                     r->observer == OVL_NO_STORE ? OVERLAP_DRY : OVERLAP_READ,
    };
    if (!ovl_offer(&r->tap, p->end)) {
        r->flags |= BAD_PHASE;
        return false;
    }
    if (!ovl_phase(&r->tap))
        r->flags |= BAD_PHASE;

    r->vi_after = vi[4];
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    const bool retired = ovl_ack(p->end, &r->current, &r->status, &r->pending, &r->ack);
    if (!retired || dp[0] != p->start || dp[1] != p->end)
        r->flags |= BAD_DMA | BAD_IRQ;
    if (!retired)
        return false;
    if (!quiet() || vi[0] || vi[9] || vi[10] != OVL_EMPTY_V || !(r->ri_after & 0x20000))
        r->flags |= BAD_SETUP;
    if (r->observer == OVL_CURRENT &&
        (r->tap.value < p->start || r->tap.value > p->end || (r->tap.value & 7)))
        r->flags |= BAD_DMA;

    const volatile uint32_t *const list = UncachedAddr(COMMANDS);
    const volatile uint32_t *const source = UncachedAddr((void *)(uintptr_t)(0x80000000u | PTP_SOURCE));
    if (hash(list, NCC_LIST_BYTES / 4) != r->command_hash ||
        list[-1] != NCC_LIST_GUARD || list[NCC_LIST_BYTES / 4] != NCC_LIST_GUARD ||
        hash(source, LB_LONG_BYTES / 4) != p->source_hash)
        r->flags |= BAD_RENDER;
    ovl_surface(p, r);
    return true;
}

static OVL_CODE bool ovl_trial(struct ovl_header *p, unsigned geometry, unsigned arm,
                               unsigned kind, unsigned observer, unsigned age)
{
    struct ovl_row *const r = &ovl_report.rows[p->complete++];
    *r = (struct ovl_row){.geometry = geometry, .arm = arm, .kind = kind,
                         .observer = observer, .surface = OVL_NO_SURFACE};
    const bool complete = ovl_visit(p, r, age);
    p->flags |= r->flags;
    if (kind < OVL_CONTROLS) {
        p->control[geometry][kind] = r->surface;
        if (r->surface == OVL_NO_SURFACE)
            return false;
    }
    return complete;
}

static OVL_CODE void ovl_controls(struct ovl_header *p)
{
    for (unsigned g = 0; g < OVL_GEOMETRIES; ++g) {
        uint32_t words[3];
        for (unsigned c = 0; c < 3; ++c) {
            const struct ovl_surface *const s = &ovl_report.surfaces[p->control[g][c]];
            const uint16_t *const pixel = &s->pixels[OVL_WATCH_Y - OVL_CROP_Y][OVL_WATCH_X - OVL_CROP_X];
            words[c] = ((uint32_t)pixel[0] << 16) | pixel[1];
        }
        if (words[OVL_RED] == NCC_CLEAR || (g == OVL_DISJOINT ?
            words[OVL_GREEN] != NCC_CLEAR || words[OVL_DRAINED] != words[OVL_RED] :
            words[OVL_GREEN] == NCC_CLEAR || words[OVL_DRAINED] == NCC_CLEAR ||
            words[OVL_RED] == words[OVL_GREEN] || words[OVL_RED] == words[OVL_DRAINED] ||
            words[OVL_GREEN] == words[OVL_DRAINED]))
            p->flags |= BAD_PAIR;
    }
}

static OVL_CODE void raster_overlap_dependencies(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    const unsigned profile = accu_test_argument();
    const bool reverse = profile == OVL_REVERSE;
    struct ovl_header *const p = &ovl_report.header;
    *p = (struct ovl_header){
        .magic = OVL_MAGIC, .version = 2, .reverse = reverse,
        .row_bytes = sizeof(struct ovl_row), .rows_offset = offsetof(struct ovl_packet, rows),
        .surfaces_offset = offsetof(struct ovl_packet, surfaces), .surface_bytes = sizeof(struct ovl_surface),
        .start = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NCC_LIST_BYTES,
        .color = PTP_COLOR, .pitch = PTP_PITCH, .watch = PTP_COLOR + 2 * (OVL_WATCH_Y * PTP_PITCH + OVL_WATCH_X),
        .tag = OVL_TAG, .crop_x = OVL_CROP_X, .crop_y = OVL_CROP_Y, .width = OVL_WIDTH, .height = OVL_HEIGHT,
    };
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    const size_t code_bytes = 4 * (accu_rdp_overlap_end - accu_rdp_overlap_code);
    if (code_bytes > ACCU_narrow_offer_code_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_rdp_overlap_code, code_bytes);
    p->source_hash = ptp_source();

    for (unsigned i = 0; i < OVL_GEOMETRIES; ++i) {
        const unsigned g = reverse ? OVL_GEOMETRIES - 1 - i : i;
        const unsigned controls = g == OVL_PARTIAL ? OVL_CONTROLS : OVL_DRAINED + 1;
        for (unsigned j = 0; j < controls; ++j) {
            const unsigned kind = reverse ? controls - 1 - j : j;
            if (!ovl_trial(p, g, 0, kind, OVL_NO_STORE, 64))
                goto export;
        }
    }
    p->calibration_count = p->complete;
    for (unsigned i = 0; i < p->calibration_count; ++i) {
        const struct ovl_row *const row = &ovl_report.rows[i];
        if (row->kind == OVL_DRAINED || row->kind == OVL_PRESEED) {
            const struct ovl_surface *const red = &ovl_report.surfaces[p->control[row->geometry][OVL_RED]];
            const uint16_t *const pixel = &red->pixels[OVL_WATCH_Y - OVL_CROP_Y][OVL_WATCH_X - OVL_CROP_X];
            if (row->split_word != (((uint32_t)pixel[0] << 16) | pixel[1]))
                p->flags |= BAD_PAIR;
        }
    }
    ovl_controls(p);

    if (!profile) {
        for (unsigned g = 0; g < OVL_GEOMETRIES; ++g)
            if (!ovl_trial(p, g, 2, OVL_PAIR, OVL_NO_STORE, 64))
                goto export;
        goto export;
    }

    const struct { const uint16_t *ages; unsigned n; } plans[] = {
        {ovl_color_ages, OVL_LEN(ovl_color_ages)}, {ovl_current_ages, OVL_LEN(ovl_current_ages)},
        {ovl_irq_ages, OVL_LEN(ovl_irq_ages)}, {ovl_tag_ages, OVL_LEN(ovl_tag_ages)},
        {ovl_tag_ages, OVL_LEN(ovl_tag_ages)},
    };
    for (unsigned i = 0; i < OVL_GEOMETRIES; ++i) {
        const unsigned g = reverse ? OVL_GEOMETRIES - 1 - i : i;
        for (unsigned j = 0; j < OVL_LEN(ovl_arms); ++j) {
            const unsigned arm = reverse ? OVL_LEN(ovl_arms) - 1 - j : j;
            const unsigned kinds = g == OVL_PARTIAL && !arm ? OVL_OBSERVERS : OVL_TAGGED;
            for (unsigned k = 0; k < kinds; ++k) {
                const unsigned observer = reverse ? kinds - 1 - k : k;
                const unsigned n = plans[observer].n;
                for (unsigned l = 0; l < n; ++l) {
                    const unsigned index = reverse ? n - 1 - l : l;
                    if (!ovl_trial(p, g, arm, OVL_PAIR, observer, plans[observer].ages[index]))
                        goto export;
                }
            }
        }
    }

export:
    C0_WRITE_STATUS(status);
    /* Move the exact surface pool adjacent to the completed records.
       The offsets describe both complete and early-exit packets. */
    p->surfaces_offset = p->rows_offset + p->row_bytes * p->complete;
    memmove((uint8_t *)p + p->surfaces_offset, ovl_report.surfaces, p->surfaces * p->surface_bytes);
    accu_probe_capture(OVL_ID, p,
                       p->surfaces_offset + p->surfaces * p->surface_bytes);
    accu_exact(result, p->flags, 0);
    const unsigned count = 3 * OVL_GEOMETRIES + 2 + OVL_GEOMETRIES * OVL_LEN(ovl_arms) *
                           (OVL_LEN(ovl_color_ages) + OVL_LEN(ovl_current_ages) + OVL_LEN(ovl_irq_ages)) +
                           2 * OVL_LEN(ovl_tag_ages);
    if (!p->flags)
        accu_exact(result, p->complete, profile ? count : 4 * OVL_GEOMETRIES + 2);
}

static const struct accu_parameter_range ovl_ranges[] = {
    {OVL_FORWARD, OVL_FORWARD, 1, "Forward overlap sweep"},
    {OVL_REVERSE, OVL_REVERSE, 1, "Reverse overlap sweep"},
};
static const struct accu_parameters ovl_parameters = {
    .ranges = ovl_ranges, .range_count = OVL_LEN(ovl_ranges),
};
const struct accu_test_meta accu_meta_1682 = {.parameters = &ovl_parameters};

ACCU_TEST_TABLE(accu_rdp_overlap_dependencies_tests) = {
    ACCU_EXPANSION_TEST(OVL_ID, "rdp.overlap-dependencies", raster_overlap_dependencies,
                              .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1682),
    {0},
};
