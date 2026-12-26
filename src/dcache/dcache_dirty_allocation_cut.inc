#define DPB_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.117.dirty_allocation_cut")))
#define DPB_DATA __attribute__((section(".rodata.accu64.after_scopes.final.117.dirty_allocation_cut")))

enum { DPB_MAGIC = 0x44504231, DPB_ARMS = 6, DPB_QUIET_TAP = 63, DPB_EDGE_TAP = 79 };

enum {
    DPB_OBSERVE, DPB_QUIET_DIRTY, DPB_QUIET_CLEAN, DPB_EARLY,
    DPB_APPROACH, DPB_NEXT_HOLD, DPB_CLEAN_NEXT, DPB_FIRST_HOLD, DPB_PASSING,
};

static const struct {
    uint8_t tap, age, passing, fresh, clean, grade;
} dpb_sites[] DPB_DATA = {
    {DPB_QUIET_TAP, 49, 0, 1, 0, DPB_QUIET_DIRTY},
    {DPB_QUIET_TAP, 49, 0, 1, 1, DPB_QUIET_CLEAN},
    {DPB_EDGE_TAP, 46, 0, 0, 0, DPB_OBSERVE},
    {DPB_EDGE_TAP, 49, 0, 0, 0, DPB_OBSERVE},
    {DPB_EDGE_TAP, 52, 0, 0, 0, DPB_OBSERVE},
    {DPB_EDGE_TAP, 76, 0, 0, 0, DPB_OBSERVE},
    {DPB_EDGE_TAP, 49, 0, 1, 0, DPB_EARLY},
    {DPB_EDGE_TAP, 148, 0, 1, 0, DPB_APPROACH},
    {DPB_EDGE_TAP, 172, 0, 1, 0, DPB_NEXT_HOLD},
    {DPB_EDGE_TAP, 172, 0, 1, 1, DPB_CLEAN_NEXT},
    {DPB_EDGE_TAP, 214, 0, 1, 0, DPB_FIRST_HOLD},
    {DPB_EDGE_TAP, 49, 1, 0, 0, DPB_PASSING},
};
enum {
    DPB_SITES = sizeof dpb_sites / sizeof *dpb_sites,
    DPB_LEGACY_VISITS = 8,
    DPB_CELLS = DPB_SITES * DPB_ARMS + DPB_LEGACY_VISITS,
    DPB_VISITS = 2 * DPB_CELLS,
};

struct dpb_row {
    struct dpr_row observed;
    struct dpb_plan plan;
    uint32_t site, clocks;
    int32_t next_lo, next_hi;
    uint32_t donor[4];
};
struct dpb_report {
    uint32_t magic, version, stride, complete, expected, flags, elapsed, clock_origin;
    uint32_t target, victim, sink, origin, code, loop, terminal, window;
    uint32_t initial_vi[VI_REGS];
    struct dvt_edge survey[2][6];
    struct dpb_row rows[DPB_VISITS];
};
_Static_assert(DPX_REPORT_OFFSET + sizeof(struct dpb_report) <= ACCU_probe_packet_BYTES &&
               sizeof(struct dpb_row) == 444 && offsetof(struct dpb_report, rows) == 264,
               "DPB1 packet and installed code use separate scratch slots");
_Static_assert(2 * DPB_IMAGE_BYTES <= ACCU_cache_probe_arena_BYTES && (DPB_IMAGE_BYTES & 31) == 0,
               "The extended worker is warmed through its terminal and return");

static DPB_CODE void dpb_line(struct dpb_row *r, const struct dvt_edge survey[6])
{
    const struct dpt_row *const t = &r->observed.cut.sample.train;
    const struct dws_sample *const s = &t->run.store.sample;
    const uint32_t *const next = t->bank.next_beam;
    const int fast = (survey[5].lo - survey[0].hi) / 5 - 2;
    const int slow = (survey[5].hi - survey[0].lo + 4) / 5 + 2;
    const int line = r->plan.fresh ? DWS_ANCHOR_LINE + 2 : DWS_ANCHOR_LINE;
    const int lines = ((int)next[2] - line) / 2;
    /* Project the post-cut CURRENT witness to the first public line
       that can collide in this launch. The legacy gate can start on
       old pending Cause at 190. The fresh gate waits for 192. */
    r->next_lo = (int32_t)(next[0] - s->open) - lines * slow;
    r->next_hi = (int32_t)(next[1] - s->open) - lines * fast;
}

static DPB_CODE void dpb_collect(struct dpb_report *p, uint32_t *code)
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
            for (unsigned i = 0; i < DPB_CELLS; ++i) {
                const unsigned cell = order ? DPB_CELLS - 1 - i : i;
                const unsigned site = cell / DPB_ARMS;
                const bool legacy = site >= DPB_SITES;
                const unsigned control = cell - DPB_SITES * DPB_ARMS;
                if ((legacy ? control / 4 : dpb_sites[site].passing) != passing)
                    continue;
                const unsigned arm = cell % DPB_ARMS;
                struct dpb_row *const r = &p->rows[p->complete++];
                struct dph_row *const row = &r->observed.cut;
                const unsigned tap = legacy ? DPB_EDGE_TAP + control % 2 : dpb_sites[site].tap;
                const unsigned age = legacy ? 49 : dpb_sites[site].age;
                const bool fresh = legacy ? (control & 2) != 0 : dpb_sites[site].fresh;
                *r = (struct dpb_row){
                    .observed.cut.sample = {
                        .train = {.order = order, .run.store = {.visible = passing, .dense = 1}},
                        .tap = {.prefix = tap, .age = age},
                    },
                    .plan = {
                        .tap = tap,
                        .endpoint = legacy ? DPB_LEGACY : arm < 2 ? arm : DPB_GAP + (arm - 2) / 2,
                        .gap = !legacy && arm >= 2 && (arm & 1) ? DPB_GAP_CLOCKS : 0,
                        .clean = !legacy && dpb_sites[site].clean,
                        .fresh = fresh,
                    },
                    .site = site,
                };
                dpt_measure(&row->sample.train, code, p->origin, vertical, p->clock_origin,
                            &row->sample.tap, NULL, fresh ? &r->observed.anchor : NULL,
                            legacy && !fresh ? NULL : &r->plan, r->donor);
                const struct dws_row *const run = &row->sample.train.run.store;
                p->flags |= run->flags;
                if (run->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                    return;
                dpb_line(r, p->survey[passing]);
                if (fresh && !dpr_witness(&r->observed, p->survey[passing]))
                    p->flags |= DWS_PHASE_ERROR;
                if (!legacy) {
                    const struct dws_sample *const s = &run->sample;
                    const unsigned halfa = row->sample.train.run.tail.pre_stamp[1] -
                                           row->sample.train.run.tail.pre_stamp[0] - 1;
                    const unsigned halfb = row->sample.tap.open - s->close - 1;
                    if (halfa > 1 || halfb > 1 || row->sample.tap.close - s->close != 3 ||
                        r->next_hi < r->next_lo)
                        p->flags |= DWS_PHASE_ERROR;
                    r->clocks = 2 * (s->close - s->open) + halfb - halfa;
                }
            }
        }
}

/* Each vector has one hold placement. Zero entries leave a cut
 * observational where the public beam bracket spans the crossing.
 * Values are CPU clocks from the same opening, with one Count half
 * resolved by the first two taps (VR4300 UM §6.3.3). */
static const uint16_t dpb_centers[][DPB_ARMS] DPB_DATA = {
    [DPB_OBSERVE]     = {5544,    0,    0,    0,    0,    0},
    [DPB_QUIET_DIRTY] = {4416, 4480, 4487, 4511, 4551, 4561},
    [DPB_QUIET_CLEAN] = {4416, 4480, 4487, 4511, 4527, 4551},
    [DPB_EARLY]       = {5544, 5608, 5615, 5639, 5679, 5689},
    [DPB_APPROACH]    = {5544, 5608, 5615, 5639, 5679,    0},
    [DPB_NEXT_HOLD]   = {5544, 5608, 5615, 5639, 5739, 5740},
    [DPB_CLEAN_NEXT]   = {5544, 5608, 5615, 5639, 5711, 5715},
    [DPB_FIRST_HOLD]  = {5544, 5669, 5677, 5700, 5739, 5750},
    [DPB_PASSING]     = {5553,    0,    0,    0,    0,    0},
};

static DPB_CODE bool dpb_match(const struct dpb_row *a, const struct dpb_row *b)
{
    const struct dws_sample *const s = &a->observed.cut.sample.train.run.store.sample;
    const struct dws_sample *const t = &b->observed.cut.sample.train.run.store.sample;
    /* Both visits individually checked DPC phase 4 and Count half.
       The Cause and reconstructed line apertures must also overlap. */
    return s->open - s->edge_hi <= t->open - t->edge_lo &&
           t->open - t->edge_hi <= s->open - s->edge_lo &&
           a->next_lo <= b->next_hi && b->next_lo <= a->next_hi;
}

static DPB_CODE void dpb_delta(const struct dpb_row *a, const struct dpb_row *b, int lo, int hi)
{
    if (dpb_match(a, b))
        accu_timing_in_range((int)b->clocks - (int)a->clocks, lo, hi);
}

static DPB_CODE void dpb_score(const struct dpb_report *p)
{
    const struct dpb_row *arms[2][DPB_SITES][DPB_ARMS];
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct dpb_row *const r = &p->rows[i];
        const struct dpx_observation *const tap = &r->observed.cut.sample.tap;
        const struct dws_row *const store = &r->observed.cut.sample.train.run.store;
        if (r->plan.endpoint == DPB_LEGACY) {
            const bool early_cause = !r->plan.fresh && r->next_lo > 2000;
            const bool hold = early_cause && tap->prefix == DPB_EDGE_TAP + !store->visible;
            /* Preserve /2's original landmarks under its old-pending
               launch. The fresh witness moves both age-49 offers early. */
            const unsigned duration = tap->close - tap->open;
            accu_timing_in_range(duration, hold ? store->visible ? 76 : 55 : 26,
                                 hold ? store->visible ? 103 : 72 : 37);
            continue;
        }
        const unsigned arm = r->plan.endpoint < DPB_GAP ? r->plan.endpoint :
                             2 + 2 * (r->plan.endpoint - DPB_GAP) + !!r->plan.gap;
        arms[r->observed.cut.sample.train.order][r->site][arm] = r;
        const unsigned grade = dpb_sites[r->site].grade;
        const int center = dpb_centers[grade][arm];
        const int error = grade == DPB_FIRST_HOLD ? 6 :
                          (grade == DPB_NEXT_HOLD || grade == DPB_CLEAN_NEXT) && arm >= 4 ? 8 :
                          grade == DPB_PASSING ? 6 : 2;
        if (center)
            accu_timing_in_range(r->clocks, center - error, center + error);
    }
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned site = 0; site < DPB_SITES; ++site) {
            const struct dpb_row *const *r = arms[order][site];
            switch (dpb_sites[site].grade) {
            case DPB_QUIET_DIRTY:
            case DPB_EARLY:
                dpb_delta(r[0], r[1], 62, 66);
                dpb_delta(r[2], r[3], 24, 24);
                dpb_delta(r[4], r[5], 8, 12);
                break;
            case DPB_QUIET_CLEAN:
                dpb_delta(r[0], r[1], 62, 66);
                dpb_delta(r[2], r[3], 24, 24);
                dpb_delta(r[4], r[5], 22, 26);
                break;
            case DPB_APPROACH:
                dpb_delta(r[2], r[3], 24, 24);
                break;
            case DPB_NEXT_HOLD:
                dpb_delta(r[0], r[1], 62, 66);
                dpb_delta(r[2], r[3], 24, 24);
                dpb_delta(r[2], r[4], 114, 134);
                dpb_delta(r[4], r[5], -9, 9);
                break;
            case DPB_CLEAN_NEXT:
                dpb_delta(r[0], r[1], 62, 66);
                dpb_delta(r[2], r[3], 24, 24);
                dpb_delta(r[2], r[4], 87, 108);
                break;
            case DPB_FIRST_HOLD:
                dpb_delta(r[0], r[1], 117, 132);
                dpb_delta(r[2], r[3], 18, 30);
                dpb_delta(r[2], r[4], 55, 72);
                break;
            default:
                break;
            }
        }
}

static DPB_CODE void dpb_test(struct accu_result *result)
{
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    sas_saved_mask = *sas_mi_mask;
    accu_on_cleanup(sas_restore);
    *sas_mi_mask = 0x555;
    *sas_mi_mask = 0x080;
    fence();

    struct dpb_report *const p = UncachedAddr(ACCU_SCRATCH(probe_packet) + DPX_REPORT_OFFSET);
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    uint32_t *const screen = &regions[0].words[SCREEN_OFFSET / 4];
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct dpb_report, rows));
    p->magic = DPB_MAGIC;
    p->version = 3;
    p->stride = sizeof(struct dpb_row);
    p->expected = DPB_VISITS;
    p->target = DPT_TARGET;
    p->victim = DPT_VICTIM;
    p->sink = DSV_SINK_PHYS;
    p->origin = PhysicalAddr(screen);
    p->code = (uintptr_t)code;
    p->loop = p->code + 4 * (dpx_loop - dpx_image);
    p->terminal = p->code + 4 * (dpx_terminal - dpx_image);
    p->window = p->code + 4 * (dpx_taps - dpx_image);
    const uint32_t scan_hash = dws_fill_scanout(screen);
    uint32_t origin;
    if (drain_empty_ai() && accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&origin) &&
        configure_vi_at(p->initial_vi, p->origin)) {
        p->clock_origin = origin;
        dpb_collect(p, code);
    } else {
        p->flags |= BAD_DEVICE;
    }
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (dws_scanout_hash(screen) != scan_hash)
        p->flags |= BAD_DATA;
    if (!p->flags)
        dpb_score(p);
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(DPT_ID, p, offsetof(struct dpb_report, rows) + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}

#undef DPB_CODE
#undef DPB_DATA
