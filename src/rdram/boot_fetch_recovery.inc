/* The independent ROS1 cutoff is in half CPU clocks. Correct the
   jump stamp to the DPC lattice before converting to 1.5-clock slots. */
enum {
    BCF_UNSCORED, BCF_RESOLVED, BCF_APERTURE, BCF_MISMATCH, BCF_NO_CLOCK,
    BCF_FETCH_HELD_SLOT = -2,
    BCF_PRECHARGE_SLOT = BCF_FETCH_HELD_SLOT - 12,
};
struct bcf_clock_fit {
    struct ros_rates rates;
    struct ros_constraint witness[2 * BCF_MARKS];
    unsigned training;
};

static int bcf_issue(const volatile struct demand_trace *s, uint32_t base, unsigned line)
{
    const unsigned half = s->stamp[1] - s->stamp[0] - 1;
    const unsigned phase = s->phase % 3;
    return ros_relative(s->stamp[0], base, line, RRA_PERIOD) +
           2 * (int)(half + ROS_ISSUE) + (phase == 1) - (phase == 2);
}

static bool bcf_clock_fit(const volatile struct bcf_packet *p, struct bcf_clock_fit *fit, uint32_t base)
{
    struct ros_clock clock = {.count = base};
    unsigned markers = 0, checked = ARRAY_COUNT(fit->witness);
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rra_row *const row = &p->rows[i].measure;
        const volatile struct demand_trace *const s = &row->visit.trace;
        const unsigned line = ros_label(&clock, s, RRA_PERIOD, NULL);
        if (line > UINT16_MAX)
            return false;
        if (row->arm != RRA_MARKER)
            continue;
        if (fit->training == checked || markers == ARRAY_COUNT(fit->witness))
            return false;

        const unsigned phase = s->phase % 3;
        const bool next = (s->value ^ s->pre[3].value) & BANK;
        const bool retained = !((s->confirm[0].value ^ s->pre[3].value) & BANK);
        const int extra = (int)row->visit.clocks - 25 - (phase == 1);
        const unsigned order = p->profile == BCF_REVERSE ? 2 * BCF_MARKS - 1 - markers : markers;
        ++markers;
        struct ros_constraint mark = {.line = line, .stamp = bcf_issue(s, base, line)};
        if (ros_spans(mark.span, phase, extra, true, next, false) != 1 ||
            retained != (!next && extra == 3))
            return false;
        if (retained || order % BCF_MARKS % 5 == 4) {
            fit->witness[--checked] = mark;
        } else {
            if (!ros_add_constraint(&fit->rates, fit->witness, fit->training, &mark))
                return false;
            fit->witness[fit->training++] = mark;
        }
    }
    if (markers != ARRAY_COUNT(fit->witness) || checked == markers ||
        !fit->rates.low.denominator || !fit->rates.high.denominator)
        return false;

    /* Each withheld witness must intersect the training solution.
       Its own interval and active timing draws never move the fit. */
    for (unsigned i = checked; i < markers; ++i) {
        struct ros_rates rates = fit->rates;
        if (!ros_add_constraint(&rates, fit->witness, fit->training, &fit->witness[i]))
            return false;
    }
    return true;
}

static int bcf_floor_ratio(int64_t numerator, int divisor)
{
    return numerator / divisor - (numerator % divisor < 0);
}

static void bcf_slot_bounds(const struct bcf_clock_fit *fit, int stamp, unsigned line,
                            int *lo_age, int *hi_age)
{
    int lower = INT32_MIN, upper = INT32_MAX;
    for (unsigned i = 0; i < fit->training; ++i) {
        const struct ros_constraint *const row = &fit->witness[i];
        const int steps = (int)row->line - (int)line;
        const struct ros_fraction lo = steps < 0 ? fit->rates.high : fit->rates.low;
        const struct ros_fraction hi = steps < 0 ? fit->rates.low : fit->rates.high;
        if (row->span[0].lo != ROS_PAST) {
            const int bound = stamp - row->stamp + row->span[0].lo +
                bcf_floor_ratio((int64_t)steps * lo.numerator, lo.denominator);
            if (bound > lower)
                lower = bound;
        }
        if (row->span[0].hi != ROS_FUTURE) {
            const int bound = stamp - row->stamp + row->span[0].hi -
                bcf_floor_ratio(-(int64_t)steps * hi.numerator, hi.denominator);
            if (bound < upper)
                upper = bound;
        }
    }
    *lo_age = lower;
    *hi_age = upper;
}

static unsigned bcf_predict(unsigned phase, int slot, unsigned delay)
{
    static const int8_t residue[] = {0, 1, -1};
    static const uint8_t cold_entry[] = {48, 49, 48};
    static const uint8_t store_release[] = {135, 134, 134};
    unsigned entry, store;
    if (slot >= BCF_FETCH_HELD_SLOT) {
        /* Refresh wins admission. Recompute the store's residue
           from the delayed first Count, before applying its quiet cost. */
        entry = 1 + (251 + residue[phase] - 3 * slot) / 2;
        store = 42 + ((phase + entry - 1) % 3 == 1);
    } else {
        /* The cold I fill won. Refresh can precharge only after its
           12-slot exclusion. A later SW consumes part of the same wait. */
        const int release = slot < BCF_PRECHARGE_SLOT ? slot : BCF_PRECHARGE_SLOT;
        entry = cold_entry[phase];
        store = (store_release[phase] - 3 * release) / 2 - delay;
    }
    return (entry << 16) | store;
}

static unsigned bcf_recovery_verdict(const struct bcf_clock_fit *fit, const volatile struct bcf_row *row,
                                     uint32_t base, unsigned line)
{
    const volatile struct demand_trace *const s = &row->measure.visit.trace;
    const unsigned phase = s->phase % 3;
    const unsigned delay = row->measure.synced[1] == 2 ? BCF_SW_SHIFT : 0;
    const int stamp = bcf_issue(s, base, line);
    int lo, hi;
    bcf_slot_bounds(fit, stamp, line, &lo, &hi);
    if (lo <= ROS_PAST || hi >= ROS_FUTURE || hi <= lo)
        return BCF_NO_CLOCK;

    unsigned allowed = 0;
    bool matches = false, multiple = false;
    const unsigned measured = (row->entry_clocks << 16) | row->store_clocks;
    for (int slot = bcf_floor_ratio(lo, 3); slot <= bcf_floor_ratio(hi - 1, 3); ++slot) {
        const struct ros_constraint observation = {.line = line, .stamp = stamp,
            .span = {{3 * slot, 3 * slot + 3}}};
        struct ros_rates rates = fit->rates;
        if (!ros_add_constraint(&rates, fit->witness, fit->training, &observation))
            continue;
        const unsigned prediction = bcf_predict(phase, slot, delay);
        multiple |= allowed && allowed != prediction;
        allowed = prediction;
        matches |= measured == prediction;
    }
    return !allowed ? BCF_NO_CLOCK : !matches ? BCF_MISMATCH : multiple ? BCF_APERTURE : BCF_RESOLVED;
}

static void bcf_score_recovery(volatile struct bcf_packet *p)
{
    struct bcf_clock_fit fit = {0};
    const uint32_t base = p->rows[0].measure.visit.trace.pre[0].lo;
    if (!bcf_clock_fit(p, &fit, base)) {
        p->flags |= BCF_BAD_CLOCK;
        return;
    }
    struct ros_clock clock = {.count = base};
    for (unsigned i = 0; i < p->count; ++i) {
        volatile struct bcf_row *const row = &p->rows[i];
        const unsigned line = ros_label(&clock, &row->measure.visit.trace, RRA_PERIOD, NULL);
        if (!row->cold || !row->measure.synced[1] || row->measure.visit.trace.offset == BCF_EARLY)
            continue;
        const unsigned verdict = bcf_recovery_verdict(&fit, row, base, line);
        row->measure.synced[2] = verdict;
        if (verdict == BCF_MISMATCH)
            p->flags |= BCF_BAD_RECOVERY;
        if (verdict == BCF_NO_CLOCK)
            p->flags |= BCF_BAD_CLOCK;
    }
}
