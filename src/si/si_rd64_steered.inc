#define RDS_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.354.si_rd64_steered")))

enum {
    RDS_MAGIC = 0x52445331, /* RDS1 */
    RDS_FIRST_AGE = 9, RDS_AGES = 5, RDS_CONTROLS = 1,
    RDS_ARMS = 2 * (RDS_AGES + RDS_CONTROLS),
    RDS_CUT_FIRST = 49, RDS_CUT_LAST = 56, RDS_CUT_EARLY_AGE = 10,
    RDS_CUT_SCAN = 2 * (RDS_CUT_LAST - RDS_CUT_FIRST + 1),
    RDS_CUT_ARMS = RDS_CUT_SCAN + 4, RDS_CUT_ROWS = 2 * RDS_CUT_ARMS,
    RDS_HISTORY_ENTRY = 1, RDS_GUARD_PHASE = 4, RDS_HISTORY_MASK = 0x0fffffff,
    RDS_SAMPLE = 64, RDS_LIVE_OFFSET = 0x10000,
    RDS_GUARD_POSITION = -3, RDS_RETIREMENT_WORDS = 148, RDS_RECOVERY_WORDS = 200,
};
struct rds_trace {
    uint32_t target, other, address, sentinel, payload, guard;
    uint32_t opening[3], reference[3], offer[3], steps, mask;
    uint32_t ri_before, ri_paused, ri_after, pause_start, pause_end;
    struct puc_edges rd;
    struct puc_ack ack;
    uint32_t first_poll, dram, neg[2], pos[2], value, load_flags, last_close;
    uint32_t history[RDS_HISTORY_TAPS], recovery[RDS_RECOVERY_TAPS][3], resumed_ri, admission;
};
struct rds_row {
    uint32_t age, reverse, steered, observe, flags, fault, origin;
    uint32_t before_status, before_mi, after_status, after_mi;
    struct rds_trace trace;
    uint32_t packet[WORDS];
};
struct rds_report {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, rd_pc, load_pc, poll_pc, source, destination, video;
    struct prb_group bridge;
    struct rds_row rows[RDS_CUT_ROWS];
};
_Static_assert(sizeof(struct rds_trace) == RDS_TRACE_SIZE &&
               offsetof(struct rds_report, rows) == 56 + sizeof(struct prb_group) &&
               offsetof(struct rds_trace, opening) == RDS_OPEN &&
               offsetof(struct rds_trace, reference) == RDS_REFERENCE &&
               offsetof(struct rds_trace, offer) == RDS_OFFER &&
               offsetof(struct rds_trace, ri_before) == RDS_RI_BEFORE &&
               offsetof(struct rds_trace, rd) == RDS_EDGES &&
               offsetof(struct rds_trace, ack) == RDS_ACK &&
               offsetof(struct rds_trace, neg) == RDS_NEG &&
               offsetof(struct rds_trace, history) == RDS_HISTORY &&
               offsetof(struct rds_trace, recovery) == RDS_RECOVERY &&
               sizeof(struct rds_report) <= RDS_LIVE_OFFSET &&
               RDS_LIVE_OFFSET + RDS_TRACE_SIZE <= ACCU_probe_packet_BYTES,
               "RDS1 live trace and capture layout");
extern const uint32_t rds_image[], rds_end[], rds_rd[], rds_load[], rds_poll[];
typedef unsigned rds_runner(struct rds_trace *, uint32_t, uint32_t, unsigned);

static RDS_TEXT unsigned rds_check(struct rds_row *r, volatile const struct si_scratch *work, unsigned phase)
{
    const struct rds_trace *const t = &r->trace;
    const uint32_t offer = t->offer[0], error = r->before_status & SI_ERROR;
    const uint32_t recovery_end = t->recovery[RDS_RECOVERY_TAPS - 1][0];
    const unsigned opening = 2 * ((t->opening[0] - r->origin) % 3) + puc_half(t->opening);
    const unsigned mask = t->mask & RDS_HISTORY_MASK;
    unsigned flags = 0;
    if (!puc_pending(r->before_status, r->before_mi, error, false) ||
        !puc_pending(r->after_status, r->after_mi, error, false) ||
        !puc_edge_within(&t->rd, offer, error, RDS_LIMIT) ||
        !puc_pending(t->ack.status, t->ack.mi, error, false) ||
        t->ack.lo - recovery_end > 256 || t->ack.hi - t->ack.lo > 256)
        flags |= PRD_STATE;
    if (!puc_taps(t->opening) || opening != RDS_GUARD_PHASE ||
        !puc_taps(t->reference) || !puc_taps(t->offer) ||
        puc_clocks(t->reference, t->offer) != (int)(2 * r->age + phase) ||
        t->first_poll - offer != RDS_TERMINAL / 2 ||
        !(t->ri_before & SIR_RI_ENABLE) || (t->ri_paused & SIR_RI_ENABLE) ||
        ((t->ri_paused ^ t->ri_after) & (SIR_RI_ENABLE | SIR_RI_BANK)) ||
        !(t->resumed_ri & SIR_RI_ENABLE) ||
        offer - t->pause_start < 94 || t->pause_end - t->pause_start > RDS_PAUSE_LIMIT ||
        t->history[t->steps % RDS_HISTORY_TAPS] != t->reference[0] ||
        (r->steered ? t->steps < 28 || t->steps > PXS_LIMIT || (mask != t->target && mask != t->other)
                    : t->steps != 0 || mask))
        flags |= PRD_PHASE;
    for (unsigned i = 0; i < RDS_RECOVERY_TAPS; ++i)
        if (!puc_taps(t->recovery[i]))
            flags |= PRD_PHASE;
    if (r->observe && (t->load_flags || t->value != t->payload || !t->neg[0] || !t->pos[0] ||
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

static inline __attribute__((always_inline)) struct rds_window rds_terminal_window(const struct rds_trace *t)
{
    const uint32_t anchor = t->reference[0];
    const int half = puc_half(t->reference);
    const uint32_t last_negative = t->rd.idle_lo - anchor > t->rd.irq_lo - anchor
                                   ? t->rd.idle_lo : t->rd.irq_lo;
    const uint32_t first_positive = t->rd.idle_hi - anchor < t->rd.irq_hi - anchor
                                     ? t->rd.idle_hi : t->rd.irq_hi;
    /* As in PRF1, align both brackets to the guard and allow for
       publication skew independently of guard displacement. */
    return (struct rds_window){
        .low = 2 * (int)(last_negative - anchor) - half - 3,
        .high = 2 * (int)(first_positive - anchor) - half + 1,
    };
}

static RDS_TEXT void rds_score(struct rds_report *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        struct rds_row *const r = &p->rows[i];
        if (r->flags)
            continue;
        const struct rds_trace *const t = &r->trace;
        const int nominal = RDS_GUARD_POSITION + (int)(r->age / SIR_PERIOD_COUNT) - 8;
        int admitted = r->steered ? pxs_next(nominal) : nominal;
        const int blocked = admitted - nominal;
        const int first = RDS_RETIREMENT_WORDS + admitted - RDS_GUARD_POSITION;
        const struct rds_window window = rds_terminal_window(t);
        const int next = (window.low - 3 + PRF_PERIOD - 1) / PRF_PERIOD;
        const int slot = !r->steered && next > first ? next : first;
        bool pass = window.low <= window.high &&
                    slot * PRF_PERIOD >= window.low - 3 && slot * PRF_PERIOD <= window.high + 3;
        /* Each read resumes from the last eligible position, including
           the first read after the RD64B handler. The unsteered
           trajectory is retained because its background word is unknown. */
        if (r->steered) {
            for (unsigned j = 0; j < RDS_RECOVERY_TAPS; ++j) {
                admitted = pxs_next(admitted + 1);
                const int expect = (RDS_RECOVERY_WORDS + 30 * (int)j + admitted - RDS_GUARD_POSITION)
                                   * PRF_PERIOD;
                const int close = puc_clocks(t->reference, t->recovery[j]);
                pass &= accu_timing_in_range(close, expect - 4, expect + 4);
            }
        }
        if (r->observe && blocked == 2 && p->complete == p->expected) {
            /* The +432 Count prompt first-word arm runs in each
               traversal. Compare disjoint data brackets before the
               terminal poll at the same CPU/RCP and SI residue. */
            const struct rds_row *const control = &p->rows[r->reverse ? p->expected - 1 : 0];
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
        struct rds_row *const r = &p->rows[i];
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

static RDS_TEXT void si_rd64_steered_scope(struct accu_result *result, bool aperture)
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
    struct rds_trace *const live = (void *)(ACCU_SCRATCH(probe_packet) + RDS_LIVE_OFFSET);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const struct prd_case command_free = {PRD_SETTLED, 0, PRD_TRANSPORT, PRD_UNSKIPPED};
    const size_t bytes = 4 * (rds_end - rds_image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    const uint32_t start = count_now();
    const unsigned arms = aperture ? RDS_CUT_ARMS : RDS_ARMS;
    *p = (struct rds_report){
        .magic = RDS_MAGIC, .version = aperture ? 4 : 3, .stride = sizeof p->rows[0], .expected = 2 * arms,
        .code = RDS_CODE, .source = physical(work->left), .destination = physical(work->right),
        .rd_pc = RDS_CODE + 4 * (rds_rd - rds_image),
        .load_pc = RDS_CODE + 4 * (rds_load - rds_image),
        .poll_pc = RDS_CODE + 4 * (rds_poll - rds_image),
    };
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
    accu_install_code((void *)RDS_CODE, rds_image, bytes);

    for (unsigned i = 0; i < p->expected; ++i) {
        const bool reverse = i >= arms;
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        const unsigned step = cell / 2;
        struct rds_row *const r = &p->rows[p->complete++];
        r->reverse = reverse;
        r->origin = p->bridge.origin;
        unsigned phase = RDS_PHASE;
        if (aperture) {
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
        if (!write_packet(work->left)) {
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
            .address = r->observe ? (uintptr_t)&work->right[0] : 0,
            .sentinel = guard_word(1, 0), .payload = prd_word(0, 0, false, PRD_UNSKIPPED),
            .guard = prd_word(PRD_GUARD_WORD, 0, false, PRD_UNSKIPPED),
        };
        r->before_status = si[SI_STATUS];
        r->before_mi = *mi_irq;
        r->fault = ((rds_runner *)RDS_CODE)(live, p->destination, r->origin,
                                            2 * r->age + phase);
        live->resumed_ri = *ri;
        r->trace = *live;
        r->after_status = si[SI_STATUS];
        r->after_mi = *mi_irq;
        r->flags = r->fault ? PRD_SETUP : rds_check(r, work, phase);
        p->flags |= r->flags;
        if (r->flags & (PRD_SETUP | PRD_STATE))
            break;
    }
finish:
    accu_refresh_cleanup(result);
    if (p->complete != p->expected || p->video || result->kind == ACCU_DIFFERENT)
        p->flags |= PRD_SETUP;
    if (changed_packet && wait_idle()) {
        acknowledge();
        if (accu_si_restore_idle_packet(work->saved)) {
            changed_packet = false;
            for (unsigned i = 0; i < WORDS; ++i)
                changed_packet |= pif_ram[i] != work->saved[i];
        }
    }
    if (changed_packet)
        p->flags |= PRD_RESTORE;
    if (aperture)
        rds_score_aperture(p);
    else
        rds_score(p);
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, sizeof *p - sizeof p->rows + p->complete * p->stride);
    accu_exact_scored(result, p->flags, PRD_TIMING | RDS_SAMPLE);
}

#undef RDS_TEXT
