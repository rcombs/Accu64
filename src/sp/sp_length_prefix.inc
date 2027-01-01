/* Keep the SRL1 offer, marker and guard reads fixed. Each target pair
   patches a single NOP to MFC0. GPRs 1–5 remain independent through
   the marker, including the same two destinations for either prefix. */
enum {
    SRP_MAGIC = 0x53525031, /* SRP1 */
    SRP_MARKER = 0, SRP_DRY, SRP_GUARDS, SRP_TARGET,
    SRP_LEN1, SRP_LEN1_TARGET, SRP_LEN2, SRP_LEN2_TARGET, SRP_STATUS2, SRP_STATUS2_TARGET,
    SRP_DRY_GUARDS, SRP_DRY_LEN2, SRP_DRY_LEN2_TARGET, SRP_ARMS,
    SRP_CENTER = 22, SRP_FLANK_ARMS = 4, SRP_CASES = SRP_ARMS + 2 * SRP_FLANK_ARMS,
    SRP_VISITS = 8 * ARRAY_COUNT(sri_phases) * SRP_CASES,
    SRP_ROWS = SRI_STROBES + SRP_VISITS,
};
_Static_assert((int)SRP_ARMS == (int)SRI_BANK_READ && (int)SRP_DRY == (int)SRI_DRY &&
               sizeof(struct sbe_packet) + SRP_ROWS * (sizeof(struct sri_row) + sizeof(struct srl_reads)) +
                   sizeof(struct sri_fit) <= ACCU_probe_packet_BYTES - 64, "SRP1 packet and tap layout");

static bool srp_dry(unsigned arm)
{
    return arm == SRP_DRY || arm >= SRP_DRY_GUARDS;
}

static bool srp_status(unsigned arm)
{
    return arm == SRP_STATUS2 || arm == SRP_STATUS2_TARGET;
}

static bool srp_has_target(unsigned arm)
{
    return arm == SRP_TARGET || arm == SRP_LEN1_TARGET || arm == SRP_LEN2_TARGET ||
           arm == SRP_STATUS2_TARGET || arm == SRP_DRY_LEN2_TARGET;
}

static uint32_t srp_plan(struct sri_row *row, unsigned cell)
{
    if (cell < SRI_STROBES / 2 || cell >= SRI_STROBES / 2 + SRP_VISITS) {
        sri_plan(row, cell < SRI_STROBES / 2 ? cell : cell + SRI_VISITS - SRP_VISITS);
        return SOURCE;
    }
    *row = (struct sri_row){.release_lo = INT32_MAX, .release_hi = INT32_MIN,
                            .cutoff_lo = INT32_MAX, .cutoff_hi = INT32_MIN};
    cell -= SRI_STROBES / 2;
    const unsigned group = cell / (2 * SRP_CASES);
    const unsigned index = cell / 2 % SRP_CASES;
    const uint8_t flank[] = {SRP_GUARDS, SRP_TARGET, SRP_LEN2, SRP_LEN2_TARGET};
    struct sop_row *const r = &row->visit.base;
    r->tap.offset = AFTER_EDGE;
    r->tap.bank = (cell ^ group ^ index) & 1;
    r->tap.arm = index < SRP_ARMS ? index : flank[(index - SRP_ARMS) % SRP_FLANK_ARMS];
    r->pad = group & 1;
    if (r->tap.arm >= SRP_GUARDS)
        r->slot = index < SRP_ARMS ? SRP_CENTER : index < SRP_ARMS + SRP_FLANK_ARMS ? 21 : 23;
    row->visit.clock.phase = sri_phases[group / 2 % ARRAY_COUNT(sri_phases)];
    return group / (2 * ARRAY_COUNT(sri_phases)) ? SWB_ALT_SOURCE : SOURCE;
}

static void srp_slots(const struct sop_row *r, uint8_t slots[SRL_TAPS])
{
    const unsigned arm = r->tap.arm;
    if (arm < SRP_GUARDS)
        return;
    slots[0] = 12;
    slots[4] = 40;
    if (arm >= SRP_LEN1 && arm != SRP_DRY_GUARDS) {
        slots[1] = r->slot - 2;
        if (arm >= SRP_LEN2)
            slots[2] = r->slot - 1;
    }
    if (srp_has_target(arm))
        slots[3] = r->slot;
}

static bool srp_patch(const struct sop_row *r, uint32_t source)
{
    uint8_t slots[SRL_TAPS] = {0};
    srp_slots(r, slots);
    return srl_install(r, source, srp_dry(r->tap.arm), 0, slots, srp_status(r->tap.arm), 0);
}

static unsigned srp_collect(const struct sop_row *r, struct srl_reads *reads)
{
    uint8_t slots[SRL_TAPS] = {0};
    srp_slots(r, slots);
    const bool dry = srp_dry(r->tap.arm);
    bool terminal = dry;
    unsigned errors = r->tap.sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM;
    for (unsigned i = 0; i < SRL_TAPS; ++i) {
        const uint32_t value = dmem[SWR_STORE_BASE / 4 + i];
        reads->values[i] = value;
        if (!slots[i]) {
            if (value != SWR_GUARD)
                errors |= BAD_SHAM;
        } else if (srp_status(r->tap.arm) && (i == 1 || i == 2)) {
            const unsigned stopped = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY;
            if ((value & ~SP_STATUS_DMA_BUSY) != (r->tap.status & ~stopped))
                errors |= BAD_SAMPLE_DATA;
        } else if (value == 0xff8) {
            terminal = true;
        } else if (value || terminal) {
            errors |= BAD_SAMPLE_LEN;
        }
    }
    if (slots[0] && (reads->values[0] != (dry ? 0xff8u : 0) || reads->values[4] != 0xff8u))
        errors |= SOP_BAD_CUT;
    return errors;
}

static void srp_score(struct sbe_packet *p, struct sri_row *rows)
{
    for (unsigned cell = SRI_STROBES / 2; cell < SRI_STROBES / 2 + SRP_VISITS; ++cell) {
        struct sop_precise_row *const r = &rows[sri_order(p->profile, cell, SRP_ROWS)].visit;
        struct sbe_row *const tap = &r->base.tap;
        const unsigned arm = tap->arm;
        const bool phase2 = r->clock.phase == 2;
        const int32_t marker = sop2_marker_close(r);
        if (arm <= SRP_DRY) {
            if (marker != (phase2 ? 1072 : 1068))
                tap->errors |= SWR_BAD_MARKER;
        } else {
            const unsigned visit = (cell - SRI_STROBES / 2) / 2;
            const unsigned group = visit / SRP_CASES;
            const unsigned index = srp_has_target(arm) ? visit % SRP_CASES - 1 : srp_dry(arm) ? SRP_DRY : SRP_MARKER;
            const unsigned peer = SRI_STROBES / 2 + 2 * (group * SRP_CASES + index) +
                                  ((tap->bank ^ group ^ index) & 1);
            const struct sop_precise_row *const control = &rows[sri_order(p->profile, peer, SRP_ROWS)].visit;
            const int32_t delta = marker - sop2_marker_close(control);
            int32_t lo = 0, hi = 0;
            /* A Cause poll spans four master ticks. Phase 2 observes
               the dry adjacent train one poll earlier. With DMA active
               the adjacent train can span one further poll. RD_LEN
               visibility within its BANK interval is observational. */
            if (arm == SRP_LEN1_TARGET) {
                lo = phase2 ? 0 : 4;
                hi = 4;
            } else if (arm == SRP_DRY_LEN2_TARGET || arm == SRP_LEN2_TARGET || arm == SRP_STATUS2_TARGET) {
                lo = phase2 ? 4 : 8;
                hi = lo + (srp_dry(arm) ? 0 : 4);
            }
            if (!accu_timing_in_range(delta, lo, hi))
                tap->errors |= SWR_BAD_MARKER;
        }
        p->errors |= tap->errors;
    }
}
