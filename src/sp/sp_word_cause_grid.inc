enum {
    SCG_ID = 2490, SCG_MAGIC = 0x53434731, /* SCG1 */
    SCG_PHASES = 8, SCG_FIRST_TAP = 19, SCG_LAST_TAP = 26,
    SCG_FIRST_MARKER = -1, SCG_LAST_MARKER = 4, SCG_MAX_ROWS = 228, SCG_DEFAULT_ROWS = 66,
};
enum {
    SCG_LEADING, SCG_TRAILING, SCG_ACTIVE, SCG_DRY_TRAILING, SCG_DRY,
    SCG_SLIDE, SCG_INERT, SCG_BUSY, SCG_DATA, SCG_PRIOR_BUSY, SCG_PRIOR_DATA,
};
enum { SCG_BAD_GRID = 1 << 13 };
struct scg_work {
    struct sbe_trace trace;
    uint32_t positive_open;
};
struct scg_row {
    uint32_t phase, delay;
    int32_t slot;                   /* Marker slots from RD_LEN; taps from its successor. */
    uint32_t positive_open;
    struct sbe_row sbe;
};
struct scg_report {
    uint32_t magic, version, full, count, expected, stride, errors, period;
    uint32_t source, destination, dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, cause_pc;
    uint32_t initial_ri, final_ri, vi_before[14], vi_after[14];
    struct scg_row rows[];
};

#define SCG_REPORT (*(struct scg_report *)ACCU_SCRATCH(probe_packet))
extern const uint32_t sbe_cause_setup[], sbe_cause_open[], sbe_cause_branch[];
extern const uint32_t sbe_grid_runway_end[], sbe_grid_positive[];
_Static_assert(sizeof(struct scg_work) <= ACCU_dcr_work_BYTES &&
               offsetof(struct scg_work, positive_open) == SBE_GRID_POS_OPEN &&
               sizeof(struct scg_row) == 252 && offsetof(struct scg_report, rows) == 188 &&
               sizeof(struct scg_report) + SCG_MAX_ROWS * sizeof(struct scg_row) <= ACCU_probe_packet_BYTES,
               "SCG1 uses the SBE1 capture scratch");

static uint32_t scg_branch(uint32_t opcode, const uint32_t *from, const uint32_t *to)
{
    return opcode | ((uint32_t)(to - from - 1) & 0xffff);
}

static unsigned scg_patch(uint32_t *image, unsigned phase)
{
    image[sbe_cause_branch - sbe_cpu] = scg_branch(*sbe_cause_branch & 0xffff0000,
                                                sbe_cause_branch, sbe_grid_positive);
    /* The branch detour costs three clocks. Phases 1 and 2 wrap by
       one original eight-clock poll to keep the Cause PC fixed. */
    const unsigned delay = phase && phase < 3 ? phase + SCG_PHASES : phase;
    if (delay)
        image[sbe_cause_setup - sbe_cpu] = scg_branch(0x10000000, sbe_cause_setup,
                                                    sbe_grid_runway_end - (delay - 3));
    return delay;
}

static unsigned scg_install(unsigned phase)
{
    uint32_t image[SBE_CPU_BYTES / 4];
    memcpy(image, sbe_cpu, sizeof image);
    const unsigned delay = scg_patch(image, phase);
    accu_install_code(CODE, image, sizeof image);
    return delay;
}

static bool scg_sham(unsigned kind)
{
    return kind >= SCG_DRY_TRAILING && kind <= SCG_INERT;
}

static void scg_worker(unsigned kind, int slot)
{
    const unsigned offer = sbe_rsp_offer - sbe_rsp, slots = sbe_rsp_slots - sbe_rsp;
    imem[offer - 1] = kind == SCG_LEADING ? *sbe_rsp_marker : 0;
    imem[offer] = scg_sham(kind) ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= RESPONSE_MAX_GAP; ++i)
        imem[slots + i] = 0;
    if (kind == SCG_TRAILING || kind == SCG_DRY_TRAILING)
        imem[slots] = *sbe_rsp_marker;

    if (kind == SCG_ACTIVE || kind == SCG_DRY || kind == SCG_INERT) {
        for (unsigned i = 0; i < sbe_rsp_wait_end - sbe_rsp_wait; ++i)
            imem[slots + i] = sbe_rsp_wait[i];
        if (kind == SCG_INERT) {
            imem[slots] = 0;
            imem[slots + 1] = 0x1400fffe; /* Never-taken BNE with original target and delay slot. */
        }
    }
    if (kind == SCG_SLIDE)
        imem[offer + slot] = *sbe_rsp_marker;
    if (kind >= SCG_BUSY) {
        if (kind >= SCG_PRIOR_BUSY) {
            imem[slots + slot - 3] = *sbe_rsp_wait;
            imem[slots + slot - 2] = 0x1400fffe;
        }
        imem[slots + slot] = kind == SCG_DATA || kind == SCG_PRIOR_DATA ?
                            0x8c0f0000 | RESPONSE_DESTINATION : 0x400f3000;
    }
    sync_bus();
}

static unsigned scg_observe(struct scg_row *r, const struct scg_report *p)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    struct sbe_row *const row = &r->sbe;
    const unsigned kind = row->arm;
    const bool marker = kind < SCG_BUSY;
    scg_worker(kind, r->slot);
    volatile struct scg_work *const work = UncachedAddr(WORK);
    *work = (struct scg_work){0};
    ((sbe_run *)CODE)(&work->trace, row->offset, row->bank * BANK, CODE);
    row->trace = work->trace;
    r->positive_open = work->positive_open;

    unsigned errors = terminal_common(row, p->end_pc, SOURCE, scg_sham(kind), marker) |
                      launch_checks(row, p->initial_ri);
    if (marker) {
        const struct sbe_trace *const t = &row->trace;
        if (t->irq.hi - r->positive_open != 1 || r->positive_open - t->irq.lo != 4)
            errors |= SCG_BAD_GRID;
        if (row->sample != RESPONSE_SHAM_VALUE)
            errors |= BAD_SHAM;
    } else if (kind == SCG_DATA || kind == SCG_PRIOR_DATA) {
        if (row->sample != (r->slot < 23 ? GUARD : tag(0)))
            errors |= BAD_SAMPLE_DATA;
    } else if (row->sample != (r->slot < 23)) {
        errors |= BAD_BUSY;
    }
    return errors;
}

static bool scg_pair(struct scg_report *p, unsigned kind, unsigned phase, unsigned delay, int slot)
{
    const unsigned first = (p->count / 2) & 1;
    for (unsigned i = 0; i < 2; ++i) {
        struct scg_row *const r = &p->rows[p->count++];
        *r = (struct scg_row){.phase = phase, .delay = delay, .slot = slot,
                              .sbe = {.arm = kind, .bank = first ^ i, .offset = FAR_BEFORE}};
        r->sbe.errors = scg_observe(r, p);
        p->errors |= r->sbe.errors;

        if (r->sbe.errors & (BAD_SETUP | BAD_STOP))
            return false;
    }
    return true;
}

static bool scg_run(struct scg_report *p)
{
    for (unsigned phase = 0; phase < SCG_PHASES; phase += p->full ? 1 : 4) {
        const unsigned delay = scg_install(phase);
        static const int8_t main_slot[] = {-1, 1, 4, 1, 4};
        for (unsigned kind = SCG_LEADING; kind <= SCG_DRY; ++kind)
            if (!scg_pair(p, kind, phase, delay, main_slot[kind]))
                return false;
        if (p->full || !phase)
            for (int slot = SCG_FIRST_MARKER; slot <= SCG_LAST_MARKER; ++slot)
                if (slot != 1 && !scg_pair(p, SCG_SLIDE, phase, delay, slot))
                    return false;

        if (!phase || phase == 4)
            if (!scg_pair(p, SCG_INERT, phase, delay, SCG_LAST_MARKER))
                return false;
    }
    const unsigned delay = scg_install(0);
    for (int slot = SCG_FIRST_TAP; slot <= SCG_LAST_TAP; ++slot) {
        if (!p->full && slot != 19 && slot != 22 && slot != 23 && slot != 26)
            continue;
        for (unsigned kind = SCG_BUSY; kind <= SCG_PRIOR_DATA; ++kind)
            if (!scg_pair(p, kind, 0, delay, slot))
                return false;
    }
    return true;
}

struct scg_window { int lo, hi; };

/* Relate the word sampled during the DMA to the CPU Cause observation. The grid
 * varies their relative position so the overlap is visible. */
static void scg_score_overlap(struct accu_result *result, struct scg_window observed, struct scg_window target)
{
    /* The negative opening and positive close bound visibility. Score
       signed separation of the whole interval from the reference. */
    const int miss = observed.hi < target.lo ? observed.hi - target.lo :
                     observed.lo > target.hi ? observed.lo - target.hi : 0;
    accu_timing_check(result, miss, 0, 0);
}

static void scg_score(struct accu_result *result, const struct scg_report *p)
{
    static const struct scg_window marker[] = {
        [SCG_LEADING] = {216, 220}, [SCG_TRAILING] = {217, 221},
        [SCG_ACTIVE] = {239, 243}, [SCG_DRY_TRAILING] = {217, 221},
        [SCG_DRY] = {221, 225}, [SCG_INERT] = {219, 224},
    };
    static const struct scg_window slide[] = {
        {216, 219}, {216, 220}, {217, 221}, {218, 222}, {219, 223}, {220, 223},
    };

    struct scg_window active[SCG_PHASES][2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct scg_row *const r = &p->rows[i];
        const unsigned kind = r->sbe.arm;
        if (kind >= SCG_BUSY)
            continue;
        const struct sbe_trace *const s = &r->sbe.trace;
        const struct scg_window seen = {(int)(s->irq.lo - s->release.lo), (int)(s->irq.hi - s->release.lo)};
        scg_score_overlap(result, seen, kind == SCG_SLIDE ? slide[r->slot - SCG_FIRST_MARKER] : marker[kind]);

        struct scg_window *const a = &active[r->phase][r->sbe.bank];
        if (kind == SCG_ACTIVE)
            *a = seen;
        if (kind == SCG_DRY)
            scg_score_overlap(result, (struct scg_window){a->lo - seen.hi, a->hi - seen.lo},
                              (struct scg_window){16, 21});
    }
}

static void sp_word_cause_grid(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556; /* Only SP can drive the observed Cause.IP2. */
    struct scg_report *const p = &SCG_REPORT;
    const bool full = accu_test_argument() != 0;
    *p = (struct scg_report){
        .magic = SCG_MAGIC, .version = 1, .full = full, .expected = full ? SCG_MAX_ROWS : SCG_DEFAULT_ROWS,
        .stride = sizeof(struct scg_row), .period = SBE_REFRESH_PERIOD,
        .source = SOURCE, .destination = RESPONSE_DESTINATION,
        .offer_pc = 4 * (sbe_rsp_offer - sbe_rsp), .sample_pc = 4 * (sbe_rsp_slots - sbe_rsp),
        .end_pc = 4 * (sbe_rsp_end - sbe_rsp - 1), .code = (uintptr_t)CODE,
        .release_pc = (uintptr_t)CODE + 4 * (sbe_release_pc - sbe_cpu),
        .cause_pc = (uintptr_t)CODE + 4 * (sbe_cause_open - sbe_cpu) + 4,
    };
    p->dram_pc = p->offer_pc - 5 * 4;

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
    install_rsp(p->dram_pc);
    (void)scg_run(p);
done:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;

    if (!address_video_guard(device_state(), false) ||
            ((p->initial_ri ^ p->final_ri) & ~(uint32_t)BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        scg_score(result, p);
    accu_probe_capture(SCG_ID, p, sizeof(*p) + p->count * sizeof(struct scg_row));
}

static const struct accu_parameter_range scg_ranges[] = {{1, 1, 1, "All Cause phases and SP slots"}};
static const struct accu_parameters scg_parameters = {.ranges = scg_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2490 = {.parameters = &scg_parameters};
