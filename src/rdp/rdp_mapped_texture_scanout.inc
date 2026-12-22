#define TEXTURE_SCANOUT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.raster_zz_texture_scanout")))

enum {
    MTV_MAGIC = 0x4d545632, /* MTV2 */
    MTV_ORIGIN = 0x550000,
    MTV_ORIGINS = 2, MTV_HORIZONTAL = 2, MTV_DRAWS = 2, MTV_UPLOADS = 2,
    MTV_MODES = MTV_DRAWS * MTV_UPLOADS * RIGHT_OBSERVERS,
    MTV_PER_ORIGIN = MTV_HORIZONTAL * MTV_MODES,
    MTV_ARMS = MTV_ORIGINS * MTV_PER_ORIGIN,
    MTV_BAD_DRAW_TIME = 0x4000, MTV_BAD_PLACEMENT_TIME = 0x8000, MTV_BAD_TMEM = 0x10000,
};

struct texture_scanout_result {
    struct composition_result composition;
    uint32_t beam_lo, beam, beam_hi, vi_width, x_scale, y_scale;
};

struct texture_scanout_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2, other_scan, scan_hash;
    struct texture_scanout_result runs[VISITS][MTV_ARMS];
};

#define texture_scanout_report (*(struct texture_scanout_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct texture_scanout_packet, runs) == 68 &&
               sizeof(struct texture_scanout_result) == 312 && sizeof texture_scanout_report <= NARROW_LIVE_OFFSET &&
               MTV_ORIGIN >= ACCU_EXPANSION_FIXTURE_BASE && MTV_ORIGIN % 2048 == 0 &&
               MTV_ORIGIN + SCAN_WORDS * 4 < FOOTPRINT_TEXELS &&
               (MTV_ORIGIN >> 20) == (FOOTPRINT_TEXELS >> 20) && MTC_ZERO_AREA == 1,
               "The second scan plane uses disjoint rows in the texture's address group");

static inline __attribute__((always_inline)) bool texture_scanout_config(uint32_t origin, unsigned horizontal)
{
    /* Let an empty field drain the previous arm, including any held
       H_START state. Program the origin while the pixel type is off. */
    if (!raster_video(0))
        return false;
    vi[0] = 0;
    vi[1] = origin;
    fence();
    return accu_vi_start_scanout(VI_CONTROL, horizontal, V_WINDOW);
}

static TEXTURE_SCANOUT_CODE bool texture_scanout_video(uint32_t origin, unsigned horizontal)
{
    return texture_scanout_config(origin, horizontal);
}

static TEXTURE_SCANOUT_CODE void texture_scanout_trial(struct texture_scanout_result *entry, uint32_t origin)
{
    struct composition_result *const data = &entry->composition;
    struct footprint_result *const r = &data->run;
    const bool status = data->observer == RIGHT_EDGE_EARLY;
    if (!quiet() || !texture_scanout_video(origin, r->h_start) || !composition_prime(r) ||
        !composition_install(status)) {
        r->errors |= BAD_SETUP;
        return;
    }

    composition_stage(r, r->arm / MTV_UPLOADS, r->arm & 1);
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    if (status)
        composition_status(r);
    else
        right_observe(r, data->observer, RASTER_PHASE, RIGHT_EDGE_LIMIT);
    const uint32_t lo = TICKS_READ();
    const uint32_t beam = vi[4];
    const uint32_t hi = TICKS_READ();
    entry->beam_lo = lo;
    entry->beam = beam;
    entry->beam_hi = hi;

    const struct raster_sample *const s = &r->sample.endpoints;
    const uint32_t closing = status ? r->sample.cuts[1].hi :
                             data->observer == RIGHT_EDGE_CURRENT ? s->cursor_hi : s->irq_hi;
    if (lo - closing > 1024 || hi - lo >= 128 || (beam & 0x3fe) < RASTER_PHASE ||
        (beam & 0x3fe) >= (V_WINDOW & 0xffff))
        r->errors |= BAD_PHASE;

    composition_finish(data, origin, MTC_WORDS);
    entry->vi_width = vi[2];
    entry->x_scale = vi[12];
    entry->y_scale = vi[13];
    if (entry->vi_width != 320 || entry->x_scale != 512 || entry->y_scale != 1024)
        r->errors |= BAD_PHASE;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        composition_surface(data, false);
}

static TEXTURE_SCANOUT_CODE void texture_scanout_pairs(struct texture_scanout_packet *p)
{
    const struct footprint_result *const first = &p->runs[0][0].composition.run;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < MTV_ARMS; ++i) {
            const struct footprint_result *const r = &p->runs[v][i].composition.run;
            const unsigned list_index = (i % MTV_MODES) / RIGHT_OBSERVERS * RIGHT_OBSERVERS;
            const struct footprint_result *const list = &p->runs[0][list_index].composition.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != list->command_hash || r->color_hash != first->color_hash ||
                r->prefix_hash != first->prefix_hash || r->texture_hash != first->texture_hash ||
                r->color_touched || r->guards)
                p->errors |= BAD_PAIR;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PAIR;
    }
}

static TEXTURE_SCANOUT_CODE void texture_scanout_score_times(struct texture_scanout_packet *p, unsigned visit,
                                                               unsigned observer)
{
    /* Physical pilot windows. Keep the nominal MTC1 closed upload bands. */
    const struct count_window closed[MTV_DRAWS][2] = {
        {{9400, 9800}, {10100, 10450}},
        {{9600, 10000}, {10200, 10550}},
    };
    const struct count_window visible_cost[MTV_ORIGINS] = {{750, 1350}, {1400, 2150}};
    struct count_window elapsed[MTV_ORIGINS][MTV_HORIZONTAL][MTV_DRAWS][MTV_UPLOADS];
    struct count_window scanout_upload[MTV_ORIGINS][MTV_DRAWS];

    for (unsigned origin = 0; origin < MTV_ORIGINS; ++origin)
        for (unsigned h = 0; h < MTV_HORIZONTAL; ++h)
            for (unsigned draw = 0; draw < MTV_DRAWS; ++draw)
                for (unsigned upload = 0; upload < MTV_UPLOADS; ++upload) {
                    const unsigned index = origin * MTV_PER_ORIGIN + h * MTV_MODES +
                                           (draw * MTV_UPLOADS + upload) * RIGHT_OBSERVERS + observer;
                    const struct raster_sample *const s = &p->runs[visit][index].composition.run.sample.endpoints;
                    elapsed[origin][h][draw][upload] = right_elapsed(s, observer);
                }

    for (unsigned origin = 0; origin < MTV_ORIGINS; ++origin) {
        const struct count_window (*const times)[MTV_DRAWS][MTV_UPLOADS] = elapsed[origin];
        for (unsigned draw = 0; draw < MTV_DRAWS; ++draw) {
            const struct count_window blank = edge_difference(times[0][draw][0], times[0][draw][1]);
            const struct count_window visible = edge_difference(times[1][draw][0], times[1][draw][1]);
            const struct count_window effect = edge_difference(blank, visible);
            scanout_upload[origin][draw] = effect;
            if (!ACCU_TIMING_WINDOW(blank, closed[draw][observer - RIGHT_EDGE_CURRENT]) ||
                !ACCU_TIMING_WINDOW(effect, visible_cost[origin]))
                p->errors |= observer == RIGHT_EDGE_CURRENT ? MTC_BAD_TERMINAL_TIME : MTC_BAD_IRQ_TIME;
        }
        for (unsigned upload = 0; upload < MTV_UPLOADS; ++upload) {
            const struct count_window blank = edge_difference(times[0][0][upload], times[0][1][upload]);
            const struct count_window visible = edge_difference(times[1][0][upload], times[1][1][upload]);
            if (!ACCU_TIMING_WINDOW(edge_difference(blank, visible), (struct count_window){-450, 250}))
                p->errors |= MTV_BAD_DRAW_TIME;
        }
    }
    for (unsigned draw = 0; draw < MTV_DRAWS; ++draw)
        if (!ACCU_TIMING_WINDOW(edge_difference(scanout_upload[0][draw], scanout_upload[1][draw]),
                      (struct count_window){150, 1350}))
            p->errors |= MTV_BAD_PLACEMENT_TIME;
}

static TEXTURE_SCANOUT_CODE void texture_scanout_score(struct texture_scanout_packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v) {
        texture_scanout_score_times(p, v, RIGHT_EDGE_CURRENT);
        texture_scanout_score_times(p, v, RIGHT_EDGE_IRQ);
        for (unsigned i = RIGHT_EDGE_EARLY; i < MTV_ARMS; i += RIGHT_OBSERVERS) {
            const struct composition_result *const r = &p->runs[v][i].composition;
            const bool upload = r->run.arm & 1;
            const bool busy = (r->run.sample.cuts[0].current | r->run.sample.cuts[1].current) & MTC_TMEM_BUSY;
            const bool counted = (r->tmem_after - r->tmem_before) & 0xffffff;
            /* An upload may be between TMEM grants at both sparse taps. */
            if ((!upload && busy) || upload != counted)
                p->errors |= MTV_BAD_TMEM;
        }
    }
}

static TEXTURE_SCANOUT_CODE void raster_texture_scanout(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct texture_scanout_packet *const p = &texture_scanout_report;
    memset(p, 0, sizeof *p);
    p->magic = MTV_MAGIC;
    p->version = 1;
    p->count = MTV_ARMS * VISITS;
    p->stride = sizeof(struct texture_scanout_result);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RIGHT_EDGE_STEP;
    p->cut1 = RIGHT_EDGE_CUT_1;
    p->cut2 = RIGHT_EDGE_CUT_2;
    p->other_scan = MTV_ORIGIN;

    narrow_seed();
    uint32_t *const other_scan = (void *)(0x80000000u | MTV_ORIGIN);
    data_cache_hit_writeback_invalidate(other_scan, SCAN_WORDS * 4);
    const volatile uint32_t *const scan_words = UncachedAddr(SCAN);
    volatile uint32_t *const other_words = UncachedAddr(other_scan);
    for (unsigned i = 0; i < SCAN_WORDS; ++i)
        other_words[i] = scan_words[i];
    fence();
    p->scan_hash = hash(scan_words, SCAN_WORDS);

    uint32_t *const source = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    for (unsigned i = 0; i < MTC_TEXTURE_BYTES / 4; ++i)
        source[i] = (i + 1) * 0x13579bdfu;
    const uint32_t texture_hash = hash(source, MTC_TEXTURE_BYTES / 4);
    data_cache_hit_writeback(source, MTC_TEXTURE_BYTES);

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < MTV_ARMS; ++i) {
            const unsigned index = v ? MTV_ARMS - 1 - i : i;
            const unsigned treatment = (index % MTV_MODES) / RIGHT_OBSERVERS;
            const unsigned horizontal = index / MTV_MODES % MTV_HORIZONTAL ? H_OPEN : 0;
            const uint32_t origin = index / MTV_PER_ORIGIN ? MTV_ORIGIN : p->scan;
            struct texture_scanout_result *const entry = &p->runs[v][index];
            struct footprint_result *const r = &entry->composition.run;
            *r = (struct footprint_result){
                .sequence = v * MTV_ARMS + i + 1, .visit = v, .arm = treatment,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .width = MTC_WIDTH, .rows = MTC_ROWS,
                .groups = MTC_GROUPS, .h_start = horizontal,
            };
            entry->composition.observer = index % RIGHT_OBSERVERS;
            texture_scanout_trial(entry, origin);
            if (!(r->errors & BAD_SETUP) && r->texture_hash != texture_hash)
                r->errors |= BAD_RENDER;
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    texture_scanout_pairs(p);
    if (hash(scan_words, SCAN_WORDS) != p->scan_hash || hash(other_words, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    if (!p->errors)
        texture_scanout_score(p);
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact_scored(result, p->errors, MTC_BAD_TERMINAL_TIME | MTC_BAD_IRQ_TIME | MTV_BAD_DRAW_TIME | MTV_BAD_PLACEMENT_TIME);
}
