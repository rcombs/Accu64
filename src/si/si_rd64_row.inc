/* At a common RD64B opening, change only the primer address. Compare
   the target, untouched same-row guard, and a pre-opened remote bank
   in separate visits so an observer cannot disturb another observer. */
#define RDR_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.356.si_rd64_row")))

enum {
    RDR_MAGIC = 0x52445231, /* RDR1 */
    RDR_ROW_BYTES = 0x800, RDR_CONFLICT_DELTA = 0x2000, RDR_AGE = 528, RDR_QUIET_LEAD = 96,
    RDR_ARMS = 9, RDR_VISITS = 2 * RDR_ARMS, RDR_FIXED_VISITS = 8,
    RDR_GUARD_OFFSET = offsetof(struct si_scratch, right) + WORDS * sizeof(uint32_t),
    ACCU_si_read_conflict_OFFSET = ACCU_si_scratch_OFFSET + RDR_GUARD_OFFSET + RDR_CONFLICT_DELTA,
    ACCU_si_read_conflict_BYTES = sizeof(uint32_t),
    ACCU_si_rd64_fixed_code_OFFSET = ACCU_SI_STREAM_CODE_OFFSET,
    ACCU_si_rd64_fixed_code_BYTES = 0xa00,
    ACCU_si_read_remote_OFFSET = (WRM_OTHER & 0x007fffff) - (ACCU_SCRATCH_BASE & 0x007fffff),
    ACCU_si_read_remote_BYTES = sizeof(uint32_t),
};
enum { RDR_TERMINAL_ONLY, RDR_SHAM_PRIMER, RDR_OPEN_ROW, RDR_CLEAN_CONFLICT, RDR_REMOTE_ROW };
ACCU_SCRATCH_CHECK(si_read_conflict, sizeof(uint32_t), 4);
ACCU_SCRATCH_CHECK(si_rd64_fixed_code, 0xa00, 32);
ACCU_SCRATCH_BEFORE(si_scratch, si_rd64_fixed_code);
ACCU_SCRATCH_BEFORE(si_rd64_fixed_code, si_read_conflict);
ACCU_SCRATCH_BEFORE(si_read_conflict, grant_release_code);
ACCU_SCRATCH_CHECK(si_read_remote, sizeof(uint32_t), 4);
ACCU_SCRATCH_BEFORE(si_read_remote, si_scratch);
_Static_assert((ACCU_si_scratch_OFFSET + RDR_GUARD_OFFSET) % RDR_ROW_BYTES >= WORDS * sizeof(uint32_t) &&
               ((WRM_OTHER ^ (ACCU_SCRATCH_BASE + ACCU_si_read_conflict_OFFSET)) & 0x100000),
               "RDR1 guard and conflict share the destination device; remote uses the other device");

struct rdr_probe {
    uint32_t load_at, primer, origin, fallback;
    uint32_t prime_open[3], prime_close[3], prime_value;
    struct accu_refresh_edge bank;
    uint32_t expired_steps, expired_mask, sham;
};
struct rdr_trace {
    struct rds_trace base;
    struct rdr_probe probe;
};
struct rdr_visit {
    struct rds_row base;
    uint32_t primer_kind, guard_observer, quiet, horizontal;
    struct puc_ack upload;
    struct rdr_probe probe;
};
struct rdr_fixed_probe {
    uint32_t bank, first_guard, offer_return[3], bank_origin, period, direct;
    uint8_t intervals[RDR_HISTORY_BUDGET];
};
struct rdr_fixed_trace {
    struct rdr_trace base;
    struct rdr_fixed_probe fixed;
};
struct rdr_fixed_visit {
    struct rdr_visit base;
    struct accu_refresh_edge anchor, after;
    uint32_t period_lo, period_hi;
    struct rdr_fixed_probe fixed;
};
struct rdr_report {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, rd_pc, load_pc, poll_pc, source, destination, video, remote, conflict;
    struct prb_group bridge;
    struct rdr_visit visit[];
};
_Static_assert(sizeof(struct rdr_trace) == RDR_TRACE_BYTES &&
               offsetof(struct rdr_trace, probe.load_at) == RDR_LOAD_AT &&
               offsetof(struct rdr_trace, probe.prime_open) == RDR_PRIME_OPEN &&
               offsetof(struct rdr_trace, probe.bank) == RDR_BANK_LO &&
               offsetof(struct rdr_trace, probe.sham) == RDR_SHAM &&
               offsetof(struct rdr_fixed_trace, fixed.bank) == RDR_FIXED_BANK &&
               offsetof(struct rdr_fixed_trace, fixed.first_guard) == RDR_FIXED_FIRST_GUARD &&
               offsetof(struct rdr_fixed_trace, fixed.offer_return) == RDR_FIXED_OFFER_RETURN &&
               offsetof(struct rdr_fixed_trace, fixed.bank_origin) == RDR_FIXED_BANK_ORIGIN &&
               offsetof(struct rdr_fixed_trace, fixed.period) == RDR_FIXED_BANK_PERIOD &&
               offsetof(struct rdr_fixed_trace, fixed.direct) == RDR_FIXED_DIRECT &&
               offsetof(struct rdr_fixed_trace, fixed.intervals) == RDR_FIXED_HISTORY &&
               sizeof(struct rdr_fixed_trace) == RDR_FIXED_TRACE_BYTES &&
               RDR_FIXED_TRACE_BYTES <= 0x2000 &&
               sizeof(struct rdr_report) + RDR_VISITS * sizeof(struct rdr_visit) <= RDS_LIVE_OFFSET &&
               sizeof(struct rdr_report) + RDR_FIXED_VISITS * sizeof(struct rdr_fixed_visit) <= RDS_LIVE_OFFSET &&
               RDS_LIVE_OFFSET + RDR_FIXED_TRACE_BYTES <= ACCU_probe_packet_BYTES,
               "RDR1 live and capture layouts");
_Static_assert(RDS_LIVE_OFFSET % 0x2000 == 0 && RDR_FIXED_TRACE_BYTES % 16 == 0,
               "The full fixed trace fits one pass over the data cache");
extern const uint32_t rdr_image[], rdr_end[], rdr_rd[], rdr_load[], rdr_poll[];
extern const uint32_t rdr_fixed_image[], rdr_fixed_end[], rdr_fixed_rd[], rdr_fixed_load[], rdr_fixed_poll[];
typedef unsigned rdr_runner(struct rdr_trace *, uint32_t, uint32_t, unsigned);

static RDR_TEXT unsigned rdr_check(struct rdr_visit *visit, volatile const struct si_scratch *work,
                                    bool projected)
{
    struct rds_row *const r = &visit->base;
    const struct rdr_probe *const s = &visit->probe;
    const struct rds_trace *const t = &r->trace;
    unsigned flags = rds_check(r, work, false, RDS_PHASE, RDR_PAUSE_LO, false, false);
    const uint32_t settle = t->pause_start - s->bank.upper;
    const unsigned error = r->before_status & SI_ERROR;
    if (!puc_pending(visit->upload.status, visit->upload.mi, error, false) ||
        visit->upload.hi - visit->upload.lo > 256)
        flags |= PRD_STATE;
    if ((!projected && (!s->bank.lower || s->bank.upper - s->bank.lower > 128 ||
                        settle < RDR_BANK_SETTLE || settle > RDR_BANK_SETTLE + 26)) ||
        visit->horizontal < RDR_H_TOTAL_MIN || visit->horizontal > RDR_H_TOTAL_MAX ||
        (s->fallback ? s->expired_steps != RDR_HISTORY_BUDGET : t->steps > RDR_HISTORY_BUDGET))
        flags |= PRD_PHASE;
    if (visit->primer_kind != RDR_TERMINAL_ONLY) {
        const uint32_t *const open = t->load_open;
        const uint32_t *const close = t->load_close;
        if (!puc_taps(s->prime_open) || !puc_taps(s->prime_close) ||
            puc_clocks(t->offer, s->prime_open) != RDR_PRIME_AT ||
            puc_clocks(s->prime_open, s->prime_close) <= RDR_TAP_TO_LW ||
            !puc_taps(open) || !puc_taps(close) ||
            puc_clocks(t->offer, open) != (int)s->load_at ||
            puc_clocks(open, close) <= RDR_TAP_TO_LW ||
            close[0] - t->offer[0] >= t->first_poll - t->offer[0] ||
            close[0] - t->offer[0] >= t->rd.idle_lo - t->offer[0] ||
            close[0] - t->offer[0] >= t->rd.irq_lo - t->offer[0])
            flags |= RDS_SAMPLE;
        if (visit->primer_kind == RDR_SHAM_PRIMER &&
            !accu_timing_in_range(puc_clocks(s->prime_open, s->prime_close) - RDR_TAP_TO_LW, 3, 3))
            flags |= PRD_TIMING;
        if (s->prime_value != s->sham ||
            (t->load_value != t->sentinel && (visit->guard_observer || t->load_value != t->payload)))
            flags |= PRD_DATA_ERROR;
    } else if (s->prime_open[0] || t->load_open[0] || t->load_close[0] || t->load_value) {
        flags |= RDS_SAMPLE;
    }
    return flags;
}

static RDR_TEXT unsigned rdr_fixed_check(const struct rdr_fixed_visit *visit)
{
    const struct rds_row *const r = &visit->base.base;
    const struct rds_trace *const t = &r->trace;
    const struct rdr_fixed_probe *const f = &visit->fixed;
    unsigned flags = 0;
    if (visit->base.horizontal != RDR_H_TOTAL_MAX ||
        ((t->ri_before >> 16) & 1) != f->bank || ((t->ri_paused >> 16) & 1) != f->bank ||
        !puc_taps(f->offer_return) || puc_clocks(t->offer, f->offer_return) <= RDR_TAP_TO_LW ||
        puc_clocks(f->offer_return, visit->base.probe.prime_open) <= 0)
        flags |= PRD_PHASE;
    const unsigned steps = r->steered ? t->steps : visit->base.probe.expired_steps;
    if (!f->first_guard || !f->period || steps > RDR_HISTORY_BUDGET)
        return flags | PRD_PHASE;
    uint32_t close = f->first_guard;
    for (unsigned i = 0; i < steps; ++i) {
        const unsigned interval = f->intervals[i];
        if (interval > 100 || interval % 48 > 4)
            flags |= PRD_PHASE;
        close += RDR_HISTORY_BASE + interval;
    }
    if (!r->steered)
        return flags;

    const uint32_t lead = t->offer[0] - t->pause_start;
    if (close != t->reference[0])
        flags |= PRD_PHASE;
    if (f->direct) {
        const struct accu_refresh_edge edge = visit->base.probe.bank;
        const uint32_t settle = t->pause_start - edge.upper;
        if (!edge.lower || edge.upper - edge.lower > 128 || lead > RDR_FIXED_PAUSE_LEAD ||
            settle < RDR_FIXED_EDGE_AIM || settle > RDR_FIXED_EDGE_LAST)
            flags |= PRD_PHASE;
        return flags;
    }
    uint32_t lo = visit->period_lo, hi = visit->period_hi;
    const uint32_t line = ((uint64_t)(t->pause_start - f->bank_origin) << RDC_BANK_SHIFT) / f->period;
    const uint32_t last_upper = visit->anchor.upper + (((uint64_t)line * hi + 0xffff) >> RDC_BANK_SHIFT);
    const uint32_t next_lower = visit->anchor.lower + (((uint64_t)(line + 1) * lo) >> RDC_BANK_SHIFT);
    if (lead != RDR_FIXED_PAUSE_LEAD || (line & 1) == f->bank || line > RDC_MAX_LINES ||
        (int32_t)(t->pause_start - last_upper) < RDC_BANK_QUIET ||
        (int32_t)(next_lower - t->pause_start) < RDC_BANK_TAIL ||
        !rdc_fit_period(visit->anchor, visit->after, &lo, &hi))
        flags |= PRD_PHASE;
    return flags;
}

static struct rdr_visit *rdr_visit_at(struct rdr_report *p, unsigned i)
{
    return (void *)((char *)p->visit + i * p->stride);
}

static RDR_TEXT void si_rd64_row_scope(struct accu_result *result, unsigned profile)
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
    struct rdr_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct rdr_fixed_trace *const fixed_live = (void *)(ACCU_SCRATCH(probe_packet) + RDS_LIVE_OFFSET);
    struct rdr_trace *const live = &fixed_live->base;
    volatile uint32_t *const conflict = UncachedAddr(ACCU_SCRATCH(si_read_conflict));
    volatile uint32_t *const remote = UncachedAddr(ACCU_SCRATCH(si_read_remote));
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const struct prd_case command_free = {PRD_SETTLED, 0, PRD_TRANSPORT, PRD_UNSKIPPED};
    const bool fixed = profile == RDR_FIXED_SCOPE;
    const unsigned offset = (profile - RDR_SCOPE_FIRST) / 4;
    const unsigned load_at = fixed || offset == 4 ? 10850 : 10842 + offset;
    const uint32_t *const image = fixed ? rdr_fixed_image : rdr_image;
    const uint32_t *const end = fixed ? rdr_fixed_end : rdr_end;
    const size_t bytes = 4 * (end - image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    const uint32_t start = count_now();
    *p = (struct rdr_report){
        .magic = RDR_MAGIC, .version = fixed ? 3 : 2,
        .stride = fixed ? sizeof(struct rdr_fixed_visit) : sizeof(struct rdr_visit),
        .expected = fixed ? RDR_FIXED_VISITS : RDR_VISITS,
        .code = RDS_CODE, .source = physical(work->left), .destination = physical(work->right),
        .rd_pc = RDS_CODE + 4 * ((fixed ? rdr_fixed_rd : rdr_rd) - image),
        .load_pc = RDS_CODE + 4 * ((fixed ? rdr_fixed_load : rdr_load) - image),
        .poll_pc = RDS_CODE + 4 * ((fixed ? rdr_fixed_poll : rdr_poll) - image),
        .remote = physical(remote), .conflict = physical(conflict),
    };
    bool changed_packet = false;
    const size_t capacity = fixed ? ACCU_si_rd64_fixed_code_BYTES : RDS_CODE_BYTES;
    if (bytes > capacity || witness_bytes > PRB_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin(result)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    p->video = *(volatile const uint32_t *)0xa4400000u;
    accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    prb_group_witness(&p->bridge);
    if (p->bridge.flags) {
        p->flags = p->bridge.flags;
        goto finish;
    }
    struct rdc_calibration calibration = {0};
    if (fixed && !rdc_calibrate(&calibration)) {
        p->flags = PRD_SETUP;
        goto finish;
    }
    accu_install_code((void *)RDS_CODE, image, bytes);

    const uint32_t marker = guard_word(1, WORDS);
    *conflict = marker;
    *remote = marker;
    fence();
    const uintptr_t primer[] = {
        [RDR_TERMINAL_ONLY] = 0,
        [RDR_SHAM_PRIMER] = (uintptr_t)&live->probe.sham,
        [RDR_OPEN_ROW] = (uintptr_t)&work->right[WORDS],
        [RDR_CLEAN_CONFLICT] = (uintptr_t)conflict,
        [RDR_REMOTE_ROW] = (uintptr_t)remote,
    };
    for (unsigned i = 0; i < p->expected; ++i) {
        struct rdr_visit *const visit = rdr_visit_at(p, p->complete++);
        struct rdr_fixed_visit *const selected = (void *)visit;
        memset(visit, 0, p->stride);
        struct rds_row *const r = &visit->base;
        r->reverse = !fixed && i >= RDR_ARMS;
        const unsigned cell = r->reverse ? p->expected - 1 - i : i;
        const unsigned kind = fixed ? (i % 2 ? RDR_SHAM_PRIMER : RDR_CLEAN_CONFLICT) :
            cell < 6 ? RDR_SHAM_PRIMER + cell % 3 : (cell < 8 ? RDR_REMOTE_ROW : RDR_TERMINAL_ONLY);
        const bool guard = fixed || (cell >= 3 && cell < 6) || kind == RDR_REMOTE_ROW;
        const bool quiet = !fixed && cell == 6;
        volatile const uint32_t *const observer = kind == RDR_REMOTE_ROW ? remote : &work->right[guard ? WORDS : 0];
        visit->primer_kind = kind;
        visit->guard_observer = guard;
        visit->quiet = quiet;
        r->origin = p->bridge.origin;
        r->age = RDR_AGE;
        /* Start every arm at the same horizontal setting. Only a
           rejected pre-offer BANK window may change the cadence. */
        if (!fixed) {
            refresh_write(0xa440001cu, RDR_H_TOTAL_MAX);
            refresh_write(0xa4400020u, (RDR_H_TOTAL_MAX << 16) | RDR_H_TOTAL_MAX);
        }
        struct accu_refresh_edge bank;
        if (!accu_refresh_rising_window(result, true, &bank) || !accu_refresh_resume(result) ||
            bank.upper - bank.lower > 128) {
            p->flags |= r->flags = PRD_SETUP;
            break;
        }
        prd_prepare(work, &command_free);
        changed_packet = true;
        start_dma(SI_WRITE, physical(work->left), true);
        if (!wait_completion()) {
            p->flags |= r->flags = PRD_SETUP;
            break;
        }
        visit->upload.lo = count_now();
        acknowledge();
        visit->upload.mi = *mi_irq;
        visit->upload.hi = count_now();
        const uint32_t upload_end = count_now();
        while (count_now() - upload_end < PRD_QUIET)
            ;
        while (count_now() >= UINT32_MAX - (RDR_HISTORY_BUDGET * 33 * SIR_PERIOD_COUNT + RDS_PAUSE_LIMIT))
            ;
        if (fixed) {
            memset(&fixed_live->fixed, 0, sizeof fixed_live->fixed);
            if (!rdc_bank_edge(&selected->anchor)) {
                p->flags |= r->flags = PRD_SETUP;
                break;
            }
            selected->period_lo = calibration.period_lo;
            selected->period_hi = calibration.period_hi;
            fixed_live->fixed.bank = (i / 2) % 2;
            fixed_live->fixed.direct = i >= RDR_FIXED_VISITS / 2;
            fixed_live->fixed.bank_origin = selected->anchor.lower + (selected->anchor.upper - selected->anchor.lower) / 2;
            fixed_live->fixed.period = selected->period_lo + (selected->period_hi - selected->period_lo) / 2;
        }
        *live = (struct rdr_trace){
            .base = {
                .target = pxs_history[RDS_HISTORY_ENTRY][0], .other = pxs_history[RDS_HISTORY_ENTRY][1],
                .address = (uintptr_t)observer,
                .sentinel = guard_word(1, guard ? WORDS : 0), .payload = prd_word(0, 0, false, PRD_UNSKIPPED),
                .guard = prd_word(PRD_GUARD_WORD, 0, false, PRD_UNSKIPPED),
            },
            .probe = {
                .load_at = quiet ? load_at - RDR_QUIET_LEAD : load_at,
                .primer = primer[kind], .origin = r->origin, .sham = marker,
            },
        };
        visit->upload.status = r->before_status = si[SI_STATUS];
        r->before_mi = *mi_irq;
        r->fault = ((rdr_runner *)RDS_CODE)(live, p->destination, r->origin, 2 * r->age + RDS_PHASE);
        live->base.resumed_ri = *ri;
        visit->probe = live->probe;
        r->trace = live->base;
        r->steered = !live->probe.fallback;
        visit->horizontal = refresh_read(0xa440001cu);
        r->after_status = si[SI_STATUS];
        r->after_mi = *mi_irq;
        r->flags = r->fault ? PRD_SETUP : rdr_check(visit, work, fixed && r->steered);
        if (fixed) {
            selected->fixed = fixed_live->fixed;
            if (!r->fault) {
                if (r->steered && !selected->fixed.direct && !rdc_bank_edge(&selected->after))
                    r->flags |= PRD_SETUP;
                else
                    r->flags |= rdr_fixed_check(selected);
            }
        }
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
    for (unsigned i = 0; i < p->complete; ++i) {
        struct rds_row *const r = &rdr_visit_at(p, i)->base;
        if (!r->flags && !rds_retirement_check(r, true))
            p->flags |= r->flags = PRD_TIMING;
    }
    p->elapsed = count_now() - start;
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct rdr_report, visit) + p->complete * p->stride);
    accu_exact_scored(result, p->flags, PRD_TIMING | RDS_SAMPLE);
}

#undef RDR_TEXT
