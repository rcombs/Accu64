enum { PHASE_CAUSE, PHASE_EARLY_STATUS, PHASE_NEAR_STATUS, PHASE_LATE_STATUS, PHASE_OBSERVERS };
enum {
    PHASE_PASSES = 2, PHASE_PROGRAMS = 2, PHASE_OFFSETS = 8,
    PHASE_SETUP = 1, PHASE_EDGE = 2, PHASE_WORK = 4, PHASE_IRQ = 8,
    PHASE_TIMING = 16, PHASE_STATUS_ORDER = 32, PHASE_SPREAD = 64,
};

static const uint8_t release_offsets[PHASE_OFFSETS] = {0, 2, 4, 8, 16, 24, 32, 48};
static const int32_t first_poll[PHASE_OBSERVERS] = {-1, 19936, 19984, 20000};

struct phase_ticks {
    uint32_t anchor, release_lo, release_hi;
    uint32_t first_lo, first_hi, first_value;
    uint32_t clear_lo, clear_hi;
    uint32_t terminal_lo, terminal_hi, terminal_value, observed;
};

struct phase_trial {
    struct phase_ticks ticks;
    uint32_t entered, beam, mask, status_before, cause_before;
    uint32_t sp, pc, checksum, mi, cause, ack, cause_ack, failed;
};

static struct phase_trial (*phase_trace)[PHASE_OFFSETS][PHASE_PROGRAMS][PHASE_OBSERVERS]
    __attribute__((section(".gnu.linkonce.b.accu64_rsp_phase_trace")));
extern void accu_rsp_phase_probe(struct phase_ticks *, unsigned delay, int32_t poll, unsigned limit);

static bool observe_release_phase(struct phase_trial *r, unsigned offset, unsigned observer,
                                  unsigned words, uint32_t checksum)
{
    if (!wait_beam_line(BRANCH_PHASE - 2) || !wait_beam_line(BRANCH_PHASE)) {
        r->failed = PHASE_SETUP;
        return false;
    }
    r->entered = 1;
    r->mask = *mi_mask;
    r->status_before = sp_registers[STATUS];
    r->cause_before = prefix_cause();
    r->beam = vi_control[4];

    if ((r->beam & 0x3fe) != BRANCH_PHASE || r->mask != 1 ||
        (r->cause_before & PREFIX_IP2) || (r->status_before & (SP_HALT | SP_DMA_FLAGS)) != SP_HALT) {
        r->failed = PHASE_SETUP;
        return false;
    }
    struct phase_ticks *const t = &r->ticks;
    accu_rsp_phase_probe(t, release_offsets[offset], first_poll[observer], TICKS_FROM_MS(2));
    r->cause = prefix_cause();
    r->mi = *mi_irq;
    r->sp = sp_registers[STATUS];
    r->pc = *sp_pc;
    r->checksum = sp_dmem[OBSERVATION_OFFSET / 4];
    sp_registers[STATUS] = SP_ACK_IRQ;
    sync_access();
    r->ack = *mi_irq;
    r->cause_ack = prefix_cause();

    const unsigned mask = observer == PHASE_CAUSE ? PREFIX_IP2 : SP_HALT;
    if (!t->observed || !(t->terminal_value & mask) ||
        t->release_hi - t->release_lo > 128 ||
        t->first_hi - t->first_lo > 128 || t->terminal_hi - t->terminal_lo > 128 ||
        (t->first_lo - t->release_lo) > TICKS_FROM_MS(2))
        r->failed |= PHASE_EDGE;
    if ((r->sp & (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK | SP_DMA_FLAGS)) !=
        (SP_HALT | SP_BROKE | SP_INTR_ON_BREAK) ||
        (observer != PHASE_CAUSE && ((t->first_value | t->terminal_value) & SP_DMA_FLAGS)) ||
        r->pc != PROGRAM_OFFSET + words * 4 || r->checksum != checksum)
        r->failed |= PHASE_WORK;

    if (!(r->mi & 1) || !(r->cause & PREFIX_IP2) || (r->ack & 1) || (r->cause_ack & PREFIX_IP2))
        r->failed |= PHASE_IRQ;
    return t->observed && (r->sp & SP_HALT);
}

/* Check the order of the observations before comparing intervals. A single poll
 * can see several state changes together. */
static void phase_check_order(struct phase_trial *r, unsigned observer, const struct phase_ticks *cause)
{
    struct phase_ticks *const t = &r->ticks;
    const uint32_t lo = t->first_lo - t->release_lo, hi = t->first_hi - t->release_lo;
    const uint32_t cause_lo = cause->clear_lo - cause->release_lo;
    const uint32_t cause_hi = cause->terminal_hi - cause->release_lo;
    const bool halted = t->first_value & SP_HALT;
    /* The near poll can straddle BREAK. Permit overlap and a short
     * publication difference between SP_STATUS and the CPU interrupt. */
    if ((observer == PHASE_EARLY_STATUS && halted) || (observer == PHASE_LATE_STATUS && !halted) ||
        (halted && hi + 8 < cause_lo) || (!halted && lo > cause_hi + 8))
        r->failed |= PHASE_STATUS_ORDER;
}

static uint32_t score_release_phase(struct phase_trial (*sweep)[PHASE_PROGRAMS][PHASE_OBSERVERS])
{
    uint32_t failed = 0;
    for (unsigned program = 0; program < PHASE_PROGRAMS; ++program) {
        const struct phase_ticks *const baseline = &sweep[0][program][PHASE_CAUSE].ticks;
        const int32_t base_lo = baseline->clear_lo - baseline->release_lo;
        const int32_t base_hi = baseline->terminal_hi - baseline->release_lo;
        for (unsigned offset = 0; offset < PHASE_OFFSETS; ++offset) {
            struct phase_trial *const arms = sweep[offset][program];
            const struct phase_ticks *const cause = &arms[PHASE_CAUSE].ticks;
            const int32_t lo = cause->clear_lo - cause->release_lo;
            const int32_t hi = cause->terminal_hi - cause->release_lo;
            /* Initial N64 brackets were 19981..19990 at every release
             * offset and for both original #1025 loop bodies. */
            if (!accu_timing_at_least(lo, 19960) || !accu_timing_at_most(hi, 20004))
                arms[PHASE_CAUSE].failed |= PHASE_TIMING;
            if (!accu_timing_at_least(lo - base_hi, -20) || !accu_timing_at_most(hi - base_lo, 20))
                arms[PHASE_CAUSE].failed |= PHASE_SPREAD;
            for (unsigned observer = 0; observer < PHASE_OBSERVERS; ++observer) {
                struct phase_trial *const r = &arms[observer];
                const uint32_t offset_seen = r->ticks.release_lo - r->ticks.anchor;
                if (!accu_timing_in_range(offset_seen, release_offsets[offset], release_offsets[offset] + 4u))
                    r->failed |= PHASE_TIMING;
                if (observer != PHASE_CAUSE)
                    phase_check_order(r, observer, cause);
                failed |= r->failed;
            }
        }
    }
    return failed;
}

static bool prepare_release_phase(struct accu_result *result)
{
    static const unsigned regs[] = {4, 8, 9, 10, 11};
    prefix_saved_mask = *mi_mask;
    if (!claim_rsp(result, &restore.state))
        return false;
    save_data(sp_dmem + OBSERVATION_OFFSET / 4, 1);
    if (!save_registers(regs, sizeof regs / sizeof *regs, BRANCH_WORDS)) {
        accu_exact(result, PHASE_SETUP, 0);
        return false;
    }
    configure_branch_beam(restore_prefix);
    *mi_mask = PREFIX_MI_ONLY_SP;
    return true;
}

__attribute__((cold)) static void rsp_release_phase(struct accu_result *result)
{
    static __typeof__(*phase_trace) layout[PHASE_PASSES] ACCU_TRACE_LAYOUT;
    phase_trace = accu_trace_work(&layout, sizeof layout);
    memset(phase_trace, 0, PHASE_PASSES * sizeof *phase_trace);
    if (!prepare_release_phase(result))
        return;
    uint32_t failed = 0;
    for (unsigned pass = 0; pass < PHASE_PASSES; ++pass) {
        for (unsigned k = 0; k < PHASE_OFFSETS; ++k)
            for (unsigned p = 0; p < PHASE_PROGRAMS; ++p)
                for (unsigned a = 0; a < PHASE_OBSERVERS; ++a) {
                    const unsigned offset = pass ? PHASE_OFFSETS - 1 - k : k;
                    const unsigned program = pass ? PHASE_PROGRAMS - 1 - p : p;
                    const unsigned observer = (a + k + p + pass) % PHASE_OBSERVERS;
                    struct phase_trial *const r = &phase_trace[pass][offset][program][observer];
                    stage_branch_program(3, program ? 2 : 0);
                    const bool complete = observe_release_phase(r, offset, observer, BRANCH_WORDS, BRANCH_ITERS * 5);
                    failed |= r->failed;
                    if (!complete)
                        goto done;
                }
        failed |= score_release_phase(phase_trace[pass]);
    }
done:
    data_cache_hit_writeback(phase_trace, PHASE_PASSES * sizeof *phase_trace);

    data_cache_hit_writeback(&phase_trace, sizeof phase_trace);
    accu_exact_scored(result, failed, PHASE_TIMING | PHASE_SPREAD);
}

static void emit_phase_trial(unsigned id, unsigned pass, unsigned offset, unsigned program,
                             unsigned observer, const struct phase_trial *r,
                             struct text_chunk *chunk, rsp_timing_text_line emit)
{
    const struct phase_ticks *const t = &r->ticks;
    emit(chunk, "ACCU64/1 SPPHASE %u %u %u %u %u %u %d %08x %08x %08x %u %02x\n",
         id, pass, offset, program, observer, release_offsets[offset],
         first_poll[observer], t->anchor, t->release_lo, t->release_hi, r->beam, r->failed);
    emit(chunk, "ACCU64/1 SPPHASEPOLL %u %u %u %u %u %08x %08x %08x %08x %08x %08x %08x %08x %u\n",
         id, pass, offset, program, observer,
         t->first_lo, t->first_hi, t->first_value, t->clear_lo, t->clear_hi,
         t->terminal_lo, t->terminal_hi, t->terminal_value, t->observed);
    emit(chunk, "ACCU64/1 SPPHASESTATE %u %u %u %u %u %02x %03x %08x %03x %03x %08x %02x %08x %02x %08x\n",
         id, pass, offset, program, observer, r->mask, r->status_before, r->cause_before,
         r->sp, r->pc, r->checksum, r->mi, r->cause, r->ack, r->cause_ack);
}

__attribute__((cold)) static void emit_release_phase(struct text_chunk *chunk, rsp_timing_text_line emit)
{
    if (!phase_trace)
        return;
    for (unsigned pass = 0; pass < PHASE_PASSES; ++pass)
        for (unsigned offset = 0; offset < PHASE_OFFSETS; ++offset)
            for (unsigned program = 0; program < PHASE_PROGRAMS; ++program)
                for (unsigned observer = 0; observer < PHASE_OBSERVERS; ++observer) {
                    const struct phase_trial *const r = &phase_trace[pass][offset][program][observer];
                    const struct phase_ticks *const t = &r->ticks;
                    if (!r->entered && !r->failed)
                        continue;
                    emit_phase_trial(RSP_RELEASE_PHASE_ID, pass, offset, program, observer, r, chunk, emit);
                    if (observer == PHASE_CAUSE && t->observed) {
                        const struct phase_ticks *const base = &phase_trace[pass][0][program][observer].ticks;
                        if (base->observed)
                            emit(chunk, "ACCU64/1 SPPHASEDELTA %u %u %u %u %+d %+d\n",
                                 RSP_RELEASE_PHASE_ID, pass, offset, program,
                                 (int32_t)(t->clear_lo - t->release_lo) - (int32_t)(base->terminal_hi - base->release_lo),
                                 (int32_t)(t->terminal_hi - t->release_lo) - (int32_t)(base->clear_lo - base->release_lo));
                    }
                }
}
