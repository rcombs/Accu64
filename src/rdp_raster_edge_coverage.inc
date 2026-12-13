#define EDGE_COVERAGE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.6.raster_edge_coverage")))
#define EDGE_COVERAGE_CONST __attribute__((section(".rodata.accu64.after_scopes.final.6.raster_edge_coverage")))

enum {
    EDGE_COVERAGE_MAGIC = 0x54455732, /* TEW2 */
    EDGE_COVERAGE_WIDTH = 4, EDGE_COVERAGE_WORDS = 4, EDGE_COVERAGE_DEPTHS = 2,
    EDGE_COVERAGE_ALIGNMENTS = 2, EDGE_COVERAGE_INSETS = 3, EDGE_COVERAGE_MODES = 3,
    EDGE_COVERAGE_CONDITIONS = EDGE_COVERAGE_MODES * EDGE_COVERAGE_DEPTHS,
    EDGE_COVERAGE_PER_INSET = EDGE_COVERAGE_ALIGNMENTS * EDGE_COVERAGE_CONDITIONS,
    EDGE_COVERAGE_ARMS = EDGE_COVERAGE_INSETS * EDGE_COVERAGE_PER_INSET,
    EDGE_AA_ENABLE = SOM_AA_ENABLE, EDGE_IMAGE_READ = SOM_READ_ENABLE,
};

struct edge_coverage_line {
    uint32_t color[EDGE_COVERAGE_WORDS], depth[EDGE_COVERAGE_WORDS];
};
struct edge_coverage_result {
    struct edge_result edge;
    struct edge_coverage_line lines[EDGE_ROWS];
};
struct edge_coverage_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct edge_coverage_result runs[VISITS][EDGE_COVERAGE_ARMS];
};

#define edge_coverage_report (*(struct edge_coverage_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct edge_coverage_packet, runs) == 60 &&
               offsetof(struct edge_coverage_result, lines) == sizeof(struct edge_result) &&
               sizeof edge_coverage_report <= NARROW_LIVE_OFFSET &&
               EDGE_COVERAGE_WORDS * 2 > EDGE_COVERAGE_WIDTH + 1 &&
               (WIDTH * 2) % 8 == 0,
               "TEW2 exports both RGBA16 and Z words at the fixed narrow sampler aperture");

static const uint32_t coverage_insets[EDGE_COVERAGE_INSETS] EDGE_COVERAGE_CONST = {0, 0x2000, 0x4000};
static const uint32_t coverage_mode_clear[EDGE_COVERAGE_MODES] EDGE_COVERAGE_CONST = {
    0, EDGE_AA_ENABLE, EDGE_IMAGE_READ,
};

static EDGE_COVERAGE_CODE void coverage_render(struct edge_coverage_result *entry)
{
    struct edge_result *const e = &entry->edge;
    struct footprint_result *const r = &e->run;
    const volatile uint16_t *const c = UncachedAddr(footprint_surface(r->color));
    const volatile uint16_t *const z = UncachedAddr(footprint_surface(r->depth));
    edge_render(e);
    for (unsigned y = 0; y < EDGE_ROWS; ++y) {
        const unsigned offset = GUARDS + (Y + y) * WIDTH + X;
        const volatile uint32_t *const cw = (const volatile uint32_t *)(c + offset);
        const volatile uint32_t *const zw = (const volatile uint32_t *)(z + offset);
        for (unsigned word = 0; word < EDGE_COVERAGE_WORDS; ++word) {
            entry->lines[y].color[word] = cw[word];
            entry->lines[y].depth[word] = zw[word];
        }
    }
}

static EDGE_COVERAGE_CODE void coverage_measure(struct edge_coverage_result *entry)
{
    struct edge_result *const e = &entry->edge;
    struct footprint_result *const r = &e->run;
    if (!narrow_begin(r))
        return;
    edge_stage(e);
    narrow_observe(r, RASTER_PHASE);
    narrow_settled_state(r);
    const struct raster_sample *const s = &r->sample.endpoints;
    if (s->last_active && (s->last_active < s->start || s->last_active >= s->end || (s->last_active & 7)))
        r->errors |= BAD_DMA;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        coverage_render(entry);
}

static EDGE_COVERAGE_CODE void coverage_pairs(void)
{
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < EDGE_COVERAGE_ARMS; ++i) {
            const unsigned first = i - i % EDGE_COVERAGE_CONDITIONS;
            struct footprint_result *const r = &edge_coverage_report.runs[v][i].edge.run;
            const struct footprint_result *const shape = &edge_coverage_report.runs[0][first].edge.run;
            const unsigned witness = (i / EDGE_COVERAGE_CONDITIONS & 1) * EDGE_COVERAGE_CONDITIONS + (i & 1);
            const struct footprint_result *const surface = &edge_coverage_report.runs[0][witness].edge.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const struct count_window launch = {s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
            if (launch.lo > shared.lo)
                shared.lo = launch.lo;
            if (launch.hi < shared.hi)
                shared.hi = launch.hi;
            if (r->command_hash != shape->command_hash || r->prefix_hash != shape->prefix_hash ||
                r->texture_hash != edge_coverage_report.runs[0][0].edge.run.texture_hash ||
                r->color_hash != surface->color_hash || r->depth_hash != surface->depth_hash)
                r->errors |= BAD_PAIR;
            edge_coverage_report.errors |= r->errors;
        }
        if (shared.lo > shared.hi)
            edge_coverage_report.errors |= BAD_PAIR;
    }
}

/* Score the cold-calibrated signed contrasts with margin for the
   384-Count observer cadence. Keep the early cuts as raw evidence. */
static EDGE_COVERAGE_CODE void coverage_check_band(const struct footprint_result *base,
                                                     struct footprint_result *inset,
                                                     struct count_window band)
{
    const struct raster_sample *const a = &base->sample.endpoints, *const b = &inset->sample.endpoints;
    const struct count_window current = edge_difference(from_offer(a, a->cursor_lo, a->cursor_hi),
                                                        from_offer(b, b->cursor_lo, b->cursor_hi));
    const struct count_window irq = edge_difference(from_offer(a, a->irq_lo, a->irq_hi),
                                                    from_offer(b, b->irq_lo, b->irq_hi));
    if (!ACCU_TIMING_WINDOW(current, band))
        inset->errors |= EDGE_BAD_TERMINAL_TIME;
    if (!ACCU_TIMING_WINDOW(irq, band))
        inset->errors |= EDGE_BAD_IRQ_TIME;
    edge_coverage_report.errors |= inset->errors;
}

static EDGE_COVERAGE_CODE void coverage_score(void)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < EDGE_COVERAGE_PER_INSET; ++i) {
            const struct footprint_result *const integer = &edge_coverage_report.runs[v][i].edge.run;
            struct footprint_result *const eighth = &edge_coverage_report.runs[v][i + EDGE_COVERAGE_PER_INSET].edge.run;
            struct footprint_result *const quarter = &edge_coverage_report.runs[v][i + 2 * EDGE_COVERAGE_PER_INSET].edge.run;
            const bool shifted = i >= EDGE_COVERAGE_CONDITIONS;
            const bool pass = integer->clear == FAR_Z;
            struct count_window band;
            if (integer->mode & EDGE_IMAGE_READ)
                band = shifted ? (struct count_window){1280, 4096} : (struct count_window){512, 2432};
            else
                band = pass && !shifted ? (struct count_window){-2048, -512} : (struct count_window){-512, 512};
            coverage_check_band(integer, eighth, band);
            coverage_check_band(integer, quarter, band);
            coverage_check_band(eighth, quarter, (struct count_window){-RASTER_STEP, RASTER_STEP});
        }
}

static EDGE_COVERAGE_CODE void raster_edge_coverage(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    memset(&edge_coverage_report, 0, sizeof edge_coverage_report);
    struct edge_coverage_packet *const p = &edge_coverage_report;
    p->magic = EDGE_COVERAGE_MAGIC;
    p->version = 1;
    p->count = EDGE_COVERAGE_ARMS * VISITS;
    p->stride = sizeof(struct edge_coverage_result);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RASTER_STEP;
    p->cut1 = NARROW_FIRST_POLL * RASTER_STEP;
    p->cut2 = NARROW_LAST_POLL * RASTER_STEP;
    narrow_seed();
    if (!narrow_install(RASTER_PHASE)) {
        p->errors |= BAD_SETUP;
        goto finished;
    }
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < EDGE_COVERAGE_ARMS; ++i) {
            const unsigned index = v ? EDGE_COVERAGE_ARMS - 1 - i : i;
            const unsigned shape = index / EDGE_COVERAGE_CONDITIONS;
            const unsigned mode = (index / EDGE_COVERAGE_DEPTHS) % EDGE_COVERAGE_MODES;
            const bool pass = index & 1;
            const unsigned left = X + (shape & 1);
            const unsigned right = left + EDGE_COVERAGE_WIDTH;
            struct edge_coverage_result *const entry = &p->runs[v][index];
            struct edge_result *const e = &entry->edge;
            e->run = (struct footprint_result){
                .sequence = v * EDGE_COVERAGE_ARMS + i + 1, .visit = v,
                .arm = shape << NARROW_SHAPE_SHIFT | (!pass ? REJECT : 0),
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .mode = footprint_modes[0] & ~coverage_mode_clear[mode],
                .clear = pass ? FAR_Z : FOOTPRINT_DEPTH_CLEAR,
                .width = EDGE_COVERAGE_WIDTH, .rows = EDGE_ROWS, .groups = NARROW_GROUPS,
                .h_start = 0,
            };
            e->left = left << 16;
            e->right = (right << 16) - coverage_insets[shape / 2];
            e->words = (right - 1) / 4 - left / 4 + 1;
            coverage_measure(entry);
            p->errors |= e->run.errors;
            ++p->completed;
            if (e->run.errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    coverage_pairs();
    if (!p->errors)
        coverage_score();
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact_scored(result, p->errors, EDGE_BAD_TERMINAL_TIME | EDGE_BAD_IRQ_TIME);
}

static EDGE_COVERAGE_CODE void edge_coverage_dispatch(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_PUBLICATION_EDGE_COVERAGE)
        raster_edge_coverage(result);
    else
        accu_rdp_publication_select(result);
}
