/* Cross the DPE1 allocator with the #2414/26 320-wide VI page model. */
#define DPR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.117.vi_dirty_rows")))
#define DPR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.117.vi_dirty_rows")))

enum {
    DPR_SCOPE = 6, DPR_MAGIC = 0x44505231, /* DPR1 */
    DPR_STRIDE = 640, DPR_SCAN_BYTES = 240 * DPR_STRIDE, DPR_BASE = LOW_REGION + SCREEN_OFFSET,
    /* At CURRENT 194, Y = ORIGIN + 77 * 640. The last tap starts
       at Y + 1280. The compared starts are 2016, 2024 and 2048
       relative to Y's page. Keep the original DPE1 origin as well. */
    DPR_NO_TURN = 608, DPR_SPLIT = 616, DPR_WHOLE = 640,
    DPR_TAIL_WORD = 0x39ad39ad, DPR_IP2 = 0x400,
};
static const uint16_t dpr_offsets[] DPR_DATA = {0, DPR_NO_TURN, DPR_SPLIT, DPR_WHOLE};
enum {
    DPR_LAYOUTS = sizeof dpr_offsets / sizeof *dpr_offsets,
    DPR_ROWS = DPR_LAYOUTS * DPE_VISITS,
    DPR_UNBROKEN_LAYOUT = 1, DPR_SPLIT_LAYOUT = 2, DPR_WHOLE_LAYOUT = 3,
    DPR_EARLY_HOLD = 84, DPR_LATE_HOLD = 82,
};
static const uint8_t dpr_passing_hold[2][DPR_LAYOUTS][2] DPR_DATA = {
    {{87, 95}, {86, 95}, {99, 108}, {93, 103}},
    {{77, 86}, {77, 86}, {90, 100}, {84, 94}},
};

struct dpr_row {
    struct dph_row cut;
    struct dpt_anchor anchor;
};
struct dpr_report {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, clock_origin;
    uint32_t target, victim, sink, origin, code, loop, post, observer;
    uint32_t initial_vi[VI_REGS], scan[DPR_LAYOUTS];
    struct dvt_edge survey[DPR_LAYOUTS][MODES][6];
    struct dpr_row rows[DPR_ROWS];
};
_Static_assert(DPX_REPORT_OFFSET + sizeof(struct dpr_report) <= ACCU_probe_packet_BYTES &&
               offsetof(struct dpr_report, rows) == 712 && sizeof(struct dpr_row) == 392,
               "DPR1 extends each DPE1 row with the fresh compare witnesses");
_Static_assert(DPR_BASE + DPR_SCAN_BYTES + DPR_WHOLE <= ACCU_EXPANSION_FIXTURE_END &&
               (DPR_BASE >> 20) == ((DPR_BASE + DPR_SCAN_BYTES + DPR_WHOLE - 1) >> 20),
               "All VI origins and their full surfaces fit in the same initialized bank interval");
_Static_assert((77 * DPR_STRIDE + DPR_NO_TURN + 2 * DPR_STRIDE) % 2048 == 2016 &&
               (77 * DPR_STRIDE + DPR_SPLIT + 2 * DPR_STRIDE) % 2048 == 2024 &&
               (77 * DPR_STRIDE + DPR_WHOLE + 2 * DPR_STRIDE) % 2048 == 0 &&
               (78 * DPR_STRIDE) / 2048 == (78 * DPR_STRIDE + DPR_WHOLE + 24) / 2048,
               "Line 194 tap geometries retain the final page of line 192");

static unsigned dpr_index(unsigned order, unsigned layout, unsigned passing, unsigned cell)
{
    if (order) {
        layout = DPR_LAYOUTS - 1 - layout;
        cell = DPE_CELLS - 1 - cell;
    }
    return ((order * DPR_LAYOUTS + layout) * MODES + (passing ^ order)) * DPE_CELLS + cell;
}

static DPR_CODE void dpr_collect(struct dpr_report *p, uint32_t *code)
{
    for (unsigned order = 0; order < VISITS; ++order)
        for (unsigned group = 0; group < DPR_LAYOUTS; ++group) {
            const unsigned layout = order ? DPR_LAYOUTS - 1 - group : group;
            for (unsigned mode = 0; mode < MODES; ++mode) {
                const unsigned passing = mode ^ order;
                const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
                /* Change the origin in blanking before the same fetch reset
                   and line-zero entry used by the parent DPE1 scope. */
                if (!wait_line(514)) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                vi[1] = p->scan[layout];
                fence();
                if (!dsv_vertical_window(vertical) ||
                    (!order && !dvt_survey(p->survey[layout][passing], DWS_ANCHOR_LINE, 6))) {
                    p->flags |= BAD_VIDEO;
                    return;
                }
                for (unsigned visit = 0; visit < DPE_CELLS; ++visit) {
                    const unsigned cell = order ? DPE_CELLS - 1 - visit : visit;
                    const unsigned cut = cell % DPE_CUTS;
                    const unsigned prefix = cut == 0 ? 1 : cut == 1 ? DPE_QUIET : DPE_FIRST_EDGE + cut - 2;
                    struct dpr_row *const observation = &p->rows[p->complete++];
                    *observation = (struct dpr_row){
                        .cut.sample.train = {.order = order, .run.store = {.visible = passing, .dense = 1}},
                        .cut.sample.tap = {.prefix = prefix, .age = cell < DPE_CUTS ? DPH_AGE : DPE_LATE_AGE},
                    };
                    struct dph_row *const row = &observation->cut;
                    dpt_measure(&row->sample.train, code, p->scan[layout], vertical, p->clock_origin,
                                &row->sample.tap, &row->cut, &observation->anchor, NULL, NULL);
                    p->flags |= row->sample.train.run.store.flags;
                    if (p->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                        return;
                }
            }
        }
}

static DPR_CODE bool dpr_witness(const struct dpr_row *row, const struct dvt_edge survey[6])
{
    const struct dpt_anchor *const a = &row->anchor;
    const struct dpt_row *const train = &row->cut.sample.train;
    const struct dws_sample *const timing = &train->run.store.sample;
    const uint32_t *const next = train->bank.next_beam;
    if (!(a->pending & DPR_IP2) || (a->clear_cause & DPR_IP2) || !(a->after & DPR_IP2) ||
        (a->prior_beam & 0x3fe) != DWS_ANCHOR_LINE - 2 || a->ack - a->prior_count > 128 ||
        a->clear_lo - a->ack > 128 || a->clear_hi - a->clear_lo > 8 ||
        timing->edge_lo - a->clear_hi - 2400 > 900 || next[2] <= DWS_ANCHOR_LINE)
        return false;

    /* Infer public line 192 from the observed public edge after the
       cut and the independent six-edge survey. Allow read aperture and
       compare-to-CURRENT skew. A prior-line trigger is ~one line early. */
    const unsigned lines = (next[2] - DWS_ANCHOR_LINE) / 2;
    const unsigned fast = (survey[5].lo - survey[0].hi) / 5 - 2;
    const unsigned slow = (survey[5].hi - survey[0].lo + 4) / 5 + 2;
    const int32_t lo = next[0] - timing->edge_hi - lines * slow;
    const int32_t hi = next[1] - timing->edge_lo - lines * fast;
    return lo <= 32 && hi >= -32;
}

static int32_t dpr_store_return(const struct dph_row *row)
{
    return row->sample.tap.close - row->sample.tap.open;
}

static DPR_CODE void dpr_score_cut(const struct dph_row *row, unsigned layout)
{
    const struct dws_row *const store = &row->sample.train.run.store;
    const struct dpx_observation *const tap = &row->sample.tap;
    const bool passing = store->visible;
    const bool late = tap->age == DPE_LATE_AGE;
    const uint32_t prefix = tap->open - store->sample.open;
    const int32_t allocation = dpr_store_return(row);
    accu_timing_in_range(store->sample.close - tap->close, 3, 8);
    if (tap->prefix == 1) {
        accu_timing_in_range(prefix, 0, 0);
        if (!passing)
            accu_timing_in_range(allocation, 18, 21);
        else if (late)
            accu_timing_in_range(allocation, 21, 25);
        else
            accu_timing_in_range(allocation, layout ? 22 : 29, layout ? 33 : 36);
        return;
    }
    if (tap->prefix == DPE_QUIET) {
        accu_timing_in_range(prefix, passing ? 2207 : 2205, passing && !late ? 2227 : 2215);
        accu_timing_in_range(allocation, 29, 36);
        return;
    }
    if (tap->prefix == DPE_FIRST_EDGE) {
        accu_timing_in_range(prefix, 2807, passing && !late ? 2831 : 2818);
        accu_timing_in_range(allocation, 26, 32);
        return;
    }

    /* Delaying the opening by 96 Count moves the next line earlier
       in the train and brings both holds onto 82. At +42 the passing
       window holds 84, and the empty window holds 85. */
    const unsigned passing_cut = late ? DPR_LATE_HOLD : DPR_EARLY_HOLD;
    const unsigned empty_cut = late ? DPR_LATE_HOLD : DPR_EARLY_HOLD + 1;
    if (passing && tap->prefix == passing_cut) {
        const uint8_t *const band = dpr_passing_hold[late][layout];
        accu_timing_in_range(prefix, late ? 2842 : 2915, late ? 2850 : 2932);
        accu_timing_in_range(allocation, band[0], band[1]);
    } else if (!passing && tap->prefix == empty_cut) {
        accu_timing_in_range(prefix, late ? 2838 : 2944, late ? 2846 : 2952);
        accu_timing_in_range(allocation, 57, 69);
    } else {
        accu_timing_in_range(allocation, 29, 36);
    }
}

static DPR_CODE void dpr_score(struct dpr_report *p)
{
    for (unsigned order = 0; order < VISITS; ++order)
        for (unsigned layout = 0; layout < DPR_LAYOUTS; ++layout)
            for (unsigned cell = 0; cell < DPE_CELLS; ++cell) {
                const struct dpr_row *const empty_row = &p->rows[dpr_index(order, layout, 0, cell)];
                const struct dpr_row *const pass_row = &p->rows[dpr_index(order, layout, 1, cell)];
                const struct dph_row *const a = &empty_row->cut;
                const struct dph_row *const b = &pass_row->cut;
                const struct dws_sample *const empty = &a->sample.train.run.store.sample;
                const struct dws_sample *const pass = &b->sample.train.run.store.sample;
                if (!dpr_witness(empty_row, p->survey[layout][0]) ||
                    !dpr_witness(pass_row, p->survey[layout][1]) ||
                    empty->open - empty->edge_hi > pass->open - pass->edge_lo ||
                    pass->open - pass->edge_hi > empty->open - empty->edge_lo) {
                    p->flags |= DWS_PHASE_ERROR;
                    continue;
                }
                if (empty->prime != wvs_seed(0, 1) || pass->prime != wvs_seed(0, 1))
                    p->flags |= BAD_DATA;
                dpr_score_cut(a, layout);
                dpr_score_cut(b, layout);
            }

    /* At the long passing-V slot, turning the page inserts wait over
       the translated unbroken control. Splitting the tap adds wait
       beyond the turn between taps. Empty-V returns are checked above. */
    const unsigned cells[] = {
        2 + DPR_EARLY_HOLD - DPE_FIRST_EDGE,
        DPE_CUTS + 2 + DPR_LATE_HOLD - DPE_FIRST_EDGE,
    };
    for (unsigned order = 0; order < VISITS; ++order)
        for (unsigned age = 0; age < sizeof cells / sizeof *cells; ++age) {
            const unsigned cell = cells[age];
            const int32_t unbroken = dpr_store_return(&p->rows[dpr_index(order, DPR_UNBROKEN_LAYOUT, 1, cell)].cut);
            const int32_t whole = dpr_store_return(&p->rows[dpr_index(order, DPR_WHOLE_LAYOUT, 1, cell)].cut);
            const int32_t split = dpr_store_return(&p->rows[dpr_index(order, DPR_SPLIT_LAYOUT, 1, cell)].cut);
            accu_timing_in_range(whole - unbroken, 3, 13);
            accu_timing_in_range(split - whole, 2, 11);
        }
}

static DPR_CODE void dpr_test(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080;
    fence();

    struct dpr_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet) + DPX_REPORT_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    volatile uint32_t *const extension = UncachedAddr(screen + DPR_SCAN_BYTES / 4);
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct dpr_report, rows));
    p->magic = DPR_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct dpr_row);
    p->expected = DPR_ROWS;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->sink = DSV_SINK_PHYS;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->loop = p->code + 4 * (dpt_hold_loop - dpt_hold_image);
    p->post = p->code + 4 * (dpt_hold_image_post - dpt_hold_image);
    p->observer = p->code + 4 * (dpt_hold_taps - dpt_hold_image);
    for (unsigned i = 0; i < DPR_LAYOUTS; ++i)
        p->scan[i] = p->origin + dpr_offsets[i];
    const uint32_t scan_hash = dws_fill_scanout(screen);
    data_cache_hit_writeback_invalidate(screen + DPR_SCAN_BYTES / 4, DPR_WHOLE);
    for (unsigned i = 0; i < DPR_WHOLE / 4; ++i)
        extension[i] = DPR_TAIL_WORD;
    fence();
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin)) {
        p->clock_origin = origin;
        dpr_collect(p, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    for (unsigned i = 0; i < DPR_WHOLE / 4; ++i)
        if (extension[i] != DPR_TAIL_WORD)
            p->flags |= BAD_DATA;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpr_score(p);
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, p, offsetof(struct dpr_report, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}

#undef DPR_CODE
#undef DPR_DATA
