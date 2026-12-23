enum {
    DPX_SCOPE = 2, DPX_MAGIC = 0x44505831, /* DPX1 */
    DPX_MIDDLE_AGE = 64, DPX_STEP = 3, DPX_RADIUS = 18,
    DPX_AGES = 1 + 2 * DPX_RADIUS / DPX_STEP,
    DPX_FIRST = DPX_EARLY_START, DPX_PREFIXES = 8, DPX_SECOND = 163, DPX_LATE_PREFIXES = 5,
    DPX_FIRST_CELLS = DPX_AGES * DPX_PREFIXES,
    DPX_LATE_CELLS = 2 * DPX_LATE_PREFIXES * 2,
    DPX_CELLS = DPX_FIRST_CELLS + DPX_LATE_CELLS,
    DPX_VISITS = 2 * 2 * DPX_CELLS, DPX_REPORT_OFFSET = 0x10000,
};

struct dpx_row {
    struct dpt_row train;
    struct dpx_observation tap;
};
struct dpx_report {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, clock_origin;
    uint32_t target, victim, sink, origin, code, loop, post, observer;
    uint32_t initial_vi[VI_REGS];
    struct dvt_edge survey[2][6];
    struct dpx_row row[DPX_VISITS];
};
_Static_assert(DPX_REPORT_OFFSET >= ACCU_cache_triples_live_OFFSET - ACCU_probe_packet_OFFSET +
                                    ACCU_cache_triples_live_BYTES &&
               DPX_REPORT_OFFSET + sizeof(struct dpx_report) <= ACCU_probe_packet_BYTES &&
               sizeof(struct dpx_row) == 320 && offsetof(struct dpx_report, row) == 264,
               "Crossing packet is separate from the DPT1 live scratch");
_Static_assert(DPX_FIRST >= DPX_EARLY_START && DPX_FIRST + DPX_PREFIXES <= DPX_EARLY_START + 8 &&
               DPX_SECOND >= DPX_LATE_START && DPX_SECOND + DPX_LATE_PREFIXES <= DPX_LATE_START + 8,
               "Each cut selects one tap in the warmed eight-allocation window");

static DSV_CODE void dpx_collect(struct dpx_report *p, uint32_t *code)
{
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned passing = mode ^ order;
            const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
            if (!dsv_vertical_window(vertical) ||
                (!order && !dvt_survey(p->survey[passing], DWS_ANCHOR_LINE, 6))) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned visit = 0; visit < DPX_CELLS; ++visit) {
                const unsigned i = order ? DPX_CELLS - 1 - visit : visit;
                struct dpx_row *const row = &p->row[p->complete++];
                *row = (struct dpx_row){
                    .train = {.order = order, .run.store = {.visible = passing, .dense = 1}},
                };
                if (i < DPX_FIRST_CELLS) {
                    row->tap.prefix = DPX_FIRST + i % DPX_PREFIXES;
                    row->tap.age = DPX_MIDDLE_AGE - DPX_RADIUS + DPX_STEP * (i / DPX_PREFIXES);
                } else {
                    const unsigned cell = i - DPX_FIRST_CELLS;
                    row->tap.prefix = DPX_SECOND + cell / 2 % DPX_LATE_PREFIXES;
                    row->tap.age = cell < DPX_LATE_PREFIXES * 2 ? DPX_MIDDLE_AGE - 12 : DPX_MIDDLE_AGE + 12;
                    row->train.arm = cell & DPT_POST;
                }
                dpt_measure(&row->train, code, p->origin, vertical, p->clock_origin, &row->tap);
                p->flags |= row->train.run.store.flags;
                if (row->train.run.store.flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                    return;
            }
        }
}

/* One selected Count aperture per complete train. The placement and
 * post/sham midpoint are fixed. Compare matching VI ages on the host;
 * the ROM grades the timed path's preconditions and functional result. */
static DSV_CODE void dpx_test(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080;
    fence();

    struct dpx_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet) + DPX_REPORT_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct dpx_report, row));
    p->magic = DPX_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dpx_row);
    p->expected = DPX_VISITS;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->sink = DSV_SINK_PHYS;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->loop = p->code + 4 * (dpx_loop - dpx_image);
    p->post = p->code + 4 * (dpx_image_post - dpx_image);
    p->observer = p->code + 4 * (dpx_taps - dpx_image);
    const uint32_t scan_hash = dws_fill_scanout(screen);
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin)) {
        p->clock_origin = origin;
        dpx_collect(p, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, p, offsetof(struct dpx_report, row) + p->complete * sizeof p->row[0]);
    accu_exact(result, p->flags, 0);
}
