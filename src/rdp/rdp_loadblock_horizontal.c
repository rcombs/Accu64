#include "test_policy.h"

#include "rdp_raster_footprint_fixture.inc"
#include "rdp_loadblock_fixture.inc"

#include "rdp_loadblock_horizontal_layout.h"

#define LB_HORIZONTAL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.999.loadblock_horizontal")))
#define LB_HORIZONTAL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.999.loadblock_horizontal")))

enum {
    LB_HORIZONTAL_MAGIC = 0x4c424831, /* LBH1 */
    LB_HORIZONTAL_PHASES = 12, LB_HORIZONTAL_OBSERVERS = RIGHT_OBSERVERS,
    LB_HORIZONTAL_ARMS = 2 * LB_HORIZONTAL_PHASES * LB_BEAM_SHAPES * 2 * LB_HORIZONTAL_OBSERVERS,
    LB_HORIZONTAL_ONSET = 0, LB_HORIZONTAL_DEFAULT_PHASE = 3,
    LB_HORIZONTAL_INSIDE = 4, LB_HORIZONTAL_LATE = 10,
    COMPACT_MASK_EARLY_LINE = 48, COMPACT_MASK_LINE = 120,
    COMPACT_UPLOAD_EARLY_LINE = 400, COMPACT_UPLOAD_LINE = 480,
};

/* All ages are relative to the closing Count stamp of the raw MI.VI
   compare on half-line 192. H_START's lead and the last *memory fetch*
   use different coordinates. HRE1 brackets late scanout contention
   near +1256 Count with these same H_START and VI scale settings. */
static const uint32_t horizontal_ages[LB_HORIZONTAL_PHASES] LB_HORIZONTAL_DATA = {
    52, 88, 124, 224, 456, 1192, 1248, 1360, 1680, 2048, 2496, 2840,
};

struct load_horizontal_live {
    struct load_beam_live sample;
    uint32_t age, early_line, late_line;
};

struct load_horizontal_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, primer_texture, sampler;
    uint32_t line, early_line, step, words, scan_hash, phases, shapes, observers, visits, begin, close;
    uint32_t second_line, second_early_line;
    uint32_t ages[LB_HORIZONTAL_PHASES];
    struct load_beam_row runs[VISITS * LB_HORIZONTAL_ARMS];
};

#define load_horizontal_report (*(struct load_horizontal_packet *)ACCU_SCRATCH(probe_packet))
#define load_horizontal_scratch (*(struct load_horizontal_live *)(ACCU_SCRATCH(probe_packet) + LOAD_INTAKE_LIVE_OFFSET))

extern const uint32_t accu_loadblock_horizontal_poll[];

_Static_assert(offsetof(struct load_horizontal_live, age) == LB_HORIZONTAL_AGE &&
               offsetof(struct load_horizontal_live, early_line) == LB_HORIZONTAL_EARLY_LINE &&
               offsetof(struct load_horizontal_live, late_line) == LB_HORIZONTAL_LATE_LINE &&
               offsetof(struct load_horizontal_packet, runs) == 140 && sizeof(struct load_beam_row) == 336 &&
               LB_BEAM_CODE_BYTES == ACCU_narrow_offer_code_BYTES &&
               (LOAD_INTAKE_LIVE_OFFSET & 0x1fff) == (NARROW_LIVE_OFFSET & 0x1fff) &&
               sizeof load_horizontal_report <= LOAD_INTAKE_LIVE_OFFSET &&
               LOAD_INTAKE_LIVE_OFFSET + sizeof load_horizontal_scratch <= ACCU_probe_packet_BYTES,
               "LBH1 uses the fixed LoadBlock live view and a separate retained packet");

static LB_HORIZONTAL_CODE struct count_window horizontal_launch(const struct raster_sample *s)
{
    return (struct count_window){s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
}

static LB_HORIZONTAL_CODE void horizontal_check_sample(struct load_beam_row *row, unsigned age, unsigned early)
{
    struct footprint_result *const r = &row->load.sample.run;
    const struct raster_sample *const s = &r->sample.endpoints;
    const struct load_beam_marks *const b = &row->beam;
    const struct count_window launch = horizontal_launch(s);
    if ((b->read_value & 0x3fe) != early ||
        !(b->early_mi & b->late_mi & 8) || ((b->early_mi | b->late_mi) & MI_DP) ||
        b->early_hi - b->early_lo >= 128 || b->read_hi - b->read_lo >= 128 ||
        b->read_lo - b->early_hi >= 128 || s->edge_hi - s->edge_lo >= 128 ||
        s->edge_lo - b->read_hi < 100000 || s->edge_hi - b->read_lo >= 350000 ||
        launch.lo < (int32_t)age || launch.lo >= (int32_t)age + 64 ||
        s->offer_hi - s->offer_lo >= 64 || !s->polls)
        r->errors |= BAD_PHASE;

    switch (row->load.sample.observer) {
    case RIGHT_EDGE_CURRENT:
        if (!s->cursor_hi || s->current != s->end || s->cursor_hi - s->offer_hi >= RIGHT_EDGE_LIMIT ||
            (s->last_active && (s->last_active < s->start || s->last_active >= s->end || s->last_active & 7)))
            r->errors |= BAD_DMA;
        break;
    case RIGHT_EDGE_IRQ:
        if (!s->irq_hi || !(s->mi & MI_DP) || s->irq_hi - s->offer_hi >= RIGHT_EDGE_LIMIT)
            r->errors |= BAD_IRQ;
        break;
    }
}

static LB_HORIZONTAL_CODE bool horizontal_plane_matches(unsigned address, uint32_t fill)
{
    const uint32_t *const plane = (const uint32_t *)footprint_surface(address);
    data_cache_hit_invalidate((void *)plane, SURFACE_BYTES);
    uint32_t changed = 0;
    for (unsigned i = 0; i < GUARDS / 2; ++i) {
        changed |= plane[i] ^ (GUARD * 0x10001u);
        changed |= plane[GUARDS / 2 + WIDTH * HEIGHT / 2 + i] ^ (GUARD * 0x10001u);
    }

    const uint32_t expected = fill * 0x10001u;
    for (unsigned i = GUARDS / 2; i < (GUARDS + WIDTH * HEIGHT) / 2; i += 4) {
        changed |= plane[i] ^ expected;
        changed |= plane[i + 1] ^ expected;
        changed |= plane[i + 2] ^ expected;
        changed |= plane[i + 3] ^ expected;
    }
    return changed == 0;
}

static LB_HORIZONTAL_CODE void horizontal_check_surfaces(struct composition_result *data)
{
    _Static_assert(WIDTH == 256 && HEIGHT == 128 && GUARDS == 16 &&
                   GUARD == 0x38e7 && BG == 0x296b && FAR_Z == 0xfffc,
                   "Update the guarded fill hashes when the planes change");
    struct footprint_result *const r = &data->run;
    if (!horizontal_plane_matches(r->color, BG) || !horizontal_plane_matches(r->depth, FAR_Z)) {
        load_intake_check_surfaces(data);
        return;
    }
    /* Exact comparison established every word in the planes. Use the
       FNV hashes for these guarded fills on the fast path. */
    r->color_hash = 0x5bd59bd5;
    r->depth_hash = 0xf2fe5bd5;
    r->color_pixel = data->second_pixel = BG;
    r->depth_pixel = FAR_Z;
}

static LB_HORIZONTAL_CODE void horizontal_trial(struct load_beam_row *row, unsigned age,
                                                unsigned early, unsigned late)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    load_clock_stage_source(&row->load);
    if (!quiet() || !load_beam_seed_tmem() || !footprint_prime(r)) {
        r->errors |= BAD_SETUP;
        return;
    }

    r->prefix_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    load_clock_stage_list(&row->load);
    const uint32_t vi_intr = vi[3];
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    load_horizontal_scratch = (struct load_horizontal_live){
        .sample.right = {r->sample, data->observer}, .age = age, .early_line = early, .late_line = late,
    };
    ((void (*)(struct load_horizontal_live *))(uintptr_t)RASTER_CODE)(&load_horizontal_scratch);
    r->sample = load_horizontal_scratch.sample.right.sample;
    row->beam = load_horizontal_scratch.sample.beam;
    horizontal_check_sample(row, age, early);
    composition_finish_at(data, PhysicalAddr(SCAN), LB_WORDS, LB_HORIZONTAL_SETTLE);

    if (vi[2] != 320 || vi[12] != 512 || vi[13] != 1024)
        r->errors |= BAD_PHASE;
    if (!(r->errors & (BAD_DMA | BAD_IRQ | BAD_SETUP))) {
        horizontal_check_surfaces(data);
        load_beam_check_source(row);
    }
    vi[3] = vi_intr;
    vi[4] = 0;
    fence();
}

static LB_HORIZONTAL_CODE bool horizontal_open_at_blank(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(vi[4] & 0x3fe)) {
            vi[9] = H_OPEN;
            fence();
            return true;
        }
    } while (TICKS_READ() - start < 2200000);
    return false;
}

static LB_HORIZONTAL_CODE void horizontal_check_pairs(struct load_horizontal_packet *p)
{
    const struct footprint_result *const first = &p->runs[0].load.sample.run;
    const unsigned half = p->count / (2 * p->visits);
    const unsigned pair = 2 * p->observers;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct load_clock_row *const row = &p->runs[i].load;
        const struct footprint_result *const r = &row->sample.run;
        const struct load_clock_row *const control = &p->runs[r->arm * p->observers].load;

        if (r->command_hash != control->sample.run.command_hash || r->prefix_hash != first->prefix_hash ||
            r->color_hash != first->color_hash || r->depth_hash != first->depth_hash ||
            r->texture_hash != first->texture_hash || row->source_hash != control->source_hash)
            p->errors |= BAD_PAIR;
        if (!(r->arm & 1u) && load_clock_ticks(&row->sample))
            p->errors |= BAD_DMA;
    }
    for (unsigned v = 0; v < p->visits; ++v)
        for (unsigned base = 0; base < half; base += pair) {
            struct count_window shared = {0, INT32_MAX};
            for (unsigned h = 0; h < 2; ++h)
                for (unsigned a = 0; a < pair; ++a) {
                    const struct load_beam_row *const row = &p->runs[(v * 2 + h) * half + base + a];
                    const struct count_window launch = horizontal_launch(&row->load.sample.run.sample.endpoints);
                    if (launch.lo > shared.lo)
                        shared.lo = launch.lo;
                    if (launch.hi < shared.hi)
                        shared.hi = launch.hi;
                }
            if (shared.lo > shared.hi)
                p->errors |= BAD_PAIR;
        }
}

static LB_HORIZONTAL_CODE struct count_window horizontal_elapsed(const struct composition_result *data)
{
    const struct raster_sample *const s = &data->run.sample.endpoints;
    const bool terminal = data->observer == RIGHT_EDGE_CURRENT;
    const int32_t lo = (terminal ? s->cursor_lo : s->irq_lo) - s->offer_hi;
    const int32_t hi = (terminal ? s->cursor_hi : s->irq_hi) - s->offer_lo;
    return (struct count_window){lo > 0 ? lo : 0, hi};
}

static LB_HORIZONTAL_CODE struct count_window horizontal_difference(struct count_window a, struct count_window b)
{
    return (struct count_window){a.lo - b.hi, a.hi - b.lo};
}

/* Check the endpoints of the horizontal sweep before interpreting the differences
 * inside it. A shift of the entire sweep can otherwise resemble a change in
 * upload cost. */
static LB_HORIZONTAL_CODE void horizontal_grade_endpoints(const struct load_beam_row *closed,
                                                          const struct load_beam_row *open,
                                                          unsigned shape, unsigned observers)
{
    /* Count aperture envelopes include the 96-Count observer cadence.
       The two endpoints use their own independent four-arm cohorts. */
    static const struct count_window mask_bounds[2] LB_HORIZONTAL_DATA = {{190, 410}, {288, 405}};
    static const struct count_window upload_bounds[2][2][2] LB_HORIZONTAL_DATA = {
        {{{1240, 1380}, {1240, 1465}}, {{1336, 1570}, {1336, 1565}}},
        {{{856, 1090}, {856, 1082}}, {{952, 1184}, {952, 1180}}},
    };
    static const struct count_window upload_effect[2][2][2] LB_HORIZONTAL_DATA = {
        {{{840, 1180}, {840, 1175}}, {{930, 1375}, {935, 1270}}},
        {{{540, 895}, {455, 790}}, {{540, 990}, {550, 890}}},
    };

    for (unsigned observer = 1; observer < observers; ++observer) {
        const unsigned tap = observer - 1;
        for (unsigned visible = 0; visible < 2; ++visible) {
            const struct load_beam_row *const mask = (visible ? open : closed) + observer;
            const struct count_window a = horizontal_elapsed(&mask->load.sample);
            const struct count_window b = horizontal_elapsed(&mask[observers].load.sample);
            ACCU_TIMING_WINDOW(a, mask_bounds[tap]);
            ACCU_TIMING_WINDOW(b, upload_bounds[shape][visible][tap]);
            ACCU_TIMING_WINDOW(horizontal_difference(b, a), upload_effect[shape][visible][tap]);
        }
    }
}

static LB_HORIZONTAL_CODE void horizontal_grade(const struct load_horizontal_packet *p)
{
    /* DPC_TMEM ticks. Most visible bounds grade the excess over closed.
       At short onset and late long service, grade the absolute open
       counter so subtracting two large counts cannot amplify a small
       phase-dependent service variation into a large relative miss. */
    static const struct count_window closed_bands[2][2] LB_HORIZONTAL_DATA = {
        {{1276, 1308}, {1340, 1382}}, {{808, 836}, {872, 912}},
    };
    static const struct count_window visible_bands[LB_HORIZONTAL_PHASES][2] LB_HORIZONTAL_DATA = {
        {{130, 174}, {864, 936}},
        {{128, 174}, {72, 116}},
        {{152, 192}, {74, 106}},
        {{146, 218}, {84, 132}},
        {{166, 206}, {92, 128}},
        {{160, 196}, {96, 136}},
        {{154, 202}, {84, 142}},
        {{140, 180}, {90, 128}},
        {{114, 156}, {96, 132}},
        {{50, 90}, {60, 88}},
        {{1378, 1412}, {2, 40}},
        {{18, 66}, {-10, 44}},
    };

    const unsigned half = p->phases * p->shapes * 2 * p->observers;
    accu_timing_relative();
    for (unsigned v = 0; v < p->visits; ++v) {
        int32_t long_excess[LB_HORIZONTAL_PHASES] = {0};
        for (unsigned phase = 0; phase < p->phases; ++phase)
            for (unsigned shape = 0; shape < p->shapes; ++shape) {
                const unsigned i = 2 * v * half + (phase * p->shapes + shape) * 2 * p->observers;
                const struct load_beam_row *const closed = &p->runs[i];
                const struct load_beam_row *const open = &p->runs[i + half];
                const int32_t closed_ticks = load_clock_ticks(&closed[p->observers].load.sample);
                const int32_t open_ticks = load_clock_ticks(&open[p->observers].load.sample);
                const unsigned full_phase = p->visits == VISITS ? phase : LB_HORIZONTAL_DEFAULT_PHASE;
                const bool late = p->ages[phase] >= (shape == 0 ? 2048u : 2496u);
                const struct count_window closed_band = closed_bands[shape][late];
                const bool late_long = full_phase == LB_HORIZONTAL_LATE && shape == 0;
                const bool short_onset = full_phase == LB_HORIZONTAL_ONSET && shape == 1;
                const struct count_window visible_band = visible_bands[full_phase][shape];
                const int32_t excess = open_ticks - closed_ticks;
                accu_timing_in_range(closed_ticks, closed_band.lo, closed_band.hi);
                accu_timing_in_range(late_long || short_onset ? open_ticks : excess,
                                     visible_band.lo, visible_band.hi);
                if (late_long)
                    accu_timing_at_most(excess, 56);
                if (shape == 0)
                    long_excess[phase] = excess;
                horizontal_grade_endpoints(closed, open, shape, p->observers);
            }

        if (p->phases == LB_HORIZONTAL_PHASES) {
            /* Check that the long upload's scanout excess falls from
               the interior phase to the late phase on each pass. */
            const int32_t drop = long_excess[LB_HORIZONTAL_INSIDE] - long_excess[LB_HORIZONTAL_LATE];
            accu_timing_in_range(drop, 110, 186);
        }
    }
}

static LB_HORIZONTAL_CODE void test(struct accu_result *result)
{
    const uint32_t begin = TICKS_READ();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool full = accu_test_argument() != 0;
    const unsigned phases = full ? LB_HORIZONTAL_PHASES : 1;
    const unsigned shapes = full ? LB_BEAM_SHAPES : 1;
    const unsigned observers = full ? LB_HORIZONTAL_OBSERVERS : 1;
    const unsigned visits = full ? VISITS : 1;
    const unsigned half = phases * shapes * 2 * observers;
    const unsigned arms = 2 * half;
    const unsigned bytes = offsetof(struct load_horizontal_packet, runs) + visits * arms * sizeof(struct load_beam_row);

    struct load_horizontal_packet *const p = &load_horizontal_report;
    memset(p, 0, bytes);
    p->magic = LB_HORIZONTAL_MAGIC;
    p->version = 2;
    p->count = visits * arms;
    p->stride = sizeof(struct load_beam_row);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->primer_texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->line = full ? RASTER_PHASE : COMPACT_MASK_LINE;
    p->early_line = full ? LB_BEAM_EARLY_LINE : COMPACT_MASK_EARLY_LINE;
    p->step = RIGHT_EDGE_STEP;
    p->words = LB_WORDS;
    p->phases = phases;
    p->shapes = shapes;
    p->observers = observers;
    p->visits = visits;
    p->begin = begin;

    if (!full) {
        p->second_line = COMPACT_UPLOAD_LINE;
        p->second_early_line = COMPACT_UPLOAD_EARLY_LINE;
    }
    memcpy(p->ages, full ? horizontal_ages : &horizontal_ages[LB_HORIZONTAL_DEFAULT_PHASE], phases * sizeof *p->ages);
    narrow_seed_texture();
    narrow_seed_scan(SCAN);
    data_cache_hit_writeback_invalidate(SCAN, SCAN_WORDS * 4);
    uint32_t *const primer_texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);

    for (unsigned i = 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        primer_texture[i] = (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback(primer_texture + 4, LB_BEAM_TMEM_BYTES - 16);
    /* FNV hash of the complete scanout pattern from narrow_seed_scan. */
    p->scan_hash = 0xb2a0cbc5;
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_loadblock_horizontal_poll, LB_BEAM_CODE_BYTES);

    for (unsigned v = 0; v < visits; ++v)
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned slot = v ? arms - 1 - i : i;
            const unsigned phase = (slot % half) / (shapes * 2 * observers);
            const unsigned arm = (slot / observers) % (shapes * 2);
            struct load_beam_row *const row = &p->runs[v * arms + slot];
            row->load.shape = load_clock_shapes[arm / 2 ? LB_SHAPES - 1 : 0];
            row->load.sample.observer = slot % observers;
            struct footprint_result *const r = &row->load.sample.run;
            *r = (struct footprint_result){
                .sequence = v * arms + i + 1, .visit = v, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE, .width = 1, .groups = 1,
                .h_start = slot >= half ? H_OPEN : 0,
            };
            if (i % half == 0) {
                const bool ready = !full && r->h_start ? horizontal_open_at_blank() : raster_video(r->h_start);
                if (!ready) {
                    r->errors = BAD_SETUP;
                    p->errors |= BAD_SETUP;
                    goto finished;
                }
            }
            /* Compact puts the mask and upload on two lines at a shared
               horizontal phase, with matched lines across H_START arms. */
            const bool compact_upload = !full && (arm & 1u);
            const unsigned early = compact_upload ? p->second_early_line : p->early_line;
            const unsigned late = compact_upload ? p->second_line : p->line;
            horizontal_trial(row, p->ages[phase], early, late);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }

    const volatile uint32_t *const texture = UncachedAddr(primer_texture);
    for (unsigned i = MTC_TEXTURE_BYTES / 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        if (texture[i] != (i + 1) * 0x13579bdfu)
            p->errors |= BAD_RENDER;
    data_cache_hit_invalidate(SCAN, SCAN_WORDS * 4);
    if (hash(SCAN, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    horizontal_check_pairs(p);
finished:
    p->close = TICKS_READ();

    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(LB_HORIZONTAL_ID, p, bytes);
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        horizontal_grade(p);
}

static const struct accu_parameter_range horizontal_ranges[] = {
    {1, 1, 1, "Full LoadBlock phase sweep"},
};
static const struct accu_parameters horizontal_parameters = {
    .ranges = horizontal_ranges, .range_count = 1,
};
const struct accu_test_meta accu_meta_2477 = {.parameters = &horizontal_parameters};

ACCU_TEST_TABLE(accu_rdp_loadblock_horizontal_tests) = {
    ACCU_EXPANSION_TEST(LB_HORIZONTAL_ID, "rdp.loadblock-horizontal-phase [ppm]", test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2477),
    {0},
};
