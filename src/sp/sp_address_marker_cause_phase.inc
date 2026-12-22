enum { SMC_ID = 2496, SMC_MAGIC = 0x534d4331 }; /* SMC1 */
static const uint16_t smc_spacing[] = {0, 1, 4, RESPONSE_ADDRESS_GAP};
enum {
    SMC_PHASE_ROWS = 4 * ARRAY_COUNT(smc_spacing),
    SMC_PRIMARY_ROWS = SCG_PHASES * SMC_PHASE_ROWS,
    SMC_DEFAULT_ROWS = SMC_PRIMARY_ROWS + 2 * SMC_PHASE_ROWS,
    SMC_FULL_ROWS = 2 * SMC_PRIMARY_ROWS,
};

_Static_assert(offsetof(struct scg_work, positive_open) == SBP_PRIME_ADDR &&
               sizeof(struct scg_report) + SMC_FULL_ROWS * sizeof(struct scg_row) <=
                   ACCU_probe_packet_BYTES, "SMC1 shares SBP1 work and SCG1 stamps");

static unsigned smc_install(unsigned phase)
{
    uint32_t image[SBP_CPU_BYTES / 4];
    sbp_image(image, true, false);
    const unsigned delay = scg_patch(image, phase);
    accu_install_code(CODE, image, sizeof image);
    return delay;
}

static unsigned smc_visit(struct scg_row *r, const struct scg_report *p)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    struct sbe_row *const row = &r->sbe;
    const bool dry = row->arm & 1;
    const unsigned offer = sbe_rsp_offer - sbe_rsp;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    for (unsigned i = 0; i < ARRAY_COUNT(smc_spacing); ++i)
        imem[offer - 1 - smc_spacing[i]] = 0;
    imem[offer - 1 - smc_spacing[row->arm / 2]] = *sbe_rsp_early;
    imem[offer] = dry ? 0 : *sbe_rsp_offer;
    imem[slots] = r->slot == 0 ? *sbe_rsp_marker : 0;
    imem[slots + 1] = r->slot == 1 ? *sbe_rsp_marker : 0;
    sync_bus();

    /* SBP1's no-load path consumes the input slot before release. SCG1
       reuses that slot for the positive opening after its Cause read. */
    volatile struct scg_work *const work = UncachedAddr(CODE + SBP_WORK_OFFSET);
    *work = (struct scg_work){0};
    ((sbe_run *)CODE)(&work->trace, row->offset, row->bank * BANK, CODE);
    row->trace = work->trace;
    r->positive_open = work->positive_open;
    const struct sbe_trace *const t = &row->trace;
    unsigned errors = terminal_common(row, p->end_pc, SOURCE, dry, true) |
                      launch_checks(row, p->initial_ri);
    if (t->irq.hi - r->positive_open != 1 || r->positive_open - t->irq.lo != 4)
        errors |= SCG_BAD_GRID;
    /* VR4300 Count advances every two CPU clocks. Odd delay phases
       fix the Count residue. Even delays admit both release halves. */
    const unsigned residue = (t->irq.hi - t->release.lo - (r->phase + 1) / 2) & 3;
    if (residue > !(r->phase & 1) ||
            (int32_t)(t->irq.hi - t->release.lo) >= row->edge_lo)
        errors |= SCG_BAD_GRID;
    if (row->sample != RESPONSE_SHAM_VALUE)
        errors |= BAD_SHAM;
    return errors;
}

/* The address marker reports DMA progress and Cause reports what the CPU sees at
 * its interrupt input. Compare them at the same phase to establish their relative
 * timing. */
static void smc_compare(struct accu_result *result, const struct scg_row *left,
                        const struct scg_row *right)
{
    if (!right)
        return;
    const struct sbe_row *const a = &left->sbe, *const b = &right->sbe;
    const int32_t x = (int32_t)(a->trace.irq.hi - a->trace.release.lo);
    const int32_t y = (int32_t)(b->trace.irq.hi - b->trace.release.lo);
    const bool matched = ((x - y) & 3) == 0 && a->edge_lo <= b->edge_hi && b->edge_lo <= a->edge_hi;

    if (matched)
        accu_timing_check(result, x - y, -4, 4);
    else if (left->phase & 1)
        accu_exact(result, SCG_BAD_GRID, 0);
}

static void smc_score(struct accu_result *result, const struct scg_report *p)
{
    const struct scg_row *cells[2][SCG_PHASES][2 * ARRAY_COUNT(smc_spacing)][2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct scg_row *const r = &p->rows[i];
        const struct sbe_row *const s = &r->sbe;
        cells[r->slot][r->phase][s->arm][s->bank] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct scg_row *const r = &p->rows[i];

        const struct sbe_row *const s = &r->sbe;
        const struct sbe_trace *const t = &s->trace;
        const struct scg_window seen = {(int)(t->irq.lo - t->release.lo), (int)(t->irq.hi - t->release.lo)};
        const struct scg_window reference = r->slot ? (struct scg_window){219, 223} :
                                             s->arm < 2 ? (struct scg_window){219, 222} :
                                                          (struct scg_window){218, 221};
        scg_score_overlap(result, seen, reference);
        if (s->arm >= 2)
            smc_compare(result, r, cells[r->slot][r->phase][s->arm & 1][s->bank]);

        if (!(s->arm & 1))
            smc_compare(result, r, cells[r->slot][r->phase][s->arm + 1][s->bank]);
        if (r->slot)
            smc_compare(result, r, cells[0][r->phase][s->arm][s->bank]);
    }
}

static void sp_address_marker_cause_phase(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556;

    struct scg_report *const p = &SCG_REPORT;
    const unsigned profile = accu_test_argument();
    *p = (struct scg_report){
        .magic = SMC_MAGIC, .version = 1, .full = profile,
        .expected = profile ? SMC_FULL_ROWS : SMC_DEFAULT_ROWS,
        .stride = sizeof(struct scg_row), .period = SBE_REFRESH_PERIOD,
        .source = SOURCE, .destination = RESPONSE_DESTINATION,
        .dram_pc = 4 * (sbe_rsp_early - sbe_rsp),
        .offer_pc = 4 * (sbe_rsp_offer - sbe_rsp), .sample_pc = 4 * (sbe_rsp_slots - sbe_rsp),
        .end_pc = 4 * (sbe_rsp_end - sbe_rsp - 1), .code = (uintptr_t)CODE,
        .release_pc = (uintptr_t)CODE + 4 * (sbe_release_pc - sbe_cpu),
        .cause_pc = (uintptr_t)CODE + 4 * (sbe_cause_open - sbe_cpu) + 4,
    };

    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors = BAD_VIDEO;
        goto done;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    p->initial_ri = *ri;
    if (!(p->initial_ri & REFRESH_ENABLE)) {
        p->errors = BAD_SETUP;
        goto done;
    }
    install_rsp(p->offer_pc - 4);

    unsigned installed_phase = SCG_PHASES;
    unsigned delay = 0;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile == 2 ? p->expected - 1 - i : i;
        const unsigned lane = cell / SMC_PRIMARY_ROWS;
        const unsigned grid = cell / SMC_PHASE_ROWS % SCG_PHASES;
        const unsigned phase = lane && !profile ? 1 + 4 * grid : grid;
        const unsigned arm = cell % SMC_PHASE_ROWS / 2;
        if (phase != installed_phase) {
            delay = smc_install(phase);
            installed_phase = phase;
        }

        struct scg_row *const r = &p->rows[p->count++];
        *r = (struct scg_row){.phase = phase, .delay = delay, .slot = lane, .sbe = {
            .arm = arm, .bank = (cell ^ phase ^ arm ^ lane) & 1, .offset = FAR_BEFORE}};
        r->sbe.errors = smc_visit(r, p);
        p->errors |= r->sbe.errors;
        if (r->sbe.errors & (BAD_SETUP | BAD_STOP))
            break;
    }
done:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;

    if (!address_video_guard(device_state(), false) ||
            p->vi_before[7] != 3093 || p->vi_after[7] != p->vi_before[7] ||
            ((p->initial_ri ^ p->final_ri) & ~(uint32_t)BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        smc_score(result, p);

    accu_probe_capture(SMC_ID, p, sizeof(*p) + p->count * sizeof(struct scg_row));
}

static const struct accu_parameter_range smc_ranges[] = {{1, 2, 1, "All Cause phases and marker positions, forward or reverse"}};
static const struct accu_parameters smc_parameters = {.ranges = smc_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2496 = {.parameters = &smc_parameters};
