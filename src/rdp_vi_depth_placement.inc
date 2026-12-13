/* Use the DTP2 fixed trial record, full-upload list and primer. */
#define DEPTH_PLACEMENT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.depth_texture_placement")))

DEPTH_PLACEMENT_CODE static uint32_t depth_image_base(bool color)
{
    return bus((color ? arena.color : arena.depth) + GUARD_COUNT);
}

DEPTH_PLACEMENT_CODE static bool depth_placement_workspace(void)
{
    const uint32_t first = bus(arena.color) + DEPTH_REGION_SHIFT;
    const size_t bytes = bus(arena.depth) + sizeof arena.depth - bus(arena.color);
    return accu_expansion_workspace(first, bytes) != NULL;
}

DEPTH_PLACEMENT_CODE static void depth_placement_init(void)
{
    memset(&depth_placement, 0, sizeof depth_placement);
    depth_placement.magic = DEPTH_PLACEMENT_MAGIC;
    depth_placement.stride = sizeof(struct depth_placement_row);
    depth_placement.placements = DEPTH_PLACEMENTS;
    depth_placement.shift = DEPTH_REGION_SHIFT;
    depth_placement.live = (uintptr_t)&depth_scratch;
    depth_placement.treatment = DEPTH_UPLOADS;
}

DEPTH_PLACEMENT_CODE static bool depth_measure_placement(struct depth_placement_row *row, unsigned phase,
                                                        unsigned layout, uint32_t seed)
{
    const uint32_t color_base = depth_image_base(true), depth_base = depth_image_base(false);
    report.color = color_base + (layout & 1 ? DEPTH_REGION_SHIFT : 0);
    report.depth = depth_base + (layout & 2 ? DEPTH_REGION_SHIFT : 0);
    struct trial *const r = &row->trial;
    r->depth_clear = seed;
    const bool done = depth_measure_textures(r, phase, &row->texture, DEPTH_UPLOADS, &row->counter);
    if (done) {
        /* The draw setup has two image addresses. The fill before it
           also binds the same Z address as color to clear that image. */
        const volatile uint32_t *const primer = UncachedAddr(arena.prime);
        row->color = primer[DEPTH_COLOR_IMAGE_WORD];
        row->depth = primer[DEPTH_Z_IMAGE_WORD];
        row->clear_image = primer[DEPTH_CLEAR_IMAGE_WORD];
        if (row->color != report.color || row->depth != report.depth ||
            row->clear_image != report.depth || primer[11] != depth_scalar_seed(seed) ||
            row->texture.hash != 0x333ef487)
            r->failed |= DEPTH_BAD_LIST;
        uint32_t hash = 2166136261u;
        for (unsigned i = 0; i < DEPTH_PRIMER_WORDS; ++i) {
            uint32_t word = primer[i];
            if (i == DEPTH_COLOR_IMAGE_WORD)
                word = color_base;
            if (i == DEPTH_Z_IMAGE_WORD || i == DEPTH_CLEAR_IMAGE_WORD)
                word = depth_base;
            if (i == 11)
                word = CLEAR_DEPTH;
            hash = (hash ^ word) * 16777619u;
        }
        row->primer_hash = hash;
        if (hash != 0xeb54b588)
            r->failed |= DEPTH_BAD_LIST;
        if (r->at_sp.end - r->at_sp.current < 48 * 1024 || (r->at_sp.mi & MI_DP))
            r->failed |= BAD_RANGE;
    }
    return done;
}

DEPTH_PLACEMENT_CODE static bool depth_placement_warm(unsigned near)
{
    struct depth_placement_row *const row = &depth_placement.warm[near];
    const bool done = depth_measure_placement(row, 0, 0, near ? 0 : CLEAR_DEPTH);
    report.warm[near] = row->trial;
    return done;
}

DEPTH_PLACEMENT_CODE static void depth_placement_check(const struct depth_placement_row arms[DEPTH_PLACEMENTS][MODES])
{
    struct bracket common[3] = {{0, UINT32_MAX}, {0, UINT32_MAX}, {0, UINT32_MAX}};
    for (unsigned layout = 0; layout < DEPTH_PLACEMENTS; ++layout)
        for (unsigned depth = 0; depth < MODES; ++depth) {
            const struct trial *const r = &arms[layout][depth].trial;
            const struct bracket stamps[] = {r->offers[0].count, r->sp_release, r->final_sp};
            const uint32_t uncertainty = r->epoch - r->edge_lo;
            for (unsigned i = 0; i < 3; ++i) {
                const uint32_t end = stamps[i].hi + uncertainty;
                if (stamps[i].lo > common[i].lo)
                    common[i].lo = stamps[i].lo;
                if (end < common[i].hi)
                    common[i].hi = end;
            }
        }
    for (unsigned i = 0; i < 3; ++i)
        if (common[i].lo > common[i].hi) {
            report.failed |= DEPTH_BAD_PHASE;
            return;
        }

    /* The original placement retains the qualified far/near contrast. */
    const struct trial *const far = &arms[0][0].trial, *const near = &arms[0][1].trial;
    if ((!accu_timing_at_most(contrast(elapsed(near->fetched, near->final_sp), elapsed(far->fetched, far->final_sp)).hi,
                              (0) - 1) ||
         !accu_timing_at_most(contrast(elapsed(near->irq, near->final_sp), elapsed(far->irq, far->final_sp)).hi,
                              (0) - 1)))
        report.failed |= BAD_CONTRAST;

    /* On the console either one-surface move advances both terminal
       events and the last cursor cut compared with either shared placement. */
    for (unsigned depth = 0; depth < MODES; ++depth)
        for (unsigned single = 1; single <= 2; ++single)
            for (unsigned shared = 0; shared < DEPTH_PLACEMENTS; shared += 3) {
                const struct trial *const a = &arms[single][depth].trial, *const b = &arms[shared][depth].trial;
                if ((!accu_timing_at_most(
                         contrast(elapsed(a->fetched, a->final_sp), elapsed(b->fetched, b->final_sp)).hi, (0) - 1) ||
                     !accu_timing_at_most(contrast(elapsed(a->irq, a->final_sp), elapsed(b->irq, b->final_sp)).hi,
                                          (0) - 1) ||
                     !accu_timing_at_least(a->cuts[CUTS - 1].current, (b->cuts[CUTS - 1].current) + 1)))
                    report.failed |= DEPTH_BAD_PLACEMENT_CONTRAST;
            }
}

DEPTH_PLACEMENT_CODE static void depth_placement_runs(void)
{
    for (unsigned phase = 0; phase < PHASES && !report.failed; ++phase)
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
            const bool reverse = (phase + visit) & 1;
            for (unsigned slot = 0; slot < DEPTH_PLACEMENTS * MODES && !report.failed; ++slot) {
                const unsigned key = reverse ? DEPTH_PLACEMENTS * MODES - 1 - slot : slot;
                const unsigned layout = key / MODES, near = key % MODES;
                struct depth_placement_row *const row = &depth_placement.trials[phase][visit][layout][near];
                row->sequence = ++report.attempted;
                if (depth_measure_placement(row, phase, layout, near ? 0 : CLEAR_DEPTH))
                    ++report.complete;
                report.failed |= row->trial.failed;
            }
        }
}

DEPTH_PLACEMENT_CODE static void depth_placement_export(struct accu_result *result)
{
    if (!report.failed && (report.complete != DEPTH_PLACEMENT_TRIALS || report.warm_complete != MODES))
        report.failed |= BAD_SCHEDULE;
    if (!report.failed)
        for (unsigned phase = 0; phase < PHASES; ++phase)
            for (unsigned visit = 0; visit < VISITS; ++visit)
                depth_placement_check(depth_placement.trials[phase][visit]);
    report.color = depth_image_base(true);
    report.depth = depth_image_base(false);
    report.ready = 1;
    memcpy(depth_placement.header, &report, sizeof depth_placement.header);
    data_cache_hit_writeback(&depth_placement, sizeof depth_placement);
    accu_probe_capture(PROBE_ID, &depth_placement, sizeof depth_placement);
    accu_exact(result, report.failed, 0);
}
