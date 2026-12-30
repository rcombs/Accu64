#include "ifetch_sp_train_layout.h"

/* Repeated SMT1-shaped trips with free-running Count and normal refresh.
   No observer executes inside the backedge. The nearest independent
   BANK witnesses before and after each train identify the clock. */
enum {
    SML_FORWARD = 0x120, SML_REVERSE, SML_SPACED_FORWARD, SML_SPACED_REVERSE,
    SML_ROT_FORWARD, SML_ROT_REVERSE, SML_ROT_SPACED_FORWARD, SML_ROT_SPACED_REVERSE,
    SML_ROT_SEAM_FORWARD, SML_ROT_SEAM_REVERSE, SML_ROT_ENDS_FORWARD, SML_ROT_ENDS_REVERSE,
    SML_ARMS = 3, SML_MARKERS = 4, SML_LINE = 2979, SML_MAX_EDGES = 258,
    SML_STALL_WORDS = (SML_MAX_EDGES + 32) / 32,
};
enum { SML_FETCH, SML_LOAD, SML_MIXED };
static const uint16_t sml_ages[] = {580, 1210, 1270, 1956};
static const uint16_t sml_lengths[] = {0, 8, 64, 256};
enum {
    SML_QUIET = SML_ARMS * 2 * SCR_PHASES,
    SML_ACTIVE = SML_ARMS * (sizeof sml_ages / sizeof *sml_ages) * (sizeof sml_lengths / sizeof *sml_lengths) * 2,
    SML_SHORT_MIXED = 4,
    SML_ROWS = SML_QUIET + SML_ACTIVE + SML_SHORT_MIXED,
};
struct sml_row {
    struct scs_row run;
    uint32_t age, length;
    struct dsr_clock_marker before[SML_MARKERS], after[SML_MARKERS];
    uint32_t words[8];
    uint32_t rank, after_rank;
    int32_t next_edge[2];
    int32_t period_lo, period_hi;
    uint32_t stalls[SML_STALL_WORDS];
};
struct sml_packet {
    struct spa_header header;
    uint32_t expected, complete, stride, origin, horizontal, leap, vertical, video, ri;
    struct sml_row rows[SML_ROWS];
};
#define SML_PACKET (*(struct sml_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t sml_body[], sml_slots[];

_Static_assert(sizeof SML_PACKET <= 0x40000 && sizeof SML_PACKET <= ACCU_probe_packet_BYTES &&
               sizeof(struct sml_row) == 1916 && offsetof(struct sml_packet, rows) == 100 &&
               SML_DEST + 8 < SML_SOURCE - 4 && SML_SOURCE + 8 < SCR_IMEM,
               "SML1 mailbox and disjoint IMEM fixture");

static unsigned sml_stride(unsigned arm)
{
    return 30 * SML_TRIP + (arm == SML_FETCH ? 0 : SMT_LOAD_COST) +
           (arm == SML_MIXED ? SMT_STORE_COST : 0);
}

static int sml_quiet(const struct scs_row *r)
{
    /* SCS1 and SMT1 supply the per-trip costs. The two quiet lengths
       check the caller's fixed entry and return cost independently. */
    return 482 + smt_launch_bias(r->phase) + sml_stride(r->arm) * r->count;
}

static void sml_coordinates(struct sml_row *row, unsigned cell)
{
    struct scs_row *const r = &row->run;
    r->pc = SCR_IMEM;
    r->source = SML_SOURCE;
    if (cell < SML_QUIET) {
        row->age = sml_ages[0];
        r->phase = cell % SCR_PHASES;
        r->count = 1 + cell / SCR_PHASES % 2;
        r->arm = cell / (2 * SCR_PHASES);
        row->length = UINT32_MAX;
        return;
    }
    if (cell >= SML_QUIET + SML_ACTIVE) {
        /* The first scout's shortest mixed exclusion was in the late
           launch. Close after one or two lines in independent visits. */
        const unsigned cut = cell - SML_QUIET - SML_ACTIVE;
        r->phase = 2 + 3 * (cut & 1);
        r->arm = SML_MIXED;
        row->age = sml_ages[sizeof sml_ages / sizeof *sml_ages - 1];
        row->length = 1 + cut / 2;
        r->count = (2 * SML_LINE * row->length) / sml_stride(r->arm);
        return;
    }
    cell -= SML_QUIET;
    const unsigned age = cell / 2 % (sizeof sml_ages / sizeof *sml_ages);
    const unsigned span = cell / (2 * (sizeof sml_ages / sizeof *sml_ages)) %
                          (sizeof sml_lengths / sizeof *sml_lengths);
    r->arm = (cell / 2) / ((sizeof sml_ages / sizeof *sml_ages) * (sizeof sml_lengths / sizeof *sml_lengths));
    r->phase = (age + 3 * ((cell & 1) ^ (span & 1))) % SCR_PHASES;
    row->age = sml_ages[age];
    row->length = sml_lengths[span];
    r->count = row->length ? (2 * SML_LINE * row->length) / sml_stride(r->arm) : 4;
}

static void sml_verify(struct sml_row *row, const uint32_t *code, unsigned words)
{
    struct scs_row *const r = &row->run;
    for (unsigned i = 0; i < words; ++i)
        if (((volatile const uint32_t *)SCR_IMEM)[i] != code[i])
            r->flags |= SCR_BAD_CODE;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t stored = ((volatile const uint32_t *)(SML_DEST - 4))[i];
        const uint32_t loaded = ((volatile const uint32_t *)(SML_SOURCE - 4))[i];
        const uint32_t expected = r->arm == SML_MIXED && i == 1 ? SCR_PRIME_WORD :
                                  r->arm == SML_MIXED && i == 2 ? SMT_SECOND_DATA : scs_word(i);
        row->words[i] = stored;
        row->words[4 + i] = loaded;
        if (stored != expected || loaded != scs_word(4 + i))
            r->flags |= SCR_BAD_WORD;
    }
    if (r->terminal || r->s.marker != SCR_TAG ||
        r->s.gpr != (r->arm == SML_FETCH ? SML_POISON1 : scs_word(5)) ||
        r->s.late != (r->arm == SML_FETCH ? SML_POISON2 : scs_word(6)))
        r->flags |= SCR_BAD_WORD;
}

static bool sml_mark(struct dsr_clock_marker *marks, const struct sml_packet *p, unsigned first)
{
    for (unsigned i = 0; i < SML_MARKERS; ++i)
        if (!local_mark_at(&marks[i], (first + i) % SCR_PHASES, -11 + (int)i, p->origin, SML_LINE, p->ri))
            return false;
    return true;
}

static struct local_bound sml_bank_bound(uint32_t lo, uint32_t hi, uint32_t base, unsigned rank)
{
    const uint32_t expected = base + SML_LINE * rank;
    return (struct local_bound){.lo = 4 * (int32_t)(lo - expected) - 8,
                               .hi = 4 * (int32_t)(hi - expected) + 8, .line = rank};
}

static bool sml_marker_bound(struct local_bound *bound, const struct dsr_clock_marker *mark,
                             uint32_t base, uint32_t *prior, unsigned *rank)
{
    for (unsigned i = 0; i < RCS_PRE_COUNT; ++i)
        if (!local_label(mark->pre[i].hi, prior, rank, SML_LINE))
            return false;
    if (!local_bound(bound, mark, base, SML_LINE, *rank + 1, false))
        return false;
    for (unsigned i = 0; i < RCS_POST_COUNT; ++i)
        if (!local_label(mark->post[i].hi, prior, rank, SML_LINE))
            return false;
    return true;
}

static struct local_bound sml_project(const struct local_bound *bounds, unsigned used,
                                      const struct ros_rates *rates, unsigned rank)
{
    struct local_bound edge = {.lo = INT32_MIN, .hi = INT32_MAX, .line = rank};
    for (unsigned i = 0; i < used; ++i)
        local_intersect(&edge, &bounds[i], rates, rank);
    return edge;
}

static bool sml_stall(int slot, unsigned arm, bool spaced)
{
    if (slot < 0)
        return smt_exposed((slot % 20 + 20) % 20);

    slot %= 2 * sml_stride(arm) / 3;
    if (arm != SML_MIXED)
        return slot < 20 ? smt_exposed(slot) : smt_stalls(slot, arm == SML_LOAD ? SMT_LOADS : 0, false);
    if (!spaced)
        return smt_stalls(slot, SMT_STORES | SMT_LOADS, false);

    /* Move the second store's windows and the LW pair by one ALU.
       The translated mixed windows are a composition hypothesis. */
    if (slot < 92)
        return slot == 26 || slot == 27 || slot == 34 || slot == 46 || slot == 47 || slot == 54 ||
               slot == 65 || slot == 66 || slot == 80;
    return smt_stalls(slot - 12, SMT_LOADS, true);
}

static bool sml_predict(struct sml_row *row, const struct local_bound *bounds, unsigned used,
                        const struct ros_rates *rates, uint32_t base, bool spaced)
{
    const struct scs_row *const r = &row->run;
    const struct scr_sample *const s = &r->s;
    const int opening_half = s->open[1] - s->open[0] - 1;
    const int quiet = sml_quiet(r);
    const int bias = smt_launch_bias(r->phase);
    bool live[SML_MAX_EDGES + 1] = {true};
    unsigned last = 0;
    for (unsigned n = 0; n <= SML_MAX_EDGES; ++n) {
        const unsigned rank = row->rank + 1 + n;
        const struct local_bound edge = sml_project(bounds, used, rates, rank);
        const int opening = 4 * (int32_t)(base + rank * SML_LINE - s->open[2]) - 2 * opening_half;
        const int lo = edge.lo + opening, hi = edge.hi + opening;
        bool next[SML_MAX_EDGES + 1] = {false};
        unsigned right = 0;
        bool more = false;
        for (unsigned k = 0; k <= last; ++k) {
            if (!live[k])
                continue;
            const int prior = 3 * (int)k;
            const int finish = 2 * (quiet + prior);
            if (hi >= finish)
                row->stalls[k / 32] |= UINT32_C(1) << (k % 32);
            if (lo > finish)
                continue;

            const int left_slot = smt_edge_slot(lo - 2 * (bias + prior));
            const int upper = hi < finish ? hi : finish;
            const int right_slot = smt_edge_slot(upper - 2 * (bias + prior));
            for (int slot = left_slot; slot <= right_slot; ++slot) {
                const unsigned step = k + sml_stall(slot, r->arm, spaced);
                if (step > SML_MAX_EDGES)
                    return false;
                next[step] = true;
                if (step > right)
                    right = step;
                more = true;
            }
        }
        if (!more)
            return true;
        memcpy(live, next, (right + 1) * sizeof live[0]);
        last = right;
    }
    return false;
}

struct sml_fit {
    struct local_bound bounds[2 * SML_MARKERS + 3];
    struct ros_rates rates;
    uint32_t base;
    unsigned used;
};

static bool sml_before_clock(const struct sml_row *row, struct sml_fit *fit,
                             uint32_t *prior, unsigned *rank)
{
    fit->base = *prior = row->before[0].pre[0].lo;
    *rank = 0;
    fit->used = 0;
    fit->bounds[fit->used++] = sml_bank_bound(fit->base, row->before[0].pre[0].hi, fit->base, 0);
    for (unsigned i = 0; i < SML_MARKERS; ++i)
        if (!sml_marker_bound(&fit->bounds[fit->used++], &row->before[i], fit->base, prior, rank))
            return false;
    const struct dsr_clock_read last = row->before[SML_MARKERS - 1].post[RCS_POST_COUNT - 1];
    fit->bounds[fit->used++] = sml_bank_bound(last.lo, last.hi, fit->base, *rank);
    return true;
}

static bool sml_fit_rates(struct sml_fit *fit)
{
    const struct local_bound *const bounds = fit->bounds;
    struct ros_rates rates = {0};
    for (unsigned i = 0; i < fit->used; ++i)
        for (unsigned j = 0; j < fit->used; ++j)
            if (bounds[i].lo != INT32_MIN && bounds[j].hi != INT32_MAX &&
                !ros_limit(&rates, bounds[i].lo, bounds[i].line, bounds[j].hi, bounds[j].line, false))
                return false;
    fit->rates = rates;
    return rates.low.denominator && rates.high.denominator;
}

static bool sml_fit_clock(struct sml_row *row, struct sml_fit *fit, unsigned guard_lead)
{
    const struct scr_sample *const s = &row->run.s;
    struct local_bound *const bounds = fit->bounds;
    uint32_t prior;
    unsigned rank;
    if (!sml_before_clock(row, fit, &prior, &rank))
        return false;
    const uint32_t base = fit->base;
    /* In completed visits the launch bracket supersedes the before-only
       anchor. Keep the legacy clock constraints for existing selectors. */
    unsigned used = fit->used - 1;
    if (!local_label(s->edge[1], &prior, &rank, SML_LINE))
        return false;
    row->rank = rank + guard_lead;
    bounds[used++] = sml_bank_bound(s->edge[0], s->edge[1], base, rank);
    for (unsigned i = 0; i < SML_MARKERS; ++i)
        if (!sml_marker_bound(&bounds[used++], &row->after[i], base, &prior, &rank))
            return false;
    row->after_rank = rank;
    const struct dsr_clock_read last = row->after[SML_MARKERS - 1].post[RCS_POST_COUNT - 1];
    bounds[used++] = sml_bank_bound(last.lo, last.hi, base, rank);

    fit->used = used;
    if (!sml_fit_rates(fit))
        return false;
    const struct local_bound edge = sml_project(bounds, used, &fit->rates, row->rank + 1);
    const int32_t relative = 4 * (int32_t)(base + edge.line * SML_LINE - s->open[2]) -
                             2 * (int32_t)(s->open[1] - s->open[0] - 1);
    row->next_edge[0] = edge.lo + relative;
    row->next_edge[1] = edge.hi + relative;
    row->period_lo = 4 * SML_LINE + local_delta(fit->rates.low, 1, false);
    row->period_hi = 4 * SML_LINE + local_delta(fit->rates.high, 1, true);
    return edge.lo <= edge.hi && row->period_lo > 0 && row->next_edge[0] > 0 &&
           row->next_edge[1] < row->period_hi;
}

static bool sml_clock(struct sml_row *row, bool spaced, bool predict)
{
    struct sml_fit fit;
    return sml_fit_clock(row, &fit, 0) &&
           (!predict || sml_predict(row, fit.bounds, fit.used, &fit.rates, fit.base, spaced));
}

static void sml_stage_visit(const uint32_t *code, unsigned words)
{
    volatile uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < words; ++i)
        imem[i] = code[i];
    for (unsigned i = 0; i < 4; ++i) {
        ((volatile uint32_t *)(SML_DEST - 4))[i] = scs_word(i);
        ((volatile uint32_t *)(SML_SOURCE - 4))[i] = scs_word(4 + i);
    }
    __asm__ volatile("sync" ::: "memory");
}

static bool sml_launch_visit(struct sml_packet *p, struct sml_row *row, const uint32_t *code, unsigned words)
{
    struct scs_row *const r = &row->run;
    sml_stage_visit(code, words);
    /* Convert the physical target age into the common caller's dwell.
       The packet reports the independently fitted age of every launch. */
    const unsigned dwell = row->age - 58;
    local_patch(0, dwell);
    __asm__ volatile("sync" ::: "memory");
    if (!sml_mark(row->before, p, r->phase)) {
        r->flags = LOCAL_BAD_MARKER;
        return false;
    }
    SCR_LIVE.sample = (struct scr_sample){.seed = r->count};
    r->sp[0] = *cbi_sp_status;
    r->pi[0] = *PI_STATUS;
    if (!cbi_halted(r->sp[0]) || r->pi[0] & 15 || accu_refresh_devices_busy()) {
        r->flags = SCR_BAD_SETUP;
        return false;
    }
    scs_launch(r->pc, p->origin, r->phase);
    if (!scs_collect_timing(r, p->origin, dwell))
        return false;
    if (!sml_mark(row->after, p, r->phase + 3))
        r->flags |= LOCAL_BAD_MARKER;
    return true;
}

static void sml_execute(struct sml_packet *p, struct sml_row *row, const uint32_t *code, unsigned words)
{
    if (sml_launch_visit(p, row, code, words))
        sml_verify(row, code, words);
}

static void sml_measure(struct sml_packet *p, struct sml_row *row)
{
    struct scs_row *const r = &row->run;
    const bool spaced = p->header.profile >= SML_SPACED_FORWARD;
    uint32_t code[SCR_BODY_BYTES / 4];
    memcpy(code, sml_body, sizeof code);
    if (r->arm == SML_MIXED) {
        code[SML_PREFIX + SML_SW1] = sml_slots[0];
        code[SML_PREFIX + SML_SW2 + spaced] = sml_slots[1];
    }
    if (r->arm != SML_FETCH) {
        const unsigned shift = spaced && r->arm == SML_MIXED;
        code[SML_PREFIX + SML_LW1 + shift] = sml_slots[2];
        code[SML_PREFIX + SML_LW2 + shift] = sml_slots[3];
    }
    sml_execute(p, row, code, sizeof code / sizeof *code);
}

static void sml_capture(struct accu_result *result)
{
    struct sml_packet *const p = &SML_PACKET;
    if (p->complete != p->expected)
        p->header.flags |= SCR_BAD_SETUP;
    const bool spaced = p->header.profile >= SML_SPACED_FORWARD;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sml_row *const row = &p->rows[i];
        if (row->run.flags)
            continue;
        if (!sml_clock(row, spaced, true)) {
            row->run.flags |= LOCAL_BAD_FIT;
        } else if (row->run.arm != SML_MIXED) {
            const int extra = (int)row->run.clocks - sml_quiet(&row->run);
            const unsigned count = (unsigned)extra / 3;
            if (extra < 0 || extra % 3 || count > SML_MAX_EDGES ||
                !(row->stalls[count / 32] & (UINT32_C(1) << (count % 32))))
                row->run.flags |= SPA_BAD_APERTURE;
        }
        p->header.flags |= row->run.flags;
    }
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->complete; ++i) {
            const struct sml_row *const row = &p->rows[i];
            const struct scs_row *const r = &row->run;
            const int quiet = sml_quiet(r);
            if (row->length == UINT32_MAX || row->next_edge[0] > 2 * quiet + 8)
                accu_timing_check(result, r->clocks, quiet, quiet);
        }
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct sml_packet, rows) + p->complete * sizeof p->rows[0]);
}

#include "ifetch_sp_train_rotation.inc"
#include "ifetch_sp_cluster.inc"

static void sml_run(struct accu_result *result, unsigned profile)
{
    struct sml_packet *const p = &SML_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    const bool cluster = profile >= SCL_SHORT_FORWARD;
    const bool rotation = profile >= SML_ROT_FORWARD && !cluster;
    p->header = (struct spa_header){.magic = 0x534d4c31, .version = cluster ? 5 : rotation ? 4 : 3,
                                   .profile = profile, .elapsed = TICKS_READ()};
    p->expected = cluster ? scl_expected(profile) : rotation ? sml_rot_schedule(NULL, profile) : SML_ROWS;
    p->stride = sizeof p->rows[0];
    spa_snapshot(&p->header, 0);
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_after_cleanup(cluster ? scl_capture : rotation ? sml_rot_capture : sml_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        !local_prepare_clock(REFRESH_NTSC_TOTAL, &p->ri, &p->origin)) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }
    p->horizontal = refresh_read(0xa440001cu);
    p->leap = refresh_read(0xa4400020u);
    p->vertical = refresh_read(0xa4400018u);
    p->video = refresh_read(0xa4400000u);
    if (p->vertical != 525 || p->video || refresh_read(0xa4400024u) ||
        refresh_read(0xa4400028u) != 0x03ff0000u) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }
    refresh_write(SCR_PRIME | 0x20000000u, SCR_PRIME_WORD);
    accu_install_code((void *)(SCR_RUNNER + 4 * (scr_ledger_capture - scr_runner)), sac_taps, 8);
    if (cluster) {
        scl_run(p);
        return;
    }
    if (rotation) {
        sml_rot_run(p);
        return;
    }
    for (unsigned i = 0; i < SML_ROWS; ++i) {
        struct sml_row *const row = &p->rows[p->complete++];
        sml_coordinates(row, (profile - SML_FORWARD) & 1 ? SML_ROWS - 1 - i : i);
        sml_measure(p, row);
        p->header.flags |= row->run.flags;
    }
}
