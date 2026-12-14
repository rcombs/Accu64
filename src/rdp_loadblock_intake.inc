#include "rdp_loadblock_intake_layout.h"

#define LOAD_INTAKE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.55.loadblock_intake")))
#define LOAD_INTAKE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.55.loadblock_intake")))

static const uint32_t load_intake_ages[] LOAD_INTAKE_DATA = {
    20, 40, 64, 96, 136, 176, 648, 736, 816, 896, 976, 1056, 1168, 1344,
};

enum {
    LOAD_INTAKE_MAGIC = 0x4c424931, /* LBI1 */
    IA16_INTAKE_MAGIC = 0x4c494131, /* LIA1 */
    IA16_SHORT_SOURCE = LB_PAGE + 0x690, IA16_LONG_SOURCE = LB_PAGE + 0x1000 + 0x238,
    IA16_SHORT_BYTES = 1024, IA16_LONG_BYTES = 2048, IA16_DXT = 512,
    LOAD_INTAKE_AGES = sizeof load_intake_ages / sizeof *load_intake_ages,
    LOAD_INTAKE_OBSERVERS = 3 + 3 * LOAD_INTAKE_AGES,
    LOAD_INTAKE_PER_VIDEO = 2 * LB_BEAM_SHAPES * LOAD_INTAKE_OBSERVERS,
    LOAD_INTAKE_ARMS = 2 * LOAD_INTAKE_PER_VIDEO,
    LOAD_INTAKE_LIVE_OFFSET = 0x3c000,
};

static const uint32_t ia16_intake_ages[LOAD_INTAKE_AGES] LOAD_INTAKE_DATA = {
    20, 40, 64, 80, 112, 160, 384, 416, 448, 480, 720, 768, 832, 912,
};
static const struct load_clock_shape ia16_intake_shapes[LB_BEAM_SHAPES] LOAD_INTAKE_DATA = {
    {IA16_SHORT_SOURCE, IA16_SHORT_BYTES, IA16_DXT},
    {IA16_LONG_SOURCE, IA16_LONG_BYTES, IA16_DXT},
};
_Static_assert((IA16_SHORT_SOURCE & 0x7ff) == 0x690 && (IA16_LONG_SOURCE & 0x7ff) == 0x238 &&
               IA16_SHORT_SOURCE - 8 >= ACCU_EXPANSION_FIXTURE_BASE &&
               IA16_SHORT_SOURCE + IA16_SHORT_BYTES + 8 < IA16_LONG_SOURCE - 8 &&
               IA16_LONG_SOURCE + IA16_LONG_BYTES + 8 < FOOTPRINT_TEXELS,
               "IA16 sources keep their page phases and disjoint guard words");

struct load_intake_live {
    struct load_beam_live sample;
    uint32_t age;
};

struct load_intake_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, primer_texture, sampler;
    uint32_t phase, age, endpoint_step, progress_step, prefix_bytes, words, scan_hash, early_line;
    uint32_t ages[LOAD_INTAKE_AGES];
    struct load_beam_row runs[VISITS][LOAD_INTAKE_ARMS];
};

#define load_intake_report (*(struct load_intake_packet *)ACCU_SCRATCH(probe_packet))
#define load_intake_scratch (*(struct load_intake_live *)(ACCU_SCRATCH(probe_packet) + LOAD_INTAKE_LIVE_OFFSET))

extern const uint32_t accu_loadblock_intake_poll[];

_Static_assert(offsetof(struct load_intake_live, age) == LOAD_INTAKE_AGE_OFFSET &&
               offsetof(struct load_intake_packet, runs) == 128 &&
               sizeof load_intake_report <= LOAD_INTAKE_LIVE_OFFSET &&
               LOAD_INTAKE_LIVE_OFFSET + sizeof load_intake_scratch <= ACCU_probe_packet_BYTES &&
               (LOAD_INTAKE_LIVE_OFFSET & 0x1fff) == (NARROW_LIVE_OFFSET & 0x1fff),
               "LBI1 keeps retained visits away from the fixed-index live sampler");

static LOAD_INTAKE_CODE void load_intake_check_sample(struct load_beam_row *row, unsigned age)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    const struct raster_sample *const s = &r->sample.endpoints;
    const struct footprint_cut *const first = &r->sample.cuts[0];
    const struct footprint_cut *const refill = &r->sample.cuts[1];
    const unsigned observer = data->observer;
    switch (observer) {
    case LOAD_INTAKE_PROGRESS:
        if (first->current <= s->start || first->current > refill->current ||
            refill->current <= s->start + LOAD_INTAKE_PREFIX_BYTES ||
            refill->current > s->end || (first->current | refill->current | refill->mi_hi) & 7 ||
            (first->mi_hi != s->start && first->mi_hi != s->previous) ||
            (refill->mi_hi < s->start && refill->mi_hi != s->previous) ||
            refill->mi_hi > s->start + LOAD_INTAKE_PREFIX_BYTES)
            r->errors |= BAD_DMA;
        if (first->hi - s->offer_hi > LOAD_INTAKE_PROGRESS_LIMIT ||
            refill->hi - s->offer_hi > LOAD_INTAKE_PROGRESS_LIMIT ||
            first->hi - first->mi >= RIGHT_EDGE_STEP || refill->hi - refill->mi >= RIGHT_EDGE_STEP)
            r->errors |= BAD_PHASE;
        break;
    case RIGHT_EDGE_CURRENT:
        if (!s->cursor_hi || s->current != s->end || s->cursor_hi - s->offer_hi >= RIGHT_EDGE_LIMIT ||
            (s->last_active && (s->last_active < s->start || s->last_active >= s->end || s->last_active & 7)))
            r->errors |= BAD_DMA;
        break;
    case RIGHT_EDGE_IRQ:
        if (!s->irq_hi || !(s->mi & MI_DP) || s->irq_hi - s->offer_hi >= RIGHT_EDGE_LIMIT)
            r->errors |= BAD_IRQ;
        break;
    case LOAD_INTAKE_CURRENT:
        if (first->current != s->previous &&
            (first->current < s->start || first->current > s->end || first->current & 7))
            r->errors |= BAD_DMA;
        break;
    case LOAD_INTAKE_STATUS:
        if (!(r->arm & 1u) && (first->current & MTC_TMEM_BUSY))
            r->errors |= BAD_DMA;
        break;
    }
    if (observer >= LOAD_INTAKE_REG_BASE &&
        (s->polls != 1 || first->lo - s->offer_hi < age ||
         first->lo - s->offer_hi >= age + 32 || first->hi - first->lo >= RIGHT_EDGE_STEP))
        r->errors |= BAD_PHASE;
}

static LOAD_INTAKE_CODE uint32_t load_intake_check_plane(struct footprint_result *r, unsigned address,
                                                        unsigned fill, uint32_t *touched)
{
    uint32_t *const plane = (uint32_t *)footprint_surface(address);
    /* DMA has retired. Discard cached copies before reading the complete
       plane in one pass, including both guard rails. */
    data_cache_hit_invalidate(plane, SURFACE_BYTES);
    const uint32_t guard_word = GUARD * 0x10001u;
    const uint32_t fill_word = fill * 0x10001u;
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < SURFACE_BYTES / 4; ++i) {
        const uint32_t word = plane[i];
        h = (h ^ word) * 16777619u;
        if (i < GUARDS / 2 || i >= (GUARDS + WIDTH * HEIGHT) / 2)
            r->guards += word != guard_word;
        else if (word != fill_word)
            *touched += (word >> 16 != fill) + ((word & 0xffff) != fill);
    }
    return h;
}

static LOAD_INTAKE_CODE void load_intake_check_surfaces(struct composition_result *data)
{
    struct footprint_result *const r = &data->run;
    const uint16_t *const color = footprint_surface(r->color);
    const uint16_t *const depth = footprint_surface(r->depth);
    r->color_hash = load_intake_check_plane(r, r->color, BG, &r->color_touched);
    r->depth_hash = load_intake_check_plane(r, r->depth, FAR_Z, &r->depth_touched);
    r->color_pixel = color[GUARDS + Y * WIDTH + X];
    r->depth_pixel = depth[GUARDS + Y * WIDTH + X];
    data->second_pixel = color[GUARDS + (Y + MTC_Y_STRIDE) * WIDTH + X + MTC_X_STRIDE];
    if (r->color_touched || r->depth_touched || r->guards)
        r->errors |= BAD_RENDER;
}

static LOAD_INTAKE_CODE void ia16_intake_stage_list(struct load_clock_row *row)
{
    struct footprint_result *const r = &row->sample.run;
    memset(COMMANDS, 0, LB_WORDS * 4);
    COMMANDS[0] = 0xfd700000; /* Width-one IA16. */
    COMMANDS[1] = row->shape.source;
    COMMANDS[2] = 0xf5700000; /* IA16, line and TMEM address zero. */
    COMMANDS[3] = 0x07000000; /* Tile 7. */
    if (r->arm & 1u) {
        COMMANDS[4] = 0xe6000000;
        COMMANDS[6] = 0xf3000000;
        COMMANDS[7] = 0x07000000 | ((row->shape.bytes / 2 - 1) << 12) | row->shape.dxt;
    }
    COMMANDS[LB_WORDS - 2] = 0xe9000000;
    r->command_hash = hash(COMMANDS, LB_WORDS);
    data_cache_hit_writeback(COMMANDS, LB_WORDS * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = r->sample.endpoints.start + LB_WORDS * 4;
}

static LOAD_INTAKE_CODE void load_intake_trial(struct load_beam_row *row, unsigned age, bool setup_video, bool ia16)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    const uint32_t origin = PhysicalAddr(SCAN);
    load_clock_stage_source(&row->load);
    if (!quiet() || (setup_video && !texture_scanout_video(origin, r->h_start)) || !load_beam_seed_tmem() ||
        !footprint_prime(r)) {
        r->errors |= BAD_SETUP;
        return;
    }

    r->prefix_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    r->sample.endpoints.previous = dp[2];
    if (ia16)
        ia16_intake_stage_list(&row->load);
    else
        load_clock_stage_list(&row->load);
    const uint32_t vi_intr = vi[3];
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    load_intake_scratch = (struct load_intake_live){
        .sample.right = {r->sample, data->observer}, .age = age,
    };
    ((void (*)(struct load_intake_live *))(uintptr_t)RASTER_CODE)(&load_intake_scratch);
    r->sample = load_intake_scratch.sample.right.sample;
    row->beam = load_intake_scratch.sample.beam;
    vi[3] = vi_intr;
    vi[4] = 0;
    fence();
    load_beam_check_phase(row);
    load_intake_check_sample(row, age);
    if (load_beam_finish_devices(row)) {
        load_intake_check_surfaces(data);
        load_beam_check_source(row);
    }

    if (data->observer == LOAD_INTAKE_TMEM) {
        const uint32_t ticks = (r->sample.cuts[0].current - data->tmem_before) & LB_TMEM_MASK;
        if (ticks > load_clock_ticks(data))
            r->errors |= BAD_DMA;
    }
    if (!(r->arm & 1u) && load_clock_ticks(data))
        r->errors |= BAD_DMA;
}

static LOAD_INTAKE_CODE void load_intake_score(const struct load_intake_packet *p)
{
    /* Absolute END-to-completion apertures from qualified LBL1 controls.
       All scores in this profile use CP0 Count. */
    static const struct count_window bounds[2][3][2] LOAD_INTAKE_DATA = {
        {{{195, 309}, {293, 398}}, {{1252, 1362}, {1251, 1356}}, {{868, 979}, {868, 974}}},
        {{{195, 309}, {293, 398}}, {{1444, 1554}, {1444, 1550}}, {{964, 1074}, {1059, 1165}}},
    };
    /* Direct-console pilot covers both reciprocal passes. Allow one
       progress-poll step at either end of the realized refill bands. */
    static const struct count_window refill_bounds[2][3] LOAD_INTAKE_DATA = {
        {{35, 122}, {1066, 1155}, {706, 795}},
        {{35, 122}, {1234, 1368}, {780, 937}},
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < LOAD_INTAKE_ARMS; ++i) {
            const struct composition_result *const data = &p->runs[v][i].load.sample;
            const struct footprint_result *const r = &data->run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const unsigned observer = data->observer;
            const unsigned mode = r->arm & 1u ? 1 + r->arm / 2 : 0;
            if (observer == LOAD_INTAKE_PROGRESS) {
                const struct footprint_cut *const first = &r->sample.cuts[0];
                const struct footprint_cut *const refill = &r->sample.cuts[1];
                const struct count_window w = refill_bounds[!!r->h_start][mode];
                accu_timing_overlaps(first->lo - s->offer_hi, first->hi - s->offer_lo, 0, 73);
                accu_timing_overlaps(refill->lo - s->offer_hi, refill->hi - s->offer_lo, w.lo, w.hi);
            } else if (observer == RIGHT_EDGE_CURRENT || observer == RIGHT_EDGE_IRQ) {
                const bool irq = observer == RIGHT_EDGE_IRQ;
                const struct count_window w = bounds[!!r->h_start][mode][irq];
                const uint32_t lo = irq ? s->irq_lo : s->cursor_lo;
                const uint32_t hi = irq ? s->irq_hi : s->cursor_hi;
                accu_timing_overlaps(lo - s->offer_hi, hi - s->offer_lo, w.lo, w.hi);
            }
        }
}

static LOAD_INTAKE_CODE void ia16_intake_score(const struct load_intake_packet *p)
{
    /* The IA16 scout measured its own END-to-refill and completion
       brackets. Margins allow a progress sample step or terminal tap
       quantization while keeping the two shapes and both beam states. */
    static const struct count_window bounds[2][4][3] LOAD_INTAKE_DATA = {
        {
            {{35, 122}, {180, 321}, {275, 414}}, /* 1 KiB mask */
            {{394, 482}, {564, 705}, {563, 700}},
            {{35, 122}, {180, 321}, {275, 414}}, /* 2 KiB mask */
            {{708, 816}, {852, 993}, {947, 1085}},
        },
        {
            {{35, 122}, {180, 323}, {275, 414}},
            {{442, 529}, {563, 707}, {660, 797}},
            {{35, 122}, {180, 322}, {275, 414}},
            {{850, 937}, {1044, 1187}, {1044, 1181}},
        },
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < LOAD_INTAKE_ARMS; ++i) {
            const struct composition_result *const data = &p->runs[v][i].load.sample;
            const struct footprint_result *const r = &data->run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const struct count_window *const windows = bounds[!!r->h_start][r->arm];
            switch (data->observer) {
            case LOAD_INTAKE_PROGRESS: {
                const struct footprint_cut *const first = &r->sample.cuts[0];
                const struct footprint_cut *const refill = &r->sample.cuts[1];
                accu_timing_overlaps(first->lo - s->offer_hi, first->hi - s->offer_lo, 0, 72);
                accu_timing_overlaps(refill->lo - s->offer_hi, refill->hi - s->offer_lo, windows[0].lo, windows[0].hi);
                break;
            }
            case RIGHT_EDGE_CURRENT:
                accu_timing_overlaps(s->cursor_lo - s->offer_hi, s->cursor_hi - s->offer_lo, windows[1].lo, windows[1].hi);
                break;
            case RIGHT_EDGE_IRQ:
                accu_timing_overlaps(s->irq_lo - s->offer_hi, s->irq_hi - s->offer_lo, windows[2].lo, windows[2].hi);
                break;
            }
        }
}

static LOAD_INTAKE_CODE void load_intake_check_pairs(struct load_intake_packet *p)
{
    const struct footprint_result *const first = &p->runs[0][0].load.sample.run;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < LOAD_INTAKE_ARMS; ++i) {
            const struct load_clock_row *const row = &p->runs[v][i].load;
            const struct footprint_result *const r = &row->sample.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const struct load_clock_row *const list = &p->runs[0][r->arm * LOAD_INTAKE_OBSERVERS].load;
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
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PHASE;
    }
}

static LOAD_INTAKE_CODE void raster_loadblock_intake(struct accu_result *result, bool ia16)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct load_intake_packet *const p = &load_intake_report;
    *p = (struct load_intake_packet){
        .magic = ia16 ? IA16_INTAKE_MAGIC : LOAD_INTAKE_MAGIC, .version = 1, .count = LOAD_INTAKE_ARMS * VISITS,
        .stride = sizeof(struct load_beam_row), .command = PhysicalAddr(COMMANDS),
        .scan = PhysicalAddr(SCAN), .primer_texture = FOOTPRINT_TEXELS, .sampler = RASTER_CODE,
        .phase = RASTER_PHASE, .age = RASTER_AGE, .endpoint_step = RIGHT_EDGE_STEP,
        .progress_step = LOAD_INTAKE_PROGRESS_STEP, .prefix_bytes = LOAD_INTAKE_PREFIX_BYTES,
        .words = LB_WORDS, .early_line = LB_BEAM_EARLY_LINE,
    };

    memcpy(p->ages, ia16 ? ia16_intake_ages : load_intake_ages, sizeof p->ages);
    narrow_seed();
    uint32_t *const primer_texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    for (unsigned i = 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        primer_texture[i] = (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback(primer_texture + 4, LB_BEAM_TMEM_BYTES - 16);
    const volatile uint32_t *const scan = UncachedAddr(SCAN);
    p->scan_hash = hash(scan, SCAN_WORDS);
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_loadblock_intake_poll, LB_BEAM_CODE_BYTES);

    static const uint32_t sparse[] LOAD_INTAKE_DATA = {LOAD_INTAKE_CURRENT, LOAD_INTAKE_STATUS, LOAD_INTAKE_TMEM};
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < LOAD_INTAKE_ARMS; ++i) {
            const unsigned index = v ? LOAD_INTAKE_ARMS - 1 - i : i;
            const unsigned arm = index % LOAD_INTAKE_PER_VIDEO / LOAD_INTAKE_OBSERVERS;
            const unsigned slot = index % LOAD_INTAKE_OBSERVERS;
            struct load_beam_row *const row = &p->runs[v][index];
            row->load.shape = ia16 ? ia16_intake_shapes[arm / 2] :
                              load_clock_shapes[arm / 2 ? LB_SHAPES - 1 : 0];
            unsigned age = 0;
            row->load.sample.observer = slot;
            if (slot >= 3) {
                row->load.sample.observer = sparse[(slot - 3) % 3];
                age = p->ages[(slot - 3) / 3];
            }
            struct footprint_result *const r = &row->load.sample.run;
            *r = (struct footprint_result){
                .sequence = v * LOAD_INTAKE_ARMS + i + 1, .visit = v, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE, .width = 1, .groups = 1,
                .h_start = index >= LOAD_INTAKE_PER_VIDEO ? H_OPEN : 0,
            };
            /* Each half of a reciprocal pass holds scanout steady.
               Blank a field before entering either half. */
            load_intake_trial(row, age, i % LOAD_INTAKE_PER_VIDEO == 0, ia16);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }

    const volatile uint32_t *const texture = UncachedAddr(primer_texture);
    for (unsigned i = MTC_TEXTURE_BYTES / 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        if (texture[i] != (i + 1) * 0x13579bdfu)
            p->errors |= BAD_RENDER;
    if (hash(scan, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    load_intake_check_pairs(p);
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
    if (p->errors)
        return;
    if (ia16)
        ia16_intake_score(p);
    else
        load_intake_score(p);
}
