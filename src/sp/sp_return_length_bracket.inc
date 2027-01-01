/* #2856's +8 Count SRI1 route with independent RD_LEN destinations.
   Offsets in this table are RSP slots from the first post-offer slot
   in the zero-pad route. Moving the offer one slot later moves each
   tap one slot earlier in IMEM, preserving its nominal release phase.
   RSP Programmer's Guide, Tables 4-1 and 4-7. */
enum {
    SRL_MAGIC = 0x53524c31, /* SRL1 */
    SRL_MARKER = 0, SRL_DRY, SRL_EARLY, SRL_LATE, SRL_FIRST_SINGLE,
    SRL_DENSE = SRL_FIRST_SINGLE + 6, SRL_EVEN, SRL_ODD, SRL_ARMS,
    SRL_TAPS = 8, SRL_VISITS = 8 * ARRAY_COUNT(sri_phases) * SRL_ARMS,
    SRL_ROWS = SRI_STROBES + SRL_VISITS,
};
static const uint8_t srl_trains[][SRL_TAPS] = {
    {12, 20, 21, 22, 23, 24, 25, 40},
    {12, 20, 22, 24, 40},
    {12, 21, 23, 25, 40},
};
struct srl_reads { uint32_t values[SRL_TAPS]; };

_Static_assert((int)SRL_ARMS == (int)SRI_BANK_READ && (int)SRL_DRY == (int)SRI_DRY &&
               40 < SOP_MARKER_SLOT && SWR_STORE_BASE + 4 * SRL_TAPS < RESPONSE_DESTINATION - 4 &&
               sizeof(struct sbe_packet) + SRL_ROWS * (sizeof(struct sri_row) + sizeof(struct srl_reads)) +
                   sizeof(struct sri_fit) <= ACCU_probe_packet_BYTES - 64, "SRL1 packet and tap layout");

static uint32_t srl_plan(struct sri_row *row, unsigned cell)
{
    if (cell < SRI_STROBES / 2 || cell >= SRI_STROBES / 2 + SRL_VISITS) {
        sri_plan(row, cell < SRI_STROBES / 2 ? cell : cell + SRI_VISITS - SRL_VISITS);
        return SOURCE;
    }
    *row = (struct sri_row){.release_lo = INT32_MAX, .release_hi = INT32_MIN,
                            .cutoff_lo = INT32_MAX, .cutoff_hi = INT32_MIN};
    cell -= SRI_STROBES / 2;
    const unsigned group = cell / (2 * SRL_ARMS);
    const unsigned arm = cell / 2 % SRL_ARMS;
    struct sop_row *const r = &row->visit.base;
    r->tap.offset = AFTER_EDGE;
    r->tap.bank = (cell ^ group ^ arm) & 1;
    r->tap.arm = arm;
    r->pad = group & 1;
    row->visit.clock.phase = sri_phases[group / 2 % ARRAY_COUNT(sri_phases)];
    if (arm >= SRL_EARLY && arm < SRL_DENSE) {
        const unsigned slot = arm == SRL_EARLY ? 12 : arm == SRL_LATE ? 40 : 20 + arm - SRL_FIRST_SINGLE;
        r->slot = slot - r->pad;
    }
    return group / (2 * ARRAY_COUNT(sri_phases)) ? SWB_ALT_SOURCE : SOURCE;
}

static bool srl_install(const struct sop_row *r, uint32_t source, bool dry, unsigned single,
                        const uint8_t *train, bool status_prefix, uint32_t target)
{
    const unsigned slots = sbe_rsp_slots - sbe_rsp;
    const unsigned stop = sbe_rsp_end - sbe_rsp - 2;
    dmem[0] = source;
    imem[sbe_rsp_offer - sbe_rsp] = dry ? 0 : *sbe_rsp_offer;
    for (unsigned i = 0; i <= SOP_MARKER_SLOT; ++i)
        imem[slots + i] = 0;
    imem[slots + SOP_MARKER_SLOT - r->pad] = *sbe_rsp_marker;
    if (single)
        imem[slots + single] = swr_read(SWB_LEN, 15);

    /* Keep the original $15 result word. Like SWR1, spill the other
       independent GPRs only after the fixed interrupt marker. */
    for (unsigned i = 0; i < SRL_TAPS; ++i) {
        const unsigned byte = SWR_STORE_BASE + 4 * i;
        dmem[byte / 4] = SWR_GUARD;
        imem[stop + i] = 0;
        if (train && train[i]) {
            const unsigned at = train[i] - r->pad;
            /* SP_STATUS is COP0 register 4 in the RSP view. */
            const uint32_t read = status_prefix && (i == 1 || i == 2) ?
                                  0x40002000u | ((i + 1) << 16) : swr_read(SWB_LEN, i + 1);
            imem[slots + at] = i == 3 && target ? target : read;
            imem[stop + i] = 0xac000000u | ((i + 1) << 16) | byte;
        }
    }
    imem[stop + SRL_TAPS] = sbe_rsp[stop];
    imem[stop + SRL_TAPS + 1] = sbe_rsp[stop + 1];
    const unsigned entry = (-4u * r->pad) & (SOP_IMEM_BYTES - 1);
    *pc = entry;
    sync_bus();
    return *pc == entry;
}

static bool srl_patch(const struct sop_row *r, uint32_t source)
{
    const unsigned arm = r->tap.arm;
    return srl_install(r, source, arm == SRL_DRY, r->slot,
                       arm >= SRL_DENSE ? srl_trains[arm - SRL_DENSE] : NULL, false, 0);
}

static unsigned srl_collect(const struct sop_row *r, struct srl_reads *reads)
{
    const unsigned arm = r->tap.arm;
    bool new_length = false;
    unsigned errors = 0;
    for (unsigned i = 0; i < SRL_TAPS; ++i) {
        const uint32_t value = dmem[SWR_STORE_BASE / 4 + i];
        reads->values[i] = value;
        if (arm < SRL_DENSE || !srl_trains[arm - SRL_DENSE][i]) {
            if (value != SWR_GUARD)
                errors |= BAD_SHAM;
        } else if (value == 0xff8) {
            new_length = true;
        } else if (value || new_length) {
            errors |= BAD_SAMPLE_LEN;
        }
    }
    if (arm >= SRL_DENSE && (reads->values[0] != 0 || !new_length))
        errors |= SOP_BAD_CUT;
    if (!r->slot && r->tap.sample != RESPONSE_SHAM_VALUE)
        errors |= BAD_SHAM;
    if (r->slot && r->tap.sample != 0 && r->tap.sample != 0xff8)
        errors |= BAD_SAMPLE_LEN;
    if ((arm == SRL_EARLY && r->tap.sample != 0) || (arm == SRL_LATE && r->tap.sample != 0xff8))
        errors |= SOP_BAD_CUT;
    return errors;
}

static void srl_score(struct sbe_packet *p, struct sri_row *rows)
{
    for (unsigned i = SRI_STROBES / 2; i < SRI_STROBES / 2 + SRL_VISITS; ++i) {
        struct sri_row *const row = &rows[sri_order(p->profile, i, SRL_ROWS)];
        struct sop_precise_row *const r = &row->visit;
        struct sbe_row *const tap = &r->base.tap;
        const unsigned group = (i - SRI_STROBES / 2) / (2 * SRL_ARMS);
        const unsigned control = SRI_STROBES / 2 + 2 * group * SRL_ARMS + (tap->bank ^ (group & 1));
        const int32_t marker = sop2_marker_close(r);
        const int32_t reference = sop2_marker_close(&rows[sri_order(p->profile, control, SRL_ROWS)].visit);
        if ((tap->arm == SRL_MARKER && marker != (r->clock.phase == 2 ? 1072 : 1068)) ||
            (tap->arm < SRL_DENSE && (marker < reference - 4 || marker > reference + 4)))
            tap->errors |= SWR_BAD_MARKER;

        /* Certify the separated SRI1 single taps on its original source.
           Leave train timing observational until its issue schedule is
           independently resolved, even if the terminal marker matches. */
        if (r->base.slot && group < 2 * ARRAY_COUNT(sri_phases) && !sri_missed_bank(tap)) {
            const int32_t shift = marker + 3 * ((int32_t)(r->base.pad + r->base.slot) - SOP_MARKER_SLOT);
            if ((row->cutoff_hi + shift <= SRI_OLD_CEILING && tap->sample != 0) ||
                (row->cutoff_lo + shift - 4 >= SRI_NEW_FLOOR && tap->sample != 0xff8))
                tap->errors |= SOP_BAD_CUT;
        }
        p->errors |= tap->errors;
    }
}
