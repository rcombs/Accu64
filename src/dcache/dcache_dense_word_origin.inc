#define DWO_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.108.dense_word_origin")))
#define DWO_DATA __attribute__((section(".rodata.accu64.after_scopes.final.108.dense_word_origin")))

enum {
    DWO_ID = 2448, DWO_MAGIC = 0x44574f31, /* DWO1 */
    DWO_FULL = 1, DWO_ORIGINS = 3, DWO_DEFAULT_ORIGINS = 2, DWO_CELLS = 8,
    DWO_ROWS = VISITS * MODES * DWO_ORIGINS * DWO_CELLS,
    DWO_SCREEN_BYTES = 320 * 240 * 2,
};
/* The late dense openings retain both prefix lengths in Default.
   The 512-line early opening straddles a service change on the
   relocated visible arm. The full sweep still measures that cut. */
static const uint8_t dwo_default[] DWO_DATA = {1, 5};

struct dwo_row {
    uint32_t region, spacing, origin_before, origin_after;
    struct dws_row store;
};
struct dwo_report {
    uint32_t magic, version, complete, expected, flags, stride, full, elapsed;
    uint32_t target, victim, origins[DWO_ORIGINS], code, first_pc[2], scan_hash[DWO_ORIGINS];
    uint32_t vi[VI_REGS];
    struct dwo_row row[DWO_ROWS];
};
_Static_assert(sizeof(struct dwo_row) == 164 && offsetof(struct dwo_report, row) == 132 &&
               ACCU_probe_packet_OFFSET + sizeof(struct dwo_report) <= ACCU_cache_triples_live_OFFSET,
               "DWO1 raw packet and live sampler are disjoint");
_Static_assert(LOW_REGION + (DWO_ORIGINS - 1) * REGION_BYTES + SCREEN_OFFSET + DWO_SCREEN_BYTES
                   <= ACCU_EXPANSION_FIXTURE_END, "DWO1 scanout placements");

extern const uint32_t dwo_spaced_image[], dwo_spaced_loop[];

static DWO_CODE bool dwo_window(uint32_t origin, unsigned visible)
{
    if (!wait_line(514))
        return false;
    /* Disable the pixel type across a full line in vertical blank.
       A late H_START write alone can retain scanout service (VHS3).
       Use Count for the reset dwell because VI_CURRENT can stop. */
    vi[0] = VI_CONTROL & ~3u;
    vi[9] = gate[visible];
    vi[1] = origin;
    fence();
    const uint32_t disabled = TICKS_READ();
    while (TICKS_READ() - disabled < 10000) {}
    vi[0] = VI_CONTROL;
    fence();
    return wait_line(0);
}

static DWO_CODE void dwo_measure(struct dwo_row *r, uint32_t *code, uint32_t scan, unsigned cell)
{
    const unsigned lines = cell < 4 ? 64 : 512;
    const unsigned spacing = cell & 2 ? DWO_SPACING : 0;
    /* Match the beam within each origin and H_START comparison. Give
       the compact run enough room to check the previous payload. */
    const unsigned anchor = lines == 64 ? 96 : DWS_ANCHOR_LINE;
    r->spacing = spacing;
    r->origin_before = vi[1];
    r->store.dense = 1;
    r->store.phase = cell & 1;
    accu_install_code(code, spacing ? dwo_spaced_image : dws_image, DWS_IMAGE_BYTES);
    dws_measure_at(&r->store, code, scan, lines, anchor);
    r->origin_after = vi[1];
    if (r->origin_before != scan || r->origin_after != scan)
        r->store.flags |= BAD_VIDEO;
}

static DWO_CODE void dwo_sweep(struct dwo_report *p, uint32_t *code, unsigned visits,
                                unsigned origins, unsigned cells)
{
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned group = 0; group < MODES * origins; ++group) {
            const unsigned order = visit ? MODES * origins - 1 - group : group;
            const unsigned visible = order / origins, origin = order % origins;
            if (!dwo_window(p->origins[origin], visible)) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned slot = 0; slot < cells; ++slot) {
                const unsigned index = visit ? cells - 1 - slot : slot;
                const unsigned cell = p->full ? index : dwo_default[index];
                struct dwo_row *const r = &p->row[p->complete++];
                *r = (struct dwo_row){.region = origin, .store = {.visit = visit, .visible = visible}};
                dwo_measure(r, code, p->origins[origin], cell);
                p->flags |= r->store.flags;
                if (r->store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE))
                    return;
            }
        }
}

struct dwo_band {
    int16_t blank_lo, blank_hi, visible_lo, visible_hi, origin_lo, origin_hi;
};

/* Original-console issue times, in Count. The origin effect subtracts
   each origin's closed result before comparing visible service. */
static const struct dwo_band dwo_bands[DWO_CELLS] DWO_DATA = {
    {2225, 2320, 260, 380, -65, 45},
    {2260, 2340, 235, 340, -175, -80},
    {2510, 2620, 145, 280, -45, 50},
    {2540, 2660, 0, 160, -78, 63},
    {18320, 18490, 2330, 2685, -457, -335},
    {18335, 18510, 2260, 2640, -495, -387},
    {20565, 20785, 1330, 1960, -270, -155},
    {20605, 20825, 1390, 1970, -330, -165},
};
static const struct dws_row *dwo_at(const struct dwo_report *p, unsigned visit, unsigned origins,
                                     unsigned cells, unsigned slot, unsigned visible, unsigned origin)
{
    const unsigned size = MODES * origins * cells;

    const unsigned index = (visible * origins + origin) * cells + slot;
    return &p->row[visit * size + (visit ? size - 1 - index : index)].store;
}

/* Changing VI origin changes the addresses fetched during scanout. Compare
 * launches at a common phase to avoid also changing when the CPU meets that
 * traffic. */
static bool dwo_shared(const struct dws_row *const rows[], unsigned count)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct dws_sample *const s = &rows[i]->sample;
        const uint32_t start = s->open - s->edge_hi, end = s->open - s->edge_lo;
        if (s->beam != rows[0]->sample.beam)
            return false;
        if (start > lo)
            lo = start;

        if (end < hi)
            hi = end;
    }
    return lo <= hi;
}

static DWO_CODE bool dwo_score(const struct dwo_report *p, unsigned visits, unsigned origins, unsigned cells)
{
    bool aligned = true;
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned slot = 0; slot < cells; ++slot) {
            const unsigned cell = p->full ? slot : dwo_default[slot];
            const struct dwo_band *const band = &dwo_bands[cell];
            const struct dws_row *const base[] = {
                dwo_at(p, visit, origins, cells, slot, 0, 0),
                dwo_at(p, visit, origins, cells, slot, 1, 0),
            };
            if (!dwo_shared(base, 2)) {
                aligned = false;
                continue;
            }
            const int32_t closed = dws_issue(base[0]), visible = dws_issue(base[1]);
            accu_timing_in_range(visible - closed, band->visible_lo, band->visible_hi);
            for (unsigned origin = 0; origin < origins; ++origin) {
                const struct dws_row *const pair[] = {
                    base[0], base[1],
                    dwo_at(p, visit, origins, cells, slot, 0, origin),
                    dwo_at(p, visit, origins, cells, slot, 1, origin),
                };
                if (!dwo_shared(pair, 4)) {
                    aligned = false;
                    continue;
                }
                const int32_t blank_run = dws_issue(pair[2]), visible_run = dws_issue(pair[3]);
                accu_timing_in_range(blank_run, band->blank_lo, band->blank_hi);
                for (unsigned i = 2; i < 4; ++i)
                    accu_timing_in_range(pair[i]->sample.sync - pair[i]->sample.close, 1, 4);
                if (origin) {
                    accu_timing_in_range(blank_run - closed, -48, 48);
                    accu_timing_in_range((visible_run - blank_run) - (visible - closed),
                                         band->origin_lo, band->origin_hi);
                }
            }
        }
    return aligned;
}

static DWO_CODE void dwo_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < LOW_REGION + DWO_ORIGINS * REGION_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_ai_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool full = accu_test_argument() == DWO_FULL;
    const unsigned visits = full ? VISITS : 1, origins = full ? DWO_ORIGINS : DWO_DEFAULT_ORIGINS;
    const unsigned cells = full ? DWO_CELLS : sizeof dwo_default / sizeof *dwo_default;
    struct dwo_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    *p = (struct dwo_report){
        .magic = DWO_MAGIC, .version = full ? 1 : 2, .expected = visits * origins * MODES * cells,
        .stride = sizeof(struct dwo_row), .full = full, .code = (uintptr_t)code,
        .target = LOW_REGION + DWS_TARGET_OFFSET, .victim = LOW_REGION + DWS_VICTIM_OFFSET,
        .first_pc = {(uintptr_t)code + 4 * (dws_loop - dws_image),
                     (uintptr_t)code + 4 * (dwo_spaced_loop - dwo_spaced_image)},
    };

    for (unsigned i = 0; i < origins; ++i) {
        uint32_t *const screen = &regions[i].words[SCREEN_OFFSET / 4];
        p->origins[i] = PhysicalAddr(screen);
        p->scan_hash[i] = dws_fill_scanout(screen);
        if (p->scan_hash[i] != p->scan_hash[0])
            p->flags |= BAD_DATA;
    }
    if (!drain_empty_ai() || !configure_vi_at(p->vi, p->origins[0]))
        p->flags |= BAD_DEVICE;

    if (!p->flags)
        dwo_sweep(p, code, visits, origins, cells);
    for (unsigned i = 0; i < origins; ++i)
        if (dws_scanout_hash(&regions[i].words[SCREEN_OFFSET / 4]) != p->scan_hash[i])
            p->flags |= BAD_DATA;
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (!p->flags && !dwo_score(p, visits, origins, cells))
        p->flags |= DWS_PHASE_ERROR;
    p->elapsed = TICKS_READ() - start;

    const size_t bytes = offsetof(struct dwo_report, row) + p->complete * sizeof(struct dwo_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(DWO_ID, p, bytes);
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range dwo_ranges[] = {
    {DWO_FULL, DWO_FULL, 1, "Reciprocal VI origin and store spacing sweep"},
};
static const struct accu_parameters dwo_parameters = {
    .ranges = dwo_ranges, .range_count = sizeof dwo_ranges / sizeof *dwo_ranges,
};
const struct accu_test_meta accu_meta_2448 = {.parameters = &dwo_parameters};

#undef DWO_CODE
#undef DWO_DATA
