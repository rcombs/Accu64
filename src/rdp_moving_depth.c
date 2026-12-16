#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_cache_pressure_layout.h"
#include "rdp_test.h"
#include "rdp_triangle_pipeline_sample.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>
#include <string.h>

enum {
    TEST_ID = 1545, MAGIC = 0x44535732, /* DSW2 */
    PITCH = 320, LINES = 240, PIXELS = PITCH * LINES,
    START = 0x500000, PRIMER = 0x506000, COLOR = 0x508000, ZBUF = 0x730000,
    TEXTURE = 0x555000, SCAN = 0x560000,
    DRAWS = 16, TRI_WORDS = 44, TRI_BYTES = 4 * TRI_WORDS, WORDS = DRAWS * TRI_WORDS + 2,
    END = START + WORDS * 4, X = 16, Y = 8, MAX_ROWS = 32,
    MODE_HI = 0xef882c3f, MODE_LO = 0x00442478,
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE = 0x772,
    INITIAL_Z = 0x59000000, STEP_Z = 0x00400000, FINAL_Z = 0x3900 - (DRAWS - 1) * 0x40,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DPC = 4, BAD_RENDER = 8, BAD_PAIR = 16,
    CURRENT = 0, IRQ, OBSERVERS, PASS = 0, REJECT, MIXED, TAPER = -0x6000,
};

struct profile { uint8_t width, rows, shift, advance, history, taper; };
#define BAND(w, n, x, dx) {w, n, x, dx, PASS, 0}, {w, n, x, dx, REJECT, 0}
#define BANDS(w, n, x) BAND(w, n, x, 0), BAND(w, n, x, 1), BAND(w, n, x, 4)
static const struct profile profiles[] = {
    BANDS(12, 20, 0), BANDS(12, 20, 1),
    BANDS(16, 20, 0), BANDS(16, 20, 1),
    BANDS(16, 32, 0),
    {16, 32, 0, 0, PASS, 1}, {16, 32, 0, 0, MIXED, 1},
};
#undef BANDS
#undef BAND

enum { PROFILES = sizeof profiles / sizeof *profiles, PER_VISIT = PROFILES * OBSERVERS, VISITS = 2 };

struct span {
    uint32_t left, right, color, depth, color_qwords, depth_qwords;
};
struct row {
    uint32_t visit, profile, observer, flags, width, height, shift, advance, history, taper;
    uint32_t command_hash, color_hash, z_hash, pixels, z_pixels, guards;
    uint32_t ri_before, ri_after, sp_before, sp_after;
    uint32_t start, end, current, status, pending, ack;
    struct pipe_sample sample;
    struct span span[MAX_ROWS];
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

extern const uint32_t accu_moving_depth_image[];

_Static_assert(sizeof(struct pipe_sample) == TP_LIVE_BYTES &&
    offsetof(struct pipe_sample, cuts) == TP_RESULTS && offsetof(struct pipe_sample, offer_lo) == TP_OFFER &&
    offsetof(struct row, sample) == 104 && offsetof(struct row, span) == 408 && sizeof(struct row) == 1176 &&
    offsetof(struct packet, rows) == 136 && sizeof REPORT + 64 <= ACCU_probe_packet_BYTES &&
    TP_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && TP_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES,
    "DSW2 fixed scratch and mailbox");
_Static_assert(END < PRIMER && PRIMER + 128 < COLOR - 32 && COLOR + PIXELS * 2 + 32 < TEXTURE &&
    TEXTURE + 64 < SCAN && SCAN + PIXELS * 2 < ZBUF - 32 &&
    COLOR / 0x200000 != ZBUF / 0x200000 &&
    X + 1 + 4 * (MAX_ROWS - 1) + 16 < PITCH && Y + MAX_ROWS < LINES,
    "DSW2 disjoint surfaces, split placement and bounded edge motion");

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static inline uint32_t *cached(uint32_t address)
{
    return (void *)(uintptr_t)(address | 0x80000000u);
}

static uint32_t hash(const volatile uint32_t *w, unsigned count)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        h = (h ^ w[i]) * 16777619u;
    return h;
}

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static uint32_t clear_depth(const struct row *r, unsigned y)
{
    return r->history == REJECT ||
        (r->history == MIXED && y >= Y && y < Y + r->height && ((y - Y) & 1)) ? 0 : FAR_Z;
}

static void init_plane(const struct row *r, uint32_t address)
{
    uint32_t *const plane = cached(address - 32);
    for (unsigned i = 0; i < 8; ++i) {
        plane[i] = GUARD * 0x10001u;
        plane[8 + PIXELS / 2 + i] = GUARD * 0x10001u;
    }
    for (unsigned y = 0; y < LINES; ++y) {
        const uint32_t value = address == COLOR ? BG : clear_depth(r, y);
        for (unsigned x = 0; x < PITCH / 2; ++x)
            plane[8 + y * PITCH / 2 + x] = value * 0x10001u;
    }
    data_cache_hit_writeback_invalidate(plane, PIXELS * 2 + 64);
}

static bool setup_video(void)
{
    static const uint32_t mode[] = {
        0x13016, SCAN, PITCH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0x006c02ec, 0x002501ff, 0x000e0204, 512, 1024,
    };
    uint32_t *const tex = cached(TEXTURE), *const scan = cached(SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PIXELS * 2);
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static bool prime(void)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (PITCH * 4 << 12) | LINES * 4,
        0xff100000 | (PITCH - 1), COLOR, 0xfe000000, ZBUF, MODE_HI, MODE_LO,
        0xfd100007, TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    memcpy(cached(PRIMER), list, sizeof list);
    data_cache_hit_writeback(cached(PRIMER), sizeof list);
    dma_barrier();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof list;
    dma_barrier();
    const bool done = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return done && dpc[DPC_CURRENT] == PRIMER + sizeof list &&
        !(dpc[DPC_STATUS] & DPC_IDLE) && !(*mi_interrupt & MI_DP);
}

static void generate(struct row *r)
{
    uint32_t *const list = cached(START);
    const uint32_t x = (X + r->shift) << 16, width = r->width << 16;
    const uint32_t bottom = (Y + r->height) * 4, top = Y * 4;
    const uint32_t left_slope = r->advance << 16, right_slope = r->taper ? (uint32_t)TAPER : left_slope;
    uint32_t tri[TRI_WORDS] = {
        [0] = 0x0f800000 | bottom, [1] = bottom << 16 | top,
        [2] = x + width, [3] = right_slope, [4] = x, [5] = left_slope,
        [6] = x + width, [7] = right_slope,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000,
        [40] = INITIAL_Z,
    };
    for (unsigned i = 0; i < DRAWS; ++i) {
        memcpy(list + i * TRI_WORDS, tri, sizeof tri);
        tri[8] = 0x000000f0;
        tri[40] -= STEP_Z;
    }
    list[WORDS - 2] = 0xe9000000;
    list[WORDS - 1] = 0;
    r->command_hash = hash(list, WORDS);
    data_cache_hit_writeback(list, WORDS * 4);
    dma_barrier();
}

static void inspect(struct row *r)
{
    /* The four RDP subpixel rows extend the swept edge by up to 3/4 of the step. */
    const unsigned swept_width = r->width + (3 * r->advance + 3) / 4;
    const volatile uint16_t *const color_guard = UncachedAddr(cached(COLOR - 32));
    const volatile uint16_t *const depth_guard = UncachedAddr(cached(ZBUF - 32));
    const volatile uint16_t *const color = color_guard + 16, *const z = depth_guard + 16;
    const volatile uint32_t *const list = UncachedAddr(cached(START));
    for (unsigned i = 0; i < 16; ++i)
        r->guards += color_guard[i] != GUARD || depth_guard[i] != GUARD ||
            color[PIXELS + i] != GUARD || z[PIXELS + i] != GUARD;
    for (unsigned j = 0; j < r->height; ++j) {
        struct span *const s = &r->span[j];
        s->left = X + r->shift + r->advance * j;
        s->right = ((s->left + r->width) << 16) + (r->taper ? (uint32_t)TAPER * j : 0);
    }
    for (unsigned y = 0; y < LINES; ++y) {
        const bool inside_y = y >= Y && y < Y + r->height;
        const uint32_t start_z = clear_depth(r, y);
        for (unsigned x = 0; x < PITCH; ++x) {
            const unsigned i = y * PITCH + x;
            const uint16_t cv = color[i], zv = z[i];
            const bool painted = cv != BG, written = zv != start_z;
            r->pixels += painted;
            r->z_pixels += written;
            if (!painted && !written)
                continue;
            struct span *const s = inside_y ? &r->span[y - Y] : NULL;
            if (!s || x < s->left || x - s->left >= swept_width ||
                    !start_z || !painted || !written || zv != FINAL_Z) {
                r->flags |= BAD_RENDER;
                continue;
            }
            const unsigned lane = x - s->left, word = x / 4 - s->left / 4;
            s->color |= (uint32_t)painted << lane;
            s->depth |= (uint32_t)written << lane;
            s->color_qwords |= (uint32_t)painted << word;
            s->depth_qwords |= (uint32_t)written << word;
        }
    }
    for (unsigned y = 0; y < r->height; ++y) {
        const struct span *const s = &r->span[y];
        if (!clear_depth(r, Y + y)) {
            if (s->color || s->depth)
                r->flags |= BAD_RENDER;
        } else if (!r->taper) {
            if (s->color != (1u << swept_width) - 1 || s->depth != s->color)
                r->flags |= BAD_RENDER;
        } else {
            const unsigned cover = __builtin_popcount(s->color);
            const unsigned span = (s->right >> 16) - s->left;
            if (s->color != ((1u << cover) - 1) || s->depth != s->color ||
                    cover < span || cover > span + 1)
                r->flags |= BAD_RENDER;
        }
    }
    r->color_hash = hash(UncachedAddr(cached(COLOR)), PIXELS / 2);
    r->z_hash = hash(UncachedAddr(cached(ZBUF)), PIXELS / 2);
    if (r->guards || r->pixels != r->z_pixels || hash(list, WORDS) != r->command_hash)
        r->flags |= BAD_RENDER;
}

static void capture(struct row *r)
{
    if (!quiet() || !prime()) {
        r->flags = BAD_SETUP;
        return;
    }
    init_plane(r, COLOR);
    init_plane(r, ZBUF);
    generate(r);
    const bool irq = r->observer == IRQ;
    WORK = (struct pipe_sample){
        .start = START, .end = END, .port = irq ? (uintptr_t)mi_interrupt : (uintptr_t)&dpc[DPC_CURRENT],
        .mask = irq ? MI_DP : 0xffffff, .targets = irq ? 1 : TP_CUTS,
        .target = {irq ? MI_DP : START + 8, START + TRI_BYTES / 2, START + TRI_BYTES,
                   START + (DRAWS / 2) * TRI_BYTES, END - 8, END},
    };
    r->ri_before = *ri;
    r->sp_before = *sp_status;
    ((void (*)(struct pipe_sample *))CODE)(&WORK);
    r->sample = WORK;
    const bool drained = accu_rdp_wait_dp();
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->pending = *mi_interrupt;
    r->sp_after = *sp_status;
    if (drained && !(r->status & DPC_BUSY))
        r->ri_after = *ri;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!drained || r->start != START || r->end != END || r->current != END ||
            (r->status & DPC_IDLE) || !(r->pending & MI_DP) || (r->ack & MI_DP) || !quiet())
        r->flags |= BAD_DPC;
    const struct pipe_sample *const s = &r->sample;
    if ((s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
            s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
            s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64 ||
            r->sp_before != r->sp_after || !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;
    if (s->seen != s->targets || !s->polls || s->endpoint_end != END)
        r->flags |= BAD_DPC;
    for (unsigned i = 0; i < s->seen; ++i) {
        const struct pipe_cut *const cut = &s->cuts[i];
        if ((cut->first.value & s->mask) < cut->target ||
                (cut->last.hi && (cut->last.value & s->mask) >= cut->target) ||
                cut->target != s->target[i] || cut->first.hi - s->offer_hi >= TP_LIMIT ||
                (!irq && (cut->first.value > END || (cut->first.value & 7))))
            r->flags |= BAD_DPC;
    }
    if (!(r->flags & BAD_DPC))
        inspect(r);
}

static void check_pairs(struct packet *p)
{
    int32_t lo[VISITS] = {0}, hi[VISITS] = {INT32_MAX, INT32_MAX};
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct row *const a = &p->rows[i];
        const struct pipe_sample *const c = &a->sample;
        const unsigned v = a->visit;
        const int32_t earliest = (int32_t)(c->offer_lo - c->edge_hi);
        const int32_t latest = (int32_t)(c->offer_hi - c->edge_lo);
        if (earliest > lo[v])
            lo[v] = earliest;
        if (latest < hi[v])
            hi[v] = latest;
        if (lo[v] > hi[v])
            p->flags |= BAD_PHASE;

        for (unsigned j = 0; j < i; ++j) {
            const struct row *const b = &p->rows[j];
            if (a->width != b->width || a->height != b->height || a->shift != b->shift ||
                    a->advance != b->advance || a->taper != b->taper)
                continue;
            if (a->command_hash != b->command_hash)
                p->flags |= BAD_PAIR;
            if (a->history == b->history && (a->color_hash != b->color_hash || a->z_hash != b->z_hash ||
                    memcmp(a->span, b->span, sizeof a->span)))
                p->flags |= BAD_PAIR;
        }
    }
}

struct timing_pair {
    struct profile a, b;
    int32_t min, max;
};

static const struct row *irq_row(const struct packet *p, unsigned visit, struct profile profile)
{
    for (unsigned i = 0; i < PROFILES; ++i) {
        if (memcmp(&profiles[i], &profile, sizeof profile))
            continue;
        const unsigned index = i * OBSERVERS + IRQ;
        return &p->rows[visit ? VISITS * PER_VISIT - 1 - index : index];
    }
    return NULL;
}

static void score_timing(const struct packet *p)
{
    /* Pilot raw MI.DP contrasts. Leave the per-row interpolation as evidence. */
    static const struct timing_pair contrasts[] = {
        {{12, 20, 1, 0, PASS, 0}, {12, 20, 0, 0, PASS, 0}, -450, 450},
        {{16, 20, 1, 0, PASS, 0}, {16, 20, 0, 0, PASS, 0}, 3600, 5200},
        {{12, 20, 0, 1, PASS, 0}, {12, 20, 0, 0, PASS, 0}, 7800, 9800},
        {{12, 20, 0, 4, PASS, 0}, {12, 20, 0, 0, PASS, 0}, 6600, 8400},
        {{16, 20, 0, 4, REJECT, 0}, {16, 20, 0, 0, REJECT, 0}, -4400, -2800},
        {{16, 32, 0, 0, MIXED, 1}, {16, 32, 0, 0, PASS, 1}, -8000, -6200},
    };
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < sizeof contrasts / sizeof *contrasts; ++i) {
            const struct timing_pair *const pair = &contrasts[i];
            const struct row *const a = irq_row(p, visit, pair->a);
            const struct row *const b = irq_row(p, visit, pair->b);
            assert(a && b);
            const struct pipe_sample *const x = &a->sample, *const y = &b->sample;
            const int32_t x_lo = (int32_t)((x->cuts[0].last.hi ? x->cuts[0].last.lo : x->offer_lo) - x->offer_hi);
            const int32_t x_hi = (int32_t)(x->cuts[0].first.hi - x->offer_lo);
            const int32_t y_lo = (int32_t)((y->cuts[0].last.hi ? y->cuts[0].last.lo : y->offer_lo) - y->offer_hi);
            const int32_t y_hi = (int32_t)(y->cuts[0].first.hi - y->offer_lo);
            accu_timing_overlaps(x_lo - y_hi, x_hi - y_lo, pair->min, pair->max);
        }
}

static void moving_depth(struct accu_result *result)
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
    accu_install_code(CODE, accu_moving_depth_image, TP_CODE_BYTES);
    for (unsigned i = 0; i < VISITS * PER_VISIT; ++i) {
        const unsigned arm = i < PER_VISIT ? i : VISITS * PER_VISIT - 1 - i;
        const struct profile *const a = &profiles[arm / OBSERVERS];
        struct row *const r = &p->rows[p->completed++];
        *r = (struct row){
            .visit = i / PER_VISIT, .profile = arm / OBSERVERS, .observer = arm % OBSERVERS,
            .width = a->width, .height = a->rows, .shift = a->shift, .advance = a->advance,
            .history = a->history, .taper = a->taper,
        };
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
    if (!p->flags) {
        accu_exact(result, p->completed, p->count);
        if (p->completed == p->count)
            score_timing(p);
    }
}

ACCU_TEST_TABLE(accu_rdp_moving_depth_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.moving-depth-span-width", moving_depth,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
