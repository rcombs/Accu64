/* These visits reuse SRI1's clock and packet. The fixed marker supplies
   a progress reference for taps. The separate BUSY loop supplies the
   SWB1 retirement marker and has no local word or length tap. */
enum {
    SPS_MAGIC = 0x53505331, /* SPS1 */
    SPS_MARKER = 0, SPS_DRY, SPS_LENGTH, SPS_WORD, SPS_BUSY, SPS_RETIRE, SPS_RETIRE_DRY,
    SPS_FIXED_SLOT = 96, SPS_TAP_SLOTS = 17, SPS_CONTROLS = 5,
    SPS_ARMS = SPS_CONTROLS + SPS_TAP_SLOTS * 2,
    SPS_MARKER_STEP = 4,
};
static const uint8_t sps_phases[] = {1, 2};
enum { SPS_GROUPS = 2 * ARRAY_COUNT(sps_phases) * 2 };
_Static_assert(SPS_GROUPS * 2 * SPS_ARMS == SRI_VISITS,
               "SPS1 and SRI1 share the acquisition envelope");

extern const uint32_t sps_retire_tail[], sps_retire_return[], sps_retire_end[];

static bool sps_retirement(unsigned arm)
{
    return arm == SPS_RETIRE || arm == SPS_RETIRE_DRY;
}

static bool sps_install(bool retired)
{
    if (!sop2_install(SOP_CPU_LENGTH))
        return false;
    uint32_t *const code = (void *)CODE;
    uint32_t *const observe = code + (sop_exact_observer - sbe_cpu);
    if (!retired) {
        /* Preserve the original train and shift its Count gate by the
           32 additional one-clock RSP slots (24 CP0 Count). */
        const uint32_t delay = *sop_exact_observer + 3 * (SPS_FIXED_SLOT - SOP_MARKER_SLOT) / 4;
        accu_install_code(observe, &delay, sizeof delay);
        return true;
    }

    const unsigned prefix = sop_exact_end - sbe_cpu;
    const unsigned length = sps_retire_end - sps_retire_tail;
    if (4 * (prefix + length) > ACCU_grant_release_code_BYTES)
        return false;
    uint32_t *const tail = code + prefix;
    uint32_t *const ret = tail + (sps_retire_return - sps_retire_tail);
    const uint32_t warm = (*sbp_warm_end & 0xffff0000u) | 4 * (prefix + length);
    const uint32_t branch = scg_branch(0x10000000, observe, tail);
    const uint32_t back = scg_branch(0x10000000, ret, code + (sbp_terminal - sbe_cpu));
    accu_install_code(tail, sps_retire_tail, 4 * length);
    accu_install_code(code + (sbp_warm_end - sbe_cpu), &warm, sizeof warm);
    accu_install_code(observe, &branch, sizeof branch);
    accu_install_code(ret, &back, sizeof back);
    return true;
}

static void sps_patch(const struct sop_row *row, uint32_t source)
{
    const unsigned arm = row->tap.arm;
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    dmem[0] = source;
    imem[sbe_rsp_offer - sbe_rsp] = arm == SPS_DRY || arm == SPS_RETIRE_DRY ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= SPS_FIXED_SLOT; ++i)
        imem[slots + i] = 0;
    if (sps_retirement(arm)) {
        for (unsigned i = 0; i < sbe_rsp_wait_end - sbe_rsp_wait; ++i)
            imem[slots + i] = sbe_rsp_wait[i];
    } else {
        imem[slots + SPS_FIXED_SLOT] = *sbe_rsp_marker;
        if (row->slot) {
            const unsigned kind = arm == SPS_WORD ? SWB_DATA : arm == SPS_BUSY ? SWB_BUSY : SWB_LEN;
            imem[slots + row->slot] = swr_read(kind, 15);
        }
    }
    const uint32_t *const tail = sbe_rsp_slots + SOP_MARKER_SLOT + 1;
    for (unsigned i = 0; i < sbe_rsp_end - tail; ++i)
        imem[slots + SPS_FIXED_SLOT + 1 + i] = tail[i];
    sync_bus();
}

/* Each ARM receives adjacent reciprocal BANK visits. Source is derived
   from the schedule and witnessed by the terminal DRAM cursor. */
static uint32_t sps_plan(struct sri_row *row, unsigned cell)
{
    if (cell < SRI_STROBES / 2 || cell >= SRI_STROBES / 2 + SRI_VISITS) {
        sri_plan(row, cell);
        return SOURCE;
    }
    *row = (struct sri_row){.release_lo = INT32_MAX, .release_hi = INT32_MIN,
                            .cutoff_lo = INT32_MAX, .cutoff_hi = INT32_MIN};
    cell -= SRI_STROBES / 2;
    const unsigned group = cell / (2 * SPS_ARMS);
    const unsigned index = cell / 2 % SPS_ARMS;
    const unsigned source = group & 1;
    const bool peak = group < 2 * ARRAY_COUNT(sps_phases);
    struct sop_precise_row *const r = &row->visit;
    struct sbe_row *const tap = &r->base.tap;
    tap->offset = peak ? AT_EDGE : AFTER_EDGE;
    tap->bank = (cell ^ group ^ index) & 1;
    r->clock.phase = sps_phases[group / 2 % ARRAY_COUNT(sps_phases)];
    static const uint8_t controls[] = {SPS_MARKER, SPS_DRY, SPS_RETIRE, SPS_RETIRE_DRY, SPS_LENGTH};
    if (index < SPS_CONTROLS) {
        tap->arm = controls[index];
        r->base.slot = index == SPS_CONTROLS - 1 ? 60 : 0;
    } else {
        const unsigned step = (index - SPS_CONTROLS) / 2;
        tap->arm = (index - SPS_CONTROLS) & 1 ? SPS_BUSY : SPS_WORD;
        /* Dense, one-instruction steps through the hardware scout cut,
           with two separated tap slots on either flank. */
        static const int8_t steps[] = {-15, -10, -6, -5, -4, -3, -2, -1, 0,
                                      1, 2, 3, 4, 5, 6, 10, 15};
        const unsigned center = (peak ? 70 : 50) - 5 * source;
        r->base.slot = center + steps[step];
    }
    return source ? SWB_ALT_SOURCE : SOURCE;
}

static const struct sri_row *sps_control(const struct sbe_packet *p, const struct sri_row *rows,
                                         unsigned group, unsigned control, unsigned bank)
{
    const unsigned pair = 2 * (group * SPS_ARMS + control);
    const unsigned cell = SRI_STROBES / 2 + pair + (bank ^ ((group ^ control) & 1));
    return &rows[sri_order(p->profile, cell, SRI_ROWS)];
}

static void sps_score(struct sbe_packet *p, struct sri_row *rows)
{
    unsigned flanks[SPS_GROUPS][2][2] = {{{0}}};
    for (unsigned i = SRI_STROBES / 2; i < SRI_STROBES / 2 + SRI_VISITS; ++i) {
        struct sri_row *const row = &rows[sri_order(p->profile, i, SRI_ROWS)];
        struct sop_precise_row *const r = &row->visit;
        struct sbe_row *const tap = &r->base.tap;
        const unsigned group = (i - SRI_STROBES / 2) / (2 * SPS_ARMS);
        if (tap->arm == SPS_RETIRE) {
            const struct sri_row *const dry = sps_control(p, rows, group, 3, tap->bank);
            /* Compare on the same guarded issue phase and require the
               independent openings to be within one collector stride.
               Use SWB1's established close-minus-dry Count bands. */
            if (sri_missed_bank(tap) || sri_missed_bank(&dry->visit.base.tap) ||
                row->cutoff_lo - dry->cutoff_hi > 16 || dry->cutoff_lo - row->cutoff_hi > 16)
                tap->errors |= SRI_BAD_BANK;
            const struct sbe_trace *const d = &dry->visit.base.tap.trace;
            const int32_t contrast = (tap->trace.irq.hi - tap->trace.release.lo) - (d->irq.hi - d->release.lo);
            const int source_step = 4 * (group & 1);
            const int lo = (tap->offset == AT_EDGE ? 48 : 29) - source_step;
            const int hi = (tap->offset == AT_EDGE ? 58 : 45) - source_step;
            if (contrast < lo || contrast > hi)
                tap->errors |= SWR_BAD_MARKER;
        } else if (tap->arm != SPS_RETIRE_DRY) {
            const int32_t close = sop2_marker_close(r);
            const bool sample = tap->arm == SPS_WORD || tap->arm == SPS_BUSY;
            const int32_t expected = (r->clock.phase == 2 ? 1072 : 1068) + 3 * (SPS_FIXED_SLOT - SOP_MARKER_SLOT);
            if (!sample) {
                if (close != expected)
                    tap->errors |= SWR_BAD_MARKER;
            } else {
                const struct sri_row *const active = sps_control(p, rows, group, 0, tap->bank);
                const int32_t marker = sop2_marker_close(&active->visit);
                if (close < marker || close > marker + SPS_MARKER_STEP)
                    tap->errors |= SWR_BAD_MARKER;
                if (!sri_missed_bank(tap) && !sri_missed_bank(&active->visit.base.tap)) {
                    /* Project the independently clocked opening through the
                       untapped marker. Include a full additional Cause
                       step for a late tap's perturbation on every row. */
                    const int32_t slot = 3 * ((int32_t)r->base.slot - SPS_FIXED_SLOT);
                    const int32_t lo = row->cutoff_lo + marker - SPS_MARKER_STEP + slot;
                    const int32_t hi = row->cutoff_hi + marker + SPS_MARKER_STEP + slot;
                    const int32_t old_end = (group & 1) ? 220 : 240;
                    const int32_t new_start = (group & 1) ? 258 : 274;
                    const bool busy = tap->arm == SPS_BUSY;
                    if (hi <= old_end) {
                        flanks[group][tap->bank][busy] |= 1;
                        if (tap->sample != (busy ? 1 : GUARD))
                            tap->errors |= SOP_BAD_CUT;
                    } else if (lo >= new_start) {
                        flanks[group][tap->bank][busy] |= 2;
                        if (tap->sample != (busy ? 0 : tag(0)))
                            tap->errors |= SOP_BAD_CUT;
                    }
                }
            }
        }
        p->errors |= tap->errors;
    }
    for (unsigned group = 0; group < SPS_GROUPS; ++group)
        for (unsigned bank = 0; bank < 2; ++bank)
            if (flanks[group][bank][0] != 3 || flanks[group][bank][1] != 3)
                p->errors |= SRI_BAD_CUTOFF;
}
