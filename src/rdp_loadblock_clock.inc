#define LOAD_CLOCK_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.53.loadblock_clock")))
#define LOAD_CLOCK_DATA __attribute__((section(".rodata.accu64.after_scopes.final.53.loadblock_clock")))

enum {
    LB_MAGIC = 0x4c424331, /* LBC1 */
    LB_PAGE = 0x57d000, LB_SHIFT_1 = 0x1c0, LB_SHIFT_2 = 0x740,
    LB_LONG_BYTES = 3200, LB_SHORT_BYTES = 2048,
    LB_LONG_DXT = 103, LB_SHORT_DXT = 256, LB_WORDS = 128 * 2,
    LB_SOURCE_GUARD = 0x74b61d93, LB_TMEM_MASK = 0xffffff,
    LB_EARLY_CURRENT = RIGHT_OBSERVERS, LB_OBSERVERS = RIGHT_OBSERVERS + 1,
    LB_SHAPES = 3, LB_MODES = LB_SHAPES * 2 * LB_OBSERVERS, LB_ARMS = 2 * LB_MODES,
};

static const struct load_clock_shape {
    uint32_t source, bytes, dxt;
} load_clock_shapes[LB_SHAPES] LOAD_CLOCK_DATA = {
    {LB_PAGE + LB_SHIFT_1, LB_LONG_BYTES, LB_LONG_DXT},
    {LB_PAGE + LB_SHIFT_2, LB_LONG_BYTES, LB_LONG_DXT},
    {LB_PAGE + LB_SHIFT_1, LB_SHORT_BYTES, LB_SHORT_DXT},
};

struct load_clock_row {
    struct composition_result sample;
    struct load_clock_shape shape;
    uint32_t source_hash, source_guard;
};
struct load_clock_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, primer_texture, sampler;
    uint32_t phase, age, step, cut1, cut2, words, scan_hash;
    struct load_clock_row runs[VISITS][LB_ARMS];
};
#define load_clock_report (*(struct load_clock_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct load_clock_packet, runs) == 68 &&
               sizeof(struct load_clock_row) == 308 && sizeof load_clock_report <= NARROW_LIVE_OFFSET &&
               COMMAND_OFFSET + LB_WORDS * 4 <= ACCU_PROBE_PACKET_OFFSET &&
               LB_PAGE % 2048 == 0 && LB_PAGE + LB_SHIFT_1 - 8 >= ACCU_EXPANSION_FIXTURE_BASE &&
               LB_SHIFT_1 + LB_LONG_BYTES <= 4096 && LB_SHIFT_2 + LB_LONG_BYTES > 4096 &&
               LB_PAGE + LB_SHIFT_2 + LB_LONG_BYTES + 8 < FOOTPRINT_TEXELS,
               "LBC1 keeps both upload starts in one page and all backing disjoint from live buffers");

static LOAD_CLOCK_CODE void load_clock_stage_source(struct load_clock_row *row)
{
    uint32_t *const source = (void *)(uintptr_t)(0x80000000u | row->shape.source);
    const unsigned words = row->shape.bytes / 4;
    source[-2] = source[-1] = source[words] = source[words + 1] = LB_SOURCE_GUARD;
    for (unsigned i = 0; i < words; ++i)
        source[i] = (i + 1) * 0x13579bdfu;
    row->source_hash = hash(source, words);
    data_cache_hit_writeback_invalidate(source - 2, row->shape.bytes + 16);
}

static LOAD_CLOCK_CODE void load_clock_stage_list(struct load_clock_row *row)
{
    struct footprint_result *const r = &row->sample.run;
    memset(COMMANDS, 0, LB_WORDS * 4);
    COMMANDS[0] = 0xfd100000; /* Width-one RGBA16. */
    COMMANDS[1] = row->shape.source;
    if (r->arm & 1u) {
        COMMANDS[2] = 0xe6000000; /* LoadSync. */
        COMMANDS[4] = 0xf3000000; /* LoadBlock, origin S=T=0. */
        COMMANDS[5] = 0x07000000 | ((row->shape.bytes / 2 - 1) << 12) | row->shape.dxt;
    }
    COMMANDS[LB_WORDS - 2] = 0xe9000000; /* Fresh FullSync after the fixed NoOp tail. */
    r->command_hash = hash(COMMANDS, LB_WORDS);
    data_cache_hit_writeback(COMMANDS, LB_WORDS * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = PhysicalAddr(COMMANDS) + LB_WORDS * 4;
}

static LOAD_CLOCK_CODE void load_clock_trial(struct load_clock_row *row)
{
    struct composition_result *const data = &row->sample;
    struct footprint_result *const r = &data->run;
    const bool status = data->observer == RIGHT_EDGE_EARLY;
    const uint32_t origin = PhysicalAddr(SCAN);
    load_clock_stage_source(row);
    if (!quiet() || !texture_scanout_video(origin, r->h_start) || !footprint_prime(r) ||
        !composition_install(status)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->prefix_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    load_clock_stage_list(row);
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    if (status)
        composition_status(r);
    else
        right_observe(r, data->observer == LB_EARLY_CURRENT ? RIGHT_EDGE_EARLY : data->observer,
                      RASTER_PHASE, RIGHT_EDGE_LIMIT);
    composition_finish(data, origin, LB_WORDS);
    if (vi[2] != 320 || vi[12] != 512 || vi[13] != 1024)
        r->errors |= BAD_PHASE;
    if (r->errors & (BAD_DMA | BAD_IRQ))
        return;
    composition_surface(data, false);
    texture_empty_depth(r);
    const volatile uint32_t *const source = (void *)(uintptr_t)(0xa0000000u | row->shape.source);
    const unsigned words = row->shape.bytes / 4;
    row->source_guard = (source[-2] ^ LB_SOURCE_GUARD) | (source[-1] ^ LB_SOURCE_GUARD) |
                        (source[words] ^ LB_SOURCE_GUARD) | (source[words + 1] ^ LB_SOURCE_GUARD);
    if (row->source_guard || hash(source, words) != row->source_hash)
        r->errors |= BAD_RENDER;
}

static LOAD_CLOCK_CODE uint32_t load_clock_ticks(const struct composition_result *r)
{
    return (r->tmem_after - r->tmem_before) & LB_TMEM_MASK;
}

static LOAD_CLOCK_CODE void load_clock_check_pairs(struct load_clock_packet *p)
{
    const struct footprint_result *const first = &p->runs[0][0].sample.run;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < LB_ARMS; ++i) {
            const struct load_clock_row *const row = &p->runs[v][i];
            const struct footprint_result *const r = &row->sample.run;
            const unsigned list_slot = r->arm * LB_OBSERVERS;
            const struct load_clock_row *const list = &p->runs[0][list_slot];
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi;
            const int32_t hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != list->sample.run.command_hash || r->prefix_hash != first->prefix_hash ||
                r->color_hash != first->color_hash || r->depth_hash != first->depth_hash ||
                r->texture_hash != first->texture_hash || row->source_hash != list->source_hash ||
                r->color_touched || r->depth_touched || r->guards)
                p->errors |= BAD_PAIR;
            if (!(r->arm & 1u) && (load_clock_ticks(&row->sample) ||
                (row->sample.observer == RIGHT_EDGE_EARLY &&
                 ((r->sample.cuts[0].current | r->sample.cuts[1].current) & MTC_TMEM_BUSY))))
                p->errors |= BAD_DMA;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PHASE;
    }
}

static LOAD_CLOCK_CODE void load_clock_score(const struct load_clock_packet *p)
{
    /* Direct-console pilot windows in DPC_TMEM ticks. Both 3200-byte
       placements share the band for the same scanout setting. */
    static const struct count_window bands[2][2] LOAD_CLOCK_DATA = {
        {{1260, 1330}, {1430, 1540}},
        {{800, 845}, {890, 985}},
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned visible = 0; visible < 2; ++visible)
            for (unsigned shape = 0; shape < LB_SHAPES; ++shape) {
                const struct count_window band = bands[shape == LB_SHAPES - 1][visible];
                const unsigned first = visible * LB_MODES + shape * 2 * LB_OBSERVERS;
                for (unsigned observer = 0; observer < LB_OBSERVERS; ++observer) {
                    const unsigned masked = first + observer;
                    const unsigned upload = masked + LB_OBSERVERS;
                    const int32_t ticks = (int32_t)load_clock_ticks(&p->runs[v][upload].sample) -
                                           (int32_t)load_clock_ticks(&p->runs[v][masked].sample);
                    accu_timing_in_range(ticks, band.lo, band.hi);
                }
            }
}

static LOAD_CLOCK_CODE void raster_loadblock_clock(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct load_clock_packet *const p = &load_clock_report;
    *p = (struct load_clock_packet){
        .magic = LB_MAGIC, .version = 1, .count = LB_ARMS * VISITS,
        .stride = sizeof(struct load_clock_row), .command = PhysicalAddr(COMMANDS),
        .scan = PhysicalAddr(SCAN), .primer_texture = FOOTPRINT_TEXELS, .sampler = RASTER_CODE,
        .phase = RASTER_PHASE, .age = RASTER_AGE, .step = RIGHT_EDGE_STEP,
        .cut1 = RIGHT_EDGE_CUT_1, .cut2 = RIGHT_EDGE_CUT_2, .words = LB_WORDS,
    };

    narrow_seed();
    uint32_t *const primer_texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    for (unsigned i = 4; i < MTC_TEXTURE_BYTES / 4; ++i)
        primer_texture[i] = (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback(primer_texture + 4, MTC_TEXTURE_BYTES - 16);
    const volatile uint32_t *const scan = UncachedAddr(SCAN);
    p->scan_hash = hash(scan, SCAN_WORDS);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < LB_ARMS; ++i) {
            const unsigned index = v ? LB_ARMS - 1 - i : i;
            struct load_clock_row *const row = &p->runs[v][index];
            const unsigned arm = index % LB_MODES / LB_OBSERVERS;
            row->shape = load_clock_shapes[arm / 2];
            row->sample.observer = index % LB_OBSERVERS;
            struct footprint_result *const r = &row->sample.run;
            *r = (struct footprint_result){
                .sequence = v * LB_ARMS + i + 1, .visit = v, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE, .width = 1, .groups = 1,
                .h_start = index >= LB_MODES ? H_OPEN : 0,
            };
            load_clock_trial(row);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    load_clock_check_pairs(p);
    if (hash(scan, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        load_clock_score(p);
}
