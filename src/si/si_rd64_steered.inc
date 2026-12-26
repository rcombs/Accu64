#define RDS_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.354.si_rd64_steered")))

enum {
    RDS_MAGIC = 0x52445331, /* RDS1 */
    RDS_FIRST_AGE = 9, RDS_AGES = 5, RDS_CONTROLS = 1,
    RDS_ARMS = 2 * (RDS_AGES + RDS_CONTROLS), RDS_ROWS = 2 * RDS_ARMS,
    RDS_CUT_FIRST = 49, RDS_CUT_LAST = 56, RDS_CUT_EARLY_AGE = 10,
    RDS_CUT_SCAN = 2 * (RDS_CUT_LAST - RDS_CUT_FIRST + 1),
    RDS_CUT_ARMS = RDS_CUT_SCAN + 4, RDS_CUT_ROWS = 2 * RDS_CUT_ARMS,
    RDS_POSTED_VERSION = 13, RDS_POSTED_LONG = 1, RDS_POSTED_TREATMENTS = 4,
    RDS_POSTED_ARMS = RDS_POSTED_TREATMENTS * (RDS_CUT_LAST - RDS_CUT_FIRST + 1),
    RSS_VERSION = 14, RSS_OPERATIONS = 3, RSS_CUTS = 4, RSS_ARMS = 2 * RSS_OPERATIONS * RSS_CUTS,
    RDS_HISTORY_ENTRY = 1, RDS_GUARD_PHASE = 4, RDS_HISTORY_MASK = 0x0fffffff,
    RDS_SAMPLE = 64, RDS_LIVE_OFFSET = 0x10000, RDS_IMAGE_OFFSET = RDS_LIVE_OFFSET + 0x200,
    RSS_IMAGE_OFFSET = RDS_LIVE_OFFSET + 0x300,
    RDS_GUARD_POSITION = -3, RDS_RETIREMENT_WORDS = 148, RDS_RECOVERY_WORDS = 200,
    RDC_ROW_BYTES = 0x800,
    RDC_FINE_LO = 2 * 5421, RDC_FINE_HI = 2 * 5431 - 1,
    RDC_FINE_CUTS = RDC_FINE_HI - RDC_FINE_LO + 1,
    RDC_CUTS = RDC_FINE_CUTS + 5, RDC_PROMPT_PHASES = 6, RDC_PER_SCOPE = 3,
    RDC_DELAYED_SCOPES = (RDC_CUTS + RDC_PER_SCOPE - 1) / RDC_PER_SCOPE,
    RDC_SCOPES = RDC_DELAYED_SCOPES + RDC_PROMPT_PHASES / RDC_PER_SCOPE,
    RDC_ARMS = 2 * RDC_PER_SCOPE + 1,
    RDC_TERMINAL = 0, RDC_DESTINATION = 1, RDC_NEIGHBOR = 2,
    RDC_EDGE_WIDTH = 64, RDC_BANK_QUIET = 94, RDC_BANK_TAIL = 40,
    RDC_MAX_LINES = (PXS_LIMIT * 33 * SIR_PERIOD_COUNT) / (RDC_BANK_NOMINAL - 1) + 128,
    RDC_CALIBRATION_EDGES = 6,
};
struct rds_trace {
    uint32_t target, other, address, sentinel, payload, guard;
    uint32_t opening[3], reference[3], offer[3], steps, mask;
    uint32_t ri_before, ri_paused, ri_after, pause_start, pause_end;
    struct puc_edges rd;
    struct puc_ack ack;
    uint32_t first_poll, dram;
    union {
        struct { uint32_t neg[2], pos[2], value, load_flags, last_close; };
        struct { uint32_t load_open[3], load_close[3], load_value; };
    };
    uint32_t history[RDS_HISTORY_TAPS], recovery[RDS_RECOVERY_TAPS][3], resumed_ri;
    union { uint32_t load_at, admission, resume_bank; };
};
struct rds_row {
    uint32_t age, reverse, steered, observe, flags, fault, origin;
    uint32_t before_status, before_mi, after_status, after_mi;
    struct rds_trace trace;
    uint32_t packet[WORDS];
};
struct rdc_row {
    struct rds_row base;
    struct accu_refresh_edge bank;
    struct puc_ack upload_ack;
    struct accu_refresh_edge bank_after;
    uint32_t period_lo, period_hi;
};
struct rdc_live {
    _Alignas(16) struct rds_trace trace;
    uint32_t bank_origin, bank_period;
};
struct rds_legacy_live {
    struct rdc_live base;
    uint64_t saved_frame[10];
};
enum rss_operation { RSS_LOAD, RSS_RD, RSS_WR };
struct rss_trace {
    uint32_t destination, gate, operation;
    uint32_t first_return[3], offer[3], returned[3], value, first_poll;
    struct puc_edges edges;
    struct puc_ack ack;
    uint32_t dram, recovery[RSS_RECOVERY_TAPS][3];
};
struct rss_live {
    struct rds_legacy_live first;
    struct rss_trace second;
};
struct rss_row {
    struct rdc_row first;
    struct rss_trace second;
    uint32_t packet[ZONE_WORDS];
};
struct rdc_calibration {
    struct accu_refresh_edge edges[RDC_CALIBRATION_EDGES];
    uint32_t used, period_lo, period_hi;
};
struct rds_report {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, rd_pc, load_pc, poll_pc, source, destination, video;
    struct prb_group bridge;
    struct rdc_calibration calibration;
    struct rdc_row rows[];
};
_Static_assert(sizeof(struct rds_trace) == RDS_TRACE_SIZE &&
               sizeof(struct rdc_live) == RDC_LIVE_SIZE &&
               offsetof(struct rds_legacy_live, saved_frame) == RDS_SAVED_FRAME &&
               sizeof(struct rds_legacy_live) == RDS_LEGACY_LIVE_BYTES &&
               offsetof(struct rdc_live, bank_origin) == RDC_BANK_ORIGIN &&
               offsetof(struct rdc_live, bank_period) == RDC_BANK_PERIOD &&
               offsetof(struct rds_report, calibration) == 56 + sizeof(struct prb_group) &&
               offsetof(struct rds_trace, opening) == RDS_OPEN &&
               offsetof(struct rds_trace, reference) == RDS_REFERENCE &&
               offsetof(struct rds_trace, offer) == RDS_OFFER &&
               offsetof(struct rds_trace, ri_before) == RDS_RI_BEFORE &&
               offsetof(struct rds_trace, rd) == RDS_EDGES &&
               offsetof(struct rds_trace, ack) == RDS_ACK &&
               offsetof(struct rds_trace, neg) == RDS_NEG &&
               offsetof(struct rds_trace, history) == RDS_HISTORY &&
               offsetof(struct rds_trace, recovery) == RDS_RECOVERY &&
               offsetof(struct rds_trace, load_open) == RDC_LOAD_OPEN &&
               offsetof(struct rds_trace, load_close) == RDC_LOAD_CLOSE &&
               offsetof(struct rds_trace, load_value) == RDC_LOAD_VALUE &&
               offsetof(struct rds_trace, load_at) == RDC_LOAD_AT &&
               offsetof(struct rds_trace, resume_bank) == RDS_RESUME_BANK &&
               sizeof(struct rds_report) + RDS_CUT_ROWS * sizeof(struct rdc_row) <= RDS_LIVE_OFFSET &&
               sizeof(struct rds_report) + 2 * RDS_POSTED_ARMS * sizeof(struct rdc_row) <= RDS_LIVE_OFFSET &&
               sizeof(struct rds_report) + 2 * RDC_ARMS * sizeof(struct rdc_row) <= RDS_LIVE_OFFSET &&
               RDS_LIVE_OFFSET + RDS_LEGACY_LIVE_BYTES <= RDS_IMAGE_OFFSET &&
               RDS_IMAGE_OFFSET + RDS_CODE_BYTES <= ACCU_probe_packet_BYTES,
               "RDS1 live trace and capture layout");
_Static_assert(offsetof(struct rss_live, second) == RSS_DESTINATION &&
               offsetof(struct rss_live, second.offer) == RSS_OFFER &&
               offsetof(struct rss_live, second.edges) == RSS_EDGES &&
               offsetof(struct rss_live, second.recovery) == RSS_RECOVERY &&
               sizeof(struct rss_live) <= RSS_LIVE_BYTES &&
               RDS_LIVE_OFFSET + RSS_LIVE_BYTES <= RSS_IMAGE_OFFSET &&
               RSS_IMAGE_OFFSET + RDS_CODE_BYTES <= ACCU_probe_packet_BYTES &&
               sizeof(struct rds_report) + 2 * RSS_ARMS * sizeof(struct rss_row) <= RDS_LIVE_OFFSET,
               "RDS1 successor live workspace and packet layout");
_Static_assert((ACCU_si_scratch_OFFSET + offsetof(struct si_scratch, right)) % RDC_ROW_BYTES +
                   (WORDS + 1) * sizeof(uint32_t) <= RDC_ROW_BYTES,
               "The collision probe and its untouched control share an RDRAM row");
_Static_assert(RDC_SCOPE + 4 * (RDC_SCOPES - 1) == RDC_SCOPE_LAST,
               "The selector range covers every collision and prompt opening");
extern const uint32_t rds_image[], rds_end[], rds_rd[], rds_load[], rds_poll[];
extern const uint32_t rdc_image[], rdc_end[], rdc_rd[], rdc_load[], rdc_poll[];
extern const uint32_t rds_posted_image[], rds_posted_end[], rds_posted_rd[], rds_posted_load[], rds_posted_poll[];
extern const uint32_t rds_posted_gate[], rds_posted_long_slot[], rds_posted_long_store[];
extern const uint32_t rds_posted_windows[][RDS_POSTED_WORDS];
extern const uint32_t rss_image[], rss_end[], rss_rd[], rss_slot[], rss_poll[];
extern const uint32_t rss_store_rd[], rss_store_wr[];
typedef unsigned rds_runner(struct rds_trace *, uint32_t, uint32_t, unsigned);

static inline struct rds_row *rds_row_at(struct rds_report *p, unsigned i)
{
    return &p->rows[i].base;
}

static RDS_TEXT bool rdc_bank_edge(struct accu_refresh_edge *edge)
{
    return accu_refresh_bank_edge(edge) && edge->upper - edge->lower <= RDC_EDGE_WIDTH;
}

/* A missed BANK update adds whole horizontal periods. Admit the pair
   only when exactly one line count fits both endpoint brackets. */
static RDS_TEXT bool rdc_fit_period(struct accu_refresh_edge base, struct accu_refresh_edge edge,
                                    uint32_t *lo, uint32_t *hi)
{
    const uint64_t earliest = (uint64_t)(edge.lower - base.upper) << RDC_BANK_SHIFT;
    const uint64_t latest = (uint64_t)(edge.upper - base.lower) << RDC_BANK_SHIFT;
    const uint32_t lines = (earliest + *hi - 1) / *hi;
    if (!lines || lines != latest / *lo)
        return false;
    const uint32_t lower = earliest / lines, upper = (latest + lines - 1) / lines;
    if (lower > *lo)
        *lo = lower;
    if (upper < *hi)
        *hi = upper;
    return *lo <= *hi;
}

static RDS_TEXT bool rdc_calibrate(struct rdc_calibration *cal)
{
    if (!rdc_bank_edge(&cal->edges[cal->used++]))
        return false;
    const struct accu_refresh_edge base = cal->edges[0];
    uint32_t *const lo = &cal->period_lo, *const hi = &cal->period_hi;
    *lo = (RDC_BANK_NOMINAL - 1) << RDC_BANK_SHIFT;
    *hi = (RDC_BANK_NOMINAL + 1) << RDC_BANK_SHIFT;
    /* The early short baseline identifies the line count at each
       longer baseline. The last fit bounds drift over a PIF search. */
    unsigned lines = 256;
    for (unsigned i = 1; i < RDC_CALIBRATION_EDGES; ++i, lines *= 4) {
        while (count_now() - base.upper < lines * RDC_BANK_NOMINAL)
            ;
        struct accu_refresh_edge *const edge = &cal->edges[cal->used++];
        if (!rdc_bank_edge(edge) || !rdc_fit_period(base, *edge, lo, hi))
            return false;
    }
    const uint32_t error = RDC_EDGE_WIDTH / 2 +
                           (((*hi - *lo + 1) * RDC_MAX_LINES) >> (RDC_BANK_SHIFT + 1));
    return error <= 60;
}

static RDS_TEXT unsigned rdc_check(const struct rdc_row *visit, bool collision)
{
    const struct rds_row *const r = &visit->base;
    const struct rds_trace *const t = &r->trace;
    const struct puc_ack *const a = &visit->upload_ack;
    unsigned flags = 0;
    if (!puc_pending(a->status, a->mi, r->before_status & SI_ERROR, false) || a->hi - a->lo > 256)
        flags |= PRD_STATE;
    uint32_t lo = visit->period_lo, hi = visit->period_hi;
    const uint32_t period = lo + (hi - lo) / 2;
    const struct accu_refresh_edge bank = visit->bank;
    const uint32_t centre = bank.lower + (bank.upper - bank.lower) / 2;
    const uint32_t line = ((uint64_t)(t->pause_start - centre) << RDC_BANK_SHIFT) / period;
    const uint32_t last_upper = bank.upper + (((uint64_t)line * hi + 0xffff) >> RDC_BANK_SHIFT);
    const uint32_t next_lower = bank.lower + (((uint64_t)(line + 1) * lo) >> RDC_BANK_SHIFT);
    if (line > RDC_MAX_LINES || (int32_t)(t->pause_start - last_upper) < RDC_BANK_QUIET ||
        (int32_t)(next_lower - t->pause_start) < RDC_BANK_TAIL ||
        !rdc_fit_period(bank, visit->bank_after, &lo, &hi))
        flags |= PRD_PHASE;
    if (t->ri_paused != (t->ri_before ^ SIR_RI_ENABLE))
        flags |= PRD_PHASE;
    if (!collision)
        return flags;
    if (r->observe == RDC_TERMINAL) {
        if (t->load_open[0] || t->load_close[0] || t->load_value)
            flags |= RDS_SAMPLE;
    } else {
        const uint32_t offer = t->offer[0];
        const uint32_t close = t->load_close[0] - offer;
        if (!puc_taps(t->load_open) || !puc_taps(t->load_close) ||
            puc_clocks(t->offer, t->load_open) != (int)t->load_at ||
            puc_clocks(t->load_open, t->load_close) <= RDC_TAP_TO_LW ||
            close >= t->first_poll - offer || close >= t->rd.idle_lo - offer ||
            close >= t->rd.irq_lo - offer)
            flags |= RDS_SAMPLE;
        if (t->load_value != t->sentinel &&
            (r->observe == RDC_NEIGHBOR || t->load_value != t->payload))
            flags |= PRD_DATA_ERROR;
    }
    return flags;
}

static RDS_TEXT unsigned rds_check(struct rds_row *r, volatile const struct si_scratch *work,
                                   bool collision, unsigned phase, unsigned pause_min, bool posted,
                                   bool successor)
{
    const struct rds_trace *const t = &r->trace;
    const uint32_t offer = t->offer[0], error = r->before_status & SI_ERROR;
    const uint32_t recovery_end = successor ? t->rd.irq_hi : t->recovery[RDS_RECOVERY_TAPS - 1][0];
    const unsigned opening = 2 * ((t->opening[0] - r->origin) % 3) + puc_half(t->opening);
    const unsigned mask = t->mask & RDS_HISTORY_MASK;
    /* In the posted window the third stamp follows SYNC. The first
       two taps still resolve the opening half at three-clock spacing. */
    const bool offer_valid = posted ? puc_half(t->offer) <= 1 &&
                                     t->offer[2] - offer >= (9 + puc_half(t->offer)) / 2 &&
                                     t->offer[2] - offer < t->first_poll - offer
                                   : puc_taps(t->offer);
    unsigned flags = 0;
    if (!puc_pending(r->before_status, r->before_mi, error, false) ||
        !puc_pending(r->after_status, r->after_mi, error, false) ||
        !puc_edge_within(&t->rd, offer, error, RDS_LIMIT) ||
        !puc_pending(t->ack.status, t->ack.mi, error, false) ||
        t->ack.lo - recovery_end > 256 || t->ack.hi - t->ack.lo > 256)
        flags |= PRD_STATE;
    if (!puc_taps(t->opening) || opening != RDS_GUARD_PHASE ||
        !puc_taps(t->reference) || !offer_valid ||
        puc_clocks(t->reference, t->offer) != (int)(2 * r->age + phase) ||
        t->first_poll - offer != RDS_TERMINAL / 2 ||
        !(t->ri_before & SIR_RI_ENABLE) || (t->ri_paused & SIR_RI_ENABLE) ||
        ((t->ri_paused ^ t->ri_after) & (SIR_RI_ENABLE | SIR_RI_BANK)) ||
        !(t->resumed_ri & SIR_RI_ENABLE) ||
        offer - t->pause_start < pause_min || t->pause_end - t->pause_start > RDS_PAUSE_LIMIT ||
        t->history[t->steps % RDS_HISTORY_TAPS] != t->reference[0] ||
        (r->steered ? t->steps < 28 || t->steps > PXS_LIMIT ||
                      (mask != t->target && mask != t->other)
                    : t->steps != 0 || mask))
        flags |= PRD_PHASE;
    if (!successor)
        for (unsigned i = 0; i < RDS_RECOVERY_TAPS; ++i)
            if (!puc_taps(t->recovery[i]))
                flags |= PRD_PHASE;
    if (!collision && r->observe && (t->load_flags || t->value != t->payload || !t->neg[0] || !t->pos[0] ||
        t->neg[1] - offer > t->pos[0] - offer || t->pos[1] - offer <= t->pos[0] - offer ||
        t->pos[1] - offer >= t->rd.idle_lo - offer || t->pos[1] - offer >= t->rd.irq_lo - offer))
        flags |= RDS_SAMPLE;
    if (t->dram != physical(work->right) + 56)
        flags |= PRD_DATA_ERROR;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t want = prd_word(i, 0, false, PRD_UNSKIPPED);
        r->packet[i] = work->right[i];
        if (pif_ram[i] != want || r->packet[i] != want || work->left[i] != want)
            flags |= PRD_DATA_ERROR;
    }
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        if (work->right[i] != guard_word(1, i) || work->left[i] != guard_word(0, i))
            flags |= PRD_DATA_ERROR;
    return flags;
}

struct rds_window { int low, high; };

static inline __attribute__((always_inline)) struct rds_window rds_edge_window(
    const uint32_t reference[3], const struct puc_edges *edges)
{
    const uint32_t anchor = reference[0];
    const int half = puc_half(reference);
    const uint32_t last_negative = edges->idle_lo - anchor > edges->irq_lo - anchor
                                   ? edges->idle_lo : edges->irq_lo;
    const uint32_t first_positive = edges->idle_hi - anchor < edges->irq_hi - anchor
                                     ? edges->idle_hi : edges->irq_hi;
    /* As in PRF1, align both brackets to the guard and allow for
       publication skew independently of guard displacement. */
    return (struct rds_window){
        .low = 2 * (int)(last_negative - anchor) - half - 3,
        .high = 2 * (int)(first_positive - anchor) - half + 1,
    };
}

static inline __attribute__((always_inline)) struct rds_window rds_terminal_window(const struct rds_trace *t)
{
    return rds_edge_window(t->reference, &t->rd);
}

static RDS_TEXT bool rds_retirement_check(const struct rds_row *r, bool recovery)
{
    const struct rds_trace *const t = &r->trace;
    const int nominal = RDS_GUARD_POSITION + (int)(r->age / SIR_PERIOD_COUNT) - 8;
    int admitted = r->steered ? pxs_next(nominal) : nominal;
    const int first = RDS_RETIREMENT_WORDS + admitted - RDS_GUARD_POSITION;
    const struct rds_window window = rds_terminal_window(t);
    const int low = window.low, high = window.high;
    const int next = (low - 3 + PRF_PERIOD - 1) / PRF_PERIOD;
    const int slot = !r->steered && next > first ? next : first;
    bool pass = low <= high && slot * PRF_PERIOD >= low - 3 && slot * PRF_PERIOD <= high + 3;
    /* Each read resumes from the last eligible position, including
       the first read after the RD64B handler. The unsteered
       trajectory is retained because its background word is unknown. */
    if (r->steered && recovery) {
        for (unsigned j = 0; j < RDS_RECOVERY_TAPS; ++j) {
            admitted = pxs_next(admitted + 1);
            const int expect = (RDS_RECOVERY_WORDS + 30 * (int)j + admitted - RDS_GUARD_POSITION)
                               * PRF_PERIOD;
            const int close = puc_clocks(t->reference, t->recovery[j]);
            pass &= accu_timing_in_range(close, expect - 4, expect + 4);
        }
    }
    return pass;
}

static RDS_TEXT void rds_score(struct rds_report *p, bool collision)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        struct rds_row *const r = rds_row_at(p, i);
        if (r->flags)
            continue;
        const struct rds_trace *const t = &r->trace;
        const int nominal = RDS_GUARD_POSITION + (int)(r->age / SIR_PERIOD_COUNT) - 8;
        const int blocked = r->steered ? pxs_next(nominal) - nominal : 0;
        bool pass = rds_retirement_check(r, true);
        if (!collision && r->observe && blocked == 2 && p->complete == p->expected) {
            /* The +432 Count prompt first-word arm runs in each
               traversal. Compare disjoint data brackets before the
               terminal poll at the same CPU/RCP and SI residue. */
            const struct rds_row *const control = rds_row_at(p, r->reverse ? p->expected - 1 : 0);
            const struct rds_trace *const q = &control->trace;
            const unsigned phase = (2 * ((t->offer[0] - r->origin) % 3) + puc_half(t->offer)) % 3;
            const unsigned prompt_phase = (2 * ((q->offer[0] - control->origin) % 3) + puc_half(q->offer)) % 3;
            const int later = 2 * (int)(t->neg[0] - t->offer[0]) - (int)puc_half(t->offer);
            const int earlier = 2 * (int)(q->pos[1] - q->offer[0]) - (int)puc_half(q->offer) + 1;
            pass &= control->flags == 0 && phase == prompt_phase &&
                    accu_timing_at_least(later - earlier, 1);
        }
        if (!pass) {
            r->flags |= PRD_TIMING;
            p->flags |= PRD_TIMING;
        }
    }
}

static RDS_TEXT int rds_path_miss(const struct rds_trace *t, struct rds_window window, int candidate)
{
    int position = pxs_next(candidate);
    const int terminal = (RDS_RETIREMENT_WORDS + position - RDS_GUARD_POSITION) * PRF_PERIOD;
    int miss = window.low > window.high ? window.low - window.high : 0;
    if (terminal < window.low - 3 && window.low - 3 - terminal > miss)
        miss = window.low - 3 - terminal;
    if (terminal > window.high + 3 && terminal - window.high - 3 > miss)
        miss = terminal - window.high - 3;

    /* Follow this same position after each return. A terminal slot
       and recovery tap from different paths never form a match. */
    for (unsigned i = 0; i < RDS_RECOVERY_TAPS; ++i) {
        position = pxs_next(position + 1);
        const int expected = (RDS_RECOVERY_WORDS + 30 * (int)i + position - RDS_GUARD_POSITION) * PRF_PERIOD;
        const int error = puc_clocks(t->reference, t->recovery[i]) - expected;
        const int excess = (error < 0 ? -error : error) - 4;
        if (excess > miss)
            miss = excess;
    }
    return miss;
}

static RDS_TEXT void rds_score_aperture(struct rds_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        struct rds_row *const r = rds_row_at(p, i);
        if (r->flags)
            continue;
        struct rds_trace *const t = &r->trace;
        const struct rds_window window = rds_terminal_window(t);
        const int candidate = RDS_GUARD_POSITION + (int)(r->age / SIR_PERIOD_COUNT) - 9;
        const int early = rds_path_miss(t, window, candidate);
        const int late = rds_path_miss(t, window, candidate + 1);
        t->admission = (early == 0) | ((late == 0) << 1);
        /* Report distance in CPU clocks from the closest complete
           legal path. Both candidates use this one set of samples. */
        if (!accu_timing_at_most(early < late ? early : late, 0)) {
            r->flags |= PRD_TIMING;
            p->flags |= PRD_TIMING;
        }
    }
}

static RDS_TEXT unsigned rdc_case(struct rds_row *r, unsigned cohort, unsigned cell, unsigned arms)
{
    static const uint16_t tail_cuts[] = {2 * 5436, 2 * 5442, 2 * 5448};
    r->steered = true;
    const bool prompt = cohort >= RDC_DELAYED_SCOPES;
    r->age = (prompt ? RDS_FIRST_AGE : 11) * SIR_PERIOD_COUNT;
    if (cell == arms - 1) {
        r->observe = RDC_TERMINAL;
        return 0;
    }
    r->observe = cell % 2 ? RDC_NEIGHBOR : RDC_DESTINATION;
    if (prompt) {
        /* Prompt offer with a completed first beat. Sample every
           CPU/RCP phase as an independent RAM latency control. */
        return 2 * 5412 + (cohort - RDC_DELAYED_SCOPES) * RDC_PER_SCOPE + cell / 2;
    }
    const unsigned cut = cohort * RDC_PER_SCOPE + cell / 2;
    if (cut < 2)
        return 2 * (5412 + 6 * cut);
    if (cut < 2 + RDC_FINE_CUTS)
        return RDC_FINE_LO + cut - 2;
    return tail_cuts[cut - 2 - RDC_FINE_CUTS];
}

static RDS_TEXT bool rdc_upload(volatile const uint32_t *packet, struct puc_ack *ack)
{
    start_dma(SI_WRITE, physical(packet), true);
    if (!wait_completion())
        return false;
    ack->lo = count_now();
    acknowledge();
    /* Match write_packet's MI readback. Use the existing settled SI
       snapshot for the status check without inserting a bus access. */
    ack->mi = *mi_irq;
    ack->hi = count_now();
    return !(ack->mi & MI_SI);
}

static RDS_TEXT bool rds_restore_packet(volatile const struct si_scratch *work)
{
    if (!wait_idle())
        return false;
    acknowledge();
    if (!accu_si_restore_idle_packet(work->saved))
        return false;
    bool restored = true;
    for (unsigned i = 0; i < WORDS; ++i)
        restored &= pif_ram[i] == work->saved[i];
    return restored;
}

static RDS_TEXT void rds_install_posted(uint32_t *image, size_t bytes, unsigned treatment)
{
    /* Assemble the complete image before installing it at the same
       scratch address for all treatments. */
    memcpy(image, rds_posted_image, bytes);
    memcpy(image + (rds_posted_gate - rds_posted_image), rds_posted_windows[treatment],
           sizeof rds_posted_windows[0]);
    if (treatment == RDS_POSTED_LONG)
        image[rds_posted_long_slot - rds_posted_image] = *rds_posted_long_store;
    accu_install_code((void *)RDS_CODE, image, bytes);
}

static RDS_TEXT void rss_prepare(struct rss_trace *t, uint32_t *image, size_t bytes,
                                 struct rds_row *r, unsigned cell)
{
    /* Cross the two first-offer histories, four cuts, and three
       successors. The nominal edge is confirmed independently by BUSY
       and MI. At timed cuts the slot follows the Count taps by 7 CPU
       clocks (VR4300 User's Manual §§4.6.5, 4.9 and 6.3.3). */
    const bool delayed = cell >= RSS_CUTS * RSS_OPERATIONS;
    const unsigned cut = cell / RSS_OPERATIONS % RSS_CUTS;
    const unsigned operation = cell % RSS_OPERATIONS;
    const unsigned words = delayed ? 153 : 149;
    const unsigned age = delayed ? 11 : RDS_FIRST_AGE;
    /* A multiple of six CPU clocks on either side preserves both
       Count halves and the DPC/SI residues at the nominal floor. */
    const unsigned offset = cut == 3 ? 48 * PRF_PERIOD : 32 * PRF_PERIOD + (cut == 1 ? -18 : 18);
    r->steered = true;
    r->age = age * SIR_PERIOD_COUNT;
    *t = (struct rss_trace){
        .destination = physical(visibility_packet),
        .gate = cut ? (words - age) * PRF_PERIOD - RDS_PHASE + offset - 7 : 0,
        .operation = operation,
    };
    volatile uint32_t *const buffer = UncachedAddr(visibility_packet);
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        buffer[i] = operation == RSS_WR && i < WORDS
                    ? prd_word(i, 0, false, PRD_UNSKIPPED) : guard_word(1, i);
    fence();
    memcpy(image, rss_image, bytes);
    if (operation != RSS_LOAD)
        image[rss_slot - rss_image] = operation == RSS_RD ? *rss_store_rd : *rss_store_wr;
    accu_install_code((void *)RDS_CODE, image, bytes);
}

static RDS_TEXT unsigned rss_check(struct rss_row *visit)
{
    const struct rds_row *const r = &visit->first.base;
    const struct rds_trace *const first = &r->trace;
    const struct rss_trace *const t = &visit->second;
    const uint32_t error = r->before_status & SI_ERROR;
    const uint32_t start = t->offer[0];
    const uint32_t finish = t->recovery[RSS_RECOVERY_TAPS - 1][0];
    unsigned flags = rds_retirement_check(r, false) ? 0 : PRD_TIMING;
    if (!puc_taps(t->first_return) || !puc_taps(t->offer) || !puc_taps(t->returned) ||
        puc_clocks(first->offer, t->first_return) <= 7 ||
        start - first->ack.hi >= RDS_PAUSE_LIMIT ||
        puc_clocks(t->offer, t->returned) <= 7 ||
        (t->gate && puc_clocks(first->offer, t->offer) != (int)t->gate))
        flags |= PRD_PHASE;
    for (unsigned i = 0; i < RSS_RECOVERY_TAPS; ++i)
        if (!puc_taps(t->recovery[i]) ||
            t->recovery[i][0] - start <= (i ? t->recovery[i - 1][0] : t->returned[0]) - start)
            flags |= PRD_PHASE;
    if (t->operation == RSS_LOAD) {
        if (t->value != first->guard)
            flags |= PRD_DATA_ERROR;
    } else {
        if (!puc_edge_within(&t->edges, start, error, RSS_LIMIT) ||
            !puc_pending(t->ack.status, t->ack.mi, error, false) ||
            t->first_poll - t->returned[0] >= RSS_LIMIT ||
            t->recovery[0][0] - start <= t->edges.irq_hi - start ||
            t->recovery[0][0] - start <= t->edges.idle_hi - start ||
            t->ack.lo - finish > 256 || t->ack.hi - t->ack.lo > 256)
            flags |= PRD_STATE;
        if (t->dram != t->destination + 56)
            flags |= PRD_DATA_ERROR;
    }
    volatile const uint32_t *const buffer = UncachedAddr(visibility_packet);
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        visit->packet[i] = buffer[i];
        const uint32_t expected = i < WORDS && t->operation != RSS_LOAD
                                  ? prd_word(i, 0, false, PRD_UNSKIPPED) : guard_word(1, i);
        if (visit->packet[i] != expected)
            flags |= PRD_DATA_ERROR;
    }
    return flags;
}

static inline unsigned rss_slot_phase(const struct rss_row *visit)
{
    const struct rds_row *const r = &visit->first.base;
    const uint32_t *const offer = visit->second.offer;
    return (2 * ((offer[0] - r->origin) % 3) + puc_half(offer) + 7) % 6;
}

static RDS_TEXT void rss_score(struct rds_report *p)
{
    struct rss_row *const rows = (void *)p->rows;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct rss_row *const visit = &rows[i];
        struct rds_row *const r = &visit->first.base;
        const struct rss_trace *const t = &visit->second;
        if (r->flags || t->operation == RSS_LOAD)
            continue;
        const unsigned cell = r->reverse ? p->expected - 1 - i : i;
        const unsigned cut = cell / RSS_OPERATIONS % RSS_CUTS;
        if (t->operation == RSS_RD) {
            /* The second RD64B retires 171 words after the first
               retirement until the 32-word floor. At the long cut
               the 16 further words move the same terminal slot. */
            const unsigned first = r->age == RDS_FIRST_AGE * SIR_PERIOD_COUNT ? 149 : 153;
            const int expected = (first + 171 + (cut == RSS_CUTS - 1 ? 16 : 0)) * PRF_PERIOD;
            const struct rds_window terminal = rds_edge_window(r->trace.reference, &t->edges);
            if (terminal.low > terminal.high ||
                !accu_timing_in_range(expected, terminal.low - 3, terminal.high + 3))
                r->flags |= PRD_TIMING;
        }
        const unsigned control_index = r->reverse ? i + t->operation : i - t->operation;
        if (control_index < p->complete) {
            const struct rss_row *const control = &rows[control_index];
            const struct rds_row *const lw = &control->first.base;
            const struct rss_trace *const q = &control->second;
            /* Match the realized offset and the DPC residue. The
               common quiet SI reference then also matches SI phase. */
            if (!lw->flags && rss_slot_phase(visit) == rss_slot_phase(control) &&
                puc_clocks(r->trace.reference, t->offer) == puc_clocks(lw->trace.reference, q->offer)) {
                const int expected = (t->operation == RSS_RD ? 140 : 34) * PRF_PERIOD;
                for (unsigned j = 0; j < RSS_RECOVERY_TAPS; ++j) {
                    const int delta = puc_clocks(r->trace.reference, t->recovery[j]) -
                                      puc_clocks(lw->trace.reference, q->recovery[j]);
                    if (!accu_timing_in_range(delta, expected - 8, expected + 8))
                        r->flags |= PRD_TIMING;
                }
            }
        }
        p->flags |= r->flags;
    }
}

static RDS_TEXT void si_rd64_steered_scope(struct accu_result *result, unsigned scope)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    volatile struct si_scratch *const work = uncached_scratch();
    if (!claim_si_at(result, work, release_si_and_restore_video))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct rds_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct rdc_live *const work_trace = (void *)(ACCU_SCRATCH(probe_packet) + RDS_LIVE_OFFSET);
    struct rds_trace *const live = &work_trace->trace;
    uint32_t *const prepared_image = (void *)(ACCU_SCRATCH(probe_packet) + RDS_IMAGE_OFFSET);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const struct prd_case command_free = {PRD_SETTLED, 0, PRD_TRANSPORT, PRD_UNSKIPPED};
    const bool aperture = scope == RDS_APERTURE_SCOPE;
    const bool posted = scope == RDS_POSTED_SCOPE;
    const bool successor = scope == RDS_SUCCESSOR_SCOPE;
    const bool collision = scope >= RDC_SCOPE && scope <= RDC_SCOPE_LAST;
    const unsigned cohort = collision ? (scope - RDC_SCOPE) / 4 : 0;
    const uint32_t *const image = successor ? rss_image : posted ? rds_posted_image : collision ? rdc_image : rds_image;
    const uint32_t *const end = successor ? rss_end : posted ? rds_posted_end : collision ? rdc_end : rds_end;
    /* Each selector runs one bounded cohort and restores the PIF before
       the next dispatch. Both orders include a terminal-only arm. */
    unsigned arms = successor ? RSS_ARMS : posted ? RDS_POSTED_ARMS : collision ? RDC_ARMS :
                    aperture ? RDS_CUT_ARMS : RDS_ARMS;
    if (collision && cohort == RDC_DELAYED_SCOPES - 1)
        arms = 2 * (RDC_CUTS - cohort * RDC_PER_SCOPE) + 1;
    const size_t bytes = 4 * (end - image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    const uint32_t start = count_now();
    *p = (struct rds_report){
        .magic = RDS_MAGIC, .version = successor ? RSS_VERSION : posted ? RDS_POSTED_VERSION :
                                      collision ? 8 : aperture ? 12 : 11,
        .stride = successor ? sizeof(struct rss_row) : sizeof(struct rdc_row), .expected = 2 * arms,
        .code = RDS_CODE, .source = physical(work->left), .destination = physical(work->right),
        .rd_pc = RDS_CODE + 4 * ((successor ? rss_rd : posted ? rds_posted_rd : collision ? rdc_rd : rds_rd) - image),
        .load_pc = RDS_CODE + 4 * ((successor ? rss_slot : posted ? rds_posted_load :
                                                  collision ? rdc_load : rds_load) - image),
        .poll_pc = RDS_CODE + 4 * ((successor ? rss_poll : posted ? rds_posted_poll :
                                                  collision ? rdc_poll : rds_poll) - image),
    };
    struct rdc_calibration *const calibration = &p->calibration;
    if (bytes > RDS_CODE_BYTES || witness_bytes > PRB_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    p->video = *(volatile const uint32_t *)0xa4400000u;
    /* Label the shared Count epoch before installing the exchange.
       The two program images reuse the same scratch instructions. */
    accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    prb_group_witness(&p->bridge);
    if (p->bridge.flags) {
        p->flags |= p->bridge.flags;
        goto finish;
    }
    if (!rdc_calibrate(calibration)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    if (!posted && !successor)
        accu_install_code((void *)RDS_CODE, image, bytes);

    for (unsigned i = 0; i < p->expected; ++i) {
        const bool reverse = i >= arms;
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        const unsigned step = cell / 2;
        struct rdc_row *const visit = (void *)((uint8_t *)p->rows + p->complete++ * p->stride);
        struct rss_row *const recovery = (void *)visit;
        struct rss_live *const successor_live = (void *)work_trace;
        struct rds_row *const r = &visit->base;
        memset(visit, 0, p->stride);
        r->reverse = reverse;
        r->origin = p->bridge.origin;
        unsigned phase = RDS_PHASE;
        if (successor) {
            rss_prepare(&successor_live->second, (void *)(ACCU_SCRATCH(probe_packet) + RSS_IMAGE_OFFSET),
                        bytes, r, cell);
        } else if (posted) {
            r->steered = true;
            r->age = (RDS_CUT_EARLY_AGE + 1) * SIR_PERIOD_COUNT;
            phase = RDS_CUT_FIRST + cell / RDS_POSTED_TREATMENTS;
            rds_install_posted(prepared_image, bytes, cell % RDS_POSTED_TREATMENTS);
        } else if (aperture) {
            /* Sample both ages at every phase without early traffic.
               Add first-word observations at the two sweep endpoints. */
            r->steered = true;
            r->observe = cell >= RDS_CUT_SCAN;
            r->age = (RDS_CUT_EARLY_AGE + (cell & 1)) * SIR_PERIOD_COUNT;
            phase = r->observe ? (step == RDS_CUT_SCAN / 2 ? RDS_CUT_FIRST : RDS_CUT_LAST)
                               : RDS_CUT_FIRST + step;
        } else {
            r->steered = step < RDS_AGES;
            r->observe = (cell & 1) == 0;
            r->age = (r->steered ? RDS_FIRST_AGE + step : RDS_FIRST_AGE + 2) * SIR_PERIOD_COUNT;
        }
        const unsigned load_at = collision ? rdc_case(r, cohort, cell, arms) : 0;
        const unsigned word = collision && r->observe == RDC_NEIGHBOR ? WORDS : 0;

        /* Acquire fresh history only after the ordinary command-free
           upload has completed and the PIF has returned to its loop. */
        struct accu_refresh_edge bank;
        if (!accu_refresh_rising_window(result, true, &bank) || !accu_refresh_resume(result) ||
            bank.upper - bank.lower > 128) {
            p->flags |= r->flags = PRD_SETUP;
            break;
        }
        prd_prepare(work, &command_free);
        changed_packet = true;
        if (!rdc_upload(work->left, &visit->upload_ack)) {
            p->flags |= r->flags = PRD_SETUP;
            break;
        }
        const uint32_t quiet = count_now();
        while (count_now() - quiet < PRD_QUIET)
            ;
        /* The edge sampler uses zero as an unset timestamp. Allow the
           full 33-word-per-interval history limit before rollover. */
        while (count_now() >= UINT32_MAX - (PXS_LIMIT * 33 * SIR_PERIOD_COUNT + RDS_PAUSE_LIMIT))
            ;
        *live = (struct rds_trace){
            .target = r->steered ? pxs_history[RDS_HISTORY_ENTRY][0] : 0,
            .other = r->steered ? pxs_history[RDS_HISTORY_ENTRY][1] : 0,
            .address = r->observe ? (uintptr_t)&work->right[word] : 0,
            .sentinel = guard_word(1, word), .payload = prd_word(0, 0, false, PRD_UNSKIPPED),
            .guard = prd_word(PRD_GUARD_WORD, 0, false, PRD_UNSKIPPED),
            .load_at = load_at,
        };
        r->before_status = si[SI_STATUS];
        r->before_mi = *mi_irq;
        /* The PIF search can end anywhere in a refresh period. Project
           BANK from the last edge before starting the cached worker. */
        visit->upload_ack.status = r->before_status;
        visit->period_lo = calibration->period_lo;
        visit->period_hi = calibration->period_hi;
        if (!rdc_bank_edge(&visit->bank)) {
            p->flags |= r->flags = PRD_SETUP;
            break;
        }
        work_trace->bank_origin = visit->bank.lower + (visit->bank.upper - visit->bank.lower) / 2;
        work_trace->bank_period = visit->period_lo + (visit->period_hi - visit->period_lo) / 2;
        r->fault = ((rds_runner *)RDS_CODE)(live, p->destination, r->origin,
                                            2 * r->age + phase);
        live->resumed_ri = *ri;
        r->trace = *live;
        if (successor)
            recovery->second = successor_live->second;
        r->after_status = si[SI_STATUS];
        r->after_mi = *mi_irq;
        r->flags = (r->fault || !rdc_bank_edge(&visit->bank_after)) ?
                   PRD_SETUP : rds_check(r, work, collision, phase, collision ? RDC_PAUSE_MIN : 94,
                                         posted, successor) |
                               rdc_check(visit, collision);
        if (successor && !r->fault)
            r->flags |= rss_check(recovery);
        if (!collision && !r->fault &&
            (!live->resume_bank || live->resume_bank - live->pause_end > RDS_RESUME_LIMIT + 64))
            r->flags |= PRD_PHASE;
        /* In the terminal-only posted visits the first-data close is
           available to retain recovery after admission is scored. */
        if (posted)
            r->trace.last_close = live->resume_bank;
        p->flags |= r->flags;
        if (r->flags & (PRD_SETUP | PRD_STATE))
            break;
    }
finish:
    accu_refresh_cleanup(result);
    if (p->complete != p->expected || p->video || result->kind == ACCU_DIFFERENT)
        p->flags |= PRD_SETUP;
    if (changed_packet && !rds_restore_packet(work))
        p->flags |= PRD_RESTORE;
    if (aperture || posted)
        rds_score_aperture(p);
    else if (successor)
        rss_score(p);
    else
        rds_score(p, collision);
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, sizeof *p + p->complete * p->stride);
    accu_exact_scored(result, p->flags, PRD_TIMING | RDS_SAMPLE);
}

#undef RDS_TEXT
