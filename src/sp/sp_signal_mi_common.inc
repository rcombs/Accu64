/* One RSP SP_STATUS write drives SIG0 and the raw SP interrupt. Each
   read is a separate replay of the guarded release and long NOP tail. */
#define SMI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.368.sp_signal_mi")))

enum {
    SMI_FIRST = 0x21, SMI_MASKED = 0x25, SMI_LAST = 0x28, SMI_MAGIC = 0x534d4931, /* SMI1 */
    SMI_PADS = 2, SMI_BREAK_TAIL = 48, SMI_GROUPS = SOP_PHASES * SMI_PADS * SMP_BANKS,
    SMI_MI_START = SMP_CAUSE_ARMS, SMI_MI_TAPS = 9,
    SMI_SP_START = SMI_MI_START + SMI_MI_TAPS, SMI_SP_TAPS = 11,
    SMI_MI_INERT = SMI_SP_START + SMI_SP_TAPS, SMI_INERT_TAPS = 3,
    SMI_SP_INERT = SMI_MI_INERT + SMI_INERT_TAPS,
    SMI_ARMS = SMI_SP_INERT + SMI_INERT_TAPS, SMI_ROWS = SMI_GROUPS * SMI_ARMS,
};

_Static_assert(sizeof(struct sbe_packet) + SMI_ROWS * sizeof(struct smp_row) + 8 <= ACCU_probe_packet_BYTES,
               "SMI1 independent read visits fit the packet arena");

static bool smi_is_sp(unsigned arm)
{
    return (arm >= SMI_SP_START && arm < SMI_MI_INERT) || arm >= SMI_SP_INERT;
}

static unsigned smi_target(unsigned phase, unsigned pad, unsigned arm)
{
    if (arm < SMP_CAUSE_ARMS)
        return SMP_CAUSE_AT + arm;
    /* The initial scout resolved the MI cut but all SP_STATUS taps
       were already new. Center that probe earlier to cover the edge. */
    const unsigned lead = smi_is_sp(arm) ? 44 : 24;
    const unsigned center = (1067 + phase % 3 + 3 * pad - lead) / 2 - SMP_MI_PREFIX;
    if (arm >= SMI_SP_INERT)
        return center + arm - SMI_SP_INERT - 1;
    if (arm >= SMI_MI_INERT)
        return center + arm - SMI_MI_INERT - 1;
    if (arm >= SMI_SP_START)
        return center + arm - SMI_SP_START - SMI_SP_TAPS / 2;
    return center + arm - SMI_MI_START - SMI_MI_TAPS / 2;
}

static SMI_CODE unsigned smi_visit(struct smp_row *r, const struct sbe_packet *p, uint32_t idle_mi,
                                     uint32_t origin, unsigned phase, bool masked)
{
    struct sop_precise_row *const sample = &r->precise;
    struct sbe_row *const tap = &sample->base.tap;
    const bool inert = tap->arm >= SMI_MI_INERT;
    const bool old_high = r->marker == SMP_CLEAR;
    const bool high = inert ? old_high : !old_high;
    const bool status = smi_is_sp(tap->arm);
    const uint32_t command = inert ? 0 : old_high ? SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_INTR
                                                  : SP_WSTATUS_SET_SIG0 | SP_WSTATUS_SET_INTR;

    /* RSP Programmer's Guide table 4-3. Prime the old level before
       acquiring BANK and drive both signals with one scalar MTC0.
       The inert worker executes that same MTC0 with a zero operand. */
    if ((sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return BAD_SETUP;
    sp[4] = old_high ? SP_WSTATUS_SET_SIG0 : SP_WSTATUS_CLEAR_SIG0;
    imem[64] = (*sbe_rsp_marker_init & 0xffff0000u) | command;
    if (!smp_prepare_rsp(r, p->sample_pc / 4, idle_mi) || !!(sp[4] & SP_STATUS_SIG0) != old_high)
        return BAD_SETUP;

    /* The shared LW has displacement eight. Its base is preloaded
       before the launch gate and stays in registers until the read. */
    unsigned errors = smp_observe_row(r, p, origin, phase, status ? 0xa4040008u : 0xa4300000u);
    errors |= smp_terminal(r, p->end_pc, idle_mi, high, high && !masked);
    if (!!(tap->status & SP_STATUS_SIG0) != high)
        errors |= SOP_BAD_CUT;
    if (tap->arm < SMP_CAUSE_ARMS) {
        if (!(masked ? smp_irq_quiet(sample) : sop2_marker(sample, high)))
            errors |= SOP_BAD_TRAIN;
    } else {
        const uint32_t value = sample->clock.cause[0];
        const unsigned bit = status ? SP_STATUS_SIG0 : SWR_MI_SP;
        const uint32_t other = status ? tap->status & ~(SP_STATUS_HALTED | SP_STATUS_BROKE | bit) : idle_mi;
        if ((value & ~bit) != other || (inert && !!(value & bit) != old_high))
            errors |= SOP_BAD_CUT;
    }
    return errors;
}

static SMI_CODE void smi_collect(struct sbe_packet *p, struct smp_row *rows, uint32_t idle_mi,
                                    uint32_t origin, unsigned marker, bool masked)
{
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = smp_index(p, i);
        const unsigned group = cell / SMI_ARMS;
        const unsigned phase = group / (SMI_PADS * SMP_BANKS);
        const unsigned pad = group / SMP_BANKS % SMI_PADS;
        const unsigned arm = cell % SMI_ARMS;
        struct smp_row *const r = &rows[p->count++];
        *r = (struct smp_row){.target = smi_target(phase, pad, arm), .marker = marker, .precise = {
            .base = {.pad = pad, .slot = p->sample_pc / 4 + pad, .tap = {
                .offset = 8, .bank = group % SMP_BANKS, .arm = arm,
            }},
        }};
        struct sbe_row *const tap = &r->precise.base.tap;
        tap->errors = smi_visit(r, p, idle_mi, origin, phase, masked);
        p->errors |= tap->errors;
        if (tap->errors & (BAD_SETUP | BAD_STOP))
            break;
    }
}

static SMI_CODE void smi_score(struct sbe_packet *p, struct smp_row *rows, bool masked)
{
    for (unsigned group = 0; group < SMI_GROUPS; ++group) {
        const unsigned first = group * SMI_ARMS;
        const struct sop_precise_row *const even = &rows[smp_index(p, first)].precise;
        for (unsigned arm = 1; arm < SMI_ARMS; ++arm) {
            struct smp_row *const r = &rows[smp_index(p, first + arm)];
            struct sop_precise_row *const visit = &r->precise;
            if (!smp_shared_opening(even, visit))
                visit->base.tap.errors |= BAD_PHASE;
            if (arm >= SMP_CAUSE_ARMS) {
                const bool status = smi_is_sp(arm);
                const unsigned phase = (visit->clock.phase + r->target + SMP_MI_PREFIX) % 3;
                /* The final opening Count precedes LW by one clock.
                   The measured SP and MI response costs each have one
                   distinct phase. Grade them even for inert reads. */
                const unsigned elapsed = status ? 25 + (phase == 1) : 15 - (phase == 2);
                uint32_t clocks;
                if (!smp_mi_cycles(&visit->clock, &clocks) || !accu_timing_in_range(clocks, elapsed, elapsed))
                    visit->base.tap.errors |= SMF_BAD_RETURN;
                if (arm < SMI_MI_INERT) {
                    /* Independent cold scouts bracket the two issue
                       cutoffs. Compare at the checked LW issue rather
                       than inferring an internal latch from its return. */
                    const unsigned cutoff = (status ? 1028 : 1043) +
                                            visit->clock.phase % 3 + 3 * visit->base.pad;
                    const unsigned issue = 2 * (r->target + SMP_MI_PREFIX);
                    const unsigned bit = status ? SP_STATUS_SIG0 : SWR_MI_SP;
                    const bool changed = !!(visit->clock.cause[0] & bit) == (r->marker == SMP_SET);
                    if (changed != (issue >= cutoff))
                        visit->base.tap.errors |= SOP_BAD_CUT;
                }
            }
            p->errors |= visit->base.tap.errors;
        }
        if (!masked) {
            struct sop_precise_row *const odd = &rows[smp_index(p, first + 1)].precise;
            const int32_t a = sop2_marker_close(even), b = sop2_marker_close(odd);
            const int32_t delta = b - a;
            if (!accu_timing_in_range(delta < 0 ? -delta : delta, 2, 2))
                odd->base.tap.errors |= SMP_BAD_PAIR;
            const int32_t expected = smp_expected_cause(even->clock.phase, even->base.pad);
            if (!accu_timing_in_range(a < b ? a : b, expected, expected))
                odd->base.tap.errors |= SWR_BAD_MARKER;
            p->errors |= odd->base.tap.errors;
        }
    }
}

#undef SMI_CODE
