#include "rdp_triangle_pipeline_layout.h"

#define PIPE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.84.triangle_pipeline")))

enum {
    PIPE_MAGIC = 0x54504431, /* TPD1 */
};

enum {
    PIPE_EMPTY = 0, PIPE_WIDE, PIPE_TAPER, PIPE_Z_RAMP, PIPE_Z_TILES, PIPE_Z_MIXED,
    PIPE_Z_WIDE, PIPE_Z_TALL, PIPE_Z_SLOPE, PIPE_AB, PIPE_BA,
    PIPE_CURRENT = 0, PIPE_IRQ = 1,
    PIPE_BOTH = 2, PIPE_X = 16, PIPE_Y = 8,
    PIPE_DEPTH_INITIAL = 0x59000000, PIPE_DEPTH_STEP = 0x00400000,
    PIPE_Z_FIRST = 0x3900, PIPE_Z_STEP = 0x40,
};

struct pipe_profile { uint8_t shape, draws, sync; };
#define PIPE_PAIR(shape, n) {shape, n, 0}, {shape, n, 1}
#define PIPE_SERIES(shape) PIPE_PAIR(shape, 1), PIPE_PAIR(shape, 2), PIPE_PAIR(shape, 4), \
                           PIPE_PAIR(shape, 8), PIPE_PAIR(shape, 16)
static const struct pipe_profile pipe_profiles[]
    __attribute__((section(".rodata.accu64.after_scopes.final.84.triangle_pipeline"))) = {
    PIPE_SERIES(PIPE_WIDE), PIPE_SERIES(PIPE_TAPER), PIPE_SERIES(PIPE_Z_RAMP),
    PIPE_PAIR(PIPE_Z_RAMP, 64),
    {PIPE_Z_TILES, 1, 0}, {PIPE_Z_TILES, 16, 0}, {PIPE_Z_TILES, 64, 0},
    {PIPE_Z_MIXED, 1, 0}, {PIPE_Z_MIXED, 16, 0}, {PIPE_Z_MIXED, 64, 0},
    {PIPE_Z_WIDE, 1, 0}, {PIPE_Z_WIDE, 16, 0}, {PIPE_Z_TALL, 1, 0}, {PIPE_Z_TALL, 16, 0},
    {PIPE_Z_SLOPE, 1, 0}, {PIPE_Z_SLOPE, 16, 0},
    {PIPE_AB, 2, 0}, {PIPE_BA, 2, 0}, {PIPE_AB, 16, 0}, {PIPE_BA, 16, 0},
    {PIPE_EMPTY, 0, 0}, {PIPE_EMPTY, 16, 0},
};
#undef PIPE_SERIES
#undef PIPE_PAIR

struct pipe_read { uint32_t lo, hi, value; };
struct pipe_cut {
    struct pipe_read last, first;
    uint32_t gate, target;
};
struct pipe_sample {
    uint32_t start, end, port, mask, target[TP_CUTS], targets;
    uint32_t previous, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    struct pipe_read first;
    uint32_t polls, seen, beam_end_lo, beam_end, beam_end_hi;
    uint32_t endpoint_end, endpoint_status, endpoint_close;
    struct pipe_cut cuts[TP_CUTS];
};
struct pipe_row {
    uint32_t profile, shape, draws, pipesync, observer, visit, errors, bytes;
    uint32_t width, rows, mode, clear, depth_first, depth_last, command_hash, triangle_hash;
    uint32_t color_hash, depth_hash, pixels, z_pixels, rejected, guards;
    uint32_t color_left, color_right, depth_left, depth_right;
    uint32_t ri_before, ri_after, sp_before, sp_after, start, end, current, status, pending, ack;
    uint32_t vi_control, vi_origin, vi_width, h_start, v_start;
    struct pipe_sample sample;
};
enum { PIPE_PROFILES = sizeof pipe_profiles / sizeof *pipe_profiles, PIPE_RUNS = 4 * PIPE_PROFILES };
struct pipe_packet {
    uint32_t magic, version, completed, errors, count, stride, command, color, depth, texture, scan;
    uint32_t sampler, sample, pitch, age, phase, step, limit, profiles, clear;
    struct pipe_row rows[PIPE_RUNS];
};
#define pipe_report (*(struct pipe_packet *)ACCU_SCRATCH(probe_packet))
#define pipe_live (*(struct pipe_sample *)ACCU_SCRATCH(cache_pressure_live))

_Static_assert(sizeof pipe_report + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct pipe_packet, rows) == 80 && sizeof(struct pipe_row) == 468,
               "TPD1 packet and mailbox layout");
_Static_assert(sizeof(struct pipe_sample) == TP_LIVE_BYTES &&
               sizeof(struct pipe_cut) == TP_RESULT_BYTES &&
               offsetof(struct pipe_sample, target) == TP_TARGET &&
               offsetof(struct pipe_sample, targets) == TP_TARGETS &&
               offsetof(struct pipe_sample, previous) == TP_EDGE &&
               offsetof(struct pipe_sample, offer_lo) == TP_OFFER &&
               offsetof(struct pipe_sample, first) == TP_FIRST &&
               offsetof(struct pipe_sample, polls) == TP_POLLS &&
               offsetof(struct pipe_sample, beam_end_lo) == TP_BEAM_END &&
               offsetof(struct pipe_sample, endpoint_end) == TP_DPC_END &&
               offsetof(struct pipe_sample, cuts) == TP_RESULTS &&
               TP_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES &&
               TP_CODE_BYTES <= ACCU_cache_pressure_code_BYTES,
               "TPD1 uses the fixed CRP1 scratch slots");
_Static_assert(PRESS_COMMAND + (64 * 44 + 2 * 64) * 4 < PRESS_PRIMER &&
               PIPE_X + 7 * 32 + 20 < PRESS_WIDTH && PIPE_Y + 7 * 24 + 20 < PRESS_HEIGHT &&
               ((PIPE_DEPTH_INITIAL - 63 * PIPE_DEPTH_STEP) >> 13) >= 0x20000,
               "The disjoint tiles fit both planes and ramp depths stay in one exponent");

extern const uint32_t accu_triangle_pipeline_image[];

static inline bool pipe_z(unsigned shape)
{
    return shape >= PIPE_Z_RAMP && shape <= PIPE_Z_SLOPE;
}

static inline bool pipe_tiles(unsigned shape)
{
    return shape == PIPE_Z_TILES || shape == PIPE_Z_MIXED;
}

static PIPE_CODE void pipe_template(uint32_t *out, unsigned shape)
{
    /* Copy the original CRP1 generated primitive before rebuilding the list.
       This also keeps its texture coefficients and edge words identical. */
    struct pressure_row row = {.shape = shape};
    pressure_list(&row);
    memcpy(out, pressure_ram(PRESS_COMMAND), (shape == PRESS_Z ? 44 : 40) * 4);
}

static inline void pipe_rect(uint32_t *tri, unsigned x, unsigned y, unsigned width, unsigned rows, unsigned slope)
{
    const unsigned bottom = (y + rows) * 4;
    const unsigned right = (x + width) << 16;
    tri[0] = 0x0f800000 | bottom;
    tri[1] = (bottom << 16) | y * 4;
    tri[2] = tri[6] = right;
    tri[4] = x << 16;
    tri[3] = tri[5] = tri[7] = slope << 16;
}

static PIPE_CODE void pipe_list(struct pipe_row *r)
{
    const bool z = pipe_z(r->shape);
    const bool alternating = r->shape == PIPE_AB || r->shape == PIPE_BA;
    uint32_t primary[44] = {0}, other[40];
    if (r->shape != PIPE_EMPTY)
        pipe_template(primary, z ? PRESS_Z : r->shape == PIPE_TAPER ? PRESS_TAPER : PRESS_WIDE);
    if (alternating) {
        pipe_template(other, PRESS_TAPER);
        /* Make the two footprints disjoint. AB and BA then paint the same
           pixels and still place each shape at the same physical addresses. */
        other[2] += 130u << 16;
        other[4] += 130u << 16;
        other[6] += 130u << 16;
    }

    const unsigned words = z ? 44 : 40;
    uint32_t *const list = pressure_ram(PRESS_COMMAND);
    uint32_t *p = list;
    r->width = r->shape == PIPE_TAPER ? 108 : z ? 20 : 96;
    r->rows = z ? 20 : 224;
    if (r->shape == PIPE_Z_WIDE) {
        r->width = 40;
        r->rows = 10;
    } else if (r->shape == PIPE_Z_TALL) {
        r->width = 16;
        r->rows = 25;
    }
    r->mode = z ? 0x00442478 : 0x005041c8;
    r->clear = FAR_Z;
    r->depth_first = z ? PIPE_DEPTH_INITIAL : 0;
    r->depth_last = !z ? 0 : pipe_tiles(r->shape) ? PIPE_DEPTH_INITIAL :
                    PIPE_DEPTH_INITIAL - (r->draws - 1) * PIPE_DEPTH_STEP;
    uint32_t digest = 2166136261u;
    for (unsigned i = 0; i < r->draws; ++i) {
        if (i) {
            *p++ = r->pipesync ? 0xe7000000 : 0;
            *p++ = 0;
        }
        if (z) {
            const unsigned x = PIPE_X + (pipe_tiles(r->shape) ? i % 8 * 32 : 0);
            const unsigned y = PIPE_Y + (pipe_tiles(r->shape) ? i / 8 * 24 : 0);
            pipe_rect(primary, x, y, r->width, r->rows, r->shape == PIPE_Z_SLOPE ? 4 : 0);
            primary[40] = pipe_tiles(r->shape) ? PIPE_DEPTH_INITIAL : PIPE_DEPTH_INITIAL - i * PIPE_DEPTH_STEP;
        }
        const bool second = alternating && ((i & 1) != (r->shape == PIPE_BA));
        const uint32_t *const tri = second ? other : primary;
        memcpy(p, tri, words * 4);
        p += words;
        for (unsigned j = 0; j < words; ++j)
            digest = (digest ^ tri[j]) * 16777619u;
    }
    *p++ = 0xe9000000;
    *p++ = 0;
    r->bytes = (p - list) * 4;
    r->triangle_hash = digest;
    r->command_hash = hash(list, r->bytes / 4);
    data_cache_hit_writeback(list, r->bytes);
    fence();
}

static PIPE_CODE void pipe_seed_mixed(const struct pipe_row *r)
{
    if (r->shape != PIPE_Z_MIXED)
        return;
    volatile uint32_t *const depth = UncachedAddr(pressure_ram(PRESS_DEPTH));
    for (unsigned i = 0; i < r->draws; ++i) {
        const unsigned x = PIPE_X + i % 8 * 32, y = PIPE_Y + i / 8 * 24;
        for (unsigned line = 0; line < 20; ++line) {
            const unsigned first = ((y + line) * PRESS_WIDTH + x) / 2;
            depth[first + 2] = depth[first + 3] = 0;
            depth[first + 6] = depth[first + 7] = 0;
        }
    }
    fence();
}

static PIPE_CODE void pipe_surface(struct pipe_row *r)
{
    const bool use_depth = pipe_z(r->shape);
    const unsigned z_written = pipe_tiles(r->shape) || !use_depth ? PIPE_Z_FIRST :
                               PIPE_Z_FIRST - (r->draws - 1) * PIPE_Z_STEP;
    volatile const uint16_t *const c = UncachedAddr(pressure_ram(PRESS_COLOR - 32));
    volatile const uint16_t *const z = UncachedAddr(pressure_ram(PRESS_DEPTH - 32));
    for (unsigned y = 0; y < PRESS_HEIGHT; ++y) {
        for (unsigned x = 0; x < PRESS_WIDTH; ++x) {
            const unsigned i = 16 + y * PRESS_WIDTH + x;
            const unsigned col = x - PIPE_X, row = y - PIPE_Y;
            const bool sloped = r->shape == PIPE_Z_SLOPE;
            const unsigned slope = sloped ? row * 4 : 0;
            /* Three more pixels receive coverage as the edges travel four
               pixels across the four subpixel samples of each scanline. */
            const unsigned covered_width = r->width + (sloped ? 3 : 0);
            const bool tile = pipe_tiles(r->shape) && col / 32 < 8 &&
                              row / 24 * 8 + col / 32 < r->draws && col % 32 < 20 && row % 24 < 20;
            const bool inside = use_depth && (pipe_tiles(r->shape) ? tile :
                                row < r->rows && col - slope < covered_width);
            const bool rejected = inside && r->shape == PIPE_Z_MIXED && (col & 4);
            const bool written = inside && !rejected;
            const unsigned before = rejected ? 0 : FAR_Z;
            const uint16_t color_word = c[i], depth_word = z[i];
            r->pixels += color_word != BG;
            r->z_pixels += depth_word != before;
            r->rejected += rejected;
            if (depth_word != (written ? z_written : before) ||
                (use_depth && (color_word != BG) != written))
                r->errors |= BAD_RENDER;
        }
    }
    for (unsigned i = 0; i < 16; ++i) {
        r->guards += c[i] != GUARD || z[i] != GUARD;
        r->guards += c[PRESS_PIXELS + 16 + i] != GUARD || z[PRESS_PIXELS + 16 + i] != GUARD;
    }
    const uint32_t *const cwords = UncachedAddr(pressure_ram(PRESS_COLOR));
    const uint32_t *const zwords = UncachedAddr(pressure_ram(PRESS_DEPTH));
    const unsigned start = (PIPE_Y * PRESS_WIDTH + PIPE_X) / 2;
    r->color_left = cwords[start];
    r->color_right = cwords[start + 2];
    r->depth_left = zwords[start];
    r->depth_right = zwords[start + 2];
    r->color_hash = hash(cwords, PRESS_PIXELS / 2);
    r->depth_hash = hash(zwords, PRESS_PIXELS / 2);
    if (r->guards ||
        (r->shape == PIPE_EMPTY && r->pixels) ||
        (r->shape == PIPE_WIDE && r->pixels != 21504) ||
        (r->shape == PIPE_TAPER && r->pixels != 12260) ||
        ((r->shape == PIPE_AB || r->shape == PIPE_BA) && r->pixels != 21504 + 12260))
        r->errors |= BAD_RENDER;
}

static PIPE_CODE void pipe_launch(struct pipe_row *r)
{
    const unsigned draw_bytes = pipe_z(r->shape) ? 176 : 160;
    const unsigned half_draws = (r->draws + 1) / 2;
    const uint32_t prefix = half_draws ? half_draws * draw_bytes + (half_draws - 1) * 8 : 0;
    const uint32_t first = r->draws ? draw_bytes : 0;
    const bool irq = r->observer == PIPE_IRQ;
    const uint32_t end = PRESS_COMMAND + r->bytes;
    pipe_live = (struct pipe_sample){
        .start = PRESS_COMMAND, .end = end,
        .port = irq ? 0xa4300008 : 0xa4100008, .mask = irq ? MI_DP : 0xffffff,
        .targets = irq ? 1 : TP_CUTS,
        .target = {irq ? MI_DP : PRESS_COMMAND + (r->draws ? 8 : 0),
                   PRESS_COMMAND + first / 2, PRESS_COMMAND + first, PRESS_COMMAND + prefix,
                   end - 8, end},
    };
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_before = *sp;
    ((void (*)(struct pipe_sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&pipe_live);
    r->sample = pipe_live;
    const struct pipe_sample *const s = &r->sample;
    if (!s->offer_hi || (s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
        s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64)
        r->errors |= BAD_PHASE;
    if (s->seen != s->targets || !s->polls || s->endpoint_end != s->end) {
        r->errors |= irq ? BAD_IRQ : BAD_DMA;
        return;
    }
    for (unsigned i = 0; i < s->seen; ++i) {
        const struct pipe_cut *const cut = &s->cuts[i];
        if ((cut->first.value & s->mask) < cut->target ||
            (cut->last.hi && (cut->last.value & s->mask) >= cut->target) ||
            cut->target != s->target[i] || cut->first.hi - s->offer_hi >= TP_LIMIT ||
            (!irq && (cut->first.value < s->start || cut->first.value > s->end || (cut->first.value & 7))))
            r->errors |= BAD_DMA;
    }
}

static PIPE_CODE void pipe_trial(struct pipe_row *r)
{
    if (!quiet() || !pressure_prime(pipe_z(r->shape))) {
        r->errors |= BAD_SETUP;
        return;
    }
    pipe_list(r);
    pipe_seed_mixed(r);
    pipe_launch(r);
    if (!accu_rdp_wait_dp()) {
        r->errors |= BAD_IRQ;
        return;
    }
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->status = dp[3];
    r->pending = *mi;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_after = *sp;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (r->start != PRESS_COMMAND || r->end != PRESS_COMMAND + r->bytes || r->current != r->end ||
        r->status & DPC_IDLE_MASK || !(r->pending & MI_DP) || r->ack & MI_DP || !quiet() ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN ||
        r->vi_width != PRESS_WIDTH || r->h_start != H_OPEN || r->v_start != V_WINDOW)
        r->errors |= BAD_ORDER;
    pipe_surface(r);
}

static PIPE_CODE void pipe_pairs(struct pipe_packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct pipe_row *const r = &p->rows[i];
        for (unsigned j = 0; j < i; ++j) {
            const struct pipe_row *const q = &p->rows[j];
            if (r->draws != q->draws)
                continue;
            const bool alternate = r->shape == PIPE_BA && q->shape == PIPE_AB;
            if (r->shape != q->shape && !alternate)
                continue;
            if (r->bytes != q->bytes ||
                (r->profile == q->profile && r->command_hash != q->command_hash) ||
                (!alternate && r->triangle_hash != q->triangle_hash) ||
                r->color_hash != q->color_hash || r->depth_hash != q->depth_hash ||
                r->pixels != q->pixels || r->z_pixels != q->z_pixels)
                p->errors |= BAD_PAIR;
        }
    }
}

static PIPE_CODE void raster_triangle_pipeline(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct pipe_packet *const p = &pipe_report;
    memset(p, 0, sizeof *p);
    p->magic = PIPE_MAGIC;
    p->version = 1;
    p->count = PIPE_RUNS;
    p->stride = sizeof(struct pipe_row);
    p->command = PRESS_COMMAND;
    p->color = PRESS_COLOR;
    p->depth = PRESS_DEPTH;
    p->texture = PRESS_TEXTURE;
    p->scan = PRESS_SCAN;
    p->sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->sample = PhysicalAddr(ACCU_SCRATCH(cache_pressure_live));
    p->pitch = PRESS_WIDTH;
    p->age = PRESS_LAUNCH;
    p->phase = PRESS_BEAM;
    p->step = TP_STEP;
    p->limit = TP_LIMIT;
    p->profiles = PIPE_PROFILES;
    p->clear = FAR_Z;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    fence();
    if (!texture_scanout_video(PRESS_SCAN, H_OPEN)) {
        p->errors = BAD_SETUP;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_triangle_pipeline_image, TP_CODE_BYTES);
    for (unsigned visit = 0; visit < PIPE_BOTH; ++visit) {
        for (unsigned j = 0; j < PIPE_PROFILES * PIPE_BOTH; ++j) {
            const unsigned index = visit ? PIPE_PROFILES * PIPE_BOTH - 1 - j : j;
            const struct pipe_profile *const arm = &pipe_profiles[index / PIPE_BOTH];
            struct pipe_row *const r = &p->rows[p->completed];
            r->profile = index / PIPE_BOTH;
            r->shape = arm->shape;
            r->draws = arm->draws;
            r->pipesync = arm->sync;
            r->visit = visit;
            r->observer = index % PIPE_BOTH;
            pipe_trial(r);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_IRQ))
                goto done;
        }
    }
    pipe_pairs(p);
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct pipe_packet, rows) + p->completed * sizeof(struct pipe_row));
    accu_exact(result, p->errors, 0);
}

#undef PIPE_CODE
