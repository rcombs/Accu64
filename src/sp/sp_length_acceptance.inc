/* Isolated readbacks on SRP1's fixed RSP launch and spill path.
   RSP Programmer's Guide Table 4-1 gives the local COP0 register view. */
enum { SRA_MAGIC = 0x53524131 /* SRA1 */ };
enum sra_arm {
    SRA_NOP, SRA_LENGTH, SRA_ONE, SRA_ONE_LENGTH, SRA_TWO, SRA_TWO_LENGTH,
    SRA_DRAM, SRA_BUSY, SRA_WORD, SRA_ACTIVE_ARMS,
    SRA_DRY_LENGTH = SRI_BANK_READ + 1, SRA_DRY_ONE, SRA_DRY_TWO,
    SRA_DRY_DRAM, SRA_DRY_BUSY, SRA_DRY_WORD, SRA_END,
};
enum {
    SRA_FIRST_SLOT = 18, SRA_LAST_SLOT = 26, SRA_CENTER_SLOT = 22,
    SRA_ARMS_PER_SLOT = SRA_ACTIVE_ARMS - 1,
    SRA_COHORTS = 2 * ARRAY_COUNT(sri_phases),
    SRA_SWEEP_CASES = (SRA_LAST_SLOT - SRA_FIRST_SLOT + 1) * SRA_ARMS_PER_SLOT,
    SRA_EARLY_CASES = 3 * 4,
    SRA_EXPANDED_CASES = 1 + SRA_SWEEP_CASES + SRA_EARLY_CASES +
                         SRA_END - SRA_DRY_LENGTH,
    SRA_ROWS = SRI_STROBES + SRA_COHORTS * SRA_EXPANDED_CASES,
};
static const int16_t sra_offsets[] = {-120, -24, -12, 16};
static const uint8_t sra_compact[][2] = {
    /* Separate visits at slot 21 distinguish acceptance from retirement;
       slot 24 verifies that BUSY and the payload then retire. */
    {21, SRA_LENGTH}, {21, SRA_DRAM}, {21, SRA_BUSY}, {21, SRA_WORD},
    {24, SRA_BUSY}, {24, SRA_WORD}, {22, SRA_DRY_TWO},
};
_Static_assert(sizeof(struct sbe_packet) + SRA_ROWS * (sizeof(struct sri_row) + sizeof(struct srl_reads)) +
               sizeof(struct sri_fit) <= ACCU_probe_packet_BYTES - 64,
               "SRA1 packet and spill area");

static unsigned sra_cases(unsigned profile)
{
    return profile ? SRA_EXPANDED_CASES : ARRAY_COUNT(sra_compact);
}

static unsigned sra_cohorts(unsigned profile)
{
    return profile ? SRA_COHORTS : ARRAY_COUNT(sri_phases);
}

static bool sra_dry(unsigned arm)
{
    return arm >= SRA_DRY_LENGTH;
}

static bool sra_target(unsigned arm)
{
    return arm != SRA_NOP && arm != SRA_ONE && arm != SRA_TWO;
}

static unsigned sra_prefix(unsigned arm)
{
    return arm == SRA_ONE || arm == SRA_ONE_LENGTH || arm == SRA_DRY_ONE ? 1 :
           arm == SRA_TWO || arm == SRA_TWO_LENGTH || arm == SRA_DRY_TWO ? 2 : 0;
}

static unsigned sra_kind(unsigned arm)
{
    switch (arm) {
    case SRA_DRAM: case SRA_DRY_DRAM: return SRA_DRAM;
    case SRA_BUSY: case SRA_DRY_BUSY: return SRA_BUSY;
    case SRA_WORD: case SRA_DRY_WORD: return SRA_WORD;
    default: return SRA_LENGTH;
    }
}

static void sra_plan(struct sri_row *row, unsigned cell, unsigned profile)
{
    const unsigned cases = sra_cases(profile);
    const unsigned visits = sra_cohorts(profile) * cases;
    if (cell < SRI_STROBES / 2 || cell >= SRI_STROBES / 2 + visits) {
        sri_plan(row, cell < SRI_STROBES / 2 ? cell : cell + SRI_VISITS - visits);
        return;
    }
    *row = (struct sri_row){.release_lo = INT32_MAX, .release_hi = INT32_MIN,
                            .cutoff_lo = INT32_MAX, .cutoff_hi = INT32_MIN};
    cell -= SRI_STROBES / 2;
    const unsigned cohort = cell / cases;
    const unsigned index = cell % cases;
    struct sop_row *const r = &row->visit.base;
    row->visit.clock.phase = sri_phases[profile ? cohort / 2 : cohort];
    /* Keep the four compact slot-21 witnesses on the same BANK
       polarity at each phase. The later controls use the other. */
    r->tap.bank = (cohort ^ (profile ? index : index >= 4)) & 1;
    r->tap.offset = sra_offsets[profile ? (profile - SRA_FIRST) / 2 : 0];
    if (!profile) {
        r->slot = sra_compact[index][0];
        r->tap.arm = sra_compact[index][1];
    } else if (!index) {
        r->tap.arm = SRA_NOP;
    } else if (index <= SRA_SWEEP_CASES) {
        r->slot = SRA_FIRST_SLOT + (index - 1) / SRA_ARMS_PER_SLOT;
        r->tap.arm = 1 + (index - 1) % SRA_ARMS_PER_SLOT;
    } else if (index <= SRA_SWEEP_CASES + SRA_EARLY_CASES) {
        const unsigned early = index - SRA_SWEEP_CASES - 1;
        const uint8_t arms[] = {SRA_LENGTH, SRA_DRAM, SRA_BUSY, SRA_WORD};
        r->slot = 12 + 2 * (early / ARRAY_COUNT(arms));
        r->tap.arm = arms[early % ARRAY_COUNT(arms)];
    } else {
        r->slot = SRA_CENTER_SLOT;
        r->tap.arm = SRA_END - (cases - index);
    }
}

static bool sra_patch(const struct sop_row *r)
{
    const unsigned arm = r->tap.arm;
    uint8_t slots[SRL_TAPS] = {0};
    const unsigned prefix = sra_prefix(arm);
    const unsigned kind = sra_kind(arm);
    if (prefix)
        slots[1] = r->slot - 2;
    if (prefix == 2)
        slots[2] = r->slot - 1;
    if (sra_target(arm))
        slots[3] = r->slot;
    /* RSP COP0 register 1 is SP_DRAM_ADDR. Hold target result in $4
       for the length, cursor, BUSY and local-data arms alike. */
    const uint32_t target = kind == SRA_DRAM ? 0x40040800u :
                            kind == SRA_BUSY ? swr_read(SWB_BUSY, 4) :
                            kind == SRA_WORD ? swr_read(SWB_DATA, 4) : 0;
    return srl_install(r, SOURCE, sra_dry(arm), 0, slots, false, target);
}

/* BEGIN SRA1 SCORE */
static unsigned sra_grade_reads(const struct sop_row *r, const struct srl_reads *reads)
{
    const unsigned arm = r->tap.arm;
    const bool dry = sra_dry(arm);
    const unsigned prefix = sra_prefix(arm);
    const unsigned kind = sra_kind(arm);
    unsigned errors = r->tap.sample == RESPONSE_SHAM_VALUE ? 0 : BAD_SHAM;
    bool terminal = dry;
    for (unsigned i = 0; i < SRL_TAPS; ++i) {
        const uint32_t v = reads->values[i];
        if ((i == 1 && prefix) || (i == 2 && prefix == 2) ||
            (i == 3 && sra_target(arm) && kind == SRA_LENGTH)) {
            if (v == 0xff8)
                terminal = true;
            else if (v || terminal)
                errors |= BAD_SAMPLE_LEN;
        } else if (i == 3 && sra_target(arm)) {
            if (kind == SRA_DRAM && (dry ? v != PRIME_SOURCE + 8 :
                v != PRIME_SOURCE + 8 && v != SOURCE && v != SOURCE + ADDRESS_LENGTH))
                errors |= BAD_CURSOR;
            if (kind == SRA_BUSY && v > !dry)
                errors |= BAD_BUSY;
            if (kind == SRA_WORD && v != GUARD && (dry || v != tag(0)))
                errors |= BAD_SAMPLE_DATA;
        } else if (v != SWR_GUARD) {
            errors |= BAD_SHAM;
        }
    }
    return errors;
}

enum sra_window { SRA_UNRESOLVED, SRA_ISOLATED, SRA_AFTER_BANK, SRA_REFRESH_HELD };

static enum sra_window sra_window(const struct sri_row *row, unsigned offer_pc, int32_t marker)
{
    const int32_t earliest_offer = row->release_lo + 3 * (int32_t)(offer_pc / 4);
    const int32_t cutoff_offer = row->cutoff_lo + 3 * (int32_t)(offer_pc / 4);
    const int32_t last = row->release_hi + marker;
    if (row->visit.base.tap.offset == sra_offsets[0] &&
        row->release_lo > -SRI_MASTER_PERIOD / 2 && last <= -128)
        return SRA_ISOLATED;
    if (row->visit.base.tap.offset == sra_offsets[3] &&
        earliest_offer >= 0 && cutoff_offer >= 32 && last < SRI_MASTER_PERIOD / 2)
        return SRA_AFTER_BANK;
    /* At the crossing, admit the held target only when the whole
       fitted release interval is inside the measured old bracket.
       Earlier brackets overlap the advancing and held outcomes. */
    if (row->visit.base.tap.offset == sra_offsets[2] &&
        !sri_missed_bank(&row->visit.base.tap) &&
        row->cutoff_lo >= -846 && row->cutoff_hi <= -834)
        return SRA_REFRESH_HELD;
    return SRA_UNRESOLVED;
}

static unsigned sra_grade(const struct sri_row *row, const struct srl_reads *reads,
                          unsigned offer_pc, int32_t marker)
{
    const struct sop_row *const r = &row->visit.base;
    const unsigned arm = r->tap.arm;
    unsigned errors = sra_grade_reads(r, reads);
    if (sra_dry(arm)) {
        /* Dry one- and two-read trains keep the original marker PC.
           Independent close polls quantize to four master ticks. */
        const unsigned delay = sra_prefix(arm) == 2 ? 8 : sra_prefix(arm) == 1 ? 4 : 0;
        const bool phase2 = row->visit.clock.phase == 2;
        const int32_t expected = (phase2 ? 1072 : 1068) + delay - (phase2 && delay ? 4 : 0);
        return errors | (marker == expected ? 0 : SWR_BAD_MARKER);
    }
    const enum sra_window window = sra_window(row, offer_pc, marker);
    if (r->tap.offset == sra_offsets[0] && window != SRA_ISOLATED)
        return errors | SRI_BAD_CUTOFF;
    if (!sra_target(arm) || window == SRA_UNRESOLVED || r->slot < SRA_FIRST_SLOT)
        return errors;
    const unsigned kind = sra_kind(arm);
    const uint32_t value = reads->values[3];
    if (window == SRA_REFRESH_HELD) {
        if (kind == SRA_LENGTH && value != 0)
            return errors | BAD_SAMPLE_LEN;
        if (kind == SRA_DRAM && value != SOURCE)
            return errors | BAD_CURSOR;
        if (kind == SRA_BUSY && value != 1)
            return errors | BAD_BUSY;
        if (kind == SRA_WORD && value != GUARD)
            return errors | BAD_SAMPLE_DATA;
        return errors;
    }
    if (kind == SRA_LENGTH && value != 0xff8)
        return errors | BAD_SAMPLE_LEN;
    if (kind == SRA_DRAM && value != SOURCE + ADDRESS_LENGTH)
        return errors | BAD_CURSOR;
    /* Leave the quiet edge between the guards ungraded. The later
       launch separately admits the length and cursor before DMEM. */
    if (r->slot <= 21 || (window == SRA_AFTER_BANK && r->slot == 22)) {
        if (kind == SRA_BUSY && value != 1)
            return errors | BAD_BUSY;
        if (kind == SRA_WORD && value != GUARD)
            return errors | BAD_SAMPLE_DATA;
    }
    if (window == SRA_ISOLATED && r->slot >= 24) {
        if (kind == SRA_BUSY && value != 0)
            return errors | BAD_BUSY;
        if (kind == SRA_WORD && value != tag(0))
            return errors | BAD_SAMPLE_DATA;
    }
    return errors;
}
/* END SRA1 SCORE */

static unsigned sra_collect(const struct sop_row *r, struct srl_reads *reads)
{
    for (unsigned i = 0; i < SRL_TAPS; ++i)
        reads->values[i] = dmem[SWR_STORE_BASE / 4 + i];
    return sra_grade_reads(r, reads);
}

static void sra_score(struct sbe_packet *p, struct sri_row *rows, const struct srl_reads *reads)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct sop_precise_row *const r = &rows[i].visit;
        if (r->base.tap.arm == SRI_BANK_READ)
            continue;
        r->base.tap.errors |= sra_grade(&rows[i], &reads[i], p->offer_pc, sop2_marker_close(r));
        p->errors |= r->base.tap.errors;
    }
}
