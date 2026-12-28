enum {
    DRO_ID = 2492, DRO_MAGIC = 0x44524f31, /* DRO1 */
    DRO_RI = 1, DRO_DISJOINT = 2, DRO_EMPTY = 4, DRO_BASELINE = 8,
    DRO_CACHED = 16, DRO_INDEPENDENT = 32,
    DRO_NO_EDIT = 64, DRO_NO_FREEZE = 128, DRO_ALT_EDIT = 256, DRO_SHIFT_EDIT = 512,
    DRO_SAFE_NOP = 1024, DRO_PRE_FROZEN = 2048, DRO_REMOTE_EDIT = 4096, DRO_NOP_DATA = 0x0056a7c8,
    DRO_TRAIN_ROUTES = 8, DRO_DRY_ROUTES = 2, DRO_STORE_OFFSET = 64,
};
/* Whole 32-byte I-cache lines preserve each relocated store's alignment. */
static const uint8_t dro_gaps[] = {0, 8, 16, 32};
static const uint8_t dro_default_gaps[] = {0, 32};
enum { DRO_FULL = 4 * PHASES * (DRO_TRAIN_ROUTES * sizeof dro_gaps + DRO_DRY_ROUTES),
       DRO_DEFAULT = 4 * (DRO_TRAIN_ROUTES * sizeof dro_default_gaps + DRO_DRY_ROUTES) };

struct dro_row {
    uint32_t gap, scratch_before[3], scratch_after[3];
    struct row trial;
};
struct dro_report {
    uint32_t magic, version, full, count, expected, stride, flags;
    uint32_t command, code, start_pc, edit_pc, freeze_pc, read_pc, scratch;
    struct dro_row row[];
};
#define DRO_REPORT (*(struct dro_report *)ACCU_SCRATCH(probe_packet))
#define DRO_SCRATCH (SOURCE + DRO_STORE_OFFSET / 4)
_Static_assert(sizeof(struct dro_row) == 304 && sizeof(struct dro_report) == 56 &&
               sizeof(struct dro_report) + DRO_FULL * sizeof(struct dro_row) <= ACCU_probe_packet_BYTES &&
               RFC_WORD_PHYS / 2048 == (RFC_WORD_PHYS + DRO_STORE_OFFSET + 4) / 2048,
               "DRO1 packet and disjoint store layout");

extern const uint32_t rfc_end_value[], rfc_bank_age[], rfc_ri_first[];

static void dro_image(uint32_t *image, unsigned route, unsigned gap, size_t bytes)
{
    memcpy(image, rfc_cpu, bytes);
    uint32_t *const start = image + (rfc_start - rfc_cpu);
    uint32_t *const first_read = image + (rfc_current - rfc_cpu) + 1;
    /* Change only the operand in each crossed arm. The immediate
       visit uses the RFC1 store PCs and the same first read PC. */
    if (route & DRO_RI)
        *first_read = *rfc_ri_first;
    if (route & DRO_EMPTY)
        image[rfc_end_value - rfc_cpu] &= 0xffff0000u;
    if (route & DRO_DISJOINT)
        image[rfc_rewrite - rfc_cpu] |= DRO_STORE_OFFSET;
    if (route & DRO_BASELINE)
        memset(start, 0, 4 * sizeof *start);
    if (gap) {
        /* Keep the pre-store stamp and four stores contiguous. Delaying
           the BANK target compensates for their earlier code placement.
           The same LW then opens after exactly gap extra issue slots. */
        uint32_t *const anchor = image + (rfc_bank_age - rfc_cpu);
        *anchor += gap / 2;
        memcpy(start - 1 - gap, start - 1, 5 * sizeof *start);
        memset(start - 1, 0, 5 * sizeof *start);
    }
}

static void dro_scratch_read(uint32_t words[3])
{
    for (unsigned i = 0; i < 3; ++i)
        words[i] = (DRO_SCRATCH - 1)[i];
}

/* The CPU can continue after posting the command. The first ordered read exposes
 * any remaining wait before its result can return. */
static unsigned dro_check(const struct dro_row *r, uint32_t start, uint32_t end, bool drained, unsigned phase)
{
    const struct row *const q = &r->trial;
    const struct work *const w = &q->w;
    const unsigned route = q->route;
    unsigned errors = 0;
    if (!quiet(&q->before) || !quiet(&q->after) || q->before.sp != q->after.sp)
        errors |= BAD_SETUP;

    if (!clocks(q, phase))
        errors |= BAD_CLOCK;
    if (route & DRO_CACHED) {
        if (w->early.current || w->early.status || w->early.mi)
            errors |= BAD_SNAPSHOT;
    } else if (route & DRO_RI) {
        if ((w->early.current ^ w->anchor[3]) & ~(uint32_t)RFC_BANK)
            errors |= BAD_SNAPSHOT;
    } else if (w->early.current != end && (!(route & DRO_INDEPENDENT) || w->early.current != start)) {
        errors |= BAD_SNAPSHOT;
    }
    const bool pre_frozen = route & DRO_PRE_FROZEN;
    const bool freeze = pre_frozen || !(route & (DRO_BASELINE | DRO_NO_FREEZE));
    if ((w->held.current != end && (!pre_frozen || w->held.current != start)) ||
        (w->held.status & 7) != (freeze ? FREEZE : 0))
        errors |= BAD_SNAPSHOT;

    if (!drained || q->terminal[1] != end || (q->terminal[2] & (DPC_BUSY | 7)) ||
            q->terminal[3] != start || q->terminal[4] != end)
        errors |= BAD_DRAIN;
    if ((q->before.mi | w->early.mi | w->held.mi | w->irq[3] | q->after.mi | q->ack) & MI_DP ||
            w->irq[2] - w->thaw[1] < RFC_IRQ_WAIT)
        errors |= BAD_IRQ;
    const bool edit = !(route & (DRO_BASELINE | DRO_NO_EDIT));
    const uint32_t command = edit && !(route & DRO_DISJOINT) ? FULLSYNC : 0;
    const bool contained = route & DRO_SAFE_NOP;
    const uint32_t scratch = edit && (route & DRO_DISJOINT) && !(route & (DRO_ALT_EDIT | DRO_REMOTE_EDIT))
        ? (contained ? DRO_NOP_DATA : FULLSYNC) : 0;
    const uint32_t high = contained ? 0 : ~GUARD;
    if (q->entry[0] != GUARD || q->entry[1] || q->entry[2] || q->entry[3] != high ||
            q->final[0] != GUARD || q->final[1] != command || q->final[2] || q->final[3] != high ||
            r->scratch_before[0] != GUARD || r->scratch_before[1] || r->scratch_before[2] != ~GUARD ||
            r->scratch_after[0] != GUARD || r->scratch_after[1] != scratch || r->scratch_after[2] != ~GUARD)
        errors |= BAD_SOURCE;
    return errors;
}

static bool dro_prepare(struct dro_row *r)
{
    struct row *const q = &r->trial;
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (RFC_WORD_PHYS + DRO_STORE_OFFSET - 16)), 32);
    if (!prepare_backing(q, 0))
        return false;
    DRO_SCRATCH[-1] = GUARD;
    DRO_SCRATCH[0] = 0;
    DRO_SCRATCH[1] = ~GUARD;
    sync_bus();
    dro_scratch_read(r->scratch_before);
    return true;
}

static unsigned dro_visit(struct dro_row *r, size_t bytes)
{
    if (!dro_prepare(r))
        return BAD_SETUP;
    struct row *const q = &r->trial;
    const unsigned route = q->route;
    const bool baseline = route & DRO_BASELINE;
    uint32_t image[RFC_CODE_BYTES / 4];
    dro_image(image, route, r->gap, bytes);
    accu_install_code((void *)(uintptr_t)RFC_CODE, image, bytes);
    /* The earlier store quartet would shift CPU/RCP phase by -gap.
       Select the compensating phase in the original Count runway. */
    const unsigned phase = (q->phase + r->gap) % PHASES;
    if (!measure(q, FULLSYNC, phase))
        return BAD_SETUP;
    const uint32_t start = baseline ? PRIME_ADDR : RFC_WORD_PHYS;
    const uint32_t end = start + (route & DRO_EMPTY ? 0 : 8);
    const bool drained = finish(q, end);
    dro_scratch_read(r->scratch_after);
    return dro_check(r, start, end, drained, phase);
}

static void dro_score(struct accu_result *result, const struct dro_report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct dro_row *const r = &p->row[i];
        const struct work *const w = &r->trial.w;
        const unsigned route = r->trial.route;
        /* The completed read has two brackets. The pre-store close
           includes the gap. Issue-to-return excludes the idle slots. */
        const int outer = route & DRO_BASELINE ? 14 : route & DRO_EMPTY ? 37 : 45;
        const int read = (route & DRO_BASELINE ? 11 : route & DRO_EMPTY ? 34 : 43) - (int)r->gap / 2;
        accu_timing_check(result, (int)(w->early.current_close - w->stamp[3]), outer, outer + 1);
        accu_timing_check(result, (int)(w->early.current_close - w->early.open), read, read + 1);
    }
}

#include "rdp_independent_publication.inc"
#include "rdp_ordered_write_isolation.inc"
#include "rdp_ordered_write_bank.inc"

static void ordered_read_drain(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned parameter = accu_test_argument();
    if (parameter == 5) {
        dro_ordered_write_bank(result);
        return;
    }
    if (parameter == 4) {
        dro_ordered_write_isolation(result);
        return;
    }
    if (parameter >= 2) {
        dro_independent_publication(result, parameter);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_on_cleanup(restore);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    const bool full = parameter != 0;
    const unsigned gap_count = full ? sizeof dro_gaps : sizeof dro_default_gaps;
    const uint8_t *const gaps = full ? dro_gaps : dro_default_gaps;
    const unsigned cases = DRO_TRAIN_ROUTES * gap_count + DRO_DRY_ROUTES;
    const unsigned per_pass = 2 * (full ? PHASES : 2) * cases;
    const size_t bytes = 4 * (rfc_cpu_end - rfc_cpu);
    struct dro_report *const p = &DRO_REPORT;
    *p = (struct dro_report){.magic = DRO_MAGIC, .version = 2, .full = full,
        .expected = full ? DRO_FULL : DRO_DEFAULT, .stride = sizeof(struct dro_row),
        .command = RFC_WORD_PHYS, .scratch = RFC_WORD_PHYS + DRO_STORE_OFFSET, .code = RFC_CODE,
        .start_pc = RFC_CODE + 4 * (rfc_start - rfc_cpu),
        .edit_pc = RFC_CODE + 4 * (rfc_rewrite - rfc_cpu),
        .freeze_pc = RFC_CODE + 4 * (rfc_freeze - rfc_cpu),
        .read_pc = RFC_CODE + 4 * (rfc_current - rfc_cpu) + 4};

    if (!accu_probe_quiet_ntsc_video() || bytes > RFC_CODE_BYTES) {
        p->flags = BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned pass = i / per_pass;
        const unsigned cell = pass ? p->expected - i - 1 : i;
        const unsigned arm = (cell / 2) % cases;
        const bool baseline = arm >= cases - DRO_DRY_ROUTES;

        const unsigned route = baseline ? DRO_BASELINE + arm % 2 : arm % DRO_TRAIN_ROUTES;
        struct dro_row *const r = &p->row[p->count++];
        *r = (struct dro_row){.gap = baseline ? 0 : gaps[arm / DRO_TRAIN_ROUTES], .trial = {
            .pass = pass, .phase = (cell / (2 * cases)) * (full ? 1 : 3),
            .bank = (cell & 1) ^ ((cell / 2) & 1), .route = route}};
        r->trial.flags = dro_visit(r, bytes);
        p->flags |= r->trial.flags;
        if (r->trial.flags & (BAD_SETUP | BAD_DRAIN))
            break;
    }
done:
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;

    accu_exact(result, p->flags, 0);
    if (!p->flags)
        dro_score(result, p);
    accu_probe_capture(DRO_ID, p, sizeof(*p) + p->count * sizeof(struct dro_row));
}

static const struct accu_parameter_range dro_ranges[] = {
    {1, 1, 1, "Full read, BANK and gap sweep"},
    {2, 2, 1, "Independent RSP tap with first CPU read"},
    {3, 3, 1, "Independent RSP tap with cached CPU tail"},
    {4, 4, 1, "Ordered RI read with RAM write and FREEZE controls"},
    {5, 5, 1, "Ordered RI read with write placement and FREEZE order"},
};
static const struct accu_parameters dro_parameters = {.ranges = dro_ranges, .range_count = sizeof dro_ranges / sizeof *dro_ranges};
const struct accu_test_meta accu_meta_2492 = {.parameters = &dro_parameters};
