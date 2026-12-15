#define LPO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.94.loadblock_page_offsets")))
#define LPO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.94.loadblock_page_offsets")))

enum {
    LPO_MAGIC = 0x4c504f31, /* LPO1 */
    LPO_PAGE_BYTES = 2048, LPO_PRIMARY = 0x1c0, LPO_PHASE8 = 0x1c8,
    LPO_EARLY = 0xc8, LPO_LATE = 0x3c8, LPO_OFFSETS = 4,
    LPO_GROUP_WORDS = 13 * 2, LPO_REPEATS = 16,
    LPO_WORKLOADS = LPO_OFFSETS * 2, LPO_ARMS = 2 * 2 * LPO_WORKLOADS * RIGHT_OBSERVERS,
    LPO_VISITS = VISITS * LPO_ARMS,
};

static const uint16_t lpo_offsets[LPO_OFFSETS] LPO_DATA = {
    LPO_PRIMARY, LPO_PHASE8, LPO_EARLY, LPO_LATE,
};

struct lpo_row {
    struct load_clock_row load;
    uint32_t group_hash;
};

struct lpo_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, primer_texture, sampler;
    uint32_t phase, age, step, cut1, cut2, group_bytes, repeated_groups, scan_hash;
    struct lpo_row rows[LPO_VISITS];
};

#define lpo_report (*(struct lpo_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct lpo_packet, rows) == 72 && sizeof(struct lpo_row) == 312 &&
               sizeof lpo_report <= NARROW_LIVE_OFFSET &&
               COMMAND_OFFSET + (LPO_GROUP_WORDS * LPO_REPEATS + 2) * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "LPO1 packet, command list and warmed sampler do not overlap");
_Static_assert(LB_PAGE % LPO_PAGE_BYTES == 0 && (unsigned)LB_SHORT_BYTES == LPO_PAGE_BYTES &&
               LPO_PHASE8 - LPO_PRIMARY == 8 && LPO_PRIMARY % 16 == 0 &&
               LPO_PHASE8 % 16 == 8 && LPO_EARLY % 16 == 8 && LPO_LATE % 16 == 8 &&
               LPO_EARLY > 8 && LPO_LATE < LPO_PAGE_BYTES &&
               LB_PAGE + LPO_EARLY - 8 >= ACCU_EXPANSION_FIXTURE_BASE &&
               LB_PAGE + LPO_LATE + LB_SHORT_BYTES + 8 < FOOTPRINT_TEXELS,
               "LPO1 source placements are aligned and cross one page with guarded backing");

static LPO_CODE unsigned lpo_list(struct lpo_row *row, unsigned sync_mask, unsigned load_mask)
{
    struct footprint_result *const r = &row->load.sample.run;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t group[LPO_GROUP_WORDS] = {
        0xe7000000, 0,                            /* PipeSync */
        0xff100000 | (WIDTH - 1), r->color,       /* Color image */
        0xfd100000, row->load.shape.source,       /* Width-one RGBA16 */
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
        0xef882c3f, MTE_RENDER_MODE,
        0xf5100000, 0x07000000,                   /* Load tile 7, TMEM zero */
        0, 0,                                    /* LoadSync or NoOp */
        0, 0,                                    /* LoadBlock or NoOp */
        0xf5100400, 0x00080200,                   /* Render tile 0 */
        0xf2000000, 0x0001c01c,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
        0xef882c3f, MTE_RENDER_MODE,
        0xef882c3f, MTE_RENDER_MODE,
    };
    for (unsigned i = 0; i < r->groups; ++i) {
        uint32_t *const slot = COMMANDS + i * LPO_GROUP_WORDS;
        memcpy(slot, group, sizeof group);
        if (sync_mask & (1u << i))
            slot[12] = 0xe6000000;
        if (load_mask & (1u << i)) {
            slot[14] = 0xf3000000;
            slot[15] = 0x073ff100;
        }
    }
    const unsigned words = r->groups * LPO_GROUP_WORDS + 2;
    COMMANDS[words - 2] = 0xe9000000;
    COMMANDS[words - 1] = 0;
    data_cache_hit_writeback(COMMANDS, words * 4);
    r->command_hash = hash(UncachedAddr(COMMANDS), words);
    row->group_hash = hash(UncachedAddr(COMMANDS), LPO_GROUP_WORDS);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = r->sample.endpoints.start + words * 4;
    fence();
    return words;
}

static LPO_CODE void lpo_trial(struct lpo_row *row, unsigned sync_mask, unsigned load_mask, unsigned age)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    const uint32_t origin = PhysicalAddr(SCAN);
    load_clock_stage_source(&row->load);
    if (!quiet() || !texture_scanout_video(origin, r->h_start) ||
        !load_beam_seed_tmem() || !footprint_prime(r) || !quiet()) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->prefix_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    const unsigned words = lpo_list(row, sync_mask, load_mask);
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    right_observe_at(r, data->observer, RASTER_PHASE, age, RIGHT_EDGE_LIMIT);
    composition_finish(data, origin, words);
    if (vi[2] != 320 || vi[12] != 512 || vi[13] != 1024)
        r->errors |= BAD_PHASE;
    if (!sync_mask && !load_mask && load_clock_ticks(data))
        r->errors |= BAD_DMA;
    if (r->errors & (BAD_DMA | BAD_IRQ))
        return;

    load_intake_check_surfaces(data);
    const volatile uint32_t *const source = UncachedAddr(pressure_ram(row->load.shape.source));
    const unsigned source_words = LB_SHORT_BYTES / 4;
    row->load.source_guard = (source[-2] ^ LB_SOURCE_GUARD) | (source[-1] ^ LB_SOURCE_GUARD) |
                             (source[source_words] ^ LB_SOURCE_GUARD) | (source[source_words + 1] ^ LB_SOURCE_GUARD);
    if (row->load.source_guard || hash(source, source_words) != row->load.source_hash)
        r->errors |= BAD_RENDER;
}

static LPO_CODE void lpo_check_pairs(struct lpo_packet *p)
{
    struct count_window launch[VISITS] = {{0, INT32_MAX}, {0, INT32_MAX}};
    const struct footprint_result *const first = &p->rows[0].load.sample.run;
    for (unsigned i = 0; i < p->completed; ++i) {
        struct lpo_row *const row = &p->rows[i];
        struct footprint_result *const r = &row->load.sample.run;
        const unsigned profile = r->arm + (r->groups == LPO_REPEATS ? LPO_WORKLOADS : 0);
        const struct lpo_row *const list = &p->rows[profile * RIGHT_OBSERVERS];
        const struct lpo_row *const single = &p->rows[r->arm * RIGHT_OBSERVERS];
        if (r->command_hash != list->load.sample.run.command_hash || row->group_hash != single->group_hash ||
            row->load.source_hash != p->rows[0].load.source_hash ||
            r->prefix_hash != first->prefix_hash || r->texture_hash != first->texture_hash ||
            r->color_hash != first->color_hash || r->depth_hash != first->depth_hash)
            r->errors |= BAD_PAIR;
        const struct raster_sample *const s = &r->sample.endpoints;
        const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
        if (lo > launch[r->visit].lo)
            launch[r->visit].lo = lo;
        if (hi < launch[r->visit].hi)
            launch[r->visit].hi = hi;
        p->errors |= r->errors;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        if (launch[visit].lo > launch[visit].hi)
            p->errors |= BAD_PHASE;
}

static LPO_CODE void lpo_score(const struct lpo_packet *p)
{
    /* Direct-console pilot envelopes for the sparse CURRENT visits.
       Denser terminal polling changes the counter on the same list. */
    static const struct count_window bands[2][2] LPO_DATA = {
        {{800, 860}, {13250, 13850}},
        {{900, 1024}, {14500, 15450}},
    };
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct composition_result *const data = &p->rows[i].load.sample;
        const struct footprint_result *const r = &data->run;
        if ((r->arm & 1) && data->observer == RIGHT_EDGE_EARLY) {
            const struct count_window band = bands[r->h_start != 0][r->groups == LPO_REPEATS];
            accu_timing_in_range(load_clock_ticks(data), band.lo, band.hi);
        }
    }
}

static LPO_CODE uint32_t lpo_seed(void)
{
    narrow_seed();
    uint32_t *const primer_texture = pressure_ram(FOOTPRINT_TEXELS);
    for (unsigned i = 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        primer_texture[i] = (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback(primer_texture, LB_BEAM_TMEM_BYTES);
    return hash(UncachedAddr(SCAN), SCAN_WORDS);
}

static LPO_CODE void raster_loadblock_page_offsets(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);

    struct lpo_packet *const p = &lpo_report;
    *p = (struct lpo_packet){
        .magic = LPO_MAGIC, .version = 1, .count = LPO_VISITS, .stride = sizeof(struct lpo_row),
        .command = PhysicalAddr(COMMANDS), .scan = PhysicalAddr(SCAN),
        .primer_texture = FOOTPRINT_TEXELS, .sampler = RASTER_CODE,
        .phase = RASTER_PHASE, .age = RASTER_AGE, .step = RIGHT_EDGE_STEP,
        .cut1 = RIGHT_EDGE_CUT_1, .cut2 = RIGHT_EDGE_CUT_2,
        .group_bytes = LPO_GROUP_WORDS * 4, .repeated_groups = LPO_REPEATS,
    };

    p->scan_hash = lpo_seed();
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_raster_right_edge_poll, RIGHT_EDGE_CODE_BYTES);
    const volatile uint32_t *const scan = UncachedAddr(SCAN);

    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < LPO_ARMS; ++i) {
            const unsigned index = visit ? LPO_ARMS - 1 - i : i;
            const unsigned profile = index / RIGHT_OBSERVERS;
            const unsigned arm = profile % LPO_WORKLOADS;
            struct lpo_row *const row = &p->rows[p->completed++];
            row->load.shape = (struct load_clock_shape){
                LB_PAGE + lpo_offsets[arm / 2], LB_SHORT_BYTES, LB_SHORT_DXT,
            };
            row->load.sample.observer = index % RIGHT_OBSERVERS;
            struct footprint_result *const r = &row->load.sample.run;
            *r = (struct footprint_result){
                .sequence = p->completed, .visit = visit, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE, .width = 1,
                .groups = profile / LPO_WORKLOADS % 2 ? LPO_REPEATS : 1,
                .h_start = profile >= 2 * LPO_WORKLOADS ? H_OPEN : 0,
            };
            const unsigned mask = arm & 1 ? (1u << r->groups) - 1 : 0;
            lpo_trial(row, mask, mask, RASTER_AGE);
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ) || !r->sample.endpoints.offer_hi)
                goto done;
        }
    lpo_check_pairs(p);
done:
    if (hash(scan, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct lpo_packet, rows) + p->completed * sizeof(struct lpo_row));
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        lpo_score(p);
}

#undef LPO_DATA
#undef LPO_CODE
