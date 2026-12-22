#define HEIGHT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.raster_edge_height")))

enum {
    HEIGHT_MAGIC = 0x54455735, /* TEW5 */
    HEIGHT_SHORT = 16, HEIGHT_TALL = 32, HEIGHT_MAX_ROWS = 64,
    HEIGHT_SHAPES = 3, HEIGHT_LAYOUTS = 3,
    HEIGHT_PER_LAYOUT = HEIGHT_SHAPES * RIGHT_DEPTHS,
    HEIGHT_GEOMETRIES = HEIGHT_LAYOUTS * HEIGHT_PER_LAYOUT,
    HEIGHT_BORDER_GEOMETRIES = 4,
    HEIGHT_SURFACES = HEIGHT_GEOMETRIES + HEIGHT_BORDER_GEOMETRIES,
    HEIGHT_ARMS = HEIGHT_SURFACES * RIGHT_OBSERVERS,
    HEIGHT_BORDER = 8, HEIGHT_LIMIT = 300000,
};

struct height_result {
    struct edge_result edge;
    uint32_t observer, settled_mi, settled_count, span_height;
    uint32_t beam_lo, beam, beam_hi;
};

struct height_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct height_result runs[VISITS][HEIGHT_ARMS];
    struct right_line surfaces[HEIGHT_SURFACES][HEIGHT_MAX_ROWS];
};

#define height_report (*(struct height_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_right_edge_previous_line[], accu_right_edge_target_line[], accu_right_edge_limit[];

_Static_assert(offsetof(struct height_packet, runs) == 60 && sizeof(struct height_result) == 320 &&
               sizeof(struct right_line) == 48 && sizeof height_report <= NARROW_LIVE_OFFSET &&
               HEIGHT_MAX_ROWS + Y <= HEIGHT && 2 * NARROW_GROUPS <= LONG,
               "TEW5 uses the TEW4 command, surface, sampler and live sample regions");

static HEIGHT_CODE bool height_install(unsigned phase)
{
    uint32_t image[RIGHT_EDGE_CODE_BYTES / 4];
    const struct { const uint32_t *slot; uint32_t before, after; } patches[] = {
        {accu_right_edge_previous_line, 0x398c0000u | (RASTER_PHASE - 2), 0x398c0000u | (phase - 2)},
        {accu_right_edge_target_line, 0x39ad0000u | RASTER_PHASE, 0x39ad0000u | phase},
        {accu_right_edge_limit, 0x3c150000u | (RIGHT_EDGE_LIMIT >> 16), 0x3c150000u | (HEIGHT_LIMIT >> 16)},
        {accu_right_edge_limit + 1, 0x36b50000u | (RIGHT_EDGE_LIMIT & 0xffff),
                                  0x36b50000u | (HEIGHT_LIMIT & 0xffff)},
    };
    memcpy(image, accu_raster_right_edge_poll, sizeof image);
    for (unsigned i = 0; i < sizeof patches / sizeof *patches; ++i) {
        const size_t word = patches[i].slot - accu_raster_right_edge_poll;
        if (word >= sizeof image / sizeof *image || image[word] != patches[i].before)
            return false;
        image[word] = patches[i].after;
    }
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), image, sizeof image);
    return true;
}

static HEIGHT_CODE void height_seed_trial(struct height_result *entry, unsigned visit, unsigned order,
                                          unsigned key, unsigned observer)
{
    const bool border = key >= HEIGHT_GEOMETRIES;
    const unsigned layout = key / HEIGHT_PER_LAYOUT;
    const bool reject = !border && (key & 1);
    const bool visible = border && (key & 1);
    const unsigned width = border ? 4 + (key - HEIGHT_GEOMETRIES) / 2 : 31 + key / 2 % HEIGHT_SHAPES;
    const bool split = layout == 2 && !border;
    const bool tall = layout == 1;
    struct edge_result *const edge = &entry->edge;
    edge->run = (struct footprint_result){
        .sequence = visit * HEIGHT_ARMS + order + 1, .visit = visit,
        .arm = key << NARROW_SHAPE_SHIFT | (reject ? REJECT : 0) | (visible ? VISIBLE : 0),
        .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
        .mode = footprint_modes[0], .clear = reject ? FOOTPRINT_DEPTH_CLEAR : FAR_Z,
        .width = width, .rows = tall || split ? HEIGHT_MAX_ROWS : EDGE_ROWS,
        .groups = split ? 2 * NARROW_GROUPS : NARROW_GROUPS,
        .h_start = visible ? H_OPEN : 0,
    };
    edge->left = X << 16;
    edge->right = (X + width) << 16;
    edge->words = (width + 3) / 4;
    entry->observer = observer;
    entry->span_height = tall ? HEIGHT_TALL : HEIGHT_SHORT;
}

static HEIGHT_CODE void height_measure(struct height_result *entry, unsigned phase, struct right_line *lines)
{
    struct edge_result *const edge = &entry->edge;
    struct footprint_result *const r = &edge->run;
    if (!narrow_begin(r))
        return;
    edge_stage_bands(edge, r->rows / entry->span_height);
    right_observe(r, entry->observer, phase, HEIGHT_LIMIT);

    /* The extra beam observation runs after the selected observer returns. */
    const uint32_t lo = TICKS_READ();
    const uint32_t beam = vi[4];
    const uint32_t hi = TICKS_READ();
    entry->beam_lo = lo;
    entry->beam = beam;
    entry->beam_hi = hi;
    const struct raster_sample *const s = &r->sample.endpoints;
    uint32_t end = r->sample.cuts[1].hi;
    if (entry->observer == RIGHT_EDGE_CURRENT)
        end = s->cursor_hi;
    else if (entry->observer == RIGHT_EDGE_IRQ)
        end = s->irq_hi;
    if (lo - end > 1024 || hi - lo > 128)
        r->errors |= BAD_PHASE;
    if (phase == HEIGHT_BORDER && ((beam & 0x3fe) < HEIGHT_BORDER || (beam & 0x3fe) >= (V_WINDOW >> 16)))
        r->errors |= BAD_PHASE;

    right_finish(r, HEIGHT_LIMIT, &entry->settled_count, &entry->settled_mi);
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        right_surface(edge, lines);
}

static HEIGHT_CODE void height_pairs(struct height_packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared[] = {{0, INT32_MAX}, {0, INT32_MAX}};
        for (unsigned i = 0; i < HEIGHT_ARMS; ++i) {
            const unsigned key = i / RIGHT_OBSERVERS;
            const bool border = key >= HEIGHT_GEOMETRIES;
            struct footprint_result *const r = &p->runs[v][i].edge.run;
            const struct footprint_result *const witness = &p->runs[0][key * RIGHT_OBSERVERS].edge.run;
            const struct footprint_result *const command = &p->runs[0][(key & ~1u) * RIGHT_OBSERVERS].edge.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
            if (lo > shared[border].lo)
                shared[border].lo = lo;
            if (hi < shared[border].hi)
                shared[border].hi = hi;
            if (r->command_hash != command->command_hash || r->prefix_hash != command->prefix_hash ||
                r->color_hash != witness->color_hash || r->depth_hash != witness->depth_hash ||
                r->texture_hash != p->runs[0][0].edge.run.texture_hash)
                r->errors |= BAD_PAIR;
            if ((key >= 2 * HEIGHT_PER_LAYOUT && !border) || (border && (key & 1))) {
                const unsigned offset = border ? 1 : HEIGHT_PER_LAYOUT;
                const struct footprint_result *const paired = &p->runs[0][(key - offset) * RIGHT_OBSERVERS].edge.run;
                if (r->color_hash != paired->color_hash || r->depth_hash != paired->depth_hash)
                    r->errors |= BAD_PAIR;
            }
            p->errors |= r->errors;
        }
        if (shared[0].lo > shared[0].hi || shared[1].lo > shared[1].hi)
            p->errors |= BAD_PAIR;
    }
}

static HEIGHT_CODE void height_check_delta(struct height_packet *p, unsigned visit, unsigned before,
                                            unsigned after, unsigned observer, struct count_window band)
{
    const struct footprint_result *const a = &p->runs[visit][before * RIGHT_OBSERVERS + observer].edge.run;
    struct footprint_result *const b = &p->runs[visit][after * RIGHT_OBSERVERS + observer].edge.run;
    const struct count_window delta =
        edge_difference(right_elapsed(&a->sample.endpoints, observer), right_elapsed(&b->sample.endpoints, observer));
    if (!ACCU_TIMING_WINDOW(delta, band)) {
        b->errors |= RIGHT_BAD_TIME;
        p->errors |= b->errors;
    }
}

static HEIGHT_CODE void height_score(struct height_packet *p)
{
    /* Conservative bands enclose the original-console calibration with
       room for the 96-Count observations at either side of each cut. */
    const struct count_window tie = {-384, 384};
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned observer = RIGHT_EDGE_CURRENT; observer <= RIGHT_EDGE_IRQ; ++observer) {
            for (unsigned layout = 0; layout < HEIGHT_LAYOUTS; ++layout) {
                const unsigned base = layout * HEIGHT_PER_LAYOUT;
                const struct count_window on = layout ? (struct count_window){34800, 39700} :
                                                        (struct count_window){17600, 19800};
                const struct count_window pass = layout ? (struct count_window){14100, 16100} :
                                                          (struct count_window){6700, 8000};
                for (unsigned reject = 0; reject < RIGHT_DEPTHS; ++reject) {
                    height_check_delta(p, v, base + reject, base + reject + 2, observer, on);
                    height_check_delta(p, v, base + reject + 2, base + reject + 4, observer, reject ? tie : pass);
                }
            }
            const struct count_window split = observer == RIGHT_EDGE_CURRENT ? (struct count_window){2450, 5200} :
                                                                               (struct count_window){800, 3600};
            for (unsigned k = 0; k < HEIGHT_PER_LAYOUT; ++k)
                height_check_delta(p, v, k + HEIGHT_PER_LAYOUT, k + 2 * HEIGHT_PER_LAYOUT, observer, split);
            for (unsigned k = 0; k < 2; ++k) {
                height_check_delta(p, v, HEIGHT_GEOMETRIES + 2 * k, HEIGHT_GEOMETRIES + 2 * k + 1, observer, tie);
                height_check_delta(p, v, HEIGHT_GEOMETRIES + k, HEIGHT_GEOMETRIES + k + 2, observer, tie);
            }
        }
}

static HEIGHT_CODE void raster_edge_height(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct height_packet *const p = &height_report;
    memset(p, 0, sizeof *p);
    p->magic = HEIGHT_MAGIC;
    p->version = 1;
    p->count = HEIGHT_ARMS * VISITS;
    p->stride = sizeof(struct height_result);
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
    unsigned installed = 0;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < HEIGHT_ARMS; ++i) {
            const unsigned index = v ? HEIGHT_ARMS - 1 - i : i;
            const unsigned key = index / RIGHT_OBSERVERS;
            const unsigned observer = index % RIGHT_OBSERVERS;
            const unsigned phase = key >= HEIGHT_GEOMETRIES ? HEIGHT_BORDER : RASTER_PHASE;
            if (phase != installed && !height_install(phase)) {
                p->errors |= BAD_SETUP;
                goto finished;
            }
            installed = phase;
            struct height_result *const entry = &p->runs[v][index];
            height_seed_trial(entry, v, i, key, observer);
            height_measure(entry, phase, v == 0 && observer == RIGHT_EDGE_EARLY ? p->surfaces[key] : NULL);
            p->errors |= entry->edge.run.errors;
            ++p->completed;
            if (entry->edge.run.errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    height_pairs(p);
    if (!p->errors)
        height_score(p);
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact_scored(result, p->errors, EDGE_BAD_TERMINAL_TIME | EDGE_BAD_IRQ_TIME | RIGHT_BAD_TIME);
}
