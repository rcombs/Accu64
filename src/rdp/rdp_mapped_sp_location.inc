/* #1507 location scope. Keep the original scheduler, scalar program and
 * prefix, including the qword immediately after the offered NOP range. */
#define LOCATION_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.mapped_sp_location")))
#define LOCATION_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.mapped_sp_location")))
enum {
    LOCATION_MAGIC = 0x4d534c31, /* MSL1 */
    LOCATION_END_PHASE = 16, LOCATION_OFFSET = 0x680, LOCATION_ROW = 0x800,
    LOCATION_LIST = (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_opaque_workspace_OFFSET + RDP_MAPPED_COMMANDS,
    LOCATION_ANCHOR = LOCATION_LIST + RDP_MAPPED_SOURCE - RDP_MAPPED_COMMANDS,
    LOCATION_LOCAL = LOCATION_LIST + LOCATION_OFFSET, LOCATION_NEAR = LOCATION_LOCAL + LOCATION_ROW,
    LOCATION_REMOTE = LOCATION_LOCAL + 0x200000,
};

static const uint32_t location_sources[] LOCATION_DATA = {
    LOCATION_ANCHOR, LOCATION_LOCAL, LOCATION_NEAR, LOCATION_REMOTE,
};

static const uint16_t location_cuts[] LOCATION_DATA = {
    8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 128, 192, 272,
};

enum {
    LOCATION_SOURCES = sizeof location_sources / sizeof *location_sources,
    LOCATION_CUTS = sizeof location_cuts / sizeof *location_cuts,
    LOCATION_ARMS = LOCATION_SOURCES * 2 * (LOCATION_CUTS * 3 - 1),
    LOCATION_ROWS = LOCATION_ARMS * VISITS,
};

struct location_report {
    struct report_header header;
    uint32_t source[LOCATION_SOURCES], rounds, length, local, end_phase;
    struct trial row[LOCATION_ROWS];
};

/* Keep the active row and its data-cache indices fixed across visits. */
#define LOCATION_WORK_OFFSET 0x20800
#define location_packet (*(struct location_report *)ACCU_SCRATCH(mapped_sp_packet))
#define location_work (*(struct trial *)(ACCU_SCRATCH(mapped_sp_packet) + LOCATION_WORK_OFFSET))
_Static_assert(sizeof location_packet <= LOCATION_WORK_OFFSET &&
               LOCATION_WORK_OFFSET + sizeof location_work <= ACCU_mapped_sp_packet_BYTES &&
               (LOCATION_WORK_OFFSET & 31) == 0 &&
               END_BYTES + 8 < LOCATION_OFFSET - 4 &&
               LOCATION_OFFSET + RDP_MAPPED_READ_BYTES + 4 <= LOCATION_ROW &&
               (LOCATION_LIST & (LOCATION_ROW - 1)) == 0 &&
               (LOCATION_LOCAL >> 20) == (LOCATION_NEAR >> 20) &&
               (LOCATION_ANCHOR >> 20) == (LOCATION_LOCAL >> 20) &&
               (LOCATION_LOCAL >> 20) != (LOCATION_REMOTE >> 20),
               "Mapped SP location packet and disjoint DMA ranges");

LOCATION_CODE static unsigned measure_location(struct trial *r, const struct report_header *p,
                                               volatile const uint32_t *commands, unsigned source)
{
    /* The eight-byte primer and visible starting registers always use the
     * original placement. Only the source input to the RSP program varies. */
    if (!stage(r, p->source, REPEATS) || ai[1] || (ai[3] & 0xc0000000u) ||
            ((*pi | *si) & 3) || (*mi_interrupt & (MI_SP | MI_DP)) ||
            (dpc[DPC_STATUS] & DPC_BUSY))
        return BAD_SETUP;
    dmem[RSP_STARTUP_INPUT / 4] = source;
    dpc[DPC_START] = p->start;
    dma_barrier();
    inflight = true;
    if (!beam_edge(r))
        return BAD_BEAM;

    const uint32_t launch = r->edge.count.hi + LAUNCH;
    events(r, launch, p->prefix_end);
    while ((int32_t)(TICKS_READ() - (launch + FOLLOWUP)) < 0) {}

    unsigned failed = 0;
    if (!finish_dp(r, p->final_end))
        failed |= BAD_DP;
    if (!finish_sp(r, source, REPEATS))
        failed |= BAD_SP;
    if ((r->after_beam.value & 0x3feu) != HALF_LINE || vi[9])
        failed |= BAD_BEAM;
    if (r->release.count.lo - launch > 96 ||
        r->first_end.count.lo - (launch + r->end_phase) > 96 ||
        r->tap.count.lo - (launch + r->tap_phase) > 128 ||
        r->append.count.lo - r->edge.count.lo >= 4096)
        failed |= BAD_CLOCK;
    /* The prefix may still be fetching when FullSync is offered. Its
     * observed cursor is independent of the terminal drain checks. */
    if (r->current_before_append < p->start || r->current_before_append > p->prefix_end ||
        (r->current_before_append & 7) ||
        (r->observer == CURRENT && (r->tap.value < p->start || r->tap.value > p->prefix_end ||
                                    (r->tap.value & 7))))
        failed |= BAD_PREFIX;
    if (r->observer == DRAM && r->tap.value != r->sp_pre[1] &&
        (r->mode == PARKED || r->tap.value < source || r->tap.value > source + RDP_MAPPED_READ_BYTES ||
         (r->tap.value & 7)))
        failed |= BAD_SP;
    if (r->observer == STATUS && r->mode == PARKED &&
        (r->tap.value & SP_LOW) != SP_STATUS_HALTED)
        failed |= BAD_SP;
    return failed | check_payload(r, commands, (void *)(uintptr_t)(0xa0000000u | source), r->mode != PARKED);
}

LOCATION_CODE static void test_location(struct accu_result *result)
{
    uint32_t *const remote = accu_expansion_workspace(LOCATION_REMOTE - 4, RDP_MAPPED_READ_BYTES + 8);
    if (get_tv_type() != TV_NTSC || !remote) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TARGETED : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_overlap_sp_claim(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(restore);

    struct location_report *const report = &location_packet;
    struct report_header *const p = &report->header;
    accu_probe_clear_buffers(report, sizeof *report);
    p->magic = LOCATION_MAGIC;
    p->version = 1;
    memcpy(report->source, location_sources, sizeof location_sources);
    report->rounds = REPEATS;
    report->length = RDP_MAPPED_READ_BYTES;
    report->local = RSP_STARTUP_DATA;
    report->end_phase = LOCATION_END_PHASE;

    if (!accu_rsp_dma_work_prepare(accu_short_row_begin, accu_short_row_end - accu_short_row_begin)) {
        p->failed = BAD_SETUP;
        goto done;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t *list, *anchor;
    prepare_prefix(p, &list, &anchor);
    for (unsigned i = 1; i < LOCATION_SOURCES; ++i) {
        uint32_t *const cached = (void *)(uintptr_t)(0x80000000u | location_sources[i]);
        volatile uint32_t *const ram = UncachedAddr(cached);
        accu_probe_clear_buffers(cached - 1, RDP_MAPPED_READ_BYTES + 8);
        ram[-1] = BEFORE_GUARD;
        ram[WORDS] = AFTER_GUARD;
        for (unsigned j = 0; j < WORDS; ++j)
            ram[j] = tag(j);
    }
    dma_barrier();
    dpc[DPC_START] = p->prefix_end;
    dpc[DPC_END] = final_end;
    dma_barrier();
    inflight = true;
    if (!accu_rdp_wait_dp()) {
        p->failed = BAD_DP;
        goto done;
    }
    *mi_mode = CLEAR_DP;
    dma_barrier();
    inflight = false;
    if (!video_mode(p->origin, 0)) {
        p->failed = BAD_BEAM;
        goto done;
    }

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < LOCATION_ARMS; ++i) {
            struct trial *const r = &location_work;
            memset(r, 0, sizeof *r);
            const unsigned key = visit ? LOCATION_ARMS - 1 - i : i;
            const unsigned taps = LOCATION_CUTS * 3 - 1, slot = key % taps + 1;
            r->sequence = p->rows + 1;
            r->visit = visit;
            r->kind = key / (2 * taps);
            r->mode = key / taps % 2 ? REPEATED : PARKED;
            r->observer = slot % 3 == 2 ? STATUS : slot % 3;
            r->end_phase = LOCATION_END_PHASE;
            r->tap_phase = location_cuts[slot / 3];
            r->failed = measure_location(r, p, UncachedAddr(list), location_sources[r->kind]);
            report->row[p->rows++] = *r;
            p->complete += !r->failed;
            p->failed |= r->failed;
            if (r->failed & (BAD_SETUP | BAD_DP | BAD_SP | BAD_BEAM))
                goto done;
        }
    }
done:
    p->ready = 1;
    const size_t bytes = offsetof(struct location_report, row) + p->rows * sizeof report->row[0];
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(ACCU_RDP_MAPPED_SP_PHASE, report, bytes);
    accu_exact(result, p->failed, 0);
}
