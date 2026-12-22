#define EDGE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.5.raster_edge")))
#define EDGE_CONST __attribute__((section(".rodata.accu64.after_scopes.final.5.raster_edge")))

enum {
    EDGE_MAGIC = 0x54455731, /* TEW1 */
    EDGE_ROWS = 32, EDGE_ARMS_PER_SHAPE = 8,
    EDGE_SHAPES = 6, EDGE_ARMS = EDGE_SHAPES * EDGE_ARMS_PER_SHAPE,
    EDGE_BAD_TERMINAL_TIME = 64, EDGE_BAD_IRQ_TIME = 128,
};
static const struct edge_shape { uint32_t width, shift, inset; } edge_shapes[EDGE_SHAPES] EDGE_CONST = {
    {4, 0, 0}, {4, 1, 0}, {4, 0, 0x4000}, {4, 1, 0x4000}, {8, 0, 0}, {8, 1, 0},
};

struct edge_result {
    struct footprint_result run;
    uint32_t left, right, words, left_guard, first, last, right_guard;
};
struct edge_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct edge_result runs[VISITS][EDGE_ARMS];
};
#define edge_report (*(struct edge_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct edge_result) == 292 && offsetof(struct edge_packet, runs) == 60 &&
               sizeof edge_report <= NARROW_LIVE_OFFSET && X % 4 == 0 &&
               (FOOTPRINT_COLOR + 2 * GUARDS) % 8 == 0 &&
               (FOOTPRINT_DEPTH + 2 * GUARDS) % 8 == 0 &&
               (WIDTH * 2) % 8 == 0,
               "TEW1 records have the qualified timing scratch and aligned RGBA16/Z words");

static EDGE_CODE void edge_stage_bands(struct edge_result *e, unsigned bands)
{
    struct footprint_result *const r = &e->run;
    const unsigned height = r->rows / bands;
    for (unsigned i = 0; i < r->groups; ++i) {
        uint32_t *const group = COMMANDS + i * GROUP_WORDS;
        const unsigned top = Y + (i % bands) * height;
        narrow_group(group, r->width, top, top + height, i / bands);
        group[4] = group[8] = e->right;
        group[6] = e->left;
    }
    const unsigned words = r->groups * GROUP_WORDS;
    COMMANDS[words] = 0xe9000000;
    COMMANDS[words + 1] = 0;
    data_cache_hit_writeback(COMMANDS, (words + 2) * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = r->sample.endpoints.start + (words + 2) * 4;
    r->command_hash = hash(UncachedAddr(COMMANDS), words + 2);
    r->prefix_hash = hash(UncachedAddr(COMMANDS), words);
    fence();
}

static inline void edge_stage(struct edge_result *e)
{
    edge_stage_bands(e, 2);
}

static EDGE_CODE uint32_t edge_marker(const volatile uint16_t *color, const volatile uint16_t *depth, unsigned index)
{
    return (uint32_t)color[index] << 16 | depth[index];
}

static EDGE_CODE void edge_render(struct edge_result *e)
{
    struct footprint_result *const r = &e->run;
    const volatile uint16_t *const c = UncachedAddr(footprint_surface(r->color));
    const volatile uint16_t *const z = UncachedAddr(footprint_surface(r->depth));
    const unsigned left = e->left >> 16;
    const unsigned right = left + r->width;
    const unsigned line = GUARDS + (Y + r->rows / 2) * WIDTH;
    const bool pass = r->clear == FAR_Z;
    const unsigned middle = line + left + r->width / 2;
    r->color_pixel = c[middle];
    r->depth_pixel = z[middle];
    e->left_guard = edge_marker(c, z, line + left - 1);
    e->first = edge_marker(c, z, line + left);
    e->last = edge_marker(c, z, line + right - 1);
    e->right_guard = edge_marker(c, z, line + right);
    r->color_hash = hash((const volatile uint32_t *)c, SURFACE_BYTES / 4);
    r->depth_hash = hash((const volatile uint32_t *)z, SURFACE_BYTES / 4);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += c[i] != GUARD || c[tail] != GUARD || z[i] != GUARD || z[tail] != GUARD;
    }
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned i = GUARDS + y * WIDTH + x;
            const uint16_t pixel = c[i], depth = z[i];
            const bool painted = pass && y >= Y && y < Y + r->rows && x >= left && x < right;
            const bool color_changed = pixel != BG, depth_changed = depth != r->clear;
            r->color_touched += color_changed;
            r->depth_touched += depth_changed;
            if (color_changed != painted || depth_changed != painted || (painted && depth != r->depth_pixel))
                ++r->guards;
        }
    if (r->guards || (pass && (r->color_pixel == BG || r->depth_pixel == FAR_Z)))
        r->errors |= BAD_RENDER;
}

static EDGE_CODE void edge_run(struct edge_result *e, unsigned phase)
{
    struct footprint_result *const r = &e->run;
    if (!narrow_begin(r))
        return;
    edge_stage(e);
    narrow_observe(r, phase);
    narrow_settled_state(r);
    const struct raster_sample *const s = &r->sample.endpoints;
    if (s->last_active && (s->last_active < s->start || s->last_active >= s->end || (s->last_active & 7)))
        r->errors |= BAD_DMA;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        edge_render(e);
}

static EDGE_CODE void edge_pairs(void)
{
    /* All geometry, video and depth-clear arms in a beam cohort share an opening. */
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window launch[2] = {{0, INT32_MAX}, {0, INT32_MAX}};
        for (unsigned i = 0; i < EDGE_ARMS; ++i) {
            struct footprint_result *const r = &edge_report.runs[v][i].run;
            const struct footprint_result *const geometry = &edge_report.runs[0][i & ~7u].run;
            const struct footprint_result *const surface = &edge_report.runs[0][i & ~5u].run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const unsigned phase = (i >> 2) & 1;
            const struct count_window a = {s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
            if (a.lo > launch[phase].lo)
                launch[phase].lo = a.lo;
            if (a.hi < launch[phase].hi)
                launch[phase].hi = a.hi;
            if (r->command_hash != geometry->command_hash || r->prefix_hash != geometry->prefix_hash ||
                r->texture_hash != geometry->texture_hash || r->color_hash != surface->color_hash ||
                r->depth_hash != surface->depth_hash)
                r->errors |= BAD_PAIR;
            edge_report.errors |= r->errors;
        }
        for (unsigned phase = 0; phase < 2; ++phase)
            if (launch[phase].lo > launch[phase].hi)
                edge_report.errors |= BAD_PAIR;
    }
}

/* Centers in 384-Count polling steps. Columns follow the eight
 * measured arms: visible, rejected, and border are bits 0, 1, 2.
 * Check intersection, since each signed bracket already includes
 * both endpoint apertures. */
static const struct edge_contrast {
    unsigned from, to;
    int8_t terminal[EDGE_ARMS_PER_SHAPE], irq[EDGE_ARMS_PER_SHAPE];
} edge_contrasts[] EDGE_CONST = {
    {0, 1, {0}, {0}},
    {4, 5, {0}, {0}},
    {0, 2, {3, 3, 3, 3, 3, 3, 3, 3}, {3, 3, 3, 3, 3, 3, 3, 3}},
    {1, 3, {7, 8, 6, 7, 6, 6, 7, 7}, {7, 8, 6, 7, 7, 7, 7, 7}},
    {2, 3, {4, 5, 3, 4, 3, 3, 4, 4}, {4, 5, 3, 4, 4, 4, 4, 4}},
};

static EDGE_CODE struct count_window edge_band(int steps)
{
    return (struct count_window){steps * RASTER_STEP - RASTER_STEP / 2, steps * RASTER_STEP + RASTER_STEP / 2};
}

static EDGE_CODE struct count_window edge_difference(struct count_window before, struct count_window after)
{
    return (struct count_window){after.lo - before.hi, after.hi - before.lo};
}

static EDGE_CODE void edge_score(void)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned p = 0; p < sizeof edge_contrasts / sizeof *edge_contrasts; ++p)
            for (unsigned n = 0; n < EDGE_ARMS_PER_SHAPE; ++n) {
                const struct edge_contrast *const c = &edge_contrasts[p];
                const struct raster_sample *const a =
                    &edge_report.runs[v][c->from * EDGE_ARMS_PER_SHAPE + n].run.sample.endpoints;
                struct footprint_result *const r = &edge_report.runs[v][c->to * EDGE_ARMS_PER_SHAPE + n].run;
                const struct raster_sample *const b = &r->sample.endpoints;
                if (!ACCU_TIMING_WINDOW(edge_difference(from_offer(a, a->cursor_lo, a->cursor_hi),
                                                        from_offer(b, b->cursor_lo, b->cursor_hi)),
                                        edge_band(c->terminal[n])))
                    r->errors |= EDGE_BAD_TERMINAL_TIME;
                if (!ACCU_TIMING_WINDOW(
                        edge_difference(from_offer(a, a->irq_lo, a->irq_hi), from_offer(b, b->irq_lo, b->irq_hi)),
                        edge_band(c->irq[n])))
                    r->errors |= EDGE_BAD_IRQ_TIME;
                edge_report.errors |= r->errors;
            }
}

static EDGE_CODE void raster_edge(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&edge_report, 0, sizeof edge_report);
    edge_report.magic = EDGE_MAGIC;
    edge_report.version = 1;
    edge_report.count = EDGE_ARMS * VISITS;
    edge_report.stride = sizeof(struct edge_result);
    edge_report.command = PhysicalAddr(COMMANDS);
    edge_report.scan = PhysicalAddr(SCAN);
    edge_report.texture = FOOTPRINT_TEXELS;
    edge_report.sampler = RASTER_CODE;
    edge_report.phase = RASTER_PHASE;
    edge_report.age = RASTER_AGE;
    edge_report.step = RASTER_STEP;
    edge_report.cut1 = NARROW_FIRST_POLL * RASTER_STEP;
    edge_report.cut2 = NARROW_LAST_POLL * RASTER_STEP;
    narrow_seed();
    unsigned installed_phase = 0;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < EDGE_ARMS; ++i) {
            const unsigned index = v ? EDGE_ARMS - 1 - i : i;
            const unsigned shape = index / EDGE_ARMS_PER_SHAPE;
            const unsigned n = index % EDGE_ARMS_PER_SHAPE;
            const unsigned arm = shape << NARROW_SHAPE_SHIFT | (n & 1 ? VISIBLE : 0) |
                                 (n & 2 ? REJECT : 0) | (n & 4 ? NARROW_BORDER : 0);
            const unsigned phase = arm & NARROW_BORDER ? NARROW_PHASE_BORDER : RASTER_PHASE;
            if (phase != installed_phase && !narrow_install(phase)) {
                edge_report.errors |= BAD_SETUP;
                goto finished;
            }
            installed_phase = phase;
            const struct edge_shape *const g = &edge_shapes[shape];
            const unsigned left = X + g->shift;
            const unsigned right = left + g->width;
            struct edge_result *const e = &edge_report.runs[v][index];
            e->run = (struct footprint_result){
                .sequence = v * EDGE_ARMS + i + 1, .visit = v, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .mode = footprint_modes[0], .clear = arm & REJECT ? FOOTPRINT_DEPTH_CLEAR : FAR_Z,
                .width = g->width, .rows = EDGE_ROWS, .groups = NARROW_GROUPS,
                .h_start = arm & VISIBLE ? H_OPEN : 0,
            };
            e->left = left << 16;
            e->right = (right << 16) - g->inset;
            e->words = (right - 1) / 4 - left / 4 + 1;
            edge_run(e, phase);
            edge_report.errors |= e->run.errors;
            ++edge_report.completed;
            if (e->run.errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    edge_pairs();
    if (!edge_report.errors)
        edge_score();
finished:
    data_cache_hit_writeback(&edge_report, sizeof edge_report);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, &edge_report, sizeof edge_report);
    accu_exact_scored(result, edge_report.errors, EDGE_BAD_TERMINAL_TIME | EDGE_BAD_IRQ_TIME);
}
