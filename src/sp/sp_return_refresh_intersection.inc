#include "rdram/ri_strobe_drift.h"
#include "rdram/ri_own_strobe_fit.h"

/* The lone RI LW is in an idle visit. The assay's copied CPU image
   still makes its first post-launch RI read after HALT and DMA idle. */
enum {
    SRI_MAGIC = 0x53524931, /* SRI1 */
};
enum {
    SRI_ACTIVE, SRI_DRY, SRI_LEN12, SRI_LEN20, SRI_LEN22, SRI_LEN23,
    SRI_LEN24, SRI_LEN25, SRI_LEN28, SRI_BUSY20, SRI_BUSY28, SRI_DATA20, SRI_DATA28,
    SRI_ARMS, SRI_BANK_READ = SRI_ARMS,
};
enum {
    SRI_STROBES = 120, SRI_MASTER_PERIOD = 4 * SBE_REFRESH_PERIOD,
    SRI_BAD_FIT = 1 << 26, SRI_BAD_BANK = 1 << 27, SRI_BAD_CUTOFF = 1 << 28,
    SRI_OLD_CEILING = 160, SRI_NEW_FLOOR = 186,
};
static const uint8_t sri_slots[] = {0, 0, 12, 20, 22, 23, 24, 25, 28, 20, 28, 20, 28};
static const uint8_t sri_phases[] = {1, 2, 4};
static const int8_t sri_offsets[] = {6, 8, 10, 14};
enum {
    SRI_VISITS = 4 * ARRAY_COUNT(sri_offsets) * ARRAY_COUNT(sri_phases) * SRI_ARMS,
    SRI_ROWS = SRI_STROBES + SRI_VISITS,
};
struct sri_row {
    struct sop_precise_row visit;
    uint32_t line;
    int32_t release_lo, release_hi;
    int32_t cutoff_lo, cutoff_hi;
};
struct sri_fit {
    uint32_t idle_mi, origin, training, models, width;
    int32_t rate_lo, rate_hi;
    uint32_t cutoff_training, cutoff_models, cutoff_width;
    int32_t cutoff_rate_lo, cutoff_rate_hi;
};
struct sri_interval { int32_t lo, hi; };

extern const uint32_t sri_bank_tail[], sri_bank_return[], sri_bank_end[], sri_bank_base[], sri_bank_load[], sbp_terminal[];
_Static_assert(sizeof(struct sri_row) == 348 && sizeof(struct sri_fit) == 48 &&
               sizeof(struct sbe_packet) + SRI_ROWS * sizeof(struct sri_row) + sizeof(struct sri_fit)
                   <= ACCU_probe_packet_BYTES - 64, "SRI1 packet and wire layout");

static unsigned sri_order(unsigned profile, unsigned index, unsigned count)
{
    return profile == SRI_REVERSE || profile == SPS_REVERSE || profile == SRL_REVERSE || profile == SRP_REVERSE ||
           (profile >= SRA_FIRST && (profile - SRA_FIRST) % 2) ?
           count - 1 - index : index;
}

/* Install the independent RI sample at the instruction after the normal
   CLEAR_HALT PC. Only the BANK visits execute this branch and delay slot. */
static bool sri_install_bank(void)
{
    const unsigned prefix = sop_exact_end - sbe_cpu;
    const unsigned length = sri_bank_end - sri_bank_tail;
    if (4 * (prefix + length) > ACCU_grant_release_code_BYTES || !sop2_install(SOP_CPU_LENGTH))
        return false;
    uint32_t *const code = (void *)CODE;
    uint32_t *const tail = code + prefix;
    uint32_t *const issue = code + (sop_exact_store - sbe_cpu);
    uint32_t *const ret = tail + (sri_bank_return - sri_bank_tail);
    const uint32_t warm = (*sbp_warm_end & 0xffff0000u) | 4 * (prefix + length);
    const uint32_t back = scg_branch(0x10000000, ret, code + (sbp_terminal - sbe_cpu));
    accu_install_code(tail, sri_bank_tail, 4 * length);
    accu_install_code(code + (sbp_warm_end - sbe_cpu), &warm, sizeof warm);
    accu_install_code(code + (sbp_launch - sbe_cpu) + 1, sri_bank_base, sizeof(uint32_t));
    const uint32_t branch[] = {scg_branch(0x10000000, issue, tail), *sri_bank_load};
    accu_install_code(issue, branch, sizeof branch);
    accu_install_code(ret, &back, sizeof back);
    return true;
}

static bool sri_patch(const struct sop_row *row)
{
    const unsigned arm = row->tap.arm;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    imem[sbe_rsp_offer - sbe_rsp] = arm == SRI_DRY ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= SOP_MARKER_SLOT; ++i)
        imem[slots + i] = 0;
    imem[slots + SOP_MARKER_SLOT - row->pad] = *sbe_rsp_marker;
    if (arm >= SRI_DATA20)
        imem[slots + row->slot] = 0x8c0f0000u | RESPONSE_DESTINATION;
    else if (row->slot)
        imem[slots + row->slot] = swr_read(arm >= SRI_BUSY20 ? SWB_BUSY : SWB_LEN, 15);
    const unsigned entry = (-4u * row->pad) & (SOP_IMEM_BYTES - 1);
    *pc = entry;
    sync_bus();
    return *pc == entry;
}

static bool sri_missed_bank(const struct sbe_row *tap)
{
    return !!(tap->trace.first_post.ri & BANK) != tap->bank;
}

static bool sri_bank_neighbors(struct sbe_row *tap, uint32_t initial)
{
    const struct sbe_trace *const t = &tap->trace;
    const uint32_t anchor = t->pre[SBE_PREFETCH - 1].hi;
    /* Polling can itself miss a flip. Validate the direction of each
       observed change and assign its actual ordinal in the clock fit. */
    if (t->stage != 2 || ((t->first_post.ri ^ initial) & ~BANK) ||
        t->first_post.hi - t->first_post.lo >= 96 ||
        (int32_t)(t->first_post.lo - anchor) < SBE_REFRESH_PERIOD + 128 ||
        (int32_t)(t->first_post.hi - anchor) >= 2 * SBE_REFRESH_PERIOD - 128)
        return false;
    uint32_t previous = t->pre[0].lo;
    for (int i = 0; i < SBE_PREFETCH + SBE_POSTFETCH; ++i) {
        const struct edge *const edge = i < SBE_PREFETCH ? &t->pre[i] : &t->post[i - SBE_PREFETCH];
        const unsigned bank = i < SBE_PREFETCH ? tap->bank ^ (i & 1) :
                              !!(t->first_post.ri & BANK) ^ ((i - SBE_PREFETCH + 1) & 1);
        if ((i && (int32_t)(edge->lo - previous) <= 0) || ((edge->ri ^ initial) & ~BANK) ||
            !!(edge->ri & BANK) != bank || edge->hi == edge->lo || edge->hi - edge->lo >= 96)
            return false;
        previous = edge->hi;
    }
    tap->edge_lo = (int32_t)(t->pre[SBE_PREFETCH - 1].lo + SBE_REFRESH_PERIOD - t->release.lo) - 2;
    tap->edge_hi = (int32_t)(anchor + SBE_REFRESH_PERIOD - t->release.lo) + 2;
    return true;
}

static void sri_plan(struct sri_row *, unsigned);
#include "sp_strobe_payload_service.inc"
#include "sp_return_length_bracket.inc"
#include "sp_length_prefix.inc"
#include "sp_length_acceptance.inc"

static unsigned sri_sample(struct sop_precise_row *r, const struct sbe_packet *p, const struct sri_fit *fit,
                           uint32_t source, struct srl_reads *reads)
{
    struct sbe_row *const tap = &r->base.tap;
    const bool calibration = tap->arm == SRI_BANK_READ;
    const bool service = p->magic == SPS_MAGIC;
    const bool prefix = p->magic == SRP_MAGIC;
    const bool acceptance = p->magic == SRA_MAGIC;
    if (reads)
        *reads = (struct srl_reads){0};
    if (!calibration) {
        if (!prepare(ADDRESS_LENGTH))
            return BAD_SETUP;
        if (service)
            sps_patch(&r->base, source);
        else if (reads) {
            if (!(acceptance ? sra_patch(&r->base) : prefix ? srp_patch(&r->base, source) : srl_patch(&r->base, source)))
                return BAD_SETUP;
        } else if (!sri_patch(&r->base))
            return BAD_SETUP;
    }
    if (calibration && ((sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED || *mi != fit->idle_mi))
        return BAD_SETUP;
    volatile struct sop_work *const work = UncachedAddr(ACCU_SCRATCH(cache_pressure_live));
    *work = (struct sop_work){.origin = fit->origin, .clock = {.phase = r->clock.phase}};
    ((sbe_run *)CODE)(&work->base, tap->offset, tap->bank * BANK, CODE);
    tap->trace = work->base;
    r->clock = work->clock;
    unsigned errors = sri_bank_neighbors(tap, p->initial_ri) ? 0 : SRI_BAD_BANK;
    if (!sop2_launch_valid(r, fit->origin))
        errors |= SOP_BAD_OPEN;
    if (calibration) {
        tap->sample = r->clock.cause[0];
        if (((tap->sample ^ p->initial_ri) & ~BANK) ||
            (sri_missed_bank(tap) && !!(tap->sample & BANK) == tap->bank) || *mi != fit->idle_mi)
            errors |= SRI_BAD_BANK;
        return errors;
    }
    if (!(service && sps_retirement(tap->arm)) && !sop2_marker(r, true))
        errors |= SOP_BAD_TRAIN;
    const bool dry = acceptance ? sra_dry(tap->arm) :
                     tap->arm == SRI_DRY || (service && tap->arm == SPS_RETIRE_DRY) ||
                     (prefix && srp_dry(tap->arm));
    errors |= terminal_common(tap, p->end_pc, source, dry, true);
    if (tap->raw != (fit->idle_mi | SWR_MI_SP) || tap->acked != fit->idle_mi)
        errors |= SWR_BAD_MI;
    if (reads)
        return errors | (acceptance ? sra_collect(&r->base, reads) : prefix ? srp_collect(&r->base, reads) : srl_collect(&r->base, reads));
    if (service) {
        if (tap->arm == SPS_LENGTH)
            return errors | (tap->sample == 0xff8 ? 0 : BAD_SAMPLE_LEN);
        if (tap->arm == SPS_WORD)
            return errors | (tap->sample == GUARD || tap->sample == tag(0) ? 0 : BAD_SAMPLE_DATA);
        if (tap->arm == SPS_BUSY)
            return errors | (tap->sample <= 1 ? 0 : BAD_BUSY);
        return errors | (tap->sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM);
    }
    if (tap->arm < SRI_LEN12)
        return errors | (tap->sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM);
    if (tap->arm >= SRI_DATA20)
        return errors | (tap->sample == GUARD || tap->sample == tag(0) ? 0 : BAD_PAYLOAD);
    if (tap->arm >= SRI_BUSY20)
        return errors | (tap->sample <= 1 ? 0 : BAD_BUSY);
    return errors | (tap->sample == 0 || tap->sample == 0xff8 ? 0 : BAD_SAMPLE_LEN);
}

static void sri_plan(struct sri_row *out, unsigned cell)
{
    struct sop_precise_row *const r = &out->visit;
    *out = (struct sri_row){.release_lo = INT32_MAX, .release_hi = INT32_MIN,
                            .cutoff_lo = INT32_MAX, .cutoff_hi = INT32_MIN};
    if (cell < SRI_STROBES / 2 || cell >= SRI_STROBES / 2 + SRI_VISITS) {
        if (cell >= SRI_STROBES / 2 + SRI_VISITS)
            cell -= SRI_VISITS;
        const unsigned shot = cell / 2;
        r->base.tap.offset = SBE_RELEASE_LEAD - 50 + (int)(29 * shot % (SRI_STROBES / 2));
        r->base.tap.bank = (cell ^ shot) & 1;
        r->base.tap.arm = SRI_BANK_READ;
        r->clock.phase = shot % SOP_PHASES;
        return;
    }
    cell -= SRI_STROBES / 2;
    const unsigned group = cell / (2 * SRI_ARMS);
    const unsigned arm = cell / 2 % SRI_ARMS;
    const unsigned trial = group / ARRAY_COUNT(sri_phases);
    r->base.tap.offset = sri_offsets[trial / 2];
    r->base.tap.bank = (cell ^ group ^ arm) & 1;
    r->base.tap.arm = arm;
    r->base.pad = trial & 1;
    r->base.slot = sri_slots[arm];
    r->clock.phase = sri_phases[group % ARRAY_COUNT(sri_phases)];
}

/* Use the nominal period only to unwrap the opportunity ordinal. The
   fitted period and epoch remain free within the independent bounds. */
static unsigned sri_line(uint32_t base, uint32_t count)
{
    const unsigned nominal = 16 * SBE_REFRESH_PERIOD + 3;
    return (16ULL * (count - base) + nominal / 2) / nominal;
}

static int32_t sri_tick(uint32_t base, uint32_t count, unsigned line, int half_ticks)
{
    return (4 * (int32_t)(count - base) - SRI_MASTER_PERIOD * (int32_t)line + half_ticks) * RSA_DRIFT_SCALE;
}

static struct rsa_clock_anchor sri_anchor(const struct edge *edge, uint32_t base, unsigned line)
{
    /* A raw Count read can be on either CPU half. Include fractional
       drift rounding at every ordinal, including the projection. */
    return (struct rsa_clock_anchor){line, sri_tick(base, edge->lo, line, 0) - (int32_t)line,
                                   sri_tick(base, edge->hi, line, 3) + (int32_t)line};
}

/* The fitter runs after the last sample. Decode each raw witness once,
   then intersect its affine bounds over the contiguous candidate rates. */
struct sri_model {
    int32_t drift;
    struct sri_interval epoch;
};

struct sri_envelope {
    struct sri_interval epochs[RSA_FIT_CAPACITY];
    int32_t last_line;
};

struct sri_fit_work {
    struct sri_envelope bank[2], cutoff[2];
    struct sri_model bank_models[RSA_FIT_CAPACITY];
    struct sri_model cutoff_models[RSA_FIT_CAPACITY];
};
_Static_assert(sizeof(struct sri_fit_work) <= ACCU_memory_dma_BYTES,
               "SRI post-capture fit workspace");

/* At increasing ordinals the next affine bound has an equal or
   steeper downward slope than every stored bound. It can tighten the
   lower envelope only from the low-rate end and the upper envelope
   only from the high-rate end. Out-of-order witnesses use a full pass. */
static void sri_apply(struct sri_envelope *envelope, unsigned rates, int32_t first,
                      struct rsa_clock_anchor anchor)
{
    const bool ordered = anchor.line >= envelope->last_line;
    if (ordered)
        envelope->last_line = anchor.line;
    struct sri_interval *const epochs = envelope->epochs;
    const int32_t shift = anchor.line * first;
    if (anchor.lo != INT32_MIN) {
        int32_t bound = anchor.lo - shift;
        for (unsigned i = 0; i < rates; ++i, bound -= anchor.line) {
            if (bound > epochs[i].lo)
                epochs[i].lo = bound;
            else if (ordered)
                break;
        }
    }
    if (anchor.hi != INT32_MAX) {
        int32_t bound = anchor.hi - shift - anchor.line * (int32_t)(rates - 1);
        for (unsigned i = rates; i-- > 0; bound += anchor.line) {
            if (bound < epochs[i].hi)
                epochs[i].hi = bound;
            else if (ordered)
                break;
        }
    }
}

static bool sri_bank_read(const struct sri_row *row)
{
    const struct sbe_row *const tap = &row->visit.base.tap;
    return tap->arm == SRI_BANK_READ && !sri_missed_bank(tap);
}

static void sri_bank_constraints(struct sri_envelope *epochs, unsigned rates, int32_t first,
                                 const struct sri_row *row, uint32_t base)
{
    const struct sop_precise_row *const r = &row->visit;
    const struct sbe_trace *const t = &r->base.tap.trace;
    for (unsigned i = 0; i < SBE_PREFETCH; ++i)
        sri_apply(epochs, rates, first, sri_anchor(&t->pre[i], base, sri_line(base, t->pre[i].hi)));
    if (sri_bank_read(row)) {
        const int32_t line = row->line;
        const bool next = !!(r->base.tap.sample & BANK) == r->base.tap.bank;
        const int open = sop2_issue_quarters(r) + 2; /* LW is in the branch delay slot. */
        const int close = 2 * (int)(r->clock.close_second - t->release.hi - 1);
        const int32_t lo = next ? INT32_MIN : sri_tick(base, t->release.lo, line, open) - line;
        const int32_t hi = next ? sri_tick(base, t->release.hi, line, close) + line : INT32_MAX;
        sri_apply(epochs, rates, first, (struct rsa_clock_anchor){line, lo, hi});
    }
    for (unsigned i = 0; i < SBE_POSTFETCH; ++i)
        sri_apply(epochs, rates, first, sri_anchor(&t->post[i], base, sri_line(base, t->post[i].hi)));
}

static int32_t sri_round(int32_t scaled, bool upper)
{
    const int32_t part = scaled % RSA_DRIFT_SCALE;
    return scaled / RSA_DRIFT_SCALE + (upper ? part > 0 : -(part < 0));
}

/* ROS1 measured an RI read's six return slots relative to its visible
   cutoff. Fit that epoch independently of the physical BANK brackets:
   they share a clock rate and may have a fixed sampling bias. */
static bool sri_cutoff_anchor(struct rsa_clock_anchor *anchor, const struct sri_row *row,
                              uint32_t base)
{
    const struct sop_precise_row *const r = &row->visit;
    const struct sbe_row *const tap = &r->base.tap;
    const unsigned residue = (r->clock.phase + 1) % 3;
    const int open_half = r->clock.open_second - r->clock.open_first - 1;
    const int close_half = r->clock.close_second - tap->trace.release.hi - 1;
    const int clocks = 2 * (int)(tap->trace.release.hi - tap->trace.release.lo) + close_half - open_half - 1;
    const int extra = clocks - (25 + (residue == 1));
    const bool next = !!(tap->sample & BANK) == tap->bank;
    struct ros_span span[2];
    if (ros_spans(span, residue, extra, true, next, false) != 1)
        return false;
    const int32_t line = row->line;
    const int correction = (residue == 1) - (residue == 2);
    const int32_t issue = sri_tick(base, tap->trace.release.lo, line, 2 * (open_half + 2) + correction);
    const int32_t lo = span[0].hi == ROS_FUTURE ? INT32_MIN : issue - span[0].hi * RSA_DRIFT_SCALE - line;
    const int32_t hi = span[0].lo == ROS_PAST ? INT32_MAX : issue - span[0].lo * RSA_DRIFT_SCALE + line;
    *anchor = (struct rsa_clock_anchor){line, lo, hi};
    return true;
}

static bool sri_compatible(struct sri_interval train, struct sri_interval held)
{
    return train.lo <= train.hi && held.lo <= held.hi &&
           train.lo <= held.hi && held.lo <= train.hi;
}

static void sri_fit_models(struct sri_fit_work *work, const struct sri_row *rows, unsigned count,
                           uint32_t base, int32_t first, unsigned rates, struct sri_fit *fit)
{
    const struct sri_interval unconstrained = {INT32_MIN, INT32_MAX};
    bool bad_cutoff[2] = {false, false};
    for (unsigned held = 0; held < 2; ++held) {
        work->bank[held].last_line = 0;
        work->cutoff[held].last_line = 0;
        for (unsigned i = 0; i < rates; ++i) {
            work->bank[held].epochs[i] = unconstrained;
            work->cutoff[held].epochs[i] = unconstrained;
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        const unsigned held = i % 5 == 4;
        const struct sri_row *const row = &rows[i];
        sri_bank_constraints(&work->bank[held], rates, first, row, base);
        if (sri_bank_read(row)) {
            struct rsa_clock_anchor anchor;
            if (sri_cutoff_anchor(&anchor, row, base))
                sri_apply(&work->cutoff[held], rates, first, anchor);
            else
                bad_cutoff[held] = true;
        }
    }

    fit->rate_lo = INT32_MAX;
    fit->rate_hi = INT32_MIN;
    for (unsigned i = 0; i < rates; ++i) {
        const int32_t drift = first + (int32_t)i;
        const struct sri_interval bank = work->bank[0].epochs[i];
        if (bank.lo > bank.hi)
            continue;
        ++fit->training;
        if (!sri_compatible(bank, work->bank[1].epochs[i]))
            continue;
        if (!fit->models)
            fit->rate_lo = drift;
        fit->rate_hi = drift;
        /* Holdouts reject rates, while projections use the intervals
           trained independently of the withheld rows. */
        work->bank_models[fit->models++] = (struct sri_model){drift, bank};
        const struct sri_interval cutoff = work->cutoff[0].epochs[i];
        if (bad_cutoff[0] || cutoff.lo == INT32_MIN || cutoff.hi == INT32_MAX || cutoff.lo > cutoff.hi)
            continue;
        ++fit->cutoff_training;
        if (bad_cutoff[1] || !sri_compatible(cutoff, work->cutoff[1].epochs[i]))
            continue;
        if (!fit->cutoff_models)
            fit->cutoff_rate_lo = drift;
        fit->cutoff_rate_hi = drift;
        work->cutoff_models[fit->cutoff_models++] = (struct sri_model){drift, cutoff};
    }
}

static int32_t sri_edge_at(const struct sri_model *model, int32_t line, bool upper)
{
    return (upper ? model->epoch.hi : model->epoch.lo) + line * model->drift;
}

/* The training upper edge is a minimum of affine bounds, so its
   projection is concave in drift. The lower edge is convex. In either
   case the surviving rates are ordered and the extremum is unimodal. */
static int32_t sri_extreme_edge(const struct sri_model *models, unsigned count, int32_t line,
                                bool upper)
{
    unsigned lo = 0, hi = count - 1;
    while (lo < hi) {
        const unsigned mid = lo + (hi - lo) / 2;
        const int32_t here = sri_edge_at(&models[mid], line, upper);
        const int32_t next = sri_edge_at(&models[mid + 1], line, upper);
        if (upper ? here < next : here > next)
            lo = mid + 1;
        else
            hi = mid;
    }
    return sri_edge_at(&models[lo], line, upper);
}

static struct sri_interval sri_projection(const struct sri_model *models, unsigned count,
                                          int32_t point, int32_t line)
{
    return (struct sri_interval){
        sri_round(point - sri_extreme_edge(models, count, line, true) - line, false),
        sri_round(point - sri_extreme_edge(models, count, line, false) + line, true),
    };
}

static void sri_project(struct sri_row *rows, unsigned count, uint32_t base,
                        const struct sri_fit_work *work, struct sri_fit *fit)
{
    for (unsigned i = 0; i < count; ++i) {
        struct sri_row *const row = &rows[i];
        const struct sop_precise_row *const r = &row->visit;
        const int32_t line = row->line;
        const int adjustment = r->base.tap.arm == SRI_BANK_READ ? 2 : 0;
        const int32_t point = sri_tick(base, r->base.tap.trace.release.lo, line,
                                       sop2_issue_quarters(r) + adjustment);
        const struct sri_interval bank = sri_projection(work->bank_models, fit->models, point, line);
        row->release_lo = bank.lo;
        row->release_hi = bank.hi;
        const unsigned width = bank.hi - bank.lo;
        if (width > fit->width)
            fit->width = width;
        if (fit->cutoff_models) {
            const struct sri_interval cutoff = sri_projection(work->cutoff_models, fit->cutoff_models,
                                                               point, line);
            row->cutoff_lo = cutoff.lo;
            row->cutoff_hi = cutoff.hi;
            const unsigned cutoff_width = cutoff.hi - cutoff.lo;
            if (cutoff_width > fit->cutoff_width)
                fit->cutoff_width = cutoff_width;
        }
    }
}

static bool sri_fit_epoch(struct sri_row *rows, unsigned count, struct sri_fit *fit)
{
    const uint32_t base = rows[0].visit.base.tap.trace.pre[0].lo;
    struct rsa_clock_anchor bounds[SBE_PREFETCH + SBE_POSTFETCH];
    unsigned view[2][2] = {{0}};
    for (unsigned i = 0; i < count; ++i) {
        struct sri_row *const row = &rows[i];
        const struct sbe_row *const tap = &row->visit.base.tap;
        const struct sbe_trace *const t = &tap->trace;
        row->line = 1 + sri_line(base, t->pre[SBE_PREFETCH - 1].hi);
        if (row->line < SBE_PREFETCH || row->line > UINT16_MAX || sri_line(base, t->post[SBE_POSTFETCH - 1].hi) > UINT16_MAX)
            return false;
        if (i == 0)
            for (unsigned j = 0; j < SBE_PREFETCH; ++j)
                bounds[j] = sri_anchor(&t->pre[j], base, sri_line(base, t->pre[j].hi));
        if (i == count - 1)
            for (unsigned j = 0; j < SBE_POSTFETCH; ++j)
                bounds[SBE_PREFETCH + j] = sri_anchor(&t->post[j], base, sri_line(base, t->post[j].hi));
        if (tap->arm == SRI_BANK_READ && !sri_missed_bank(tap))
            view[i % 5 == 4][tap->bank] |= 1u << !!(tap->sample & BANK);
    }
    if (view[0][0] != 3 || view[0][1] != 3 || view[1][0] != 3 || view[1][1] != 3)
        return false;
    int32_t low, high;
    if (!rsa_drift_bounds(bounds, ARRAY_COUNT(bounds), &low, &high))
        return false;
    struct sri_fit_work *const work = (void *)ACCU_SCRATCH(memory_dma);
    sri_fit_models(work, rows, count, base, low, high - low + 1, fit);
    if (!fit->models)
        return false;
    sri_project(rows, count, base, work, fit);
    return true;
}

static void sri_score(struct sbe_packet *p, struct sri_row *rows)
{
    unsigned flanks[2] = {0};
    for (unsigned i = 0; i < SRI_ROWS; ++i) {
        struct sri_row *const row = &rows[i];
        struct sop_precise_row *const r = &row->visit;
        struct sbe_row *const tap = &r->base.tap;
        if (tap->arm == SRI_BANK_READ)
            continue;
        const int32_t marker = sop2_marker_close(r);
        const unsigned cell = sri_order(p->profile, i, SRI_ROWS) - SRI_STROBES / 2;
        const unsigned group = cell / (2 * SRI_ARMS);
        const unsigned control = SRI_STROBES / 2 + 2 * group * SRI_ARMS + (tap->bank ^ (group & 1));
        const int32_t delta = marker - sop2_marker_close(&rows[sri_order(p->profile, control, SRI_ROWS)].visit);
        if (delta < -4 || delta > 4 || (tap->arm == SRI_ACTIVE && marker != (r->clock.phase == 2 ? 1072 : 1068)))
            tap->errors |= SWR_BAD_MARKER;

        /* The common control bounds the Cause marker, including its
           publication delay. Move that window by the known RSP slot
           distance. Never constrain the clock fit with a length value. */
        if (tap->arm >= SRI_LEN12 && tap->arm <= SRI_LEN28 && !sri_missed_bank(tap)) {
            const int32_t offset = 3 * ((int32_t)(r->base.pad + r->base.slot) - SOP_MARKER_SLOT);
            const int32_t lo = row->cutoff_lo + marker - 4 + offset;
            const int32_t hi = row->cutoff_hi + marker + offset;
            if (hi <= SRI_OLD_CEILING) {
                flanks[tap->bank] |= 1;
                if (tap->sample != 0)
                    tap->errors |= SOP_BAD_CUT;
            } else if (lo >= SRI_NEW_FLOOR) {
                flanks[tap->bank] |= 2;
                if (tap->sample != 0xff8)
                    tap->errors |= SOP_BAD_CUT;
            }
        }
        if (tap->arm >= SRI_BUSY20 && tap->arm <= SRI_BUSY28 && tap->sample != 1)
            tap->errors |= BAD_BUSY;
        if (tap->arm >= SRI_DATA20 && tap->sample != GUARD)
            tap->errors |= BAD_SAMPLE_DATA;
        p->errors |= tap->errors;
    }
    if (flanks[0] != 3 || flanks[1] != 3)
        p->errors |= SRI_BAD_CUTOFF;
}

static void sri_run(struct accu_result *result, unsigned profile, bool acceptance)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool service = profile == SPS_FORWARD || profile == SPS_REVERSE;
    const bool bracket = acceptance || profile >= SRL_FORWARD;
    const bool prefix = profile == SRP_FORWARD || profile == SRP_REVERSE;
    const bool needs_alt = !acceptance && (service || bracket);
    volatile uint32_t *const alt = needs_alt ? accu_expansion_workspace(SWB_ALT_SOURCE, 8) : NULL;
    if (needs_alt && !alt) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *const mask = (void *)0xa430000cu;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    *mask = 0x5556;

    struct sbe_packet *const p = UncachedAddr(&PACKET);
    struct sri_row *const rows = (void *)p->rows;
    const unsigned count = acceptance ? SRI_STROBES + sra_cohorts(profile) * sra_cases(profile) :
                           prefix ? SRP_ROWS : bracket ? SRL_ROWS : SRI_ROWS;
    struct srl_reads *const reads = (void *)(rows + count);
    struct sri_fit fit = {0};
    *p = (struct sbe_packet){
        .magic = acceptance ? SRA_MAGIC : prefix ? SRP_MAGIC : bracket ? SRL_MAGIC : service ? SPS_MAGIC : SRI_MAGIC,
        .version = acceptance ? 2 : bracket ? 1 : service ? 3 : 2, .profile = profile,
        .expected = count,
        .stride = sizeof(*rows), .period = SBE_REFRESH_PERIOD, .source = SOURCE,
        .destination = RESPONSE_DESTINATION, .offer_pc = 4 * (sbe_rsp_offer - sbe_rsp),
        .sample_pc = 4 * (sbe_rsp_slots - sbe_rsp), .end_pc = 4 * (sbe_rsp_end - sbe_rsp - 1),
        .code = (uintptr_t)CODE, .release_pc = (uintptr_t)CODE + 4 * (sop_exact_store - sbe_cpu),
    };
    if (service)
        p->end_pc += 4 * (SPS_FIXED_SLOT - SOP_MARKER_SLOT);
    if (bracket)
        p->end_pc += 4 * SRL_TAPS;
    p->dram_pc = p->offer_pc - 4;
    if (!address_video(false) || !address_video_guard(device_state(), false)) {
        p->errors = BAD_VIDEO;
        goto finish;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->vi_before[i] = vi[i];
    vi[4] = 0;
    sync_bus();
    fit.idle_mi = *mi;
    p->initial_ri = *ri;
    if ((fit.idle_mi & (SWR_MI_SP | SWR_MI_VI)) || !(p->initial_ri & REFRESH_ENABLE) ||
        !accu_rdp_entry_phase(&fit.origin) || !sri_install_bank()) {
        p->errors = BAD_SETUP;
        goto finish;
    }
    if (alt) {
        data_cache_hit_writeback_invalidate((void *)alt, 16);
        volatile uint32_t *const bus = UncachedAddr(alt);
        bus[0] = tag(0);
        bus[1] = tag(1);
    }
    enum { BANK_IMAGE, SP_IMAGE, RETIRED_IMAGE } image = BANK_IMAGE;
    install_rsp(p->dram_pc);
    if (!service)
        sop_install_runway();
    for (unsigned i = 0; i < p->expected; ++i) {
        struct sri_row *const row = &rows[i];
        const unsigned cell = sri_order(profile, i, p->expected);
        uint32_t source = SOURCE;
        if (service)
            source = sps_plan(row, cell);
        else if (acceptance)
            sra_plan(row, cell, profile);
        else if (prefix)
            source = srp_plan(row, cell);
        else if (bracket)
            source = srl_plan(row, cell);
        else
            sri_plan(row, cell);
        const unsigned arm = row->visit.base.tap.arm;
        const unsigned next_image = arm == SRI_BANK_READ ? BANK_IMAGE :
                                    service && sps_retirement(arm) ? RETIRED_IMAGE : SP_IMAGE;
        if (next_image != image) {
            if (!(next_image == BANK_IMAGE ? sri_install_bank() :
                  service ? sps_install(next_image == RETIRED_IMAGE) : sop2_install(SOP_CPU_LENGTH))) {
                p->errors |= BAD_SETUP;
                break;
            }
            image = next_image;
        }
        ++p->count;
        row->visit.base.tap.errors = sri_sample(&row->visit, p, &fit, source, bracket ? &reads[i] : NULL);
        p->errors |= row->visit.base.tap.errors;
        if (row->visit.base.tap.errors & (BAD_SETUP | BAD_STOP | BAD_STAMP | BAD_PHASE | SOP_BAD_OPEN | SRI_BAD_BANK))
            break;
    }
finish:
    for (unsigned i = 0; i < 14; ++i)
        p->vi_after[i] = vi[i];
    p->final_ri = *ri;
    if (!address_video_guard(device_state(), false) || p->vi_before[7] != 3093 ||
        p->vi_after[7] != p->vi_before[7] || ((p->initial_ri ^ p->final_ri) & ~BANK))
        p->errors |= BAD_VIDEO;
    if (p->count != p->expected)
        p->errors |= BAD_SETUP;
    if (!p->errors && !sri_fit_epoch(rows, p->count, &fit))
        p->errors |= SRI_BAD_FIT;
    if (!p->errors && (!fit.cutoff_models || fit.cutoff_width > 24))
        p->errors |= SRI_BAD_CUTOFF;
    if (!p->errors) {
        if (service)
            sps_score(p, rows);
        else if (acceptance)
            sra_score(p, rows, reads);
        else if (prefix)
            srp_score(p, rows);
        else if (bracket)
            srl_score(p, rows);
        else
            sri_score(p, rows);
    }
    size_t bytes = sizeof(*p) + p->count * sizeof(*rows);
    if (bracket) {
        memmove((uint8_t *)p + bytes, reads, p->count * sizeof(*reads));
        bytes += p->count * sizeof(*reads);
    }
    memcpy((uint8_t *)p + bytes, &fit, sizeof fit);
    if (service)
        accu_exact_scored(result, p->errors, SWR_BAD_MARKER | SOP_BAD_CUT | BAD_SAMPLE_LEN);
    else
        accu_exact(result, p->errors, 0);
    accu_probe_capture(acceptance ? SRA_ID : SOP_ID, p, bytes + sizeof fit);
}

static void sri_scope(struct accu_result *result, unsigned profile)
{
    sri_run(result, profile, false);
}

static void sp_length_acceptance(struct accu_result *result)
{
    sri_run(result, accu_test_argument(), true);
}

static const struct accu_parameter_range sra_ranges[] = {
    {SRA_FIRST, SRA_LAST, 1, "Isolated SP length edge, far and across BANK, forward/reverse"},
};
static const struct accu_parameters sra_parameters = {.ranges = sra_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4123 = {.parameters = &sra_parameters};
