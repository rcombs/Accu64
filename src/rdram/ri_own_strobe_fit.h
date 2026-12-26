#ifndef ACCU64_RI_OWN_STROBE_FIT_H
#define ACCU64_RI_OWN_STROBE_FIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Coordinates use half CPU clocks. An age in [lo, hi) requires the
   epoch to be in (stamp - line * drift - hi, stamp - line * drift - lo].
   The period drift is modeled independently of the epoch. */
struct ros_span { int8_t lo, hi; };
struct ros_constraint {
    int32_t stamp;
    uint16_t line;
    uint8_t options, chosen;
    struct ros_span span[2];
};
struct ros_fraction { int32_t numerator; uint16_t denominator; bool open; };
struct ros_rates { struct ros_fraction low, high; };
enum { ROS_PAST = INT8_MIN, ROS_FUTURE = INT8_MAX };

static inline int64_t ros_fraction_difference(struct ros_fraction a, struct ros_fraction b)
{
    return (int64_t)a.numerator * b.denominator - (int64_t)b.numerator * a.denominator;
}

/* Intersect the domain with lower - left*T <= upper - right*T,
   or its strict counterpart. Zero denominators mark unbounded ends. */
static inline bool ros_limit(struct ros_rates *rates, int32_t lower, unsigned left,
                             int32_t upper, unsigned right, bool open)
{
    if (left == right)
        return lower < upper || (!open && lower == upper);
    const bool low = left > right;
    struct ros_fraction *const end = low ? &rates->low : &rates->high;
    const struct ros_fraction candidate = low
        ? (struct ros_fraction){lower - upper, left - right, open}
        : (struct ros_fraction){upper - lower, right - left, open};
    const int64_t order = ros_fraction_difference(candidate, *end);
    if (!end->denominator || (low ? order > 0 : order < 0) || (!order && open))
        *end = candidate;
    const int64_t width = ros_fraction_difference(rates->high, rates->low);
    return !rates->low.denominator || !rates->high.denominator ||
        width > 0 || (!width && !rates->low.open && !rates->high.open);
}

static inline unsigned ros_spans(struct ros_span result[2], unsigned residue, int extra,
                                 bool has_bit, bool next, bool marker)
{
    if (marker) {
        result[0] = next ? (struct ros_span){0, ROS_FUTURE} : (struct ros_span){ROS_PAST, 0};
        return 1;
    }
    const int high = 4 + (residue == 0), tail = 1 + (residue == 0);
    unsigned count = 1;
    if (extra == 0) {
        result[0] = (struct ros_span){ROS_PAST, -9};
        result[1] = (struct ros_span){9, ROS_FUTURE};
        count = 2;
    } else if (extra == 3) {
        result[0] = (struct ros_span){-9, 0};
        result[1] = (struct ros_span){3, 6};
        count = 2;
    } else if (extra == high) {
        result[0] = (struct ros_span){0, 3};
    } else if (extra == tail) {
        result[0] = (struct ros_span){6, 9};
    } else {
        return 0;
    }
    if (!has_bit)
        return count;
    if (count == 2) {
        result[0] = result[next];
        return 1;
    }
    return next;
}

static inline bool ros_add_constraint(struct ros_rates *rates, const struct ros_constraint *rows,
                                      size_t count, const struct ros_constraint *current)
{
    const struct ros_span span = current->span[current->chosen];
    for (size_t i = 0; i < count; ++i) {
        const struct ros_span prior = rows[i].span[rows[i].chosen];
        if (span.hi != ROS_FUTURE && prior.lo != ROS_PAST &&
            !ros_limit(rates, current->stamp - span.hi, current->line,
                       rows[i].stamp - prior.lo, rows[i].line, true))
            return false;
        if (prior.hi != ROS_FUTURE && span.lo != ROS_PAST &&
            !ros_limit(rates, rows[i].stamp - prior.hi, rows[i].line,
                       current->stamp - span.lo, current->line, true))
            return false;
    }
    return true;
}

/* Each chosen branch constrains a convex rate interval. If neither
   branch fits, revisit the latest unresolved choice. Replay its prefix
   to recover the exact domain, keeping the search state off the stack. */
static inline bool ros_feasible(struct ros_constraint *rows, size_t singles, size_t count,
                                struct ros_rates reference)
{
    struct ros_rates rates = reference;
    for (size_t i = 0; i < singles; ++i) {
        rows[i].chosen = 0;
        if (!ros_add_constraint(&rates, rows, i, &rows[i]))
            return false;
    }
    const struct ros_rates fixed = rates;
    size_t i = singles;
    unsigned option = 0;
    while (i < count) {
        struct ros_rates candidate = rates;
        rows[i].chosen = option;
        if (ros_add_constraint(&candidate, rows, i, &rows[i])) {
            rates = candidate;
            ++i;
            option = 0;
        } else if (!option) {
            option = 1;
        } else {
            while (i > singles && rows[i - 1].chosen)
                --i;
            if (i == singles)
                return false;
            --i;
            rates = fixed;
            for (size_t j = singles; j < i; ++j)
                if (!ros_add_constraint(&rates, rows, j, &rows[j]))
                    return false;
            option = 1;
        }
    }
    return true;
}

#endif
