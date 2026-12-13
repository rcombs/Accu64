#define RFR_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.43.rsp_first_retirement." #name)))
#define RFR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.43.rsp_first_retirement")))

enum { RFR_FIRST, RFR_LATER, RFR_SHAM, RFR_FORMS };
enum { RFR_QUICK_MARK = RVP_MARKER + 1, RFR_QUICK_STATUS, RFR_QUICK_IRQ, RFR_PRE_MARK };
enum {
    RFR_VECTOR_KEY = 1 << 14, RFR_COUNTER = 0x178, RFR_SEED_WORD = 0x360, RFR_LEAD = 6,
    RFR_WORD = 0x51ad23c0, RFR_LONG = RVI_ITERATIONS, RFR_SHORT = RVI_ITERATIONS / 2,
};
struct rfr_tap { uint8_t observer, age; };
static const struct rfr_tap rfr_scalar_taps[] RFR_DATA = {
    {RVP_PRE, 224}, {RFR_QUICK_STATUS, 0}, {RVP_POST, 0}, {RVP_POST, 8},
    {RFR_PRE_MARK, 224}, {RFR_QUICK_MARK, 0}, {RVP_MARKER, 0}, {RVP_MARKER, 1}, {RVP_MARKER, 2},
    {RVP_MARKER, 3}, {RVP_MARKER, 4}, {RVP_MARKER, 6}, {RVP_MARKER, 8},
    {RVP_MARKER, 10}, {RVP_MARKER, 12}, {RVP_MARKER, 16}, {RVP_MARKER, 24},
    {RVP_MARKER, 32}, {RVP_MARKER, 48}, {RVP_MARKER, 64},
    {RFR_QUICK_IRQ, 0}, {RVD_IRQ, 0}, {RVD_IRQ, 8}, {RVD_IRQ, 16},
    {RVD_IRQ, 24}, {RVD_IRQ, 40}, {RVD_IRQ, 64},
};
static const int16_t rfr_signal_offsets[] RFR_DATA = {-64, -40, -24, -12, -6, 0, 6, 12, 24, 40, 64};
static const int16_t rfr_irq_offsets[] RFR_DATA = {-80, -32, 0, 32, 80};
enum {
    RFR_SCALAR_TAPS = sizeof rfr_scalar_taps / sizeof *rfr_scalar_taps,
    RFR_SIG_TAPS = sizeof rfr_signal_offsets / sizeof *rfr_signal_offsets,
    RFR_IRQ_TAPS = sizeof rfr_irq_offsets / sizeof *rfr_irq_offsets,
    RFR_ROWS = 2 * RVP_PHASES * (RFR_FORMS * RFR_SCALAR_TAPS + 4 * (RFR_SIG_TAPS + RFR_IRQ_TAPS)),
};
_Static_assert((int)RFR_ROWS <= (int)RVD_ROWS && RFR_COUNTER + 4 < RVI_SAVED,
               "First retirement and length controls fit the report and local guards");

extern const uint32_t accu_rfr_seed[], accu_rfr_seed_end[], accu_rfr_body[], accu_rfr_body_end[];
extern const uint32_t accu_rfr_first[], accu_rfr_later[], accu_rfr_break[];
extern const uint32_t accu_rvp_after_release[], accu_rvp_wait[], accu_rvp_tap_open[];

static RFR_TEXT(quick) void rfr_quick(bool quick)
{
    const unsigned start = rvp_pc(accu_rvp_after_release);
    const uint32_t short_path[] = {
        rvc_branch(0x04110000u, start, rvp_pc(accu_rvp_tap_open)),
        0,
        rvc_branch(0x10000000u, start + 8, rvp_pc(accu_rvp_wait)),
        0,
    };
    /* The two Count bookends and LW at the common tap are unchanged. */
    accu_install_code((void *)start, quick ? short_path : accu_rvp_after_release, sizeof short_path);
}

static RFR_TEXT(scalar) bool rfr_scalar(unsigned form)
{
    dmem[RFR_SEED_WORD / 4] = GUARD;
    dmem[RFR_SEED_WORD / 4 + 1] = GUARD;
    /* Verify the preloaded registers through their local copies. The
       setup run's PC is superseded by the sampled release. */
    auxiliary(accu_rfr_seed, accu_rfr_seed_end);
    const uint32_t idle = SP_STATUS_HALTED | SP_STATUS_BROKE;
    if ((sp[4] & (idle | DMA_FLAGS)) != idle || (*mi & SP_IRQ) ||
        dmem[RFR_SEED_WORD / 4] != RFR_WORD || dmem[RFR_SEED_WORD / 4 + 1])
        return false;
    install(accu_rfr_body, accu_rfr_body_end);
    imem[RVI_IMEM / 4 + (accu_rfr_first - accu_rfr_body)] = form == RFR_FIRST ? *accu_rfr_first : 0;
    imem[RVI_IMEM / 4 + (accu_rfr_later - accu_rfr_body)] = form == RFR_LATER ? *accu_rfr_later : 0;
    dmem[RVP_MARK_DMEM / 4 - 1] = GUARD;
    dmem[RVP_MARK_DMEM / 4] = RVP_OLD_MARK;
    dmem[RVP_MARK_DMEM / 4 + 1] = ~GUARD;
    dmem[RFR_COUNTER / 4] = GUARD;
    dmem[RFR_COUNTER / 4 + 1] = ~GUARD;
    sync_bus();
    return true;
}

static RFR_TEXT(loop) void rfr_loop(const struct rvd_report *p, unsigned worker, unsigned length,
                                  struct output *want)
{
    const enum kernel kernel = worker ? LQV_IMMEDIATE : MAC_INDEPENDENT;
    expected(kernel, want);
    install(accu_rvi_worker, accu_rvi_worker_end);
    for (unsigned i = 0; i < RVI_SLOTS; ++i)
        imem[p->body / 4 + i] = p->work[worker][i];
    /* The second pass resets the same loop counter in the branch delay slot. */
    const unsigned reset = (p->signal - p->imem) / 4 + 3;
    imem[p->imem / 4] = (accu_rvi_worker[0] & 0xffff0000u) | length;
    imem[p->imem / 4 + reset] = (accu_rvi_worker[reset] & 0xffff0000u) | length;
    want->iterations = 2 * length;

    if (kernel == MAC_INDEPENDENT && length != RFR_LONG) {
        const unsigned pairs = want->iterations * RVI_SLOTS / 2;
        for (unsigned i = 0; i < 8; ++i) {
            const int64_t product = (int64_t)(int16_t)inputs[2][i] * (int16_t)inputs[3][i] * 65536;
            const int64_t acc = (product + inputs[0][i]) * pairs;
            const int64_t before = acc - product;
            const int64_t lo_mid = before >> 16, hi_mid = acc >> 16;
            want->lane[0][i] = lo_mid < INT16_MIN ? 0 : lo_mid > INT16_MAX ? UINT16_MAX : (uint16_t)before;
            want->lane[1][i] = hi_mid < INT16_MIN ? INT16_MIN : hi_mid > INT16_MAX ? INT16_MAX : hi_mid;
            want->lane[2][i] = acc >> 32;
            want->lane[3][i] = acc >> 16;
            want->lane[4][i] = acc;
        }
    }
    sync_bus();
}

static RFR_TEXT(visit) void rfr_visit(struct rvd_report *p, unsigned key, unsigned observer, unsigned target,
                                     const struct output *want)
{
    struct rvd_row *const r = &p->rows[p->count++];
    const unsigned phase = (key >> 9) & 3, form = (key >> 11) & 3;
    const bool scalar = !(key & RFR_VECTOR_KEY);
    const bool quick = observer >= RFR_QUICK_MARK && observer <= RFR_QUICK_IRQ;
    const bool before = observer == RVP_PRE || observer == RFR_PRE_MARK;
    const bool marker = observer == RVP_MARKER || observer == RFR_QUICK_MARK || observer == RFR_PRE_MARK;
    const bool irq = observer == RVD_IRQ || observer == RFR_QUICK_IRQ;
    const struct rvp_plan plan = {
        {RVD_FIRST_AGE, RVD_FIRST_AGE, 0xa4040008u, 0, 0xa4100004u, 0,
         marker ? 0xa4000000u + RVP_MARK_DMEM : irq ? 0xa4300008u : 0xa4040010u, target},
        before ? 1 : scalar ? 2 : 0,
    };
    r->key = key;
    r->observer = observer;
    r->target = target;
    if (!quiet() || (*mi & (SP_IRQ | RVD_MI_DP)) || (sp[4] & DMA_FLAGS) || (scalar && !rfr_scalar(form))) {
        r->flags = BAD_SETUP;
        r->status = sp[4];
        r->pc = *pc;
        r->mi = *mi;
        r->local_hash = dmem[RFR_SEED_WORD / 4];
        r->guard_left = dmem[RFR_SEED_WORD / 4 + 1];
        goto record;
    }
    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    const uint32_t mem = sp[0], cursor = sp[1];
    if (!scalar) {
        dmem[RVI_OUTPUT / 4] = 0;
        for (unsigned i = 0; i < 4; ++i)
            dmem[RVI_STORE / 4 + i] = GUARD;
    }
    rfr_quick(quick);
    rvp_patch(accu_rvp_phase, rvc_branch(*accu_rvp_phase, rvp_pc(accu_rvp_phase),
                                        rvp_pc(accu_rvp_sled_end) - phase * 8));
    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    typedef unsigned rfr_sampler(const struct rvp_plan *, struct rvd_clock *);
    if (((rfr_sampler *)(uintptr_t)p->cpu)(&plan, &r->clock)) {
        r->flags = BAD_PHASE | RVD_NO_CLOCK;
        goto record;
    }
    struct rvd_clock *const c = &r->clock;
    if (quick)
        c->a_lo = c->a_hi = c->b_lo = c->b_hi = 0;
    r->ri_after = *ri_select;
    r->mi = *mi;
    r->pc = *pc;
    r->status = sp[4];
    r->mem = sp[0];
    r->cursor = sp[1];
    r->len = sp[2];
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->dp_status = dp[3];
    sp[4] = STOP_SP;
    sync_bus();
    r->ack = *mi;

    if (!quiet() || c->edge_hi - c->edge_lo > 128 || c->stop - c->edge_hi > 128 ||
        c->release_lo - c->edge_hi - RVD_RELEASE_AGE > 24 ||
        c->release_hi - c->release_lo > 80 || c->tap_hi - c->tap_lo > 128 ||
        c->close - c->release_hi < RVD_WAIT_AGE)
        r->flags |= BAD_PHASE;
    if (before) {
        if (c->release_lo - c->tap_hi > 64 ||
            (marker ? c->value != RVP_OLD_MARK : !(c->value & SP_STATUS_HALTED)))
            r->flags |= RVD_BAD_SAMPLE;
    } else if (c->tap_lo - c->release_hi - target > 16) {
        r->flags |= BAD_PHASE;
    }

    const uint32_t finish = scalar ? p->imem + 4 * (accu_rfr_break - accu_rfr_body) : p->stop;
    const uint32_t expected = SP_STATUS_HALTED | SP_STATUS_BROKE | (scalar ? 0 : SP_STATUS_SIG0);
    if (!(r->mi & SP_IRQ) || (r->status & (expected | DMA_FLAGS | SP_STATUS_SIG0)) != expected ||
        r->pc != finish + 4 || r->mem != mem || r->cursor != cursor)
        r->flags |= BAD_RSP;
    if ((r->mi & RVD_MI_DP) || (r->dp_status & RVD_DP_ACTIVE) || (r->ack & (SP_IRQ | RVD_MI_DP)))
        r->flags |= BAD_ACK;

    if (scalar) {
        r->worker_hash = dmem[RFR_COUNTER / 4];
        r->local_hash = dmem[RVP_MARK_DMEM / 4];
        r->guard_left = dmem[RVP_MARK_DMEM / 4 - 1];
        r->guard_right = dmem[RVP_MARK_DMEM / 4 + 1];
        if (r->worker_hash != RFR_LEAD || r->local_hash != (form == RFR_SHAM ? RVP_OLD_MARK : RFR_WORD) ||
            r->guard_left != GUARD || r->guard_right != ~GUARD || dmem[RFR_COUNTER / 4 + 1] != ~GUARD)
            r->flags |= BAD_DATA;
        if (marker && c->value != RVP_OLD_MARK && (form == RFR_SHAM || c->value != RFR_WORD))
            r->flags |= RVD_BAD_SAMPLE;
    } else {
        struct output actual;
        if (!check_data(&actual, want, false))
            r->flags |= BAD_DATA;
        r->worker_hash = actual.iterations;
        for (unsigned lane = 0; lane < 5; ++lane)
            for (unsigned i = 0; i < 8; ++i)
                r->local_hash = rvd_hash(r->local_hash, actual.lane[lane][i]);
    }
record:
    p->failed |= r->flags;
}

static RFR_TEXT(run) void rfr_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct rvd_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x52465231; /* RFR1 */
    p->version = 1;
    p->mode = RFR_SCOPE;
    p->row_bytes = sizeof(struct rvd_row);
    p->imem = RVI_IMEM;
    p->body = RVI_IMEM + 4 * (accu_rvi_body - accu_rvi_worker);
    p->signal = RVI_IMEM + 4 * (accu_rvi_signal - accu_rvi_worker);
    p->stop = RVI_IMEM + 4 * (accu_rvi_break - accu_rvi_worker);
    p->cpu = rvp_pc(accu_rvp_cpu);
    p->release = rvp_pc(accu_rvp_release);
    p->offer_a = rvp_pc(accu_rvp_offer_a);
    p->offer_b = rvp_pc(accu_rvp_offer_b);
    p->tap = rvp_pc(accu_rvp_tap);
    p->local = RVP_MARK_DMEM;
    if (!accu_probe_quiet_ntsc_video() || !quiet() ||
        !auxiliary(accu_rvi_save, accu_rvi_save_end)) {
        p->failed = BAD_SETUP;
        goto report;
    }
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    restore_inputs();
    prepare();
    accu_install_code((void *)p->cpu, accu_rvp_cpu, FG_CODE_BYTES);
    rvp_patch(accu_rvp_offer_a, 0);
    rvp_patch(accu_rvp_offer_b, 0);
    memcpy(p->work[0], accu_rvi_bodies + MAC_INDEPENDENT * RVI_SLOTS, sizeof p->work[0]);
    memcpy(p->work[1], accu_rvi_bodies + LQV_IMMEDIATE * RVI_SLOTS, sizeof p->work[1]);

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < RFR_FORMS * RVP_PHASES && !(p->failed & RVD_ABORT); ++i) {
            const unsigned cell = visit ? RFR_FORMS * RVP_PHASES - 1 - i : i;
            const unsigned key = (visit << 8) | ((cell % RVP_PHASES) << 9) | ((cell / RVP_PHASES) << 11);
            for (unsigned t = 0; t < RFR_SCALAR_TAPS && !(p->failed & RVD_ABORT); ++t) {
                const struct rfr_tap *const tap = &rfr_scalar_taps[visit ? RFR_SCALAR_TAPS - 1 - t : t];
                rfr_visit(p, key, tap->observer, tap->age, NULL);
            }
        }
        for (unsigned i = 0; i < 4 && !(p->failed & RVD_ABORT); ++i) {
            const unsigned cell = visit ? 3 - i : i;
            const unsigned worker = cell >> 1;
            const bool short_loop = cell & 1;
            struct output want;
            rfr_loop(p, worker, short_loop ? RFR_SHORT : RFR_LONG, &want);
            const unsigned signal = rvp_centers[RVD_SIG][worker] / (short_loop ? 2 : 1);
            const unsigned terminal = rvp_centers[RVD_IRQ][worker] / (short_loop ? 2 : 1);
            for (unsigned phase = 0; phase < RVP_PHASES && !(p->failed & RVD_ABORT); ++phase) {
                const unsigned key = RFR_VECTOR_KEY | (visit << 8) | (worker << 5) | (short_loop << 11) |
                                     ((visit ? RVP_PHASES - 1 - phase : phase) << 9);
                for (unsigned n = 0; n < RFR_SIG_TAPS + RFR_IRQ_TAPS && !(p->failed & RVD_ABORT); ++n) {
                    const unsigned t = visit ? RFR_SIG_TAPS + RFR_IRQ_TAPS - 1 - n : n;
                    const bool irq = t >= RFR_SIG_TAPS;
                    rfr_visit(p, key, irq ? RVD_IRQ : RVD_SIG,
                              irq ? terminal + rfr_irq_offsets[t - RFR_SIG_TAPS] : signal + rfr_signal_offsets[t],
                              &want);
                }
            }
        }
    }

    if (!auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        p->failed |= BAD_RESTORE;
    C0_WRITE_STATUS(status);
report:
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct rvd_report, rows) + p->count * sizeof p->rows[0]);
    accu_exact(result, p->failed, 0);
}
