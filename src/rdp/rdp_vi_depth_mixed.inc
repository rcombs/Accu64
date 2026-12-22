/* The mixed-depth profiles reuse DTP3's fixed timed trial.
   DTP4 exports two layouts and DTP5 exports all four. */
enum {
    DEPTH_MIXED_MAGIC = 0x44545034, /* DTP4 */
    DEPTH_MIXED_RECIPROCAL_MAGIC = 0x44545035, /* DTP5 */
    DEPTH_MIXED_LAYOUTS = 2,
    DEPTH_MIXED_TRIALS_MAX = VISITS * DEPTH_PLACEMENTS * DEPTH_MIXED_PATTERNS,
    DEPTH_FOOTPRINTS = sizeof footprints / sizeof *footprints,
    DEPTH_MAX_ROWS = 40,
    DEPTH_SPLIT_FAR_TOP = 0x0a, DEPTH_ALTERNATE_FAR_EVEN = 0x00,
    DEPTH_CADENCE_RESIDUAL = 2048,
};
/* Balance the two cadences using the measured all-pass row widths.
   Each polarity keeps 71 far rows and the same total accepted pixels. */
static const uint8_t depth_mixed_splits[DEPTH_FOOTPRINTS]
    __attribute__((section(".rodata.accu64.after_scopes.final.3.depth_mixed"))) = {22, 21, 20, 20};

struct depth_mixed_color {
    uint32_t color_hash, depth_hash;
};
struct depth_mixed_row {
    struct depth_placement_row base;
    uint32_t accepted[DEPTH_FOOTPRINTS], rejected[DEPTH_FOOTPRINTS];
};
struct depth_mixed_report {
    uint32_t header[offsetof(struct rdp_vi_fetch_report, warm) / sizeof(uint32_t)];
    uint32_t magic, stride, layouts, shift, live, split_far_top, alternate_far_even;
    uint32_t split[DEPTH_FOOTPRINTS];
    uint32_t covered[DEPTH_FOOTPRINTS][DEPTH_MAX_ROWS];
    struct depth_mixed_color expected[DEPTH_MIXED_SEEDS];
    struct depth_placement_row warm[MODES];
    struct depth_mixed_row trials[DEPTH_MIXED_TRIALS_MAX];
};
#define depth_mixed (*(struct depth_mixed_report *)ACCU_SCRATCH(depth_placement_raw))
_Static_assert(sizeof depth_mixed <= ACCU_depth_placement_raw_BYTES &&
               sizeof(struct depth_mixed_row) == 460, "Mixed depth packet layout");

DEPTH_PLACEMENT_CODE static bool depth_mixed_near(uint32_t seed, unsigned footprint, unsigned row)
{
    const unsigned mode = seed - 1;
    const unsigned flip = mode / DEPTH_MIXED_PATTERNS;
    const bool far = mode % DEPTH_MIXED_PATTERNS ?
        (row & 1) == ((DEPTH_ALTERNATE_FAR_EVEN >> footprint & 1) ? 0u : 1u) :
        (row < depth_mixed.split[footprint]) == ((DEPTH_SPLIT_FAR_TOP >> footprint & 1) != 0);
    return far == flip;
}

DEPTH_PLACEMENT_CODE static void depth_prime_mixed(uint32_t seed)
{
    volatile uint32_t *const depth = surface(report.depth);
    for (unsigned i = 0; i < DEPTH_FOOTPRINTS; ++i) {
        const struct footprint *const f = &footprints[i];
        for (unsigned row = 0; row < f->rows; ++row)
            if (depth_mixed_near(seed, i, row))
                for (unsigned x = f->x; x < f->x + f->width; x += 2)
                    depth[((f->y + row) * WIDTH + x) / 2] = 0;
    }
    sync_bus();
}

static unsigned depth_mixed_arms(void)
{
    return depth_mixed.layouts * DEPTH_MIXED_PATTERNS;
}

static size_t depth_mixed_bytes(unsigned layouts)
{
    return offsetof(struct depth_mixed_report, trials) +
        VISITS * layouts * DEPTH_MIXED_PATTERNS * sizeof(struct depth_mixed_row);
}

static struct depth_mixed_row *depth_mixed_slot(unsigned visit, unsigned layout, unsigned pattern)
{
    return &depth_mixed.trials[visit * depth_mixed_arms() + layout * DEPTH_MIXED_PATTERNS + pattern];
}

DEPTH_PLACEMENT_CODE static void depth_mixed_init(bool reciprocal)
{
    const unsigned layouts = reciprocal ? DEPTH_PLACEMENTS : DEPTH_MIXED_LAYOUTS;
    memset(&depth_mixed, 0, depth_mixed_bytes(layouts));
    depth_mixed.magic = reciprocal ? DEPTH_MIXED_RECIPROCAL_MAGIC : DEPTH_MIXED_MAGIC;
    depth_mixed.stride = sizeof(struct depth_mixed_row);
    depth_mixed.layouts = layouts;
    depth_mixed.shift = DEPTH_REGION_SHIFT;
    depth_mixed.live = (uintptr_t)&depth_scratch;
    depth_mixed.split_far_top = DEPTH_SPLIT_FAR_TOP;
    depth_mixed.alternate_far_even = DEPTH_ALTERNATE_FAR_EVEN;
    for (unsigned i = 0; i < DEPTH_FOOTPRINTS; ++i)
        depth_mixed.split[i] = depth_mixed_splits[i];
}

static unsigned depth_pixel_count(uint32_t color)
{
    return ((color >> 16) != (CLEAR_COLOR >> 16)) + ((uint16_t)color != (uint16_t)CLEAR_COLOR);
}

/* Project each mixed result from the checked all-pass frame before the
   near warmup replaces it. The full frame and its guard stay independent. */
DEPTH_PLACEMENT_CODE static void depth_mixed_reference(void)
{
    const volatile uint32_t *const color = surface(report.color), *const depth = surface(report.depth);
    for (unsigned i = 0; i < DEPTH_MIXED_SEEDS; ++i)
        depth_mixed.expected[i] = (struct depth_mixed_color){2166136261u, 2166136261u};
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; x += 2) {
            const unsigned word = (y * WIDTH + x) / 2;
            const uint32_t c = color[word], z = depth[word];
            unsigned i;
            for (i = 0; i < DEPTH_FOOTPRINTS; ++i) {
                const struct footprint *const f = &footprints[i];
                if (y - f->y < f->rows && x - f->x < f->width)
                    break;
            }
            const unsigned row = i < DEPTH_FOOTPRINTS ? y - footprints[i].y : 0;
            if (i < DEPTH_FOOTPRINTS)
                depth_mixed.covered[i][row] += depth_pixel_count(c);
            for (unsigned k = 0; k < DEPTH_MIXED_SEEDS; ++k) {
                const bool near = i < DEPTH_FOOTPRINTS && depth_mixed_near(k + 1, i, row);
                struct depth_mixed_color *const w = &depth_mixed.expected[k];
                w->color_hash = (w->color_hash ^ (near ? CLEAR_COLOR : c)) * 16777619u;
                w->depth_hash = (w->depth_hash ^ (near ? 0 : z)) * 16777619u;
            }
        }
}

DEPTH_PLACEMENT_CODE static bool depth_mixed_warm(unsigned near)
{
    struct depth_placement_row *const row = &depth_mixed.warm[near];
    const bool done = depth_measure_placement(row, 0, 0, near ? 0 : CLEAR_DEPTH);
    if (done && !near && !row->trial.failed)
        depth_mixed_reference();
    report.warm[near] = row->trial;
    return done;
}

DEPTH_PLACEMENT_CODE static void depth_mixed_coverage(struct depth_mixed_row *row)
{
    struct trial *const r = &row->base.trial;
    const struct depth_mixed_color *const expected = &depth_mixed.expected[r->depth_clear - 1];
    if (r->color_hash != expected->color_hash || r->depth_hash != expected->depth_hash)
        r->failed |= BAD_SURFACE;
    const volatile uint32_t *const color = surface(report.color);
    unsigned near_rows = 0, total_rows = 0;
    for (unsigned i = 0; i < DEPTH_FOOTPRINTS; ++i) {
        const struct footprint *const f = &footprints[i];
        total_rows += f->rows;
        for (unsigned y = 0; y < f->rows; ++y) {
            unsigned painted = 0;
            for (unsigned x = f->x; x < f->x + f->width; x += 2)
                painted += depth_pixel_count(color[((y + f->y) * WIDTH + x) / 2]);
            const bool near = depth_mixed_near(r->depth_clear, i, y);
            const unsigned reference = depth_mixed.covered[i][y];
            if (painted != (near ? 0 : reference))
                r->failed |= BAD_SURFACE;
            row->accepted[i] += painted;
            if (near) {
                ++near_rows;
                row->rejected[i] += reference;
            }
        }
        if (!row->accepted[i] || !row->rejected[i])
            r->failed |= BAD_SURFACE;
    }
    if (near_rows * 2 != total_rows)
        r->failed |= BAD_SURFACE;
}

DEPTH_PLACEMENT_CODE static void depth_mixed_runs(void)
{
    for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
        for (unsigned slot = 0; slot < depth_mixed_arms() && !report.failed; ++slot) {
            const unsigned key = (visit & 1) ? depth_mixed_arms() - 1 - slot : slot;
            const unsigned layout = key / DEPTH_MIXED_PATTERNS, pattern = key % DEPTH_MIXED_PATTERNS;
            const uint32_t seed = 1 + pattern + (visit / 2) * DEPTH_MIXED_PATTERNS;
            struct depth_mixed_row *const row = depth_mixed_slot(visit, layout, pattern);
            row->base.sequence = ++report.attempted;
            if (depth_measure_placement(&row->base, 0, layout, seed)) {
                depth_mixed_coverage(row);
                ++report.complete;
            }
            report.failed |= row->base.trial.failed;
        }
}

static struct signed_window depth_mixed_elapsed(const struct trial *r, bool irq)
{
    return elapsed(irq ? r->irq : r->fetched, r->final_sp);
}

static bool depth_small_residual(struct signed_window residual)
{
    return accu_timing_at_least(residual.lo, -DEPTH_CADENCE_RESIDUAL) &&
           accu_timing_at_most(residual.hi, DEPTH_CADENCE_RESIDUAL);
}

DEPTH_PLACEMENT_CODE static void depth_mixed_export(struct accu_result *result)
{
    if (!report.failed && (report.complete != VISITS * depth_mixed_arms() || report.warm_complete != MODES))
        report.failed |= BAD_SCHEDULE;
    const bool reciprocal = depth_mixed.layouts == DEPTH_PLACEMENTS;
    for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
        const bool flipped = visit >= VISITS / 2;
        struct trial arms[DEPTH_PLACEMENTS][DEPTH_MIXED_PATTERNS];
        for (unsigned layout = 0; layout < depth_mixed.layouts; ++layout)
            for (unsigned pattern = 0; pattern < DEPTH_MIXED_PATTERNS; ++pattern)
                arms[layout][pattern] = depth_mixed_slot(visit, layout, pattern)->base.trial;
        if (!depth_match_phase(arms, depth_mixed.layouts, reciprocal)) {
            report.failed |= DEPTH_BAD_PHASE;
            continue;
        }
        for (unsigned layout = 0; layout < depth_mixed.layouts; ++layout) {
            const struct depth_mixed_row *const split = depth_mixed_slot(visit, layout, 0);
            const struct depth_mixed_row *const alternate = depth_mixed_slot(visit, layout, 1);
            unsigned split_pass = 0, alternate_pass = 0;
            for (unsigned f = 0; f < DEPTH_FOOTPRINTS; ++f) {
                split_pass += split->accepted[f];
                alternate_pass += alternate->accepted[f];
            }
            if (split_pass != alternate_pass || (reciprocal && split_pass != (flipped ? 3690 : 3498)))
                report.failed |= BAD_SURFACE;
        }
        for (unsigned pattern = 0; pattern < DEPTH_MIXED_PATTERNS; ++pattern) {
            for (unsigned single = 1; single <= (reciprocal ? 2u : 1u); ++single)
                for (unsigned shared = 0; shared < depth_mixed.layouts; shared += 3) {
                    const struct trial *const a = &arms[single][pattern], *const b = &arms[shared][pattern];
                    if ((!accu_timing_at_most(contrast(depth_mixed_elapsed(a, false), depth_mixed_elapsed(b, false)).hi,
                                              (0) - 1) ||
                         !accu_timing_at_most(contrast(depth_mixed_elapsed(a, true), depth_mixed_elapsed(b, true)).hi,
                                              (0) - 1) ||
                         !accu_timing_at_least(a->cuts[CUTS - 1].current, (b->cuts[CUTS - 1].current) + 1)))
                        report.failed |= DEPTH_BAD_PLACEMENT_CONTRAST;
                }
        }
        for (unsigned irq = 0; irq < 2; ++irq) {
            struct signed_window time[DEPTH_PLACEMENTS][DEPTH_MIXED_PATTERNS], cadence[DEPTH_PLACEMENTS];
            for (unsigned layout = 0; layout < depth_mixed.layouts; ++layout) {
                for (unsigned pattern = 0; pattern < DEPTH_MIXED_PATTERNS; ++pattern)
                    time[layout][pattern] = depth_mixed_elapsed(&arms[layout][pattern], irq);
                cadence[layout] = contrast(time[layout][1], time[layout][0]);
            }
            for (unsigned single = 1; single <= (reciprocal ? 2u : 1u); ++single) {
                const struct signed_window change = contrast(cadence[single], cadence[0]);
                if ((flipped ? !accu_timing_at_most(change.hi, (0) - 1) : !accu_timing_at_least(change.lo, (0) + 1)))
                    report.failed |= DEPTH_BAD_CADENCE_CONTRAST;
            }
            if (reciprocal) {
                if (!depth_small_residual(contrast(cadence[2], cadence[1])) ||
                    !depth_small_residual(contrast(cadence[3], cadence[0])))
                    report.failed |= DEPTH_BAD_CADENCE_CONTRAST;
                for (unsigned pattern = 0; pattern < DEPTH_MIXED_PATTERNS; ++pattern)
                    if ((!accu_timing_at_least(contrast(time[2][pattern], time[1][pattern]).lo, (0) + 1) ||
                         !accu_timing_at_most(contrast(time[3][pattern], time[0][pattern]).hi, (0) - 1)))
                        report.failed |= DEPTH_BAD_PLACEMENT_CONTRAST;
            }
        }
    }
    report.color = depth_image_base(true);
    report.depth = depth_image_base(false);
    report.ready = 1;
    memcpy(depth_mixed.header, &report, sizeof depth_mixed.header);
    const size_t bytes = depth_mixed_bytes(depth_mixed.layouts);
    data_cache_hit_writeback(&depth_mixed, bytes);
    accu_probe_capture(PROBE_ID, &depth_mixed, bytes);
    accu_exact(result, report.failed, 0);
}
