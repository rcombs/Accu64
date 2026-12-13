#define RPE_TEXT(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.44.rsp_effect_publication." #name)))
#define RPE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.44.rsp_effect_publication")))

enum { RPE_FIRST, RPE_MIDDLE, RPE_LATER, RPE_SHAM, RPE_DELAY_BREAK, RPE_FORMS };
enum { RPE_MIDDLE_SLOT = 3, RPE_BREAK_NOPS = 16, RPE_MAX_NOPS = 28, RPE_GATE = 0x100, RPE_NO_IRQ = 1 << 14 };
static const uint16_t rpe_marker_taps[] RPE_DATA = {0, 1, 2, 3, 4, 5, 6, 8, 12, 16, RPE_GATE + 40};
static const uint16_t rpe_completion_taps[] RPE_DATA = {0, 4, 8, 16, 28, RPE_GATE + 24, RPE_GATE + 48};
enum {
    RPE_MARKER_TAPS = sizeof rpe_marker_taps / sizeof *rpe_marker_taps,
    RPE_COMPLETION_TAPS = sizeof rpe_completion_taps / sizeof *rpe_completion_taps,
    RPE_TAPS = 2 + RPE_MARKER_TAPS + 4 * RPE_COMPLETION_TAPS,
    RPE_ROWS = VISITS * RVP_PHASES * RPE_FORMS * RPE_TAPS,
};
_Static_assert((int)RPE_ROWS <= (int)RVD_ROWS &&
               RVI_IMEM + 4 * (RFR_LEAD + RPE_BREAK_NOPS + 6) < 0x1000,
               "Publication profiles fit the mailbox and local instruction memory");

extern const uint32_t accu_rvp_release_command[];

static RPE_TEXT(program) bool rpe_program(unsigned form)
{
    const unsigned base_form = form == RPE_FIRST || form == RPE_DELAY_BREAK ? RFR_FIRST :
                               form == RPE_LATER ? RFR_LATER : RFR_SHAM;
    if (!rfr_scalar(base_form))
        return false;
    if (form == RPE_MIDDLE) {
        imem[RVI_IMEM / 4] = accu_rfr_body[1];
        imem[RVI_IMEM / 4 + RPE_MIDDLE_SLOT] = *accu_rfr_first;
    }
    if (form == RPE_DELAY_BREAK) {
        const unsigned at = RVI_IMEM / 4 + (accu_rfr_break - accu_rfr_body);
        for (unsigned n = 0; n < RPE_BREAK_NOPS; ++n)
            imem[at + n] = 0;
        imem[at + RPE_BREAK_NOPS] = *accu_rfr_break;
        imem[at + RPE_BREAK_NOPS + 1] = 0;
    }
    sync_bus();
    return true;
}

static RPE_TEXT(path) bool rpe_path(bool short_path, unsigned nops, bool irq)
{
    const unsigned start = rvp_pc(accu_rvp_after_release);
    const unsigned wait = rvp_pc(accu_rvp_wait);
    uint32_t route[RPE_MAX_NOPS + 4] = {0};
    if (sizeof route > wait - start || (short_path && nops > RPE_MAX_NOPS))
        return false;
    /* Each short route branches to the original cached Count/LW/Count.
       Program and warm its slots before starting the beam wait. */
    if (short_path) {
        route[nops] = rvc_branch(0x04110000u, start + 4 * nops, rvp_pc(accu_rvp_tap_open));
        route[nops + 2] = rvc_branch(0x10000000u, start + 4 * (nops + 2), wait);
    } else {
        memcpy(route, accu_rvp_after_release, sizeof route);
        route[(rvp_pc(accu_rvp_offer_a) - start) / 4] = 0;
        route[(rvp_pc(accu_rvp_offer_b) - start) / 4] = 0;
    }
    accu_install_code((void *)start, route, sizeof route);
    const unsigned command = irq ? FG_RELEASE :
        (FG_RELEASE & ~SP_WSTATUS_SET_INTR_BREAK) | SP_WSTATUS_CLEAR_INTR_BREAK;
    rvp_patch(accu_rvp_release_command, (*accu_rvp_release_command & 0xffff0000u) | command);
    return true;
}

static RPE_TEXT(visit) void rpe_visit(struct rvd_report *p, unsigned key, unsigned observer, unsigned target)
{
    const unsigned form = (key >> 11) & 7;
    const unsigned phase = (key >> 9) & 3;
    const bool irq = !(key & RPE_NO_IRQ);
    const bool before = observer == RVP_PRE || observer == RFR_PRE_MARK;
    const bool marker = observer == RVP_MARKER || observer == RFR_PRE_MARK;
    const bool sample_irq = observer == RVD_IRQ;
    const bool short_path = !before && !(target & RPE_GATE);
    const unsigned age = target & 0xff;
    const struct rvp_plan plan = {
        {RVD_FIRST_AGE, RVD_FIRST_AGE, 0xa4040008u, 0, 0xa4100004u, 0,
         marker ? 0xa4000000u + RVP_MARK_DMEM : sample_irq ? 0xa4300008u : 0xa4040010u, age},
        before ? 1 : 2,
    };
    struct rvd_row *const r = &p->rows[p->count++];
    r->key = key;
    r->observer = observer;
    r->target = target;
    if (!quiet() || (*mi & (SP_IRQ | RVD_MI_DP)) || (sp[4] & DMA_FLAGS) || !rpe_program(form) ||
        !rpe_path(short_path, short_path ? age : 0, irq)) {
        r->flags = BAD_SETUP;
        goto record;
    }

    sp[4] = STOP_SP;
    *pc = RVI_IMEM;
    const uint32_t mem = sp[0], cursor = sp[1], len = sp[2];
    rvp_patch(accu_rvp_phase, rvc_branch(*accu_rvp_phase, rvp_pc(accu_rvp_phase),
                                        rvp_pc(accu_rvp_sled_end) - phase * 8));
    r->ri_before = *ri_select;
    vi[0] = 0x13016;
    sync_bus();
    typedef unsigned rpe_sampler(const struct rvp_plan *, struct rvd_clock *);
    struct rvd_clock *const c = &r->clock;
    if (((rpe_sampler *)(uintptr_t)p->cpu)(&plan, c)) {
        r->flags = BAD_PHASE | RVD_NO_CLOCK;
        goto record;
    }
    /* Neither timing path offers DMA or END. Clear saved register slots
       that have no offer meaning on the direct route. */
    if (short_path)
        c->a_lo = c->a_hi = c->b_lo = c->b_hi = 0;
    r->ri_after = *ri_select;
    r->mi = *mi;
    r->status = sp[4];
    r->pc = *pc;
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
            (marker ? c->value != RVP_OLD_MARK :
                (c->value & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) != SP_STATUS_HALTED))
            r->flags |= RVD_BAD_SAMPLE;
    } else if (c->tap_lo - c->release_hi - (short_path ? 0 : age) > (short_path ? 48 : 16)) {
        r->flags |= BAD_PHASE;
    }

    const uint32_t expected_status = SP_STATUS_HALTED | SP_STATUS_BROKE |
        (irq ? SP_STATUS_INTERRUPT_ON_BREAK : 0);
    const uint32_t status_mask = SP_STATUS_HALTED | SP_STATUS_BROKE |
        SP_STATUS_INTERRUPT_ON_BREAK | DMA_FLAGS | SP_STATUS_SIG0;
    const unsigned finish = p->source[form == RPE_DELAY_BREAK];
    if ((r->status & status_mask) != expected_status || r->pc != finish + 4 ||
        r->mem != mem || r->cursor != cursor || r->len != len)
        r->flags |= BAD_RSP;
    if (!!(r->mi & SP_IRQ) != irq || (r->mi & RVD_MI_DP) || (r->dp_status & RVD_DP_ACTIVE) ||
        (r->ack & (SP_IRQ | RVD_MI_DP)) || (sample_irq && !irq && (c->value & SP_IRQ)))
        r->flags |= BAD_ACK;

    r->worker_hash = dmem[RFR_COUNTER / 4];
    r->local_hash = dmem[RVP_MARK_DMEM / 4];
    r->guard_left = dmem[RVP_MARK_DMEM / 4 - 1];
    r->guard_right = dmem[RVP_MARK_DMEM / 4 + 1];
    const uint32_t end_word = form == RPE_SHAM ? RVP_OLD_MARK : RFR_WORD;
    if (r->worker_hash != RFR_LEAD || r->local_hash != end_word || r->guard_left != GUARD ||
        r->guard_right != ~GUARD || dmem[RFR_COUNTER / 4 + 1] != ~GUARD)
        r->flags |= BAD_DATA;
    if ((marker && c->value != RVP_OLD_MARK && c->value != end_word) ||
        (!before && !marker && !sample_irq && (c->value & DMA_FLAGS)))
        r->flags |= RVD_BAD_SAMPLE;
record:
    p->failed |= r->flags;
}

static RPE_TEXT(cell) void rpe_cell(struct rvd_report *p, unsigned visit, unsigned key)
{
    for (unsigned n = 0; n < RPE_TAPS && !(p->failed & RVD_ABORT); ++n) {
        unsigned t = visit ? RPE_TAPS - 1 - n : n;
        if (t < 2) {
            rpe_visit(p, key, t ? RFR_PRE_MARK : RVP_PRE, 224);
        } else if (t < 2 + RPE_MARKER_TAPS) {
            rpe_visit(p, key, RVP_MARKER, rpe_marker_taps[t - 2]);
        } else {
            t -= 2 + RPE_MARKER_TAPS;
            const unsigned group = t / RPE_COMPLETION_TAPS;
            rpe_visit(p, key | (group & 1 ? RPE_NO_IRQ : 0), group < 2 ? RVP_POST : RVD_IRQ,
                      rpe_completion_taps[t % RPE_COMPLETION_TAPS]);
        }
    }
}

static RPE_TEXT(run) void rpe_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct rvd_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = 0x52504531; /* RPE1 */
    p->version = 1;
    p->mode = RPE_SCOPE;
    p->row_bytes = sizeof(struct rvd_row);
    p->imem = RVI_IMEM;
    p->body = RVI_IMEM + 4 * RPE_MIDDLE_SLOT;
    p->stop = RVI_IMEM + 4 * (accu_rfr_break - accu_rfr_body);
    p->cpu = rvp_pc(accu_rvp_cpu);
    p->release = rvp_pc(accu_rvp_release);
    p->tap = rvp_pc(accu_rvp_tap);
    p->source[0] = p->stop;
    p->source[1] = p->stop + 4 * RPE_BREAK_NOPS;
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

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < RPE_FORMS * RVP_PHASES && !(p->failed & RVD_ABORT); ++i) {
            const unsigned cell = visit ? RPE_FORMS * RVP_PHASES - 1 - i : i;
            const unsigned key = (visit << 8) | ((cell % RVP_PHASES) << 9) | ((cell / RVP_PHASES) << 11);
            rpe_cell(p, visit, key);
        }
    }

    if (!auxiliary(accu_rvi_restore, accu_rvi_restore_end))
        p->failed |= BAD_RESTORE;
    C0_WRITE_STATUS(status);
report:
    accu_probe_capture(ACCU_RSP_FOREGROUND, p, offsetof(struct rvd_report, rows) + p->count * sizeof p->rows[0]);
    accu_exact(result, p->failed, 0);
}

static RPE_TEXT(dispatch_other) void rpe_dispatch_other(struct accu_result *result)
{
    if (accu_memory_map_argument() == RPE_SCOPE)
        rpe_run(result);
    else
        hfp_dispatch_other(result);
}
