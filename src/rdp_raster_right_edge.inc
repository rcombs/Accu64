#include "rdp_raster_right_edge_layout.h"

#define RIGHT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.raster_right_edge")))

enum {
    RIGHT_MAGIC = 0x54455734, /* TEW4 */
    RIGHT_SHAPES = 6, RIGHT_DEPTHS = 2, RIGHT_OBSERVERS = 3,
    RIGHT_CONDITIONS = RIGHT_DEPTHS * RIGHT_OBSERVERS,
    RIGHT_ARMS = RIGHT_SHAPES * RIGHT_CONDITIONS,
    RIGHT_WINDOW = 40,
    RIGHT_BAD_TIME = 0x1000,
    RIGHT_COLOR_DARK = 0xb801, RIGHT_COLOR_LIGHT = 0xc001, RIGHT_DEPTH = 0x3540,
};

struct right_live {
    struct footprint_sample sample;
    uint32_t observer;
};
struct right_line {
    uint32_t color_mask[2], depth_mask[2];
    uint32_t color_boundary[2], depth_boundary[2];
    uint32_t color_guard[2], depth_guard[2];
};
struct right_result {
    struct edge_result edge;
    uint32_t observer, settled_mi, settled_count;
    struct right_line lines[EDGE_ROWS];
};
struct right_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct right_result runs[VISITS][RIGHT_ARMS];
};
#define right_report (*(struct right_packet *)ACCU_SCRATCH(probe_packet))
#define right_sample (*(struct right_live *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))
extern const uint32_t accu_raster_right_edge_poll[];

_Static_assert(offsetof(struct right_live, observer) == RIGHT_EDGE_OBSERVER &&
               offsetof(struct right_packet, runs) == 60 && sizeof(struct right_result) == 1840 &&
               sizeof right_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + sizeof right_sample <= ACCU_probe_packet_BYTES &&
               RIGHT_EDGE_CODE_BYTES == ACCU_narrow_offer_code_BYTES &&
               RIGHT_WINDOW >= 33 && RIGHT_WINDOW <= 64 && X % 4 == 0,
               "Right-edge buffer shares the narrow sampler's fixed code and data slots");

static RIGHT_CODE void right_surface(struct edge_result *e, struct right_line *lines)
{
    struct footprint_result *const r = &e->run;
    const volatile uint16_t *const c = UncachedAddr(footprint_surface(r->color));
    const volatile uint16_t *const z = UncachedAddr(footprint_surface(r->depth));
    const unsigned boundary = r->width <= 5 ? 4 : 32;
    const unsigned right = X + ((r->width + 3) & ~3u);
    const bool crossed = r->clear == FAR_Z && r->width > boundary;
    const uint32_t fill[] = {BG * 0x10001u, r->clear * 0x10001u};
    const uint64_t expected = r->clear == FAR_Z ? (1ull << r->width) - 1 : 0;
    edge_render(e);
    for (unsigned y = 0; y < r->rows; ++y) {
        const unsigned screen_y = Y + y;
        const unsigned row = GUARDS + screen_y * WIDTH;
        /* X=20 and X=48 both use column zero of the square RGB dither. */
        const uint32_t written[] = {screen_y & 3 ? RIGHT_COLOR_DARK : RIGHT_COLOR_LIGHT, RIGHT_DEPTH};
        struct right_line scratch;
        struct right_line *const line = lines ? &lines[y] : &scratch;
        const volatile uint16_t *const planes[] = {c + row, z + row};
        uint32_t *const masks[] = {line->color_mask, line->depth_mask};
        uint32_t *const words[] = {line->color_boundary, line->depth_boundary};
        uint32_t *const guards[] = {line->color_guard, line->depth_guard};
        for (unsigned plane = 0; plane < 2; ++plane) {
            const volatile uint16_t *const pixels = planes[plane];
            uint64_t mask = 0;
            for (unsigned x = 0; x < RIGHT_WINDOW; ++x)
                mask |= (uint64_t)(pixels[X + x] != (uint16_t)fill[plane]) << x;
            masks[plane][0] = mask >> 32;
            masks[plane][1] = mask;
            if (mask != expected)
                r->errors |= BAD_RENDER;
            const volatile uint32_t *const left_words = (const volatile uint32_t *)(pixels + X - 4);
            const volatile uint32_t *const boundary_words = (const volatile uint32_t *)(pixels + X + boundary);
            const volatile uint32_t *const right_words = (const volatile uint32_t *)(pixels + right);
            for (unsigned i = 0; i < 2; ++i) {
                words[plane][i] = boundary_words[i];
                guards[plane][i] = right_words[i];
                if (left_words[i] != fill[plane] || guards[plane][i] != fill[plane])
                    r->errors |= BAD_RENDER;
            }
            const uint32_t first = crossed ? (written[plane] << 16) | (fill[plane] & 0xffff) : fill[plane];
            if (words[plane][0] != first || words[plane][1] != fill[plane])
                r->errors |= BAD_RENDER;
        }
    }
}

static RIGHT_CODE void right_observe_at(struct footprint_result *r, unsigned observer, unsigned phase,
                                        unsigned age, unsigned limit)
{
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    right_sample = (struct right_live){r->sample, observer};
    ((void (*)(struct right_live *))(uintptr_t)RASTER_CODE)(&right_sample);
    r->sample = right_sample.sample;
    const struct raster_sample *const s = &r->sample.endpoints;
    if ((s->previous & 0x3fe) != phase - 2 || (s->line & 0x3fe) != phase ||
        (s->beam & 0x3fe) != phase || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < age || s->offer_lo - s->edge_hi >= age + 64 ||
        s->offer_hi - s->offer_lo >= 64 || !s->polls) {
        r->errors |= BAD_PHASE;
        return;
    }

    if (observer == RIGHT_EDGE_EARLY) {
        for (unsigned i = 0; i < 2; ++i) {
            const struct footprint_cut *const cut = &r->sample.cuts[i];
            const unsigned cut_age = i ? RIGHT_EDGE_CUT_2 : RIGHT_EDGE_CUT_1;
            if (cut->lo - s->offer_hi < cut_age || cut->lo - s->offer_hi >= cut_age + 32 ||
                cut->hi - cut->lo >= RIGHT_EDGE_STEP)
                r->errors |= BAD_PHASE;
            if (cut->current < s->start || cut->current > s->end || cut->current & 7 ||
                (i && cut->current < r->sample.cuts[0].current))
                r->errors |= BAD_DMA;
        }
    } else if (observer == RIGHT_EDGE_CURRENT) {
        if (!s->cursor_hi || s->current != s->end || s->cursor_hi - s->offer_hi >= limit ||
            (s->last_active && (s->last_active < s->start || s->last_active >= s->end || s->last_active & 7)))
            r->errors |= BAD_DMA;
    } else if (!s->irq_hi || !(s->mi & MI_DP) || s->irq_hi - s->offer_hi >= limit) {
        r->errors |= BAD_IRQ;
    }
}

static inline void right_observe(struct footprint_result *r, unsigned observer, unsigned phase, unsigned limit)
{
    right_observe_at(r, observer, phase, RASTER_AGE, limit);
}

static RIGHT_CODE void right_finish(struct footprint_result *r, unsigned limit,
                                     uint32_t *settled_count, uint32_t *settled_mi)
{
    const struct raster_sample *const s = &r->sample.endpoints;
    const uint32_t begin = s->offer_hi ? s->offer_hi : TICKS_READ();
    while (TICKS_READ() - begin < limit) {}
    *settled_count = TICKS_READ();
    *settled_mi = *mi;
    r->final_start = dp[0];
    r->final_end = dp[1];
    r->final_current = dp[2];
    r->status = dp[3];
    *mi_mode = 0x800;
    fence();
    r->mi_after_ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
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
    const unsigned words = r->groups * GROUP_WORDS;
    if (hash(UncachedAddr(COMMANDS), words + 2) != r->command_hash)
        r->errors |= BAD_RENDER;
    if (r->final_start != s->start || r->final_end != s->end || r->final_current != s->end ||
        (r->status & DPC_IDLE_MASK) || !quiet())
        r->errors |= BAD_DMA;
    if (!(*settled_mi & MI_DP) || r->mi_after_ack & MI_DP)
        r->errors |= BAD_IRQ;
    if (r->vi_control != VI_CONTROL || r->vi_origin != PhysicalAddr(SCAN) ||
        r->final_h_start != r->h_start || r->final_v_start != V_WINDOW || !(r->ri_before & r->ri_after & 0x20000))
        r->errors |= BAD_PHASE;
}

static RIGHT_CODE void right_pairs(struct right_packet *p)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        /* Pair all observers and geometries at the same measured offer age. */
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < RIGHT_ARMS; ++i) {
            struct footprint_result *const r = &p->runs[visit][i].edge.run;
            const struct footprint_result *const command = &p->runs[0][i - i % RIGHT_CONDITIONS].edge.run;
            const struct footprint_result *const render = &p->runs[0][i - i % RIGHT_OBSERVERS].edge.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != command->command_hash || r->prefix_hash != command->prefix_hash ||
                r->color_hash != render->color_hash || r->depth_hash != render->depth_hash ||
                r->texture_hash != p->runs[0][0].edge.run.texture_hash)
                r->errors |= BAD_PAIR;
            p->errors |= r->errors;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PAIR;
    }
}

static RIGHT_CODE struct count_window right_elapsed(const struct raster_sample *s, unsigned observer)
{
    return observer == RIGHT_EDGE_CURRENT ? from_offer(s, s->cursor_lo, s->cursor_hi) :
                                            from_offer(s, s->irq_lo, s->irq_hi);
}

static RIGHT_CODE void right_score(struct right_packet *p)
{
    /* The profile resolves signed service steps with separate 96-Count
       observers. The near clear checks the same edges with zero writes. */
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned shape = 0; shape < RIGHT_SHAPES; ++shape) {
            const unsigned step = shape % 3;
            if (!step)
                continue;
            for (unsigned condition = 0; condition < RIGHT_CONDITIONS; ++condition) {
                const unsigned observer = condition % RIGHT_OBSERVERS;
                if (observer == RIGHT_EDGE_EARLY)
                    continue;
                const unsigned i = shape * RIGHT_CONDITIONS + condition;
                struct footprint_result *const a = &p->runs[v][i - RIGHT_CONDITIONS].edge.run;
                struct footprint_result *const b = &p->runs[v][i].edge.run;
                const struct count_window contrast =
                    edge_difference(right_elapsed(&a->sample.endpoints, observer),
                                    right_elapsed(&b->sample.endpoints, observer));
                struct count_window band = {-384, 384};
                if (shape < 3 && step == 1)
                    band = (struct count_window){-1600, -750};
                else if (shape >= 3 && step == 1)
                    band = observer == RIGHT_EDGE_CURRENT ? (struct count_window){17800, 19100} :
                                                           (struct count_window){18100, 19600};
                else if (shape >= 3 && b->clear == FAR_Z)
                    band = (struct count_window){6800, 7900};
                if (!ACCU_TIMING_WINDOW(contrast, band)) {
                    b->errors |= RIGHT_BAD_TIME;
                    p->errors |= b->errors;
                }
            }
        }
}

static RIGHT_CODE void raster_right_edge(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct right_packet *const p = &right_report;
    memset(p, 0, sizeof *p);
    p->magic = RIGHT_MAGIC;
    p->version = 2;
    p->count = RIGHT_ARMS * VISITS;
    p->stride = sizeof(struct right_result);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RIGHT_EDGE_STEP;
    p->cut1 = RIGHT_EDGE_CUT_1;
    p->cut2 = RIGHT_EDGE_CUT_2;

    narrow_seed();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_raster_right_edge_poll, RIGHT_EDGE_CODE_BYTES);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < RIGHT_ARMS; ++i) {
            const unsigned index = v ? RIGHT_ARMS - 1 - i : i;
            const unsigned shape = index / RIGHT_CONDITIONS;
            const unsigned width = (shape < 3 ? 3 : 31) + shape % 3;
            const bool reject = index / RIGHT_OBSERVERS % RIGHT_DEPTHS;
            struct right_result *const entry = &p->runs[v][index];
            struct edge_result *const e = &entry->edge;
            struct footprint_result *const r = &e->run;
            *r = (struct footprint_result){
                .sequence = v * RIGHT_ARMS + i + 1, .visit = v,
                .arm = shape << NARROW_SHAPE_SHIFT | (reject ? REJECT : 0),
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .mode = footprint_modes[0], .clear = reject ? FOOTPRINT_DEPTH_CLEAR : FAR_Z,
                .width = width, .rows = EDGE_ROWS, .groups = NARROW_GROUPS,
            };
            entry->observer = index % RIGHT_OBSERVERS;
            e->left = X << 16;
            e->right = (X + width) << 16;
            e->words = (width + 3) / 4;
            if (narrow_begin(r)) {
                edge_stage(e);
                right_observe(r, entry->observer, RASTER_PHASE, RIGHT_EDGE_LIMIT);
                right_finish(r, RIGHT_EDGE_LIMIT, &entry->settled_count, &entry->settled_mi);
                if (!(r->errors & (BAD_DMA | BAD_IRQ)))
                    right_surface(e, entry->lines);
            }
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    right_pairs(p);
    if (!p->errors)
        right_score(p);
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact_scored(result, p->errors, EDGE_BAD_TERMINAL_TIME | EDGE_BAD_IRQ_TIME | RIGHT_BAD_TIME);
}
