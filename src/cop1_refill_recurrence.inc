#define RRP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.106.refill_recurrence")))
#define RRP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.106.refill_recurrence")))

enum {
    RRP_MAGIC = 0x52525031, /* RRP1 */
    IRR_MAGIC = 0x49525231, /* IRR1 */
    IRP_MAGIC = 0x49525031, /* IRP1 */
    RRP_VISITS = 2, RRP_GAPS = 6, RRP_CONSUMERS = 2,
    RRP_LIVE_DELTA = 0x31000,
};

static const uint8_t rrp_advance[] RRP_DATA = {0, 1, 2, 4};
static const uint8_t rrp_alias[] RRP_DATA = {0, 4, 7};
enum {
    RRP_SET_ROWS = sizeof rrp_alias * RRP_CONSUMERS * RRP_GAPS,
    RRP_LONG_ROWS = sizeof rrp_advance * RRP_SET_ROWS,
    RRP_VISIT_ROWS = RRP_LONG_ROWS + RRP_SET_ROWS,
    RRP_ROWS = RRP_VISITS * RRP_VISIT_ROWS,
};

enum irr_mode {
    IRR_PRELOADED_MFC1, IRR_LWC1_INTEGER_MOVE, IRR_LW_INTEGER_MOVE, IRR_MODES,
};
static const uint8_t irr_recurrence[] RRP_DATA = {0, 1, 3};
enum {
    IRR_ADVANCES = 2, IRR_CACHE_CASES = 2, IRR_LENGTHS = 2,
    IRR_VISIT_ROWS = IRR_LENGTHS * IRR_MODES * IRR_CACHE_CASES * IRR_ADVANCES * sizeof irr_recurrence,
};

static const uint8_t irp_alias[] RRP_DATA = {0, 4, 3, 5, 6};
enum {
    IRP_RECURRENCES = 3, IRP_LENGTHS = 2,
    IRP_LENGTH_ROWS = sizeof irp_alias * IRR_ADVANCES * IRP_RECURRENCES,
    IRP_TRAIN_ROWS = IRP_LENGTH_ROWS * IRP_LENGTHS,
    IRP_VISIT_ROWS = IRP_TRAIN_ROWS + sizeof irp_alias * RRP_GAPS,
};

struct rrp_row {
    struct rso_row rso;
    uint32_t recurrence, records;
};
struct rrp_report {
    uint32_t magic, version, complete, flags, stride, visit_rows;
    uint32_t demand, alias, scan, spill, live, code, loop, middle, runway, consumer, tail, backedge;
    uint32_t records, record_stride, line, scan_hash;
    struct rrp_row rows[RRP_ROWS];
};

_Static_assert((unsigned)IRR_VISIT_ROWS <= RRP_VISIT_ROWS && (unsigned)IRP_VISIT_ROWS <= RRP_VISIT_ROWS &&
               RRP_GAPS - 1 <= RSO_MAX_ADVANCE &&
               sizeof(struct rrp_row) == 228 && offsetof(struct rrp_report, rows) == 88 &&
               sizeof(struct rrp_report) <= RRP_LIVE_DELTA &&
               RRP_LIVE_DELTA + sizeof(struct rso_observer) <= ACCU_probe_packet_BYTES &&
               ((ACCU_probe_packet_OFFSET + RRP_LIVE_DELTA) & 0x1fff) ==
                   (ACCU_cache_triples_live_OFFSET & 0x1fff),
               "Retained packet and live tag observer use disjoint scratch with the original data indices");

extern const uint32_t rrp_image[], rrp_end[], rrp_loop[], rrp_middle[], rrp_runway[], rrp_last[];
extern const uint32_t rrp_consumer[], rrp_backedge[];
extern const uint32_t rrp_middle_transfer[], rrp_last_witness[];
extern const struct {
    uint32_t middle_load, middle_move, last_load, independent_move, last_store;
} rrp_integer_words;

static RRP_CODE void rrp_install(uint32_t *code, const struct rrp_row *r, enum irr_mode mode)
{
    uint32_t image[DCT_CODE_BYTES / 4];
    memcpy(image, rrp_image, sizeof image);
    rso_patch_body(image, rrp_last - rrp_image, rrp_consumer - rrp_image, r->rso.dti.gaps, r->rso.independent);

    if (mode != IRR_PRELOADED_MFC1)
        image[rrp_consumer - rrp_image] = rrp_integer_words.independent_move;
    if (mode == IRR_LW_INTEGER_MOVE) {
        image[rrp_middle - rrp_image] = rrp_integer_words.middle_load;
        image[rrp_middle_transfer - rrp_image] = rrp_integer_words.middle_move;
        image[rrp_last - rrp_image - r->rso.dti.gaps] = rrp_integer_words.last_load;
        image[rrp_last_witness - rrp_image] = rrp_integer_words.last_store;
    }

    const unsigned branch = rrp_backedge - rrp_image;
    const int displacement = (rrp_loop - rrp_backedge) - 1 - (int)r->recurrence;
    image[branch] = (image[branch] & 0xffff0000u) | (uint16_t)displacement;
    accu_install_code(code, image, sizeof image);
}

static RRP_CODE void rrp_configure(struct rrp_row *r, unsigned visit, unsigned cell)
{
    struct dti_row *const d = &r->rso.dti;
    r->records = cell < RRP_LONG_ROWS ? DCT_RECORDS : 1;
    r->rso.launch = DCT_LAUNCH;
    d->visit = visit;
    d->gaps = rrp_advance[cell / RRP_SET_ROWS % sizeof rrp_advance];
    r->recurrence = cell % RRP_GAPS;
    r->rso.independent = (cell / RRP_GAPS) % RRP_CONSUMERS;
    d->profile = cell / (RRP_GAPS * RRP_CONSUMERS) % sizeof rrp_alias;
    d->alias = rrp_alias[d->profile];
}

static RRP_CODE enum irr_mode irr_configure(struct rrp_row *r, unsigned visit, unsigned cell)
{
    struct dti_row *const d = &r->rso.dti;
    r->recurrence = irr_recurrence[cell % sizeof irr_recurrence];
    cell /= sizeof irr_recurrence;
    d->gaps = cell % IRR_ADVANCES;
    cell /= IRR_ADVANCES;
    d->profile = cell % IRR_CACHE_CASES;
    d->alias = d->profile ? 7 : 0;
    cell /= IRR_CACHE_CASES;
    r->records = cell / IRR_MODES ? 8 : DCT_RECORDS;
    r->rso.launch = DCT_LAUNCH;
    r->rso.independent = 1;
    d->visit = visit;
    return cell % IRR_MODES;
}

static RRP_CODE void irp_configure(struct rrp_row *r, unsigned visit, unsigned cell)
{
    struct dti_row *const d = &r->rso.dti;
    if (cell < IRP_TRAIN_ROWS) {
        r->records = cell / IRP_LENGTH_ROWS ? 8 : DCT_RECORDS;
        cell %= IRP_LENGTH_ROWS;
        r->recurrence = cell % IRP_RECURRENCES;
        cell /= IRP_RECURRENCES;
        d->gaps = cell % IRR_ADVANCES;
        d->profile = cell / IRR_ADVANCES;
    } else {
        cell -= IRP_TRAIN_ROWS;
        r->records = 1;
        d->profile = cell / RRP_GAPS;
        /* Keep the whole runway and move the last LW through six slots.
           The existing backedge executes but falls through after one record. */
        d->gaps = cell % RRP_GAPS;
    }
    d->alias = irp_alias[d->profile];
    d->visit = visit;
    r->rso.launch = DCT_LAUNCH;
    r->rso.independent = 1;
}

static RRP_CODE void rrp_score(struct accu_result *result, const struct rrp_report *report)
{
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct rrp_row *const r = &report->rows[i];
        if (r->rso.dti.alias)
            continue;
        if (r->records == 1) {
            accu_timing_check(result, dti_issue(&r->rso.dti), 19, 20);
        } else {
            const int32_t base = !r->rso.independent && !r->rso.dti.gaps ? 454 : 438;
            const int32_t extra = (r->records - 1) * r->recurrence;
            accu_timing_check(result, dti_issue(&r->rso.dti), base + extra / 2, base + (extra + 1) / 2);
        }
    }
}

static RRP_CODE void refill_recurrence_phase(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct rrp_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    struct rso_observer *const live = (void *)(ACCU_SCRATCH(probe_packet) + RRP_LIVE_DELTA);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    uint32_t *const scan = (void *)ACCU_SCRATCH(timed_scanout);
    const bool pairs = profile == COP1_INTEGER_PAIR_PHASE;
    const bool integer_control = profile == COP1_INTEGER_RECURRENCE;
    memset(report, 0, sizeof *report);
    report->magic = pairs ? IRP_MAGIC : integer_control ? IRR_MAGIC : RRP_MAGIC;
    report->version = 1;
    report->stride = sizeof(struct rrp_row);
    report->visit_rows = pairs ? IRP_VISIT_ROWS : integer_control ? IRR_VISIT_ROWS : RRP_VISIT_ROWS;
    report->demand = PhysicalAddr(ACCU_SCRATCH(cop1_cache_window) + DCT_TARGET_OFFSET);
    report->alias = report->demand + DCT_ALIAS;
    report->scan = PhysicalAddr(scan);
    report->spill = DCT_SPILL;
    report->live = (uintptr_t)live;
    report->code = (uintptr_t)code;
    report->loop = (uintptr_t)(code + (rrp_loop - rrp_image));
    report->middle = (uintptr_t)(code + (rrp_middle - rrp_image));
    report->runway = (uintptr_t)(code + (rrp_runway - rrp_image));
    report->consumer = (uintptr_t)(code + (rrp_consumer - rrp_image));
    report->tail = report->demand + DCT_BYTES - DCT_LINE;
    report->backedge = (uintptr_t)(code + (rrp_backedge - rrp_image));
    report->records = DCT_RECORDS;
    report->record_stride = DCT_STRIDE;
    report->line = DCT_BEAM;

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (sizeof *code * (rrp_end - rrp_image) != DCT_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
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

    for (unsigned visit = 0; visit < RRP_VISITS; ++visit)
        for (unsigned i = 0; i < report->visit_rows; ++i) {
            struct rrp_row *const r = &report->rows[report->complete++];
            const unsigned cell = visit ? report->visit_rows - 1 - i : i;
            enum irr_mode mode = IRR_PRELOADED_MFC1;
            if (pairs) {
                irp_configure(r, visit, cell);
                mode = IRR_LW_INTEGER_MOVE;
            } else if (integer_control) {
                mode = irr_configure(r, visit, cell);
            } else {
                rrp_configure(r, visit, cell);
            }
            rrp_install(code, r, mode);
            rso_sample(&r->rso, code, live, report->scan, r->rso.dti.alias | r->records << 16, r->records);
            report->flags |= r->rso.dti.flags;
            if (r->rso.dti.flags & (DCT_BAD_SETUP | DCT_BAD_PHASE))
                goto done;
        }
    if (dct_scan_hash(scan) != report->scan_hash)
        report->flags |= DCT_BAD_DATA;

done:
    const size_t bytes = offsetof(struct rrp_report, rows) + report->complete * sizeof(struct rrp_row);
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && (integer_control || pairs))
        accu_exact(result, report->complete, RRP_VISITS * report->visit_rows);
    else if (!report->flags)
        rrp_score(result, report);
}

#undef RRP_DATA
#undef RRP_CODE
