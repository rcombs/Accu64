#define DTR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.131.triple_replacement")))
#define DTR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.131.triple_replacement")))

enum {
    DTR_MAGIC = 0x44545231, /* DTR1 */
    DTR_VISITS = 2, DTR_PHASES = 3,
    DTR_EARLY = 256, DTR_LATE = 512, DTR_APERTURE = 2000, DTR_BEAM_APERTURE = 16000,
};

static const struct dti_case dtr_cases[] DTR_DATA = {
    {0, 0, 0, 0}, {0, 0, 0, DTI_GAP_LW_SW}, {0, 0, 0, DTI_GAP_FP},
    {1, 0, 0, 0}, {1, 0, 0, DTI_GAP_LW_SW}, {1, 0, 0, DTI_GAP_FP},
    {4, 0, 0, 0}, {4, 0, 0, DTI_GAP_LW_SW}, {4, 0, 0, DTI_GAP_FP},
    {7, 0, 0, 0}, {7, 0, 0, DTI_GAP_LW_SW}, {7, 0, 0, DTI_GAP_FP},
    {7, 0, 1, 0}, {7, 0, 1, DTI_GAP_LW_SW}, {7, 0, 1, DTI_GAP_FP},
    {7, 0, 7, 0}, {7, 0, 7, DTI_GAP_LW_SW}, {7, 0, 7, DTI_GAP_FP},
};
enum { DTR_CASES = sizeof dtr_cases / sizeof *dtr_cases,
       DTR_ROWS = DTR_VISITS * DTR_PHASES * DTR_CASES };

struct dtr_bus {
    uint32_t origin, phase, lead, edge[2], ri[2], prime, open[2], close[2];
};
struct dtr_live {
    struct dct_clock clock;
    struct dtr_bus bus;
};
struct dtr_row {
    struct dti_row dti;
    struct dtr_bus bus;
    uint32_t cycles;
};
struct dtr_report {
    uint32_t magic, version, complete, flags, stride, cases;
    uint32_t demand, alias, scan, spill, live, code, loop, middle, last, consumer;
    uint32_t records, record_stride, line, scan_hash;
    struct dtr_row row[DTR_ROWS];
};

_Static_assert(offsetof(struct dtr_live, bus) == DTR_ORIGIN &&
               offsetof(struct dtr_live, bus.edge) == DTR_RI_EDGE &&
               offsetof(struct dtr_live, bus.open) == DTR_OPEN &&
               sizeof(struct dtr_live) == DTR_CLOCK_BYTES &&
               DTR_CLOCK_BYTES <= ACCU_cache_triples_live_BYTES &&
               (ACCU_triple_replacement_code_OFFSET - ACCU_fill_end_code_OFFSET) % 0x4000 == 0 &&
               ACCU_probe_packet_OFFSET + sizeof(struct dtr_report) <= ACCU_cache_triples_live_OFFSET &&
               (DCT_TARGET_OFFSET - 4) / 2048 ==
               (DCT_TARGET_OFFSET + DTR_RECORDS * DCT_STRIDE - 1) / 2048,
               "Replacement report, fixed I-cache indices, and one demand page");

extern const uint32_t dtr_image[], dtr_loop[], dtr_middle[], dtr_last[];

static DTR_CODE bool dtr_phase(const struct dtr_row *row, uint32_t *cycles)
{
    const struct dtr_bus *const b = &row->bus;
    const uint32_t *const c = row->dti.clock;
    const uint32_t open = c[DCT_OPEN / 4], issue = c[DCT_OPEN / 4 + 1];
    const uint32_t ordered = c[DCT_OPEN / 4 + 2];
    const uint32_t stamp[] = {b->open[0], b->open[1], open, issue, b->close[0], b->close[1]};
    if (!accu_count_phase_cycles(stamp, cycles))
        return false;
    const unsigned phase = (2 * ((open - b->origin) % 3) + b->open[1] - b->open[0] - 1) % 6;
    const unsigned beam = c[DCT_AFTER / 4 + 1] & 0x3fe;
    /* The rising BANK edge may arrive several lines after the VI edge.
       With V empty, scanout has no active lines throughout that wait.
       The ordered endpoint has its own bound before the next refresh. */
    return phase == b->phase && b->prime == DCT_GUARD &&
           (c[0] & 0x3fe) == DCT_BEAM - 2 && (c[1] & 0x3fe) == DCT_BEAM &&
           c[3] - c[2] <= 128 && beam >= DCT_BEAM && beam <= DCT_BEAM + 16 &&
           c[DCT_AFTER / 4 + 2] - c[DCT_AFTER / 4] <= 128 &&
           b->edge[1] - b->edge[0] <= 128 && b->edge[0] - c[2] <= DTR_BEAM_APERTURE &&
           (b->ri[0] & 0x3ffffu) == (row->dti.ri_before & 0x2ffffu) + 0x10000u &&
           b->ri[0] == b->ri[1] &&
           open - b->edge[1] >= b->lead && open - b->edge[1] <= b->lead + 40 &&
           ordered - issue <= 128 && ordered - b->edge[0] <= DTR_APERTURE;
}

static DTR_CODE void dtr_measure(struct dtr_row *row, const struct dtr_report *report,
                                 uint32_t *code, unsigned origin, unsigned phase, unsigned lead)
{
    uint32_t *const target = (void *)(uintptr_t)(report->demand | 0x80000000u);
    uint32_t *const alias = (void *)(uintptr_t)(report->alias | 0x80000000u);
    struct dtr_live *const live = (void *)ACCU_SCRATCH(cache_triples_live);
    struct dti_row *const r = &row->dti;
    struct mix_state state;
    uint32_t image[ACCU_triple_replacement_code_BYTES / 4];
    memcpy(image, dtr_image, sizeof image);
    dti_patch(image, r->gaps);
    accu_install_code(code, image, sizeof image);
    memset(live, 0, sizeof *live);
    live->bus.origin = origin;
    live->bus.phase = phase;
    live->bus.lead = lead;
    dct_seed(target, alias);
    if (!dct_devices(&state, report->scan, false)) {
        r->flags = DCT_BAD_SETUP;
        return;
    }
    r->mi_before = state.mi;
    r->ri_before = state.ri;
    typedef unsigned (*worker)(uint32_t *, unsigned, unsigned, struct dct_clock *);
    const unsigned failure = ((worker)code)(target, r->alias | r->dirty << 4, 0, &live->clock);
    row->bus = live->bus;
    memcpy(r->clock, &live->clock, sizeof r->clock);
    if (failure || !dtr_phase(row, &row->cycles))
        r->flags |= DCT_BAD_PHASE;
    if (!dct_devices(&state, report->scan, false) || (r->ri_before ^ state.ri) & ~0x10000u)
        r->flags |= DCT_BAD_SETUP;
    r->mi_after = state.mi;
    r->ri_after = state.ri;
    for (unsigned i = 0; i < DTI_TAP_TAGS; ++i) {
        const unsigned tap = i < DCT_ACTIVE_LINES ? i : DTR_RECORDS * DCT_ACTIVE_LINES - DTI_TAP_TAGS + i;
        r->tag_before[i] = live->clock.pre_tags[tap];
        r->tag_after[i] = live->clock.post_tags[tap];
    }
    if (!failure)
        dti_payload_layout(r, target, alias, &live->clock, false, DTR_RECORDS, DTR_RECORDS, false, r->alias);
}

static DTR_CODE void dtr_grade(struct accu_result *result, const struct dtr_report *report)
{
    /* Eight 19-instruction records and a four-clock opening runway.
       The warm adjacent schedule has two dependent COP1 slots per
       record. For external service, the manual leaves memory time
       variable and admits a one-PCycle SClock alignment difference.
       Calibrate each realized opening separately (VR4300 UM §7.5.6,
       §11.3.2/Table 11-1). Columns are DPC-relative phases 0, 2 and 4. */
    static const uint16_t nominal[DTR_CASES][DTR_PHASES] DTR_DATA = {
        {172, 172, 172}, {172, 172, 172}, {164, 164, 164},       /* resident */
        {461, 460, 460}, {460, 458, 459}, {460, 458, 459},       /* first clean */
        {436, 437, 436}, {436, 437, 436}, {436, 434, 435},       /* last clean */
        {1012, 1010, 1011}, {988, 989, 987}, {989, 987, 988},   /* all clean */
        {1204, 1205, 1203}, {1204, 1205, 1203}, {1204, 1202, 1203}, /* first dirty */
        {1664, 1664, 1663}, {1664, 1664, 1663}, {1664, 1664, 1663}, /* all dirty */
    };
    for (unsigned start = 0; start < report->complete; start += DTR_CASES) {
        const struct dtr_row *const group = &report->row[start];
        const unsigned phase = group->bus.phase / 2;
        const bool reverse = group->dti.visit != 0;
        for (unsigned profile = 0; profile < DTR_CASES; ++profile) {
            const struct dtr_row *const row = group + (reverse ? DTR_CASES - 1 - profile : profile);
            const int32_t clocks = nominal[profile][phase];
            accu_timing_check(result, row->cycles, clocks, clocks);
            if (profile < 3)
                continue;
            /* Hold the spacing fixed when isolating replacement and
               take dirty increments against the matching clean triple. */
            const unsigned control = (row->dti.dirty ? 9 : 0) + profile % 3;
            const struct dtr_row *const other = group + (reverse ? DTR_CASES - 1 - control : control);
            const int32_t delta = clocks - nominal[control][phase];
            accu_timing_check(result, (int32_t)row->cycles - (int32_t)other->cycles, delta, delta);
        }
    }
}

static DTR_CODE void triple_replacement(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct dtr_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const code = (void *)ACCU_SCRATCH(triple_replacement_code);
    uint32_t *const scan = (void *)ACCU_SCRATCH(timed_scanout);
    memset(report, 0, sizeof *report);
    report->magic = DTR_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct dtr_row);
    report->cases = DTR_CASES;
    report->demand = PhysicalAddr(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET);
    report->alias = report->demand + DCT_ALIAS;
    report->scan = PhysicalAddr(scan);
    report->spill = DCT_SPILL;
    report->live = (uintptr_t)&dct_live;
    report->code = (uintptr_t)code;
    report->loop = (uintptr_t)(code + (dtr_loop - dtr_image));
    report->middle = (uintptr_t)(code + (dtr_middle - dtr_image));
    report->last = (uintptr_t)(code + (dtr_last - dtr_image));
    report->consumer = report->last + 4;
    report->records = DTR_RECORDS;
    report->record_stride = DCT_STRIDE;
    report->line = DCT_BEAM;
    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    uint32_t origin = 0;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        report->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < MIX_SCAN_BYTES / 4; ++i)
        scan[i] = i / 1280 & 1 ? 0x52495249 : 0x29492949;
    data_cache_hit_writeback_invalidate(scan, MIX_SCAN_BYTES);
    report->scan_hash = dct_scan_hash(scan);
    if (!dct_video(false, report->scan)) {
        report->flags = DCT_BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < DTR_VISITS; ++visit) {
        for (unsigned p = 0; p < DTR_PHASES; ++p) {
            const unsigned phase = 2 * (visit ? DTR_PHASES - 1 - p : p);
            for (unsigned i = 0; i < DTR_CASES; ++i) {
                const unsigned profile = visit ? DTR_CASES - 1 - i : i;
                const struct dti_case *const arm = &dtr_cases[profile];
                struct dtr_row *const row = &report->row[report->complete++];
                row->dti.visit = visit;
                row->dti.profile = profile;
                row->dti.gaps = arm->gaps;
                row->dti.alias = arm->alias;
                row->dti.dirty = arm->dirty;
                dtr_measure(row, report, code, origin, phase, visit ? DTR_LATE : DTR_EARLY);
                report->flags |= row->dti.flags;
            }
        }
    }
    if (dct_scan_hash(scan) != report->scan_hash)
        report->flags |= DCT_BAD_DATA;

done:
    const size_t bytes = offsetof(struct dtr_report, row) + report->complete * sizeof(struct dtr_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags)
        dtr_grade(result, report);
}

#undef DTR_CODE
#undef DTR_DATA
