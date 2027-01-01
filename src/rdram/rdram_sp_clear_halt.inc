/* SHD1 holds CPU DPC_END and the resident, DMA-free RSP image fixed.
   Only the clear-HALT gate moves in the release sweep. Independent
   CP0 Cause samples observe the short BREAK visits. */
enum {
    SHD_ID = 4140, SHD_MAGIC = 0x53484431, /* SHD1 */
    SHD_REPEAT = 39, SHD_ORIGINAL_LATE = 96, SHD_DRY_SLOT = 96,
    SHD_CAUSE_EDGE = 64,
};
enum { SHD_PARKED, SHD_FULL, SHD_NO_SUCCESSOR, SHD_ONE, SHD_TEN };
static const struct crb_owner_window shd_windows[] = {
    [SHD_PARKED] = {0, CRB_OWNER_AGE},
    [SHD_FULL] = {TRAIN_BYTES, CRB_OWNER_AGE},
    [SHD_NO_SUCCESSOR] = {40 * 8, CRB_OWNER_AGE},
    [SHD_ONE] = {41 * 8, CRB_OWNER_AGE},
    [SHD_TEN] = {50 * 8, CRB_OWNER_AGE},
};

static void shd_add(struct crb_packet *p, unsigned owner, int clock, unsigned observer,
                    unsigned slot, unsigned command, unsigned age, int half)
{
    struct crb_key *const key = crb_add(p, owner, 0, command, observer, age, half, slot, DLK_TRAIN_CPU);
    if (key)
        key->release_shift = (uint8_t)clock;
}

static void shd_cursor(struct crb_packet *p, unsigned owner, int clock, unsigned slot)
{
    shd_add(p, owner, clock, DLK_TRAIN_CURSOR, slot, CRB_NOP, DLK_TRAIN_NOP, 0);
}

static void shd_cause_slot(struct crb_packet *p, unsigned owner, int clock, unsigned after, unsigned slot)
{
    const unsigned cpu = 2 * TC_SP_RELEASE + clock + after;
    const unsigned first = cpu & 1;
    shd_add(p, owner, clock, DLK_TRAIN_DRY, slot, DLK_CAUSE, (cpu + first) / 2, -(int)first);
}

/* START SHD1 SCORE */
static unsigned shd_phase(int clock)
{
    const int phase = clock % SHD_REPEAT;
    return phase < 0 ? phase + SHD_REPEAT : phase;
}

static unsigned shd_late_edge(int clock)
{
    const unsigned phase = shd_phase(clock);
    const int repeats = (clock - (int)phase) / SHD_REPEAT;
    /* The plateau edges are direct late cursor measurements. The
       rest of the sweep follows the three-CPU-clock, two-slot grid. */
    const int edge = phase >= 29 && phase <= 31 ? 244 :
                     phase >= 32 && phase <= 37 ? 238 : (789 - 2 * phase) / 3;
    return edge - 26 * repeats;
}

static unsigned shd_first_cause(unsigned owner, int clock, unsigned slot)
{
    static const uint8_t successor_extra[] = {5, 5, 3, 2, 2};
    const unsigned phase = shd_phase(clock);
    const unsigned index = phase - 32;
    const bool successor = owner == SHD_FULL || owner == SHD_ONE || owner == SHD_TEN;
    const unsigned extra = successor && index < COUNT(successor_extra) ? successor_extra[index] : 0;
    /* A four-slot change in the local BREAK instruction adds six
       CPU clocks to the independently sampled first visible Cause. */
    return 166 + (phase % 3 != 0) + 3 * (slot - SHD_DRY_SLOT) / 2 + extra;
}

static unsigned shd_cursor_grade(const struct crb_row *row, int clock)
{
    const struct crb_key *const k = &row->key;
    if (k->owner == SHD_PARKED)
        return row->local == OWNER_LIST ? 0 : BAD_DP;
    if (k->slot <= 4) {
        uint32_t words = 40;
        if (k->owner != SHD_NO_SUCCESSOR &&
            ((clock >= 32 && clock <= 37 && k->slot == 4) || (clock >= 38 && k->slot == 2)))
            ++words;
        return row->local == OWNER_LIST + 8 * words ? 0 : BAD_DP;
    }
    const unsigned first = shd_late_edge(clock);
    for (unsigned q = 0; q < 3; ++q) {
        const int offset = (int)k->slot - (int)(first + 26 * q);
        if (offset >= -1 && offset <= 4) {
            const unsigned words = 131 + 10 * q + offset;
            return row->local == OWNER_LIST + 8 * words ? 0 : BAD_DP;
        }
    }
    return BAD_SETUP;
}

static unsigned shd_row_grade(const struct crb_row *row)
{
    const struct crb_key *const k = &row->key;
    const struct tc_trace *const t = &row->time;
    const int clock = (int8_t)k->release_shift;
    const int release_half = t->half_tap[1] - t->sp.lo;
    const int realized = 2 * (int)(t->sp.lo - t->open[2]) + release_half - 2 * TC_SP_RELEASE - 2;
    if (realized != clock || t->pi.lo - t->open[2] != CRB_OWNER_AGE || t->pi.hi - t->pi.lo != 3)
        return BAD_PHASE;
    if (t->sp.hi - t->sp.lo != 3)
        return BAD_TIMING;
    if (k->command == DLK_CAUSE) {
        const int sample_half = t->half_tap[3] - t->cpu.lo;
        const int sample = 2 * (int)(t->cpu.lo - t->sp.lo) + sample_half - release_half;
        const int expected = 2 * ((int)k->age - TC_SP_RELEASE) + k->half - clock;
        if (sample != expected)
            return BAD_PHASE;
        const bool pending = t->cpu_word & 0x400;
        return pending == (sample >= (int)shd_first_cause(k->owner, clock, k->slot)) ? 0 : SHD_CAUSE_EDGE;
    }
    return shd_cursor_grade(row, clock);
}

static void shd_report(struct accu_result *result, struct crb_packet *p)
{
    if (result->kind == ACCU_FAULT)
        return;
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < p->count; ++i) {
        struct crb_row *const r = &p->rows[i];
        if (!r->flags)
            r->flags = shd_row_grade(r);
        const struct tc_trace *const t = &r->time;
        const uint32_t lower = t->open[2] - t->bank[1], upper = t->open[2] - t->bank[0];
        if (lower > lo)
            lo = lower;
        if (upper < hi)
            hi = upper;
        if (t->bank[2] != p->rows[0].time.bank[2])
            r->flags |= BAD_PHASE;
        p->flags |= r->flags;
    }
    if (lo > hi)
        p->flags |= BAD_PHASE;
    accu_exact(result, p->flags, 0);
}
/* END SHD1 SCORE */

static void shd_bracket(struct crb_packet *p, int clock, unsigned q)
{
    const unsigned edge = shd_late_edge(clock) + 26 * q;
    for (unsigned slot = edge - 1; slot <= edge + 1; ++slot)
        shd_cursor(p, SHD_FULL, clock, slot);
}

static void shd_anchors(struct crb_packet *p)
{
    for (int clock = 0; clock <= SHD_ORIGINAL_LATE; clock += SHD_ORIGINAL_LATE) {
        for (unsigned q = 1; q <= 2; ++q)
            shd_bracket(p, clock, q);
        shd_cursor(p, SHD_PARKED, clock, shd_late_edge(clock));
    }
}

static void shd_cursor_sweep(struct crb_packet *p)
{
    for (int clock = -6; clock <= 43; ++clock)
        shd_bracket(p, clock, 0);
    shd_bracket(p, SHD_ORIGINAL_LATE, 0);
    shd_anchors(p);
    for (int clock = 27; clock <= 40; ++clock)
        for (unsigned q = 1; q <= 2; ++q)
            shd_bracket(p, clock, q);
    /* Pair steps 29–31 and 32–34 at the same projected CPU time,
       subtracting two RSP slots for the three later CPU clocks. */
    for (int clock = 32; clock <= 34; ++clock)
        shd_cursor(p, SHD_FULL, clock, 242);
}

static void shd_cause_bracket(struct crb_packet *p, unsigned owner, int clock, unsigned slot)
{
    const unsigned edge = shd_first_cause(owner, clock, slot);
    shd_cause_slot(p, owner, clock, edge - 1, slot);
    shd_cause_slot(p, owner, clock, edge, slot);
}

static void shd_cause_sweep(struct crb_packet *p)
{
    for (int i = -6; i <= 44; ++i) {
        const int clock = i == 44 ? SHD_ORIGINAL_LATE : i;
        for (unsigned owner = SHD_PARKED; owner <= SHD_FULL; ++owner) {
            shd_cause_bracket(p, owner, clock, SHD_DRY_SLOT);
            shd_cause_bracket(p, owner, clock, SHD_DRY_SLOT + 4);
        }
    }
}

static void shd_clips(struct crb_packet *p, int clock, bool second_break)
{
    const unsigned last = clock >= 38 ? 2 : 4;
    for (unsigned owner = SHD_PARKED; owner <= SHD_TEN; ++owner) {
        shd_cause_bracket(p, owner, clock, SHD_DRY_SLOT);
        if (second_break)
            shd_cause_bracket(p, owner, clock, SHD_DRY_SLOT + 4);
        if (owner != SHD_PARKED) {
            shd_cursor(p, owner, clock, last - 1);
            shd_cursor(p, owner, clock, last);
        }
    }
}

static void shd_clip_sweep(struct crb_packet *p)
{
    for (int clock = 27; clock <= 39; ++clock)
        shd_clips(p, clock, true);
}

static void shd_compact(struct crb_packet *p)
{
    static const uint8_t steps[] = {0, 1, 2, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 39, SHD_ORIGINAL_LATE};
    for (unsigned i = 0; i < COUNT(steps); ++i) {
        const unsigned clock = steps[i];
        shd_bracket(p, clock, 0);
        shd_cause_bracket(p, SHD_PARKED, clock, SHD_DRY_SLOT);
        shd_cause_bracket(p, SHD_FULL, clock, SHD_DRY_SLOT);
    }
    shd_anchors(p);
    shd_cursor(p, SHD_FULL, 32, 242);
    static const uint8_t cuts[] = {31, 32, 36, 37};
    for (unsigned i = 0; i < COUNT(cuts); ++i)
        for (unsigned owner = SHD_NO_SUCCESSOR; owner <= SHD_TEN; ++owner) {
            const unsigned clock = cuts[i];
            shd_cause_bracket(p, owner, clock, SHD_DRY_SLOT);
            shd_cursor(p, owner, clock, 3);
            shd_cursor(p, owner, clock, 4);
        }
    for (unsigned owner = SHD_PARKED; owner <= SHD_TEN; ++owner)
        shd_cause_bracket(p, owner, 32, SHD_DRY_SLOT + 4);
}

static void shd_schedule(struct crb_packet *p)
{
    if (!p->profile)
        shd_compact(p);
    else if (p->profile >= 5)
        shd_clip_sweep(p);
    else if (p->profile >= 3)
        shd_cause_sweep(p);
    else
        shd_cursor_sweep(p);
}

static void sp_clear_halt_across_dp(struct accu_result *result)
{
    static const struct crb_scope scope = {
        .id = SHD_ID, .magic = SHD_MAGIC, .last_profile = 6,
        .shift_rsp = true, .dmem_operand = true, .halt_sweep = true,
        .windows = shd_windows, .schedule = shd_schedule, .report = shd_report,
    };
    crb_run(result, &scope);
}

static const struct accu_parameter_range shd_ranges[] = {
    {1, 2, 1, "One-clock clear-HALT sweep with reciprocal local cursor taps"},
    {3, 4, 1, "Independent BREAK Cause samples, with active and parked DPC"},
    {5, 6, 1, "Reciprocal BREAK and CURRENT comparison with clipped successors"},
};
static const struct accu_parameters shd_parameters = {.ranges = shd_ranges, .range_count = COUNT(shd_ranges)};
const struct accu_test_meta accu_meta_4140 = {.parameters = &shd_parameters};
