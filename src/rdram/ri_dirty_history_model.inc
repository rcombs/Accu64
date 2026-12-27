#include "ri_own_strobe_fit.h"

/* Use half CPU clocks for the oscillator and one RCP slot for
   the store schedule. Bounds are inclusive and rounded outward. */
enum { DSH_PERIOD_HALF = 4 * DSR_BANK_PERIOD, DSH_SLOT_HALF = 3 };
struct dsh_window { int32_t lo, hi; };
struct dsh_strobe {
    struct dsh_window at;
    uint16_t line;
    bool withheld;
};
struct dsh_fit {
    struct dsh_strobe strobe[DSH_MARKERS];
    uint16_t line[DSH_ROWS];
    struct ros_rates drift;
};
_Static_assert(sizeof(struct dsh_packet) + sizeof(struct dsh_fit) <= ACCU_probe_packet_BYTES,
               "DSR1 retained samples and independent strobe fit workspace");

static unsigned dsh_marks_after(unsigned ordinal)
{
    return (ordinal % DSH_GROUP + 1) * DSR_CLOCK_MARKERS / DSH_GROUP;
}

static bool dsh_label(uint32_t count, uint32_t *prior, unsigned *line)
{
    const uint32_t gap = count - *prior;
    const unsigned steps = (gap + DSR_BANK_PERIOD / 2) / DSR_BANK_PERIOD;
    if (gap - steps * DSR_BANK_PERIOD + 384 > 768 || *line + steps + 2 > UINT16_MAX)
        return false;
    *line += steps;
    *prior = count;
    return true;
}

static bool dsh_marker_bound(struct dsh_strobe *bound, const struct dsr_clock_marker *m,
                             uint32_t zero, unsigned line, bool withheld)
{
    const unsigned residue = m->phase % 3;
    const uint32_t previous = m->pre[RCS_PRE_COUNT - 1].ri;
    const bool new_bank = !!((m->value ^ previous) & BANK);
    const int excess = (int)dsr_clocks(m->stamp, m->stamp + 3) - 25 - (residue == 1);
    const bool retained = !((m->confirm[0].ri ^ previous) & BANK);
    struct ros_span limits[2];
    if (ros_spans(limits, residue, excess, true, new_bank, false) != 1 ||
        retained != (!new_bank && excess == 3))
        return false;
    const int stamp = 4 * (int32_t)(m->stamp[0] - zero) - (int)line * DSH_PERIOD_HALF +
                      2 * (int)(dsr_count_half(m->stamp) + DSR_CLOCK_LOAD_CYCLES) +
                      (residue == 1) - (residue == 2);
    *bound = (struct dsh_strobe){
        .at = {limits[0].hi == ROS_FUTURE ? INT32_MIN : stamp - limits[0].hi,
               limits[0].lo == ROS_PAST ? INT32_MAX : stamp - limits[0].lo},
        .line = line, .withheld = withheld,
    };
    return true;
}

static int dsh_round_rate(struct ros_fraction rate, int steps, bool up)
{
    const int64_t numerator = (int64_t)rate.numerator * steps;
    return numerator / rate.denominator + (numerator % rate.denominator > 0 && up) -
           (numerator % rate.denominator < 0 && !up);
}

static struct dsh_window dsh_project(const struct dsh_fit *fit, unsigned count, unsigned line)
{
    struct dsh_window out = {INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < count; ++i) {
        const struct dsh_strobe *const s = &fit->strobe[i];
        if (s->withheld)
            continue;
        const int steps = (int)line - s->line;
        if (s->at.lo != INT32_MIN) {
            const int lo = s->at.lo + dsh_round_rate(steps >= 0 ? fit->drift.low : fit->drift.high, steps, false);
            if (lo > out.lo)
                out.lo = lo;
        }
        if (s->at.hi != INT32_MAX) {
            const int hi = s->at.hi + dsh_round_rate(steps >= 0 ? fit->drift.high : fit->drift.low, steps, true);
            if (hi < out.hi)
                out.hi = hi;
        }
    }
    return out;
}

static bool dsh_fit_projections(struct dsh_fit *fit, unsigned count)
{
    fit->drift = (struct ros_rates){0};
    for (unsigned i = 0; i < count; ++i) {
        const struct dsh_strobe *const a = &fit->strobe[i];
        if (a->withheld)
            continue;
        for (unsigned j = 0; j < i; ++j) {
            const struct dsh_strobe *const b = &fit->strobe[j];
            if (b->withheld)
                continue;
            if ((a->at.lo != INT32_MIN && b->at.hi != INT32_MAX &&
                 !ros_limit(&fit->drift, a->at.lo, a->line, b->at.hi, b->line, false)) ||
                (b->at.lo != INT32_MIN && a->at.hi != INT32_MAX &&
                 !ros_limit(&fit->drift, b->at.lo, b->line, a->at.hi, a->line, false)))
                return false;
        }
    }
    if (!fit->drift.low.denominator || !fit->drift.high.denominator)
        return false;
    for (unsigned i = 0; i < count; ++i) {
        const struct dsh_strobe *const s = &fit->strobe[i];
        if (s->withheld) {
            const struct dsh_window predicted = dsh_project(fit, count, s->line);
            if (predicted.lo > s->at.hi || predicted.hi < s->at.lo)
                return false;
        }
    }
    return true;
}

static bool dsh_fit_clock(const struct dsh_packet *p, struct dsh_fit *fit, uint32_t zero)
{
    uint32_t prior = zero;
    unsigned line = 0, marker = 0;
    for (unsigned i = 0; i < p->complete; ++i) {
        if (!dsh_label(p->rows[i].sample.anchor.count.hi, &prior, &line))
            return false;
        fit->line[i] = line + 1;
        const unsigned emitted = (i / DSH_GROUP) * DSR_CLOCK_MARKERS + dsh_marks_after(i);
        if (emitted == marker)
            continue;
        const struct dsr_clock_marker *const m = &p->markers[marker].sample;
        for (unsigned j = 0; j < RCS_PRE_COUNT; ++j)
            if (!dsh_label(m->pre[j].hi, &prior, &line))
                return false;
        if (!dsh_marker_bound(&fit->strobe[marker], m, zero, line + 1, marker % DSR_CLOCK_MARKERS % 5 == 4))
            return false;
        for (unsigned j = 0; j < RCS_POST_COUNT; ++j)
            if (!dsh_label(m->post[j].hi, &prior, &line))
                return false;
        ++marker;
    }
    return marker == DSH_MARKERS && dsh_fit_projections(fit, DSH_MARKERS);
}

static unsigned dsh_quiet_half(unsigned lines)
{
    /* These launch residues issue one clean line every 33 RCP slots.
       Crossing into the second row costs five slots on line 41. */
    return 99 * lines - 1 + 15 * (lines > 40);
}

static unsigned dsh_predict(unsigned lines, const int edges[2], const unsigned holds[2])
{
    unsigned event = 0;
    int delay = 0, previous = -33;
    for (unsigned i = 0; i < lines; ++i) {
        int demand = 33 * (int)i + 5 * (i > 40) + delay;
        if (event < 2 && edges[event] <= demand) {
            /* DSR1's clean request permits refresh as soon as the
               preceding read releases the bus, twelve slots after
               that demand. The first wait shifts all later demands. */
            const int release = previous + 12;
            const int start = edges[event] > release ? edges[event] : release;
            const int added = (int)holds[event++] + start - demand;
            delay += added;
            demand += added;
        }
        previous = demand;
    }
    return (dsh_quiet_half(lines) + 3 * delay) / 2;
}

static int dsh_slot(int edge)
{
    /* As in DSR1 v15, ceil((edge - 1) / 3) maps a measured strobe
       to the possible service slot relative to the opening stamp. */
    return (edge + (edge >= 1 ? 1 : -1)) / DSH_SLOT_HALF;
}

static unsigned dsh_grade_row(const struct dsh_fit *fit, uint32_t zero, unsigned i, const struct dsh_row *r)
{
    const uint32_t clocks = dsr_clocks(r->sample.open, r->sample.close);
    if (r->sample.lead == DSH_QUIET)
        return clocks == dsh_quiet_half(r->lines) / 2 ? DSH_UNIQUE : DSH_CONTRADICTION;
    const unsigned line = fit->line[i];
    const int open = 4 * (int32_t)(r->sample.open[2] - zero) + 2 * dsr_count_half(r->sample.open);
    const struct dsh_window first = dsh_project(fit, DSH_MARKERS, line);
    const struct dsh_window second = dsh_project(fit, DSH_MARKERS, line + 1);
    if (first.lo == INT32_MIN || first.hi == INT32_MAX || second.lo == INT32_MIN || second.hi == INT32_MAX ||
        first.lo > first.hi || second.lo > second.hi || first.hi - first.lo > 160 || second.hi - second.lo > 160)
        return DSH_NO_CLOCK;

    const int from = (int)line * DSH_PERIOD_HALF - open;
    const int second_from = from + DSH_PERIOD_HALF;
    const int period_lo = DSH_PERIOD_HALF + dsh_round_rate(fit->drift.low, 1, false);
    const int period_hi = DSH_PERIOD_HALF + dsh_round_rate(fit->drift.high, 1, true);
    const unsigned holds[2] = {54 + 2 * (r->arm == DSH_EVEN + r->bank),
                               54 + 2 * (r->arm == DSH_ODD - r->bank)};
    bool matches = false, multiple = false;
    unsigned first_prediction = 0;
    for (int a = dsh_slot(first.lo + from); a <= dsh_slot(first.hi + from); ++a)
        for (int b = dsh_slot(second.lo + second_from); b <= dsh_slot(second.hi + second_from); ++b) {
            /* The two slots must admit the same divider period.
               Retain the possible outcomes separately. */
            if (3 * (b - a) + 3 < period_lo || 3 * (b - a) - 3 > period_hi)
                continue;
            const int edges[] = {a, b};
            const unsigned prediction = dsh_predict(r->lines, edges, holds);
            matches |= clocks == prediction;
            multiple |= first_prediction && prediction != first_prediction;
            if (!first_prediction)
                first_prediction = prediction;
        }
    return !matches ? DSH_CONTRADICTION : multiple ? DSH_UNRESOLVED : DSH_UNIQUE;
}

static void dsh_score(struct dsh_packet *p)
{
    struct dsh_fit *const fit = (void *)(p + 1);
    const uint32_t zero = p->rows[0].sample.anchor.count.lo;
    if (!dsh_fit_clock(p, fit, zero)) {
        p->flags |= DSH_BAD_CLOCK;
        return;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct dsh_row *const r = &p->rows[i];
        if (r->sample.control)
            continue;
        r->model = dsh_grade_row(fit, zero, i, r);
        if (r->model == DSH_CONTRADICTION)
            r->flags |= DSH_BAD_MODEL;
        else if (r->model == DSH_NO_CLOCK)
            r->flags |= DSH_BAD_CLOCK;
        p->flags |= r->flags;
    }
}
