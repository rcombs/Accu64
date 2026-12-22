#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_cache_pressure_layout.h"
#include "rdp_test.h"
#include "rdp_triangle_pipeline_sample.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    TEST_ID = 1550, MAGIC = 0x44535734, /* DSW4 */
    PITCH = 320, LINES = 240, PIXELS = PITCH * LINES,
    START = 0x500000, PRIMER = 0x506000, COLOR = 0x508000, ZBUF = 0x730000,
    TEXTURE = 0x555000, SCAN = 0x560000,
    DRAWS = 16, TRI_WORDS = 44, TRI_BYTES = 4 * TRI_WORDS, WORDS = DRAWS * TRI_WORDS + 2,
    END = START + WORDS * 4, X = 32, Y = 8, ROWS = 24, MAX_WIDTH = 16,
    MODE_HI = 0xef882c3f, MODE_LO = 0x00442478,
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE = 0x772,
    INITIAL_Z = 0x59000000, STEP_Z = 0x00400000, FINAL_Z = 0x3900 - (DRAWS - 1) * 0x40,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DPC = 4, BAD_RENDER = 8, BAD_PAIR = 16,
    IRQ = 1, OBSERVERS = 2, VISITS = 2,
};

struct profile { uint8_t width, midpoint, walk, mirror, reject; };
#define ZPAIR(w, y, s, m) {w, y, s, m, 0}, {w, y, s, m, 1}
#define GEOMETRY(w, y) ZPAIR(w, y, 0, 0), ZPAIR(w, y, 1, 0), ZPAIR(w, y, 0, 1), ZPAIR(w, y, 1, 1)
static const struct profile profiles[] = {GEOMETRY(8, 12), GEOMETRY(16, 12), GEOMETRY(8, 4)};
#undef GEOMETRY
#undef ZPAIR
enum { PROFILES = sizeof profiles / sizeof *profiles, PER_VISIT = PROFILES * OBSERVERS };

struct geometry {
    uint32_t width, midpoint, mirror;
    int32_t major_step, upper_step, lower_x, lower_step;
};
struct span { int32_t left, right; uint32_t origin, color, depth, color_qwords, depth_qwords; };
struct row {
    uint32_t visit, profile, observer, flags, reject;
    uint32_t command_hash, color_hash, z_hash, pixels, z_pixels, guards;
    uint32_t ri_before, ri_after, sp_before, sp_after;
    uint32_t start, end, current, status, pending, ack;
    struct pipe_sample sample;
    struct geometry geometry;
    struct span span[ROWS];
};
struct packet {
    uint32_t magic, version, count, completed, flags, stride, profiles, per_visit;
    uint32_t command, end, color, depth, texture, scan, sampler, live;
    uint32_t pitch, x, y, draws, bytes, mode_hi, mode_lo, phase, age, step, vi[8];
    struct row rows[VISITS * PER_VISIT];
};

#define WORK (*(struct pipe_sample *)ACCU_SCRATCH(cache_pressure_live))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define CODE ((void *)ACCU_SCRATCH(cache_pressure_code))
extern const uint32_t accu_depth_interior_image[];

_Static_assert(sizeof(struct pipe_sample) == TP_LIVE_BYTES && offsetof(struct pipe_sample, cuts) == TP_RESULTS &&
    offsetof(struct row, sample) == 84 && offsetof(struct row, span) == 416 && sizeof(struct row) == 1088 &&
    offsetof(struct packet, rows) == 136 && sizeof REPORT + 64 <= ACCU_probe_packet_BYTES &&
    TP_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && TP_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES,
    "DSW4 packet and fixed scratch sampler");
_Static_assert(END < PRIMER && PRIMER + 128 < COLOR - 32 && COLOR + PIXELS * 2 + 32 < TEXTURE &&
    TEXTURE + 64 < SCAN && SCAN + PIXELS * 2 < ZBUF - 32 && COLOR / 0x200000 != ZBUF / 0x200000 &&
    X > MAX_WIDTH + ROWS / 2 && X + MAX_WIDTH + ROWS / 2 < PITCH && Y + ROWS < LINES &&
    MAX_WIDTH + 2 < 32, "DSW4 split planes and mask bounds");

#include "rdp_split_depth_setup.inc"

static struct geometry shape_for(const struct profile *p)
{
    const int32_t sign = p->mirror ? -1 : 1;
    const int32_t major_step = p->walk ? sign * 0x8000 : 0;
    const int32_t width = p->width * 0x10000;
    /* Eight aligned 16.16 units keep the per-quarter steps exact at
     * the RDP's edge precision. Both mirrored slopes round toward zero. */
    const int32_t upper = width / (8 * p->midpoint) * 8;
    const int32_t lower = width / (8 * (ROWS - p->midpoint)) * 8;
    return (struct geometry){p->width, p->midpoint, p->mirror,
        major_step, major_step + sign * upper,
        (X << 16) + p->midpoint * major_step + sign * width,
        major_step - sign * lower};
}

static void init_plane(const struct row *r, uint32_t address)
{
    uint32_t *const plane = cached(address - 32);
    const uint32_t value = address == COLOR ? BG : r->reject ? 0 : FAR_Z;
    for (unsigned i = 0; i < 8; ++i) {
        plane[i] = GUARD * 0x10001u;
        plane[8 + PIXELS / 2 + i] = GUARD * 0x10001u;
    }
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        plane[8 + i] = value * 0x10001u;

    data_cache_hit_writeback_invalidate(plane, PIXELS * 2 + 64);
}

static void generate(struct row *r)
{
    uint32_t *const list = cached(START);
    const struct geometry *const g = &r->geometry;
    const uint32_t y_mid = (Y + g->midpoint) * 4;
    for (unsigned i = 0; i < DRAWS; ++i) {
        const uint32_t tri[TRI_WORDS] = {
            [0] = 0x0f000000 | (g->mirror ? 0 : 0x00800000) | ((Y + ROWS) * 4),
            [1] = y_mid << 16 | (Y * 4),
            [2] = g->lower_x, [3] = g->lower_step, [4] = X << 16, [5] = g->major_step,
            [6] = X << 16, [7] = g->upper_step,
            [8] = i ? 0x000000f0 : 0x00f00000, [9] = 0xff, [25] = 0x00010000,
            [40] = INITIAL_Z - i * STEP_Z,
        };

        memcpy(list + i * TRI_WORDS, tri, sizeof tri);
    }
    list[WORDS - 2] = 0xe9000000;
    list[WORDS - 1] = 0;
    r->command_hash = hash(list, WORDS);
    data_cache_hit_writeback(list, WORDS * 4);
    dma_barrier();
}

static int32_t minimum(int32_t a, int32_t b) { return a < b ? a : b; }
static int32_t maximum(int32_t a, int32_t b) { return a > b ? a : b; }

/* Inspect interior and edge pixels separately. A change in span coverage can look
 * like a depth failure if only the boundary is sampled. */
static void inspect(struct row *r)
{
    const struct geometry *const g = &r->geometry;
    const volatile uint16_t *const c_guard = UncachedAddr(cached(COLOR - 32));
    const volatile uint16_t *const z_guard = UncachedAddr(cached(ZBUF - 32));
    const volatile uint16_t *const c = c_guard + 16, *const z = z_guard + 16;
    const uint16_t start_z = r->reject ? 0 : FAR_Z;
    for (unsigned i = 0; i < 16; ++i)
        r->guards += c_guard[i] != GUARD || z_guard[i] != GUARD ||
            c[PIXELS + i] != GUARD || z[PIXELS + i] != GUARD;

    for (unsigned y = 0; y < LINES; ++y) {
        const unsigned j = y - Y;
        struct span *const s = j < ROWS ? &r->span[j] : NULL;
        unsigned outer_right = 0, inner_left = 0, inner_right = 0;
        if (s) {
            const int32_t row = j;
            const bool upper = j < g->midpoint;
            const int32_t minor_step = upper ? g->upper_step : g->lower_step;
            const int32_t major = (X << 16) + row * g->major_step;
            const int32_t minor = upper ? (X << 16) + row * minor_step :
                g->lower_x + (row - (int32_t)g->midpoint) * minor_step;
            const int32_t last_major = major + 3 * (g->major_step >> 2);
            const int32_t last_minor = minor + 3 * (minor_step >> 2);
            s->left = g->mirror ? minor : major;
            s->right = g->mirror ? major : minor;
            const int32_t last_left = g->mirror ? last_minor : last_major;
            const int32_t last_right = g->mirror ? last_major : last_minor;
            s->origin = minimum(s->left, last_left) >> 16;
            outer_right = (maximum(s->right, last_right) + 0xffff) >> 16;
            inner_left = (maximum(s->left, last_left) + 0xffff) >> 16;
            inner_right = minimum(s->right, last_right) >> 16;
        }

        for (unsigned x = 0; x < PITCH; ++x) {
            const unsigned i = y * PITCH + x;
            const bool painted = c[i] != BG;
            const uint16_t depth = z[i];
            const bool written = depth != start_z;
            r->pixels += painted;
            r->z_pixels += written;
            if (!painted && !written) {
                if (s && !r->reject && x >= inner_left && x < inner_right)
                    r->flags |= BAD_RENDER;
                continue;
            }
            if (!s || x < s->origin || x >= outer_right || r->reject || !painted || !written || depth != FINAL_Z) {
                r->flags |= BAD_RENDER;
                continue;
            }
            const unsigned lane = x - s->origin, word = x / 4 - s->origin / 4;
            s->color |= 1u << lane;
            s->depth |= 1u << lane;
            s->color_qwords |= 1u << word;
            s->depth_qwords |= 1u << word;
        }
    }
    r->color_hash = hash(UncachedAddr(cached(COLOR)), PIXELS / 2);
    r->z_hash = hash(UncachedAddr(cached(ZBUF)), PIXELS / 2);

    if (r->guards || r->pixels != r->z_pixels || (!r->reject && !r->pixels) ||
            hash(UncachedAddr(cached(START)), WORDS) != r->command_hash)
        r->flags |= BAD_RENDER;
}

#include "rdp_split_depth_capture.inc"

static void check_pairs(struct packet *p)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned i = 0; i < PER_VISIT; ++i) {
            const struct pipe_sample *const s = &p->rows[visit * PER_VISIT + i].sample;
            if (s->offer_lo - s->edge_hi > lo)
                lo = s->offer_lo - s->edge_hi;
            if (s->offer_hi - s->edge_lo < hi)
                hi = s->offer_hi - s->edge_lo;
        }

        if (lo > hi)
            p->flags |= BAD_PHASE;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        const unsigned arm = r->profile * OBSERVERS;
        const struct row *const a = &p->rows[arm];
        if (r->command_hash != a->command_hash || r->color_hash != a->color_hash || r->z_hash != a->z_hash ||
                memcmp(r->span, a->span, sizeof r->span) ||
                r->command_hash != p->rows[(r->profile ^ 1) * OBSERVERS].command_hash)
            p->flags |= BAD_PAIR;
    }
}

static void depth_interior(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);
    struct packet *const p = &REPORT;
    *p = (struct packet){
        .magic = MAGIC, .version = 1, .count = VISITS * PER_VISIT, .stride = sizeof(struct row),
        .profiles = PROFILES, .per_visit = PER_VISIT, .command = START, .end = END,
        .color = COLOR, .depth = ZBUF, .texture = TEXTURE, .scan = SCAN,
        .sampler = (uintptr_t)CODE, .live = (uintptr_t)&WORK,
        .pitch = PITCH, .x = X, .y = Y, .draws = DRAWS, .bytes = WORDS * 4,
        .mode_hi = MODE_HI, .mode_lo = MODE_LO, .phase = PRESS_BEAM, .age = PRESS_LAUNCH, .step = TP_STEP,
    };

    if (!quiet() || !setup_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    const unsigned regs[] = {0, 1, 2, 6, 9, 10, 12, 13};
    for (unsigned i = 0; i < sizeof regs / sizeof *regs; ++i)
        p->vi[i] = vi[regs[i]];
    accu_install_code(CODE, accu_depth_interior_image, TP_CODE_BYTES);
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned arm = i < PER_VISIT ? i : p->count - 1 - i;

        const struct profile *const a = &profiles[arm / OBSERVERS];
        struct row *const r = &p->rows[p->completed++];
        *r = (struct row){.visit = i / PER_VISIT, .profile = arm / OBSERVERS, .observer = arm % OBSERVERS,
            .reject = a->reject, .geometry = shape_for(a)};
        capture(r);
        p->flags |= r->flags;
        if (r->flags & (BAD_SETUP | BAD_DPC | BAD_PHASE))
            break;
    }

    if (!p->flags)
        check_pairs(p);
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(TEST_ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->completed, p->count);
}

ACCU_TEST_TABLE(accu_rdp_depth_interior_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.depth-interior-edge", depth_interior,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
