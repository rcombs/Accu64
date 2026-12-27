/* The guest grades the raw BANK visibility model using half-Count
   units. The decoder also exports the narrower ROS1 return-shape
   polygons. A suppressed toggle contributes no inequality. */
enum {
    BPC_ANCHOR_MARGIN = 32, BPC_LOAD_ISSUE = 9,
    BPC_LIMITS = 2 + ACCU_IPL3_PRECLEAR_ROWS + ACCU_IPL3_DIVIDER_ROWS,
};

struct bpc_ratio { int32_t num, den; };
struct bpc_period { struct bpc_ratio lo, hi; };
struct bpc_tap { int32_t ordinal, stamp; };
struct bpc_clock {
    struct bpc_tap lows[BPC_LIMITS], highs[BPC_LIMITS];
    unsigned low_count, high_count;
};
struct count_preclear_fit {
    struct bpc_period period;
    uint32_t target, first, last, matches, parity;
};

static bool bpc_less(struct bpc_ratio a, struct bpc_ratio b)
{
    return (int64_t)a.num * b.den < (int64_t)b.num * a.den;
}

static bool bpc_bound_period(const struct bpc_clock *clock, struct bpc_period *period)
{
    /* Eliminating the common phase requires every lower intercept
       to be at or below every upper intercept at the chosen rate. */
    for (unsigned l = 0; l < clock->low_count; ++l) {
        const struct bpc_tap low = clock->lows[l];
        for (unsigned h = 0; h < clock->high_count; ++h) {
            const struct bpc_tap high = clock->highs[h];
            const int32_t distance = low.ordinal - high.ordinal;
            const int32_t time = low.stamp - high.stamp;
            if (distance > 0) {
                const struct bpc_ratio bound = {time, distance};
                if (bpc_less(period->lo, bound))
                    period->lo = bound;
            } else if (distance < 0) {
                const struct bpc_ratio bound = {-time, -distance};
                if (bpc_less(bound, period->hi))
                    period->hi = bound;
            } else if (time > 0) {
                return false;
            }
        }
    }
    return !bpc_less(period->hi, period->lo);
}

static bool bpc_bank_changed(uint32_t before, uint32_t after)
{
    return ((before ^ after) & ACCU_IPL3_REFRESH_BANK) != 0;
}

static bool bpc_groups(struct bpc_clock *clock, const struct accu_ipl3_divider_marker *rows,
                       unsigned groups, unsigned anchor_ordinal)
{
    const struct accu_ipl3_divider_marker *previous = NULL;
    unsigned previous_ordinal = 0;
    for (unsigned g = 0; g < groups; ++g) {
        const struct accu_ipl3_divider_marker *first = NULL;
        const unsigned entry = anchor_ordinal + 1 + g * ACCU_IPL3_DIVIDER_SPAN;
        for (unsigned i = 0; i < ACCU_IPL3_DIVIDER_MARKS; ++i, ++rows) {
            if (!bpc_bank_changed(rows->old, rows->confirm))
                continue;
            const unsigned ordinal = entry + i;
            if (!first) {
                if (previous && bpc_bank_changed(previous->confirm, rows->old) !=
                                !!((ordinal - previous_ordinal - 1) & 1))
                    return false;
                first = rows;
            }
            if (bpc_bank_changed(rows->old, rows->value)) {
                const uint32_t half = rows->close[1] - rows->close[0] - 1;
                clock->highs[clock->high_count++] = (struct bpc_tap){ordinal, 2 * rows->close[0] + half + 1};
            } else {
                const uint32_t half = rows->open[1] - rows->open[0] - 1;
                clock->lows[clock->low_count++] = (struct bpc_tap){ordinal, 2 * rows->open[0] + half + BPC_LOAD_ISSUE};
            }
            previous = rows;
            previous_ordinal = ordinal;
        }
        if (!first)
            return false;
    }
    return true;
}

static void bpc_anchor(struct bpc_clock *clock, const uint32_t stamps[3], unsigned ordinal)
{
    clock->lows[clock->low_count++] = (struct bpc_tap){ordinal, 2 * (stamps[0] - BPC_ANCHOR_MARGIN)};
    clock->highs[clock->high_count++] = (struct bpc_tap){ordinal, 2 * (stamps[1] + BPC_ANCHOR_MARGIN)};
}

static bool bpc_forecast(struct count_preclear_fit *fit, const struct accu_ipl3_preclear *early,
                         const uint32_t wait[4], unsigned delay)
{
    struct bpc_clock clock;
    clock.low_count = clock.high_count = 0;
    /* #174 gives 1971.96879–1972.02418 Count, rounded outward.
       With this prior, the 512-period blank runway selects one
       ordinal between adjacent groups. */
    fit->period = (struct bpc_period){{394393756, 100000}, {394404838, 100000}};
    fit->target = 2 * (wait[0] + 3 + delay + ACCU_IPL3_PRECLEAR_LANDING_TICKS) +
                  (wait[1] - wait[0] - 1);
    bpc_anchor(&clock, early->anchor, 0);
    return bpc_groups(&clock, early->markers, ACCU_IPL3_PRECLEAR_GROUPS, 0) &&
           bpc_bound_period(&clock, &fit->period);
}

static bool bpc_holdout(struct count_preclear_fit *fit, const struct accu_ipl3_preclear *early,
                        const struct accu_ipl3_divider *late)
{
    struct bpc_clock clock;
    clock.low_count = clock.high_count = 0;
    bpc_anchor(&clock, early->anchor, 0);
    if (!bpc_groups(&clock, early->markers, ACCU_IPL3_PRECLEAR_GROUPS, 0))
        return false;
    const unsigned lows = clock.low_count, highs = clock.high_count;
    const uint32_t age_lo = 2 * (late->anchor[0] - early->anchor[1] - 2 * BPC_ANCHOR_MARGIN);
    const uint32_t age_hi = 2 * (late->anchor[1] - early->anchor[0] + 2 * BPC_ANCHOR_MARGIN);
    fit->first = ((uint64_t)age_lo * fit->period.hi.den + fit->period.hi.num - 1) / fit->period.hi.num;
    fit->last = (uint64_t)age_hi * fit->period.lo.den / fit->period.lo.num;
    for (unsigned n = fit->first; n <= fit->last; ++n) {
        clock.low_count = lows;
        clock.high_count = highs;
        bpc_anchor(&clock, late->anchor, n);
        struct bpc_period common = fit->period;
        if (bpc_groups(&clock, late->markers, ACCU_IPL3_DIVIDER_GROUPS, n) &&
            bpc_bound_period(&clock, &common)) {
            ++fit->matches;
            /* Active loader traffic can change BANK parity across
               the unobserved gap. Preserve either observed relation. */
            fit->parity |= 1u << (n & 1);
        }
    }
    return fit->matches != 0;
}
