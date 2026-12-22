#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_cache_pressure_layout.h"
#include "rdp_test.h"
#include "rdp_triangle_pipeline_sample.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    TEST_ID = 1548, MAGIC = 0x44535733, /* DSW3 */
    PITCH = 320, LINES = 240, PIXELS = PITCH * LINES,
    START = 0x500000, PRIMER = 0x506000, COLOR = 0x508000, ZBUF = 0x730000,
    TEXTURE = 0x555000, SCAN = 0x560000,
    DRAWS = 16, TRI_WORDS = 44, TRI_BYTES = 4 * TRI_WORDS, WORDS = DRAWS * TRI_WORDS + 2,
    END = START + WORDS * 4, X = 16, Y = 8, Y_SECOND = 40, MAX_ROWS = 24,
    MODE_HI = 0xef882c3f, MODE_LO = 0x00442478,
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE = 0x772,
    INITIAL_Z = 0x59000000, STEP_Z = 0x00400000, DEPTH_FIRST = 0x3900,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DPC = 4, BAD_RENDER = 8, BAD_PAIR = 16,
    IRQ = 1, OBSERVERS = 2, SINGLE = 0, BLOCKED, INTERLEAVED,
};

struct profile { uint8_t width, height, walk, half, order, reject; };
#define ZPAIR(w, n, x, h, o) {w, n, x, h, o, 0}, {w, n, x, h, o, 1}
#define TAPER(w, n, h) ZPAIR(w, n, 0, h, SINGLE), ZPAIR(w, n, 1, h, SINGLE)
static const struct profile profiles[] = {
    TAPER(8, 12, 0), TAPER(8, 24, 0), TAPER(8, 24, 1), TAPER(16, 24, 0),
    ZPAIR(8, 12, 1, 0, BLOCKED), ZPAIR(8, 12, 1, 0, INTERLEAVED),
};
#undef TAPER
#undef ZPAIR
enum { PROFILES = sizeof profiles / sizeof *profiles, PER_VISIT = PROFILES * OBSERVERS, VISITS = 2 };

struct shape {
    uint32_t top, height, width, left, count;
    int32_t left_step, right_step;
};
struct span { uint32_t left, right, color, depth, color_qwords, depth_qwords; };
struct row {
    uint32_t visit, profile, observer, flags, reject, order, shapes;
    uint32_t command_hash, color_hash, z_hash, pixels, z_pixels, guards;
    uint32_t ri_before, ri_after, sp_before, sp_after;
    uint32_t start, end, current, status, pending, ack;
    struct pipe_sample sample;
    struct shape shape[2];
    struct span span[2][MAX_ROWS];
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

extern const uint32_t accu_thin_depth_image[];

_Static_assert(sizeof(struct pipe_sample) == TP_LIVE_BYTES && offsetof(struct pipe_sample, cuts) == TP_RESULTS &&
    offsetof(struct row, sample) == 92 && offsetof(struct row, span) == 452 && sizeof(struct row) == 1604 &&
    offsetof(struct packet, rows) == 136 && sizeof REPORT + 64 <= ACCU_probe_packet_BYTES &&
    TP_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && TP_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES,
    "DSW3 packet and fixed scratch sampler");
_Static_assert(END < PRIMER && PRIMER + 128 < COLOR - 32 && COLOR + PIXELS * 2 + 32 < TEXTURE &&
    TEXTURE + 64 < SCAN && SCAN + PIXELS * 2 < ZBUF - 32 && COLOR / 0x200000 != ZBUF / 0x200000 &&
    X + MAX_ROWS + 17 < PITCH && Y + MAX_ROWS <= Y_SECOND && Y_SECOND + MAX_ROWS < LINES,
    "DSW3 non-overlapping footprints and split planes");

#include "rdp_split_depth_setup.inc"

static struct shape shape_for(const struct profile *p, unsigned top, unsigned height, unsigned count)
{
    const int32_t walk = p->walk << 16;
    /* Round the narrowing step upward. The final nominal row is within
     * one subpixel LSB per row of the one-pixel right-edge target. */
    const int32_t taper = (((p->width - 1) << 16) + height - 2) / (height - 1);
    return (struct shape){top, height, p->width, (X << 16) + (p->half << 15),
                         count, walk, walk - taper};
}

static void seed_plane(uint32_t address, uint32_t fill)
{
    uint32_t *const plane = cached(address - 32);
    for (unsigned i = 0; i < 8; ++i) {
        plane[i] = GUARD * 0x10001u;
        plane[8 + PIXELS / 2 + i] = GUARD * 0x10001u;
    }
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        plane[8 + i] = fill;

    data_cache_hit_writeback_invalidate(plane, PIXELS * 2 + 64);
}

static void init_plane(const struct row *r, uint32_t address)
{
    const uint32_t value = address == COLOR ? BG : r->reject ? 0 : FAR_Z;
    seed_plane(address, value * 0x10001u);
}

static void write_taper(uint32_t *dst, const struct shape *g, unsigned draw, unsigned ordinal)
{
    const uint32_t top = g->top * 4, bottom = (g->top + g->height) * 4;
    const uint32_t right = g->left + (g->width << 16);
    const uint32_t tri[TRI_WORDS] = {
        [0] = 0x0f800000 | bottom, [1] = bottom << 16 | top,
        [2] = right, [3] = g->right_step, [4] = g->left, [5] = g->left_step,
        [6] = right, [7] = g->right_step,
        [8] = draw ? 0x000000f0 : 0x00f00000, [9] = 0xff, [25] = 0x00010000,
        [40] = INITIAL_Z - ordinal * STEP_Z,
    };

    memcpy(dst, tri, sizeof tri);
}

static void generate(struct row *r)
{
    uint32_t *const list = cached(START);
    unsigned ordinal[2] = {0};
    for (unsigned i = 0; i < DRAWS; ++i) {
        const unsigned which = r->order == INTERLEAVED ? i & 1 :
            r->order == BLOCKED && i >= DRAWS / 2;
        write_taper(list + i * TRI_WORDS, &r->shape[which], i, ordinal[which]++);
    }
    list[WORDS - 2] = 0xe9000000;
    list[WORDS - 1] = 0;
    r->command_hash = hash(list, WORDS);

    data_cache_hit_writeback(list, WORDS * 4);
    dma_barrier();
}

static void inspect(struct row *r)
{
    const volatile uint16_t *const c_guard = UncachedAddr(cached(COLOR - 32));
    const volatile uint16_t *const z_guard = UncachedAddr(cached(ZBUF - 32));
    const volatile uint16_t *const c = c_guard + 16, *const z = z_guard + 16;
    const uint16_t start_z = r->reject ? 0 : FAR_Z;
    for (unsigned i = 0; i < 16; ++i)
        r->guards += c_guard[i] != GUARD || z_guard[i] != GUARD ||
            c[PIXELS + i] != GUARD || z[PIXELS + i] != GUARD;

    unsigned which = 0;
    for (unsigned y = 0; y < LINES; ++y) {
        if (r->shapes > 1 && y >= r->shape[1].top)
            which = 1;
        const struct shape *const g = &r->shape[which];
        const unsigned j = y - g->top;
        struct span *const s = j < g->height ? &r->span[which][j] : NULL;
        unsigned left = 0, outer_right = 0, inner_left = 0, inner_right = 0;
        if (s) {
            s->left = g->left + (int32_t)j * g->left_step;
            s->right = g->left + (g->width << 16) + (int32_t)j * g->right_step;
            const int32_t swept_right = s->right + 3 * (g->right_step / 4);
            const int32_t swept_left = s->left + 3 * (g->left_step / 4);
            left = s->left >> 16;
            const int32_t right = s->right;
            outer_right = ((swept_right > right ? swept_right : right) + 0xffff) >> 16;
            inner_left = (swept_left + 0xffff) >> 16;
            inner_right = (swept_right < right ? swept_right : right) >> 16;
        }

        const unsigned final_z = DEPTH_FIRST - (g->count - 1) * 0x40;
        for (unsigned x = 0; x < PITCH; ++x) {
            const unsigned i = y * PITCH + x;
            const uint16_t pixel = c[i], depth = z[i];
            const bool painted = pixel != BG, written = depth != start_z;
            r->pixels += painted;
            r->z_pixels += written;
            if (!painted && !written) {
                if (s && !r->reject && x >= inner_left && x < inner_right)
                    r->flags |= BAD_RENDER;
                continue;
            }
            if (!s || x < left || x >= outer_right || r->reject || !painted || !written || depth != final_z) {
                r->flags |= BAD_RENDER;
                continue;
            }
            const unsigned lane = x - left, word = x / 4 - left / 4;
            s->color |= 1u << lane;
            s->depth |= 1u << lane;
            s->color_qwords |= 1u << word;
            s->depth_qwords |= 1u << word;
        }

        if (s && !r->reject && !s->color)
            r->flags |= BAD_RENDER;
    }
    r->color_hash = hash(UncachedAddr(cached(COLOR)), PIXELS / 2);
    r->z_hash = hash(UncachedAddr(cached(ZBUF)), PIXELS / 2);
    if (r->guards || r->pixels != r->z_pixels || (!r->reject && !r->pixels) ||
            hash(UncachedAddr(cached(START)), WORDS) != r->command_hash)
        r->flags |= BAD_RENDER;
}

#include "rdp_split_depth_capture.inc"

static const struct row *find_row(const struct packet *p, unsigned visit, unsigned profile, unsigned observer)
{
    const unsigned arm = profile * OBSERVERS + observer;
    return &p->rows[visit ? VISITS * PER_VISIT - 1 - arm : arm];
}

/* Verify that the two surfaces agree before comparing costs. Even a one-pixel
 * coverage difference changes the work on a thin row. */
static bool same_surface(const struct row *a, const struct row *b)
{
    return a->color_hash == b->color_hash && a->z_hash == b->z_hash &&
        !memcmp(a->span, b->span, sizeof a->span);
}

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
    for (unsigned profile = 0; profile < PROFILES; ++profile) {
        const struct row *const a = find_row(p, 0, profile, 0);
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned obs = 0; obs < OBSERVERS; ++obs) {
                const struct row *const b = find_row(p, visit, profile, obs);
                if (a->command_hash != b->command_hash || !same_surface(a, b))
                    p->flags |= BAD_PAIR;
            }

        if (a->command_hash != find_row(p, 0, profile ^ 1, 0)->command_hash)
            p->flags |= BAD_PAIR;
        if (a->order == INTERLEAVED && !same_surface(a, find_row(p, 0, profile - 2, 0)))
            p->flags |= BAD_PAIR;
    }
}

static void thin_depth(struct accu_result *result)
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
    accu_install_code(CODE, accu_thin_depth_image, TP_CODE_BYTES);
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned arm = i < PER_VISIT ? i : p->count - 1 - i;

        const struct profile *const a = &profiles[arm / OBSERVERS];
        struct row *const r = &p->rows[p->completed++];
        const bool mixed = a->order != SINGLE;
        *r = (struct row){
            .visit = i / PER_VISIT, .profile = arm / OBSERVERS, .observer = arm % OBSERVERS,
            .reject = a->reject, .order = a->order, .shapes = 1 + mixed,
            .shape = {shape_for(a, Y, a->height, mixed ? DRAWS / 2 : DRAWS)},
        };
        if (mixed)
            r->shape[1] = shape_for(a, Y_SECOND, MAX_ROWS, DRAWS / 2);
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

#include "rdp_opaque_taper.inc"

ACCU_TEST_TABLE(accu_rdp_thin_depth_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.varying-thin-depth-rows", thin_depth,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {OT_ID, "rdp.split-plane-opaque-taper (Count)", opaque_taper, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2484},
    {0},
};
