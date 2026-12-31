#include "dcache_dense_word_layout.h"

#define DWS_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.dense_word")))
#define DWS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.108.dense_word")))

enum {
    DWS_MAGIC = 0x44575331, /* DWS1 */
    DWS_FULL = 1, DWS_LENGTHS = 5, DWS_PHASES = 2, DWS_ANCHOR_LINE = 192, DWS_LONG_LINES = 1024,
    DWS_ROWS = 2 * 2 * DWS_PHASES * DWS_LENGTHS * 2,
    DWS_TARGET_OFFSET = TARGET_OFFSET, DWS_VICTIM_OFFSET = 0x2000,
    DWS_TARGET_VALUE = 0x13579bdf, DWS_VICTIM_VALUE = 0x6f51a2d3,
    DWS_TAG_ERROR = 32, DWS_EVICTION_ERROR = 64, DWS_PHASE_ERROR = 128,
};

static const unsigned dws_lengths[DWS_LENGTHS] DWS_DATA = {64, 128, 256, 512, DWS_LONG_LINES};
static const unsigned dws_ages[DWS_PHASES] DWS_DATA = {24, 2560};
static const struct { unsigned lines, phase; } dws_default_cells[] DWS_DATA = {
    {64, 0}, {512, 0}, {DWS_LONG_LINES, 0}, {DWS_LONG_LINES, 1},
};

struct dws_sample {
    uint32_t lines, age, anchor, witness;
    uint32_t previous, beam, edge_lo, edge_hi, open, close, sync;
    uint32_t end_lo, end_beam, end_hi, ordered, word, prime;
    uint32_t pre_errors, pre_first, pre_last, post_errors, post_first, post_last;
};
struct dws_row {
    uint32_t visit, visible, dense, phase, flags;
    uint32_t h_start, ri_before, ri_after, mi_before, mi_after;
    uint32_t evicted_first, evicted_last, eviction_errors, data_errors;
    struct dws_sample sample;
};
struct dws_report {
    uint32_t magic, version, complete, expected, flags, stride, full;
    uint32_t target, victim, origin, code, first_pc;
    uint32_t vi[VI_REGS], scan_hash;
    struct dws_row row[DWS_ROWS];
};

_Static_assert(sizeof(struct dws_sample) == DWS_SAMPLE_BYTES &&
               offsetof(struct dws_sample, open) == DWS_OPEN &&
               offsetof(struct dws_sample, ordered) == DWS_ORDERED &&
               offsetof(struct dws_sample, post_last) == DWS_POST_LAST &&
               sizeof(struct dws_sample) <= ACCU_cache_triples_live_BYTES &&
               sizeof(struct dws_row) == 148 && offsetof(struct dws_report, row) == 108 &&
               ACCU_probe_packet_OFFSET + sizeof(struct dws_report) <= ACCU_cache_triples_live_OFFSET,
               "Dense store runner and packet layouts");
_Static_assert(DWS_CACHE_BYTES == CACHE_BYTES &&
               (DWS_TARGET_OFFSET - DWS_VICTIM_OFFSET) % DWS_CACHE_BYTES == 0 &&
               DWS_VICTIM_OFFSET + DWS_CACHE_BYTES + 2 * GUARDS * 4 <= DWS_TARGET_OFFSET &&
               DWS_TARGET_OFFSET + 2 * DWS_CACHE_BYTES + GUARDS * 4 <= SCREEN_OFFSET,
               "Same-region victim, wrapping target and scanout are disjoint");

extern const uint32_t dws_image[], dws_loop[];
typedef unsigned (*dws_run)(uint32_t *, uint32_t *, volatile struct dws_sample *);

static inline void dws_sparse_slots(uint32_t *slots)
{
    for (unsigned i = 1; i < 8; ++i)
        if (i != 4)
            slots[i] = 0;
}

static DWS_CODE void dws_install(uint32_t *code, bool dense)
{
    uint32_t *const image = code + DWS_IMAGE_BYTES / sizeof *code;
    memcpy(image, dws_image, DWS_IMAGE_BYTES);
    if (!dense)
        dws_sparse_slots(image + (dws_loop - dws_image));
    accu_install_code(code, image, DWS_IMAGE_BYTES);
}

static DWS_CODE void dws_seed(uint32_t *buffer, unsigned words, unsigned role)
{
    for (int i = -GUARDS; i < (int)words + GUARDS; ++i)
        buffer[i] = wvs_seed(role, i);
    data_cache_hit_writeback_invalidate(buffer - GUARDS, (words + 2 * GUARDS) * sizeof *buffer);
}

static DWS_CODE uint32_t dws_fill_scanout(uint32_t *screen)
{
    uint32_t hash = 2166136261u;
    for (unsigned y = 0; y < 240; ++y) {
        const uint32_t word = y & 16 ? 0x21512151 : 0x39ad39ad;
        for (unsigned x = 0; x < 160; ++x) {
            screen[y * 160 + x] = word;
            hash = (hash ^ word) * 16777619u;
        }
    }

    data_cache_hit_writeback_invalidate(screen, 320 * 240 * 2);
    return hash;
}

static DWS_CODE uint32_t dws_scanout_hash(uint32_t *screen)
{
    data_cache_hit_invalidate(screen, 320 * 240 * 2);
    const volatile uint32_t *const words = screen;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < 160 * 240; ++i)
        hash = (hash ^ words[i]) * 16777619u;
    return hash;
}

static DWS_CODE unsigned dws_words(const volatile uint32_t *ram, int first, int end,
                                   int owned, unsigned role, bool dense)
{
    unsigned errors = 0;
    for (int i = first; i < end; ++i) {
        uint32_t value = wvs_seed(role, i);
        if (i >= 0 && i < owned) {
            if (role == 1 && (i & 3) == 3)
                value = DWS_VICTIM_VALUE;
            else if (!role && (dense || (i & 3) == 0))
                value = DWS_TARGET_VALUE;
        }
        errors += ram[i] != value;
    }
    return errors;
}

static DWS_CODE void dws_check_payload(struct dws_row *r, uint32_t *target, uint32_t *victim,
                                       unsigned words, unsigned original)
{
    const volatile uint32_t *const target_ram = UncachedAddr(target);
    const volatile uint32_t *const victim_ram = UncachedAddr(victim);
    const bool wrapped = words > DWS_CACHE_BYTES / 4;
    const unsigned evicted = wrapped ? DWS_CACHE_BYTES / 4 : 0;
    r->evicted_first = wrapped ? target_ram[0] : victim_ram[3];
    r->evicted_last = wrapped ? target_ram[evicted - 4] : victim_ram[original - 1];
    r->eviction_errors = dws_words(victim_ram, -GUARDS, original + GUARDS, original, 1, false);

    if (wrapped)
        r->eviction_errors += dws_words(target_ram, 0, evicted, evicted, 0, r->dense);
    data_cache_hit_writeback_invalidate(target + evicted, (words - evicted) * sizeof *target);
    r->data_errors = dws_words(target_ram, -GUARDS, 0, words, 0, r->dense) +
                     dws_words(target_ram, evicted, words + GUARDS, words, 0, r->dense);
    const uint32_t marker = wrapped ? DWS_TARGET_VALUE : DWS_VICTIM_VALUE;
    r->eviction_errors += r->sample.word != marker;
    r->data_errors += r->sample.prime != wvs_seed(0, 1);
    if (r->eviction_errors)
        r->flags |= DWS_EVICTION_ERROR;

    if (r->data_errors)
        r->flags |= BAD_DATA;
}

static DWS_CODE void dws_measure_at(struct dws_row *r, uint32_t *code, uint32_t scan,
                                    unsigned lines, unsigned anchor)
{
    uint32_t *const target = &regions[0].words[DWS_TARGET_OFFSET / 4];
    uint32_t *const victim = &regions[0].words[DWS_VICTIM_OFFSET / 4];
    const unsigned words = 4 * lines;
    const unsigned original = words > DWS_CACHE_BYTES / 4 ? DWS_CACHE_BYTES / 4 : words;
    const uint32_t *const witness = words > original ? target + original - 4 : victim + original - 1;
    volatile struct dws_sample *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    dws_seed(target, words, 0);
    dws_seed(victim, original, 1);
    live->lines = lines;
    live->age = dws_ages[r->phase];
    live->anchor = anchor;
    live->witness = (uintptr_t)UncachedAddr(witness);

    struct devices before, after;
    sample_devices(&before);
    r->ri_before = *wvs_ri;
    r->mi_before = before.mi;
    r->h_start = vi[9];
    if (!quiet(&before) || ai[2] || !(r->ri_before & WVS_REFRESH_ENABLED)) {
        r->flags = BAD_DEVICE;
        return;
    }

    if (((dws_run)code)(target, victim, live)) {
        r->flags = BAD_EDGE;
        return;
    }
    r->sample = *live;
    sample_devices(&after);
    r->ri_after = *wvs_ri;
    r->mi_after = after.mi;
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= BAD_DEVICE;

    if (r->h_start != gate[r->visible] || vi[9] != r->h_start || vi[1] != scan ||
        vi[0] != VI_CONTROL || vi[2] != 320 || vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_VIDEO;

    const struct dws_sample *const c = &r->sample;
    const uint32_t run = c->close - c->open;
    if (c->beam != c->previous + 2 || c->beam < DWS_MIN_BEAM || c->beam > DWS_MAX_BEAM ||
        (anchor && c->beam != anchor) || c->edge_hi - c->edge_lo > 128 ||
        c->open - c->edge_hi < c->age || c->open - c->edge_hi > c->age + 16 ||
        !run || run >= 250000 || c->sync - c->close > 256 ||
        c->end_hi - c->end_lo > 128 || c->ordered - c->sync > 512 ||
        c->end_beam < c->beam || c->end_beam >= 511)
        r->flags |= BAD_EDGE;

    if (c->pre_errors || c->post_errors)
        r->flags |= DWS_TAG_ERROR;
    dws_check_payload(r, target, victim, words, original);
}

static DWS_CODE void dws_measure(struct dws_row *r, uint32_t *code, uint32_t scan,
                                 unsigned lines, bool full)
{
    dws_install(code, r->dense);
    /* Both long phases share the full sweep's qualified scanline. */
    const unsigned anchor = full || lines == DWS_LONG_LINES ? DWS_ANCHOR_LINE : 0;
    dws_measure_at(r, code, scan, lines, anchor);
}

static DWS_CODE bool dws_horizontal(uint32_t horizontal)
{
    if (vi[9] == horizontal)
        return true;
    if (!wait_line(522))
        return false;
    vi[9] = horizontal;
    fence();
    return wait_line(0);
}

static inline bool dws_window(unsigned visible)
{
    return dws_horizontal(gate[visible]);
}

static inline const struct dws_row *dws_arm(const struct dws_report *p, unsigned cells, unsigned visit,
                                           unsigned cell, unsigned visible, unsigned dense)
{
    const unsigned bank = visit * 2 + (visible ^ visit);
    const unsigned slot = visit ? cells - 1 - cell : cell;
    return &p->row[(bank * cells + slot) * 2 + (dense ^ visit)];
}

static DWS_CODE int32_t dws_phase_radius(const struct dws_report *p, unsigned cells,
                                         unsigned visit, unsigned cell)
{
    uint32_t lo = 0, hi = UINT32_MAX, radius = 0;
    for (unsigned mode = 0; mode < 2; ++mode)
        for (unsigned dense = 0; dense < 2; ++dense) {
            const struct dws_sample *const c = &dws_arm(p, cells, visit, cell, mode, dense)->sample;
            const uint32_t start = c->open - c->edge_hi, end = c->open - c->edge_lo;
            const uint32_t half_width = (end - start + 1) / 2;
            if (start > lo)
                lo = start;
            if (end < hi)
                hi = end;
            if (half_width > radius)
                radius = half_width;
        }
    return lo <= hi ? (int32_t)radius : -1;
}

struct dws_band {
    int16_t dense_difference;
    uint16_t closed_min, closed_max, visible_min, visible_max;
};

/* The hardware bounds compare the two issue-slot-matched streams.
   The early and late rows account for the observed launch phase
   spread, including the minor variation across steady scanlines. */
static const struct dws_band dws_bands[DWS_LENGTHS][DWS_PHASES] DWS_DATA = {
    {{28, 2245, 2295, 275, 355}, {28, 2270, 2325, 245, 335}},
    {{30, 4540, 4620, 555, 670}, {30, 4560, 4660, 525, 655}},
    {{32, 9150, 9270, 1110, 1310}, {32, 9110, 9250, 1130, 1345}},
    {{36, 18300, 18490, 2330, 2685}, {36, 18310, 18515, 2260, 2640}},
    {{44, 36590, 36920, 4780, 5280}, {44, 36600, 36960, 4720, 5260}},
};

/* Late-minus-early changes in the visible contrast. The 256-line
   prefix crosses a different service boundary from its shorter
   and longer neighbors. */
static const int16_t dws_phase_bands[DWS_LENGTHS][2] DWS_DATA = {
    {-65, -4}, {-60, 4}, {3, 66}, {-104, -29}, {-90, -23},
};

static inline int32_t dws_issue(const struct dws_row *r)
{
    return (int32_t)(r->sample.close - r->sample.open);
}

/* A narrow delay can move between adjacent issue positions. Keep the sweep
 * indexed by position so the location of the delay survives grading. */
static DWS_CODE void dws_score(struct accu_result *result, const struct dws_report *p)
{
    const unsigned visits = p->full ? 2 : 1;
    const unsigned cells = p->expected / (4 * visits);
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned cell = 0; cell < cells; ++cell) {
            const struct dws_row *const anchor = dws_arm(p, cells, visit, cell, 0, 0);
            const unsigned length = __builtin_ctz(anchor->sample.lines) - 6;
            const struct dws_band *const band = &dws_bands[length][anchor->phase];
            const int32_t cs = dws_issue(anchor);
            const int32_t cd = dws_issue(dws_arm(p, cells, visit, cell, 0, 1));
            const int32_t vs = dws_issue(dws_arm(p, cells, visit, cell, 1, 0));
            const int32_t vd = dws_issue(dws_arm(p, cells, visit, cell, 1, 1));
            accu_timing_check(result, cs, band->closed_min, band->closed_max);
            accu_timing_check(result, cd, band->closed_min, band->closed_max);
            accu_timing_check(result, vs - cs, band->visible_min, band->visible_max);
            accu_timing_check(result, vd - cd, band->visible_min, band->visible_max);
            accu_timing_check(result, cd - cs, -band->dense_difference, band->dense_difference);
            accu_timing_check(result, vd - vs, -band->dense_difference, band->dense_difference);
            if (anchor->phase && cell &&
                dws_arm(p, cells, visit, cell - 1, 0, 0)->sample.lines == anchor->sample.lines) {
                const int16_t *const phase_band = dws_phase_bands[length];
                int32_t min = phase_band[0], max = phase_band[1];
                if (!p->full) {
                    /* Default can use different scanlines. Allow the beam-edge
                       timestamp uncertainty while still requiring a late drop. */
                    const int32_t radius = dws_phase_radius(p, cells, visit, cell - 1) +
                                           dws_phase_radius(p, cells, visit, cell);
                    min -= radius;
                    max += radius;
                    if (max >= 0)
                        max = -1;
                }
                const int32_t closed[] = {cs, cd}, visible[] = {vs, vd};
                for (unsigned dense = 0; dense < 2; ++dense) {
                    const int32_t closed_shift = closed[dense] -
                        dws_issue(dws_arm(p, cells, visit, cell - 1, 0, dense));
                    const int32_t visible_shift = visible[dense] -
                        dws_issue(dws_arm(p, cells, visit, cell - 1, 1, dense));
                    accu_timing_check(result, visible_shift - closed_shift, min, max);
                    /* The 1,024-line stream evicts its first half. Check
                       each window's phase shift before cancellation can
                       hide an error in the visible-minus-closed shift. */
                    if (anchor->sample.lines == DWS_LONG_LINES) {
                        accu_timing_check(result, closed_shift, 6, 38);
                        accu_timing_check(result, visible_shift, -64, -8);
                    }
                }
            }
        }
}

#include "dcache_dense_word_phase.inc"
#include "dcache_dense_word_translation.inc"
#include "dcache_dense_word_fine.inc"
#include "dcache_dense_word_pair.inc"

static DWS_CODE void dws_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < LOW_REGION + REGION_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    const unsigned argument = accu_test_argument();
    if (argument == DWT_FORWARD || argument == DWT_REVERSE) {
        dwt_test(result, argument);
        return;
    }
    if (argument == DTX_PROFILE) {
        dtx_test(result, DWS_ID, false);
        return;
    }
    if (argument == DCF_FORWARD || argument == DCF_REVERSE) {
        dcf_test(result, argument);
        return;
    }
    if (argument == DCP_FORWARD || argument == DCP_REVERSE) {
        dcp_test(result, argument);
        return;
    }

    const bool full = argument == DWS_FULL;
    const unsigned visits = full ? 2 : 1;
    const unsigned cells = full ? DWS_PHASES * DWS_LENGTHS
                                : sizeof dws_default_cells / sizeof *dws_default_cells;
    struct dws_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    memset(p, 0, sizeof *p);
    p->magic = DWS_MAGIC;
    p->version = 1;
    p->expected = visits * 4 * cells;
    p->stride = sizeof(struct dws_row);
    p->full = full;
    p->target = LOW_REGION + DWS_TARGET_OFFSET;
    p->victim = LOW_REGION + DWS_VICTIM_OFFSET;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->first_pc = p->code + (uintptr_t)(dws_loop - dws_image) * sizeof *code;
    p->scan_hash = dws_fill_scanout(screen);

    if (!drain_empty_ai() || !configure_vi_at(p->vi, p->origin)) {
        p->flags = BAD_DEVICE;
        goto finish;
    }
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned visible = mode ^ visit;
            if (!dws_window(visible)) {
                p->flags |= BAD_VIDEO;
                goto finish;
            }
            for (unsigned slot = 0; slot < cells; ++slot) {
                const unsigned cell = visit ? cells - 1 - slot : slot;
                const unsigned lines = full ? dws_lengths[cell / DWS_PHASES] : dws_default_cells[cell].lines;
                const unsigned phase = full ? cell % DWS_PHASES : dws_default_cells[cell].phase;
                for (unsigned arm = 0; arm < 2; ++arm) {
                    struct dws_row *const r = &p->row[p->complete++];
                    r->visit = visit;
                    r->visible = visible;
                    r->dense = arm ^ visit;
                    r->phase = phase;
                    dws_measure(r, code, p->origin, lines, full);
                    p->flags |= r->flags;
                    if (r->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                        goto finish;
                }
            }
        }

    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (!p->flags)
        for (unsigned visit = 0; visit < visits; ++visit)
            for (unsigned cell = 0; cell < cells; ++cell)
                if (dws_phase_radius(p, cells, visit, cell) < 0)
                    p->flags |= DWS_PHASE_ERROR;

    const size_t bytes = offsetof(struct dws_report, row) + p->complete * sizeof(struct dws_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(DWS_ID, p, bytes);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dws_score(result, p);
}

static const struct accu_parameter_range dws_ranges[] = {
    {DWS_FULL, DWS_FULL, 1, "Reciprocal 64-to-1024-line sweep"},
    {DWT_FORWARD, DWT_FORWARD, 1, "Late beam allocation"},
    {DWT_REVERSE, DWT_REVERSE, 1, "Late beam reverse"},
    {DTX_PROFILE, DTX_PROFILE, 1, "Horizontal phase and refresh translation"},
    {DCF_FORWARD, DCF_REVERSE, 1, "512-line phase cuts"},
    {DCP_FORWARD, DCP_REVERSE, 1, "Closed early and late phase pairs"},
};
static const struct accu_parameters dws_parameters = {
    .ranges = dws_ranges, .range_count = sizeof dws_ranges / sizeof *dws_ranges,
};
const struct accu_test_meta accu_meta_2415 = {.parameters = &dws_parameters};

#undef DWS_CODE
#undef DWS_DATA
