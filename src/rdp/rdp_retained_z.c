#include "probe_capture.h"
#include "probe_devices.h"
#include "probe_timing.h"
#include "rdp_retained_z_geometry.h"
#include "rdp_retained_z_layout.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2476, MAGIC = 0x525a4131, /* RZA1 */
    LIST = 0x1b3000, TEXTURE = 0x1bb000, COLOR = 0x1bb820, DEPTH = 0x1cc020,
    SPLIT = DEPTH + 0x200000, SCAN = 0x1dc800, PRIME = 0x202000,
    WIDTH = 256, WIDE_PITCH = 260, HEIGHT = 128, SCAN_WIDTH = 320, SCAN_HEIGHT = 240,
    VI_MODE = 0x13016, VI_VERTICAL = 0x002501ff,
    TRI_WORDS = 44, GROUP = 4, GUARDS = 8, MAX_DRAWS = 16,
    SETUP_WORDS = 10, GROUP_WORDS = 10, TEX_WORDS = 32,
    MAX_WORDS = SETUP_WORDS + MAX_DRAWS * TRI_WORDS + MAX_DRAWS / GROUP * GROUP_WORDS + 2,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_OFFER = 4, BAD_DP = 8,
    BAD_SURFACE = 16, BAD_HASH = 32, BAD_PHASE = 64,
};
#define CLEAR_COLOR UINT32_C(0x294b294b)
#define CLEAR_DEPTH UINT32_C(0xfffcfffc)
#define GUARD UINT32_C(0x197e42cb)

enum { COMPACT, FULL };
enum { FETCH, IRQ, OBSERVERS, VISITS = 2, PLACEMENTS = 2, COMPACT_ARMS = 2 };
static const struct footprint shapes[] = {RDP_RETAINED_FOOTPRINTS};
enum { SHAPES = sizeof shapes / sizeof *shapes };
static const unsigned texels[] = {RDP_RETAINED_COLOR0, RDP_RETAINED_COLOR1};
struct treatment {
    uint8_t draws, color_shift, depth_shift;
};
struct draw_pass {
    struct footprint footprint;
    unsigned pitch, draws, texture;
    bool straight;
};
static const struct treatment treatments[] = {
    {8,0,0}, {8,8,8}, {8,16,16}, {8,24,24}, {8,32,32}, {8,40,40}, {8,48,48}, {8,56,56},
    {1,0,0}, {2,0,0}, {16,0,0},
};
enum { TREATMENTS = sizeof treatments / sizeof *treatments,
       FULL_ARMS = SHAPES * PLACEMENTS * TREATMENTS * OBSERVERS, MAX_ROWS = VISITS * FULL_ARMS };
struct stamps {
    uint32_t lo, hi;
};
struct tap {
    struct stamps time;
    uint32_t value;
};
struct sample {
    uint32_t start, setup_end, draw_end, port, mask, match;
    struct stamps edge, start_offer, setup_offer;
    uint32_t pre_current, pre_status, pre_mi;
    struct stamps pre, draw;
    struct tap below, positive;
    uint32_t polls, beam_before, beam_after;
};
struct devices {
    uint32_t sp, ai_len, ai_status, pi, si, ri;
};
struct row {
    uint32_t visit, shape, place, treatment, observer, flags, color, depth, command_hash, prime_hash;
    uint32_t color_hash, z_hash, paint_count, z_count, anchor_color, anchor_z, guards;
    uint32_t pending, ack, status, final_current, final_end, final_start;
    struct devices before, after;
    struct sample sample;
};
struct packet {
    uint32_t magic, version, profile, count, expected, flags, stride;
    uint32_t code, live, list, texture, scan, color, depth, split;
    uint32_t vi_control, vi_h, vi_v, vi_width, vi_x, vi_y, vi_hsync;
    struct row row[MAX_ROWS];
};

#define live_sample (*(struct sample *)ACCU_SCRATCH(texture_rows_live))
#define report (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample) == RZA_SAMPLE_BYTES &&
               offsetof(struct sample, pre_current) == RZA_PRE_CURRENT &&
               offsetof(struct sample, draw) == RZA_DRAW_OFFER &&
               offsetof(struct sample, below) == RZA_BELOW &&
               offsetof(struct sample, positive) == RZA_POSITIVE &&
               offsetof(struct sample, polls) == RZA_POLLS &&
               offsetof(struct sample, beam_after) == RZA_BEAM_AFTER &&
               offsetof(struct packet, row) == 88 && sizeof(struct row) == 252 &&
               sizeof report <= ACCU_probe_packet_BYTES, "RZA1 sampler and packet layout");
_Static_assert(LIST + MAX_WORDS * 4 + GUARDS * 4 < TEXTURE - GUARDS * 4 &&
               TEXTURE + 2 * TEX_WORDS * 4 + GUARDS * 4 < COLOR - GUARDS * 4 &&
               COLOR + 56 + WIDE_PITCH * HEIGHT * 2 + GUARDS * 4 < DEPTH - GUARDS * 4 &&
               DEPTH + 56 + WIDE_PITCH * HEIGHT * 2 + GUARDS * 4 < SCAN &&
               SCAN + SCAN_WIDTH * SCAN_HEIGHT * 2 <= PRIME &&
               SPLIT + 56 + WIDE_PITCH * HEIGHT * 2 + GUARDS * 4 < 0x3f0000 &&
               (COLOR & 63) == 32 && (DEPTH & 63) == 32 && (SPLIT & 63) == 32, "RZA1 surface placement");
_Static_assert(RZA_CODE_BYTES == ACCU_texture_rows_code_BYTES &&
               RZA_SAMPLE_BYTES <= ACCU_texture_rows_live_BYTES, "RZA1 uses the fixed texture row sampler views");
ACCU_SCRATCH_BEFORE(texture_rows_code, texture_rows_live);
ACCU_SCRATCH_BEFORE(texture_rows_live, probe_packet);

extern const uint32_t accu_retained_z_sampler[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const ri = (void *)0xa4700010u;

static uint32_t *ram(uint32_t addr)
{
    return (void *)(uintptr_t)(0x80000000u | addr);
}

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void command(uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

static uint32_t hash(const uint32_t *words, unsigned count)
{
    uint32_t result = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        result = (result ^ words[i]) * 16777619u;
    return result;
}

static void prepare_sources(void)
{
    uint32_t *const texture = ram(TEXTURE);
    for (unsigned i = 0; i < GUARDS; ++i) {
        ram(TEXTURE - GUARDS * 4)[i] = GUARD + i;
        texture[TEX_WORDS * 2 + i] = GUARD - i;
    }
    for (unsigned i = 0; i < TEX_WORDS * 2; ++i)
        texture[i] = texels[i / TEX_WORDS];

    data_cache_hit_writeback(texture - GUARDS, TEX_WORDS * 8 + GUARDS * 8);
    uint16_t *const scan = (void *)ram(SCAN);
    for (unsigned i = 0; i < SCAN_WIDTH * SCAN_HEIGHT; ++i)
        scan[i] = (i / SCAN_WIDTH & 16) ? 0x5295 : 0x318d;
    data_cache_hit_writeback(scan, SCAN_WIDTH * SCAN_HEIGHT * 2);
}

static bool video_start(void)
{
    const uint32_t mode[] = {
        0, SCAN, SCAN_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    fence();
    return accu_vi_start_scanout(VI_MODE, 0, VI_VERTICAL);
}

static uint32_t prepare_list(const struct draw_pass *pass)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    uint32_t *p = ram(LIST);
    command(&p, 0xe7000000, 0);
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xef882c3f, 0x00552078);
    command(&p, 0xf5101000, 0x00080200);
    command(&p, 0xf2000000, (31 * 4 << 12) | 4);

    const struct footprint *const f = &pass->footprint;
    const uint32_t source = TEXTURE + pass->texture * TEX_WORDS * 4;
    for (unsigned i = 0; i < pass->draws; ++i) {
        if (!(i % GROUP)) {
            command(&p, 0xe7000000, 0);
            command(&p, 0xfd10001f, source);
            command(&p, 0xf5100000, 7u << 24);
            command(&p, 0xe6000000, 0);
            command(&p, 0, 0); /* Original LoadBlock slot with texture resident. */
        }
        const unsigned bottom = (f->y + f->rows) * 4;
        uint32_t triangle[TRI_WORDS] = RDP_RETAINED_TRIANGLE(f, bottom, (0x28000u - i * 0x600u) << 13);
        /* Keep the 0F command and Y limits. The upper minor edge in
           SGI's RDP Command Summary has a separate X slope word. */
        if (pass->straight)
            triangle[7] = 0;
        memcpy(p, triangle, sizeof triangle);
        p += TRI_WORDS;
    }
    command(&p, 0xe9000000, 0);
    const unsigned words = p - ram(LIST);
    for (unsigned i = 0; i < GUARDS; ++i) {
        ram(LIST - GUARDS * 4)[i] = GUARD + i;
        p[i] = GUARD - i;
    }

    data_cache_hit_writeback(ram(LIST) - GUARDS, words * 4 + GUARDS * 8);
    return words;
}

static bool prime(struct row *r, const struct draw_pass *pass)
{
    uint32_t *p = ram(PRIME);
    const unsigned pitch = pass->pitch, bytes = pitch * HEIGHT * 2;
    const uint32_t extent = ((pitch - 1) * 4 << 12) | (HEIGHT - 1) * 4;
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (pitch * 4 << 12) | HEIGHT * 4);
    command(&p, 0xef300000, 0);
    command(&p, 0xfe000000, r->depth);
    command(&p, 0xff100000 | (pitch - 1), r->depth);
    command(&p, 0xf7000000, CLEAR_DEPTH);
    command(&p, 0xf6000000 | extent, 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (pitch - 1), r->color);
    command(&p, 0xf7000000, CLEAR_COLOR);
    command(&p, 0xf6000000 | extent, 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xef882c3f, 0x00552078);
    command(&p, 0xfd10001f, TEXTURE + pass->texture * TEX_WORDS * 4);
    command(&p, 0xf5100000, 7u << 24);
    command(&p, 0xe6000000, 0);
    command(&p, 0xf3000000, (7u << 24) | (63u << 12) | 256);
    command(&p, 0xe9000000, 0);

    const unsigned words = p - ram(PRIME);
    r->prime_hash = hash(ram(PRIME), words);
    data_cache_hit_writeback(ram(PRIME), words * 4);

    uint32_t *const c = ram(r->color) - GUARDS, *const z = ram(r->depth) - GUARDS;
    data_cache_hit_writeback_invalidate(c, bytes + GUARDS * 8);
    data_cache_hit_writeback_invalidate(z, bytes + GUARDS * 8);
    volatile uint32_t *const color = UncachedAddr(c), *const depth = UncachedAddr(z);
    for (unsigned i = 0; i < GUARDS; ++i) {
        color[i] = depth[i] = GUARD + i;
        color[bytes / 4 + GUARDS + i] = depth[bytes / 4 + GUARDS + i] = GUARD - i;
    }
    fence();
    dpc[DPC_START] = PRIME;
    fence();
    dpc[DPC_END] = PRIME + words * 4;
    fence();

    const bool done = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    fence();
    return done && !(*mi_interrupt & MI_DP) && dpc[DPC_CURRENT] == PRIME + words * 4 && !(dpc[DPC_STATUS] & DPC_BUSY);
}

static void devices(struct devices *out)
{
    *out = (struct devices){*sp_status, ai[1], ai[3], *pi, *si, *ri};
}

static bool quiet(const struct devices *d)
{
    return (d->sp & 0xd) == 1 && !d->ai_len && !(d->ai_status & 0xc0000000u) &&
           !((d->pi | d->si) & 3) && (d->ri & 0x20000);
}

static void invalidate_surface(uint32_t address, unsigned bytes)
{
    const uint32_t lo = (address - GUARDS * 4) & ~15u;
    const uint32_t hi = (address + bytes + GUARDS * 4 + 15u) & ~15u;
    /* RDK's hit-invalidate requires whole D-cache lines. The
       RDP image is allowed to start at either half of a CPU cache line. */
    data_cache_hit_invalidate(ram(lo), hi - lo);
}

static void verify_surface(struct row *r, unsigned words, const struct draw_pass *pass)
{
    uint32_t *const c = ram(r->color), *const z = ram(r->depth);
    const unsigned pitch = pass->pitch, bytes = pitch * HEIGHT * 2;
    invalidate_surface(r->color, bytes);
    invalidate_surface(r->depth, bytes);
    const struct footprint *const f = &pass->footprint;
    const unsigned anchor = (f->y + 1) * pitch / 2 + (f->x + 8) / 2;
    r->anchor_color = c[anchor];
    r->anchor_z = z[anchor];
    /* All traversed Z values are in exponent segment 1. Programming
       Manual §15.5.9, Z Image Format. Delta Z is zero. */
    const uint32_t last_z = 0x28000u - (pass->draws - 1) * 0x600u;
    const uint32_t compressed = (0x800u | ((last_z - 0x20000u) >> 5)) << 2;
    const uint32_t color_pixel = texels[pass->texture] & 0xffffu;
    unsigned errors = 0, painted = 0, depth_words = 0;
    uint32_t color_hash = 2166136261u, depth_hash = color_hash;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < pitch; x += 2) {
            const unsigned i = y * pitch / 2 + x / 2;
            const uint32_t color_word = c[i], z_word = z[i];
            const bool paint = color_word != CLEAR_COLOR, depth = z_word != CLEAR_DEPTH;
            const bool inside = y - f->y < f->rows && x - f->x < f->width;
            color_hash = (color_hash ^ color_word) * 16777619u;
            depth_hash = (depth_hash ^ z_word) * 16777619u;
            if (pass->straight) {
                const bool right = y - f->y < f->rows && x + 1 - f->x < f->width;
                const uint32_t expected_color = ((inside ? color_pixel : CLEAR_COLOR & 0xffffu) << 16) |
                                                (right ? color_pixel : CLEAR_COLOR & 0xffffu);
                const uint32_t expected_z = ((inside ? compressed : CLEAR_DEPTH & 0xffffu) << 16) |
                                            (right ? compressed : CLEAR_DEPTH & 0xffffu);
                painted += (color_word >> 16 != CLEAR_COLOR >> 16) +
                           ((color_word & 0xffffu) != (CLEAR_COLOR & 0xffffu));
                depth_words += (z_word >> 16 != CLEAR_DEPTH >> 16) +
                               ((z_word & 0xffffu) != (CLEAR_DEPTH & 0xffffu));
                errors += color_word != expected_color || z_word != expected_z;
            } else {
                painted += paint;
                depth_words += depth;
                errors += !inside && (paint || depth);
            }
        }

    const uint32_t *const list = UncachedAddr(ram(LIST)), *const texture = UncachedAddr(ram(TEXTURE));
    const uint32_t *const list_guard = UncachedAddr(ram(LIST - GUARDS * 4));
    const uint32_t *const texture_guard = UncachedAddr(ram(TEXTURE - GUARDS * 4));
    for (unsigned i = 0; i < GUARDS; ++i) {
        r->guards += c[(int)i - GUARDS] != GUARD + i;
        r->guards += z[(int)i - GUARDS] != GUARD + i;
        r->guards += c[bytes / 4 + i] != GUARD - i;
        r->guards += z[bytes / 4 + i] != GUARD - i;
        r->guards += list_guard[i] != GUARD + i || list[words + i] != GUARD - i;
        r->guards += texture_guard[i] != GUARD + i || texture[TEX_WORDS * 2 + i] != GUARD - i;
    }
    r->paint_count = painted;
    r->z_count = depth_words;
    r->color_hash = color_hash;
    r->z_hash = depth_hash;

    if (errors || r->guards || !painted || !depth_words ||
        r->anchor_color != texels[pass->texture] || r->anchor_z != compressed * 0x10001u)
        r->flags |= BAD_SURFACE;
    if (hash(list, words) != r->command_hash ||
        texture[0] != texels[0] || texture[TEX_WORDS - 1] != texels[0] ||
        texture[TEX_WORDS] != texels[1] || texture[TEX_WORDS * 2 - 1] != texels[1])
        r->flags |= BAD_HASH;
}

static unsigned measure(struct row *r, const struct draw_pass *pass, unsigned color_shift, unsigned depth_shift)
{
    r->color = COLOR + color_shift;
    r->depth = (r->place ? SPLIT : DEPTH) + depth_shift;
    const unsigned words = prepare_list(pass);
    r->command_hash = hash(ram(LIST), words);
    devices(&r->before);
    if (!quiet(&r->before) || !prime(r, pass))
        return BAD_SETUP;

    live_sample = (struct sample){.start = LIST, .setup_end = LIST + SETUP_WORDS * 4, .draw_end = LIST + words * 4,
        .port = r->observer == FETCH ? 0xa4100008u : 0xa4300008u,
        .mask = r->observer == FETCH ? 0xffffffu : MI_DP,
        .match = r->observer == FETCH ? LIST + words * 4 : MI_DP};
    int (*const sample)(struct sample *) = (void *)(uintptr_t)ACCU_SCRATCH(texture_rows_code);
    const int status = sample(&live_sample);
    r->sample = live_sample;
    if (status == 1)
        return BAD_BEAM;

    if (status == 2) {
        r->pending = *mi_interrupt;
        r->status = dpc[DPC_STATUS];
        r->final_start = dpc[DPC_START];
        r->final_end = dpc[DPC_END];
        r->final_current = dpc[DPC_CURRENT];
        devices(&r->after);
        return BAD_DP;
    }

    const struct sample *const s = &r->sample;
    if (s->edge.hi - s->edge.lo > 128 || s->beam_before != RZA_BEAM)
        r->flags |= BAD_BEAM;
    if (s->start_offer.lo - s->edge.hi - RZA_FIRST > 16 ||
        s->draw.lo - s->edge.hi - RZA_SECOND > 16 ||
        s->pre.lo - s->edge.hi - RZA_PRE > 16 ||
        s->pre_current != s->setup_end || (s->pre_mi & MI_DP) ||
        (s->below.value & s->mask) == s->match || (s->positive.value & s->mask) != s->match ||
        !s->polls || s->positive.time.hi - (s->polls == 1 ? s->draw.lo : s->below.time.lo) > 128)
        r->flags |= BAD_OFFER;

    if (!accu_rdp_wait_dp())
        return r->flags | BAD_DP;
    r->pending = *mi_interrupt;
    r->status = dpc[DPC_STATUS];
    r->final_start = dpc[DPC_START];
    r->final_end = dpc[DPC_END];
    r->final_current = dpc[DPC_CURRENT];
    *mi_mode = 0x800;
    fence();
    r->ack = *mi_interrupt;
    devices(&r->after);

    if (!quiet(&r->after) || (r->status & (DPC_BUSY | 3)) || !(r->pending & MI_DP) || (r->ack & MI_DP) ||
        r->final_start != s->start || r->final_end != s->draw_end || r->final_current != s->draw_end)
        r->flags |= BAD_DP;
    verify_surface(r, words, pass);
    return r->flags;
}

static void trials(struct packet *p)
{
    const unsigned arms = p->profile == FULL ? FULL_ARMS : COMPACT_ARMS;
    const struct row *references[SHAPES][MAX_DRAWS + 1] = {0};
    p->expected = VISITS * arms;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned index = visit ? arms - 1 - i : i;
            const unsigned group = index / OBSERVERS;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.visit = visit, .observer = index % OBSERVERS};
            if (p->profile == FULL) {
                r->shape = group / (PLACEMENTS * TREATMENTS);
                r->place = group / TREATMENTS % PLACEMENTS;
                r->treatment = group % TREATMENTS;
            } else {
                r->observer = IRQ;
                r->treatment = index ? 4 : 0;
            }
            const struct treatment *const t = &treatments[r->treatment];
            const struct draw_pass pass = {.footprint = shapes[r->shape], .pitch = WIDTH,
                                            .draws = t->draws, .texture = r->shape / 2};
            r->flags = measure(r, &pass, t->color_shift, t->depth_shift);
            const struct row **const reference = &references[r->shape][t->draws];
            if (!*reference)
                *reference = r;
            const struct row *const ref = *reference;
            if (r->command_hash != ref->command_hash || r->color_hash != ref->color_hash || r->z_hash != ref->z_hash)
                r->flags |= BAD_HASH;
            p->flags |= r->flags;
            if (r->flags & (BAD_SETUP | BAD_BEAM | BAD_OFFER | BAD_DP))
                return;
        }
}

static const unsigned draw_count_base[SHAPES][PLACEMENTS] = {
    {7610, 5890}, {8110, 6230}, {9040, 7140}, {7850, 6110},
};

/* Signed elapsed Count from two scout boots with intersecting offer
   brackets, rounded to hundreds. Rows are A–D, shared then split,
   CURRENT then MI.DP, and +8 through +56 in eight-byte steps. */
static const int16_t shift_count[SHAPES][PLACEMENTS][OBSERVERS][7] = {
    {{{-8700, -6600, -5200, -3100, -6400, -4600, -2700},
      {-11500, -8800, -6800, -4100, -8400, -6000, -3600}},
     {{-6100, -4700, -3900, -2400, -4500, -3400, -2300},
      {-8100, -6100, -5100, -3200, -6000, -4400, -3100}}},
    {{{4100, -6500, -3400, -2600, 600, -4200, -900},
      {5400, -8600, -4400, -3500, 900, -5500, -1200}},
     {{3700, -4000, -1800, -1600, 800, -2600, -100},
      {4900, -5300, -2300, -2200, 1200, -3400, -100}}},
    {{{2800, 4300, 7000, 2700, 5200, 7300, 11000},
      {3700, 5700, 9300, 3600, 6900, 9700, 14600}},
     {{2100, 2800, 4700, 1700, 3500, 4700, 7800},
      {2700, 3700, 6200, 2400, 4700, 6200, 10300}}},
    {{{-9000, -7300, -5800, -3400, -6800, -5100, -3300},
      {-12000, -9800, -7700, -4500, -9000, -6800, -4400}},
     {{-6300, -5200, -4300, -2800, -4800, -3600, -2800},
      {-8400, -7000, -5700, -3700, -6300, -5000, -3700}}},
};

static const struct row *row_at(const struct packet *p, unsigned visit, unsigned shape, unsigned place,
                                unsigned treatment, unsigned observer)
{
    const unsigned index = p->profile == FULL ?
        ((shape * PLACEMENTS + place) * TREATMENTS + treatment) * OBSERVERS + observer : treatment != 0;
    return &p->row[visit ? p->count - 1 - index : index];
}

static struct signed_window age(struct stamps edge, struct stamps stamp)
{
    return (struct signed_window){stamp.lo - edge.hi, stamp.hi - edge.lo};
}

static struct signed_window elapsed(const struct sample *s)
{
    /* Some one-draw lists reach terminal CURRENT before the first poll.
       Use the offer as the lower bound in the absence of a negative tap. */
    const struct stamps event = {s->polls == 1 ? s->draw.lo : s->below.time.lo, s->positive.time.hi};
    return age(s->draw, event);
}

static bool intersects(struct signed_window a, struct signed_window b)
{
    return a.lo <= b.hi && b.lo <= a.hi;
}

/* Compare the aligned and displaced depth accesses against their controls.
 * Subtracting the control isolates the extra cost of retaining the depth data. */
static bool score_delta(const struct row *a, const struct row *b, int32_t lo, int32_t hi)
{
    const struct sample *const x = &a->sample, *const y = &b->sample;
    if (!intersects(age(x->edge, x->start_offer), age(y->edge, y->start_offer)) ||
        !intersects(age(x->edge, x->setup_offer), age(y->edge, y->setup_offer)) ||
        !intersects(age(x->edge, x->draw), age(y->edge, y->draw)))
        return false;
    const struct signed_window u = elapsed(x), v = elapsed(y);
    accu_timing_overlaps(v.lo - u.hi, v.hi - u.lo, lo, hi);
    return true;
}

static bool score(const struct packet *p)
{
    bool matched = true;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->row[i];
        const unsigned t = r->treatment, observer = r->observer, draws = treatments[t].draws;
        const unsigned shape = r->shape, place = r->place, visit = r->visit;
        const int32_t per_draw = draw_count_base[shape][place];
        if (t && t < 8) {
            const int32_t midpoint = shift_count[shape][place][observer][t - 1];
            const struct row *const original = row_at(p, visit, shape, place, 0, observer);
            matched &= score_delta(original, r, midpoint - 500, midpoint + 500);
        } else if (observer == IRQ) {
            const struct signed_window span = elapsed(&r->sample);
            accu_timing_overlaps(span.lo, span.hi, per_draw * draws - 320, per_draw * draws + 360);
            if (p->profile == FULL && draws > 1) {
                const struct row *const fetched = row_at(p, visit, shape, place, t, FETCH);
                matched &= score_delta(fetched, r, 2 * per_draw - 1200, 2 * per_draw + 300);
            }
        } else if (draws <= 2) {
            const struct signed_window span = elapsed(&r->sample);
            accu_timing_overlaps(span.lo, span.hi, draws == 1 ? -8 : 80, draws == 1 ? 120 : 260);
        }
    }
    return matched;
}

static void run_scope(struct accu_result *result, unsigned id, uint32_t magic, unsigned compact_rows,
                      void (*visit_scope)(struct packet *), bool (*grade)(const struct packet *))
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct packet *const p = UncachedAddr(&report);
    const unsigned profile = accu_test_argument();
    const unsigned maximum = profile == FULL ? MAX_ROWS : compact_rows;
    data_cache_hit_writeback_invalidate(&report, offsetof(struct packet, row) + maximum * sizeof(struct row));
    memset(p, 0, offsetof(struct packet, row));
    p->magic = magic;
    p->version = 1;
    p->profile = profile;
    p->stride = sizeof(struct row);
    p->code = PhysicalAddr(ACCU_SCRATCH(texture_rows_code));
    p->live = PhysicalAddr(&live_sample);
    p->list = LIST;
    p->texture = TEXTURE;
    p->scan = SCAN;
    p->color = COLOR;
    p->depth = DEPTH;
    p->split = SPLIT;
    prepare_sources();
    accu_install_code(ACCU_SCRATCH(texture_rows_code), accu_retained_z_sampler, RZA_CODE_BYTES);

    if (video_start())
        visit_scope(p);
    else
        p->flags |= BAD_SETUP;

    p->vi_control = vi[0];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->vi_width = vi[2];
    p->vi_x = vi[12];
    p->vi_y = vi[13];
    p->vi_hsync = vi[7];
    if (p->vi_control != VI_MODE || p->vi_h || p->vi_v != VI_VERTICAL || p->vi_width != SCAN_WIDTH ||
        p->vi_x != 512 || p->vi_y != 1024 || p->vi_hsync != 3093 || p->count != p->expected)
        p->flags |= BAD_SETUP;

    accu_exact(result, p->flags, 0);
    if (!p->flags && grade && !grade(p)) {
        p->flags |= BAD_PHASE;
        accu_exact(result, p->flags, 0);
    }
    fence();
    accu_probe_capture(id, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

static void test(struct accu_result *result)
{
    run_scope(result, ID, MAGIC, VISITS * COMPACT_ARMS, trials, score);
}

#include "rdp_retained_z_boundaries.inc"

static const struct accu_parameter_range ranges[] = {{FULL, FULL, 1, "Full geometry sweep"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2476 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_retained_z_tests) = {
    ACCU_EXPANSION_TEST(ID, "rdp.retained-z-alignment (Count)", test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2476),
    ACCU_EXPANSION_TEST(RZB_ID, "rdp.retained-z-span-boundaries (Count)", rzb_test,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2476),
    {0},
};
