enum { PRIOR_DRAINED, PRIOR_LIVE, PRIOR_ARMS, PRIOR_DWELL = 768 };
enum { PRIOR_DP, PRIOR_SP, PRIOR_EVENTS };
enum {
    PRIOR_SETUP = 1, PRIOR_LAUNCH = 2, PRIOR_ORDER = 4, PRIOR_ACK = 8,
    PRIOR_DP_STATE = 16, PRIOR_SP_STATE = 32, PRIOR_PAYLOAD = 64,
};
struct prior_span { uint32_t lo, hi; };
struct prior_state {
    struct prior_span ticks;
    uint32_t current, dpc_status, sp_status, mi;
};
struct prior_event {
    struct prior_span edge, ack;
    uint32_t mi, after_ack, current, dpc_status, sp_status;
};
struct prior_trial {
    uint32_t end, beam, ai_len, pc, work, paint, failed;
    struct prior_span submission, release;
    struct prior_state before, after;
    struct prior_event event[PRIOR_EVENTS];
};
static struct prior_trial (*prior_release_trace)[PRIOR_ARMS]
    __attribute__((section(".gnu.linkonce.b.accu64_prior_release_trace")));

static struct prior_state sample_prior_state(uint32_t epoch)
{
    struct prior_state s;
    s.ticks.lo = TICKS_READ() - epoch;
    s.current = dpc[DPC_CURRENT];
    s.dpc_status = dpc[DPC_STATUS];
    s.sp_status = *sp_status;
    s.mi = *mi_interrupt;
    s.ticks.hi = TICKS_READ() - epoch;
    return s;
}

static void observe_prior_notices(struct prior_trial *t, uint32_t epoch, uint32_t clear[PRIOR_EVENTS],
                                  struct prior_span sample, uint32_t mi, bool service)
{
    static const unsigned bits[] = {MI_DP, MI_SP};
    for (unsigned i = 0; i < PRIOR_EVENTS; ++i) {
        struct prior_event *e = &t->event[i];
        if (!(mi & bits[i])) {
            clear[i] = sample.lo;
            continue;
        }

        if (!e->edge.hi) {
            e->edge = (struct prior_span){clear[i], sample.hi};
            e->mi = mi;
            e->current = dpc[DPC_CURRENT];
            e->dpc_status = dpc[DPC_STATUS];
            e->sp_status = *sp_status;
        }
        if (!service || e->ack.hi)
            continue;
        e->ack.lo = TICKS_READ() - epoch;

        if (i == PRIOR_DP)
            ack_dp();
        else {
            *sp_status = SP_WSTATUS_CLEAR_INTR;
            dma_barrier();
        }
        e->after_ack = *mi_interrupt;
        e->ack.hi = TICKS_READ() - epoch;
    }
}

static bool wait_prior_notices(struct prior_trial *t, uint32_t epoch, uint32_t clear[PRIOR_EVENTS],
                               bool launched)
{
    const uint32_t start = TICKS_READ();
    do {
        struct prior_span read;
        read.lo = TICKS_READ() - epoch;
        const uint32_t mi = *mi_interrupt;
        read.hi = TICKS_READ() - epoch;
        observe_prior_notices(t, epoch, clear, read, mi, true);

        if (t->event[PRIOR_DP].ack.hi && (!launched || t->event[PRIOR_SP].ack.hi))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(4));
    return false;
}

/* Record DP state when SP is released. A completion already pending at release
 * belongs to prior work even if the CPU services it afterward. */
static bool prior_release_trial(struct prior_trial *t, bool live, uint32_t terminal_pc)
{
    const unsigned last = sizeof draw / sizeof *draw - 1;
    volatile uint32_t *const pixels = UncachedAddr(draw);
    pixels[0] = pixels[last] = ~FILL;
    accu_prior_dp_rsp_reset();
    dma_barrier();

    const uint32_t base = physical(commands);
    t->end = base + sizeof commands;
    const uint32_t epoch = TICKS_READ();
    if (!wait_line(PHASE - 6) || !wait_line(live ? PHASE : PHASE - 4))
        goto timeout;
    dpc[DPC_START] = base;
    dma_barrier();
    uint32_t clear[PRIOR_EVENTS] = {TICKS_READ() - epoch, TICKS_READ() - epoch};
    if (*mi_interrupt & (MI_DP | MI_SP))
        goto timeout;
    dp_inflight = true;
    t->submission.lo = TICKS_READ() - epoch;
    dpc[DPC_END] = t->end;
    dma_barrier();
    t->submission.hi = TICKS_READ() - epoch;

    if (!live && (!wait_prior_notices(t, epoch, clear, false) || !wait_line(PHASE)))
        goto timeout;
    const uint32_t settle = TICKS_READ();
    while (TICKS_READ() - settle < PRIOR_DWELL) {}
    t->beam = vi[4];
    t->ai_len = *ai;
    t->before = sample_prior_state(epoch);
    observe_prior_notices(t, epoch, clear, t->before.ticks, t->before.mi, false);
    t->release.lo = TICKS_READ() - epoch;
    accu_overlap_sp_launch(false);
    t->release.hi = TICKS_READ() - epoch;
    t->after = sample_prior_state(epoch);
    observe_prior_notices(t, epoch, clear, t->after.ticks, t->after.mi, true);

    if (!wait_prior_notices(t, epoch, clear, true))
        goto timeout;

    const struct prior_event *dp = &t->event[PRIOR_DP], *sp = &t->event[PRIOR_SP];
    if ((t->beam & 0x3feu) != PHASE || t->ai_len ||
        (t->before.sp_status & 0xfu) != SP_STATUS_HALTED ||
        t->before.current != t->end || (t->before.mi & (MI_DP | MI_SP)) ||
        (live ? !(t->before.dpc_status & COMMAND_BUSY) : (t->before.dpc_status & DPC_BUSY)))
        t->failed |= PRIOR_LAUNCH;
    if (live ? (dp->edge.lo < t->release.hi || dp->edge.hi >= sp->edge.lo ||
                dp->ack.hi >= sp->edge.lo) : (dp->ack.hi >= t->release.lo))
        t->failed |= PRIOR_ORDER;

    if ((dp->after_ack & MI_DP) || (sp->after_ack & MI_SP) || (*mi_interrupt & (MI_DP | MI_SP)))
        t->failed |= PRIOR_ACK;
    if (dp->current != t->end || (dp->dpc_status & DPC_BUSY) ||
        (dp->sp_status & 0xfu) != (live ? 0 : SP_STATUS_HALTED))
        t->failed |= PRIOR_DP_STATE;
    t->pc = *sp_pc;
    t->work = accu_prior_dp_rsp_work();
    if ((sp->sp_status & 0x36fu) != (3 | SP_STATUS_INTERRUPT_ON_BREAK) ||
        sp->current != t->end || (sp->dpc_status & DPC_BUSY) || t->pc != terminal_pc)
        t->failed |= PRIOR_SP_STATE;
    t->paint = pixels[0];

    if (t->paint != FILL || pixels[last] != FILL || t->work != PRIOR_SP_ITERATIONS * 7)
        t->failed |= PRIOR_PAYLOAD;
    return true;

timeout:
    t->failed |= PRIOR_SETUP;
    return false;
}

__attribute__((cold)) static void prior_release_case(struct accu_result *result)
{
    static __typeof__(*prior_release_trace) layout[OVERLAP_REPEATS] ACCU_TRACE_LAYOUT;
    prior_release_trace = accu_trace_work(&layout, sizeof layout);
    memset(prior_release_trace, 0, OVERLAP_REPEATS * sizeof *prior_release_trace);
    owned_si = owned_dp = owned_sp = owned_vi = owned_ai = dp_inflight = false;
    if (!accu_rdp_claim(result))
        return;
    owned_dp = true;
    accu_on_cleanup(restore_overlap);

    if (!accu_overlap_sp_claim(result))
        return;
    owned_sp = true;
    accu_on_cleanup(restore_overlap);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    const uint32_t terminal_pc = accu_prior_dp_rsp_prepare();
    if (!terminal_pc) {
        accu_exact(result, PRIOR_SETUP, 0);
        return;
    }
    configure_vi();
    prepare_fill_commands(commands);

    data_cache_hit_writeback_invalidate(draw, sizeof draw);
    uint32_t failed = 0;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned i = 0; i < PRIOR_ARMS; ++i) {
            const unsigned arm = i ^ (n & 1);
            struct prior_trial *t = &prior_release_trace[n][arm];
            const bool complete = prior_release_trial(t, arm == PRIOR_LIVE, terminal_pc);
            failed |= t->failed << (arm * 8);
            if (!complete)
                goto done;
        }
done:
    data_cache_hit_writeback(prior_release_trace, OVERLAP_REPEATS * sizeof *prior_release_trace);

    data_cache_hit_writeback(&prior_release_trace, sizeof prior_release_trace);
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_prior_release(struct text_chunk *chunk, overlap_text_line emit)
{
    if (!prior_release_trace)
        return;
    for (unsigned n = 0; n < OVERLAP_REPEATS; ++n)
        for (unsigned arm = 0; arm < PRIOR_ARMS; ++arm) {
            const struct prior_trial *t = &prior_release_trace[n][arm];
            if (!t->end)
                continue;
            emit(chunk, "ACCU64/1 PRIORDP %u %u %u %02x %06x %u %u %u %u %u %u %03x %08x %08x\n",
                 PRIOR_DP_SP_ID, n, arm, t->failed, t->end, t->beam, t->ai_len,
                 t->submission.lo, t->submission.hi, t->release.lo, t->release.hi, t->pc, t->work, t->paint);
            const struct prior_state *const states[] = {&t->before, &t->after};
            for (unsigned i = 0; i < 2; ++i) {
                const struct prior_state *s = states[i];
                emit(chunk, "ACCU64/1 PRIORDPSTATE %u %u %u %u %u %u %06x %03x %03x %02x\n",
                     PRIOR_DP_SP_ID, n, arm, i, s->ticks.lo, s->ticks.hi, s->current, s->dpc_status, s->sp_status, s->mi);
            }
            for (unsigned i = 0; i < PRIOR_EVENTS; ++i) {
                const struct prior_event *e = &t->event[i];
                if (e->edge.hi)
                    emit(chunk, "ACCU64/1 PRIORDPIRQ %u %u %u %u %u %u %u %u %02x %02x %06x %03x %03x %+d %+d\n",
                         PRIOR_DP_SP_ID, n, arm, i, e->edge.lo, e->edge.hi, e->ack.lo, e->ack.hi, e->mi, e->after_ack,
                         e->current, e->dpc_status, e->sp_status,
                         (int32_t)e->edge.lo - (int32_t)t->release.hi,
                         (int32_t)e->edge.hi - (int32_t)t->release.lo);
            }
        }
}
