"""Exact feasible six-slot timing for ROS1. Coordinates are half CPU clocks."""

from fractions import Fraction

from check_ri_collision import difference

SLOTS = ((None, -9), (-9, 0), (0, 3), (3, 6), (6, 9), (9, None))
ISSUE = 9


def compatible_slots(residue, extra, next_bit, marker=False):
    if marker:
        return [(0, None) if next_bit else (None, 0)]
    costs = (0, 3, 4 + (residue == 0), 3, 1 + (residue == 0), 0)
    return [slot for i, (slot, cost) in enumerate(zip(SLOTS, costs, strict=True))
            if extra == cost and (next_bit is None or next_bit == (i >= 2))]


def add_bound(rates, lower, upper, strict):
    """Require lower(T) <= upper(T), with optional strictness."""
    low, high = rates
    a, x = lower
    b, y = upper
    if a == b:
        return rates if x < y or (x == y and not strict) else None
    point = Fraction(x - y, a - b)
    if a > b:
        if low is None or point > low[0] or (point == low[0] and strict):
            low = point, strict
    elif high is None or point < high[0] or (point == high[0] and strict):
        high = point, strict
    if low is not None and high is not None:
        if low[0] > high[0] or (low[0] == high[0] and (low[1] or high[1])):
            return None
    return low, high


def intersect(rates, lowers, uppers, lower, upper):
    if lower is not None:
        for u in uppers:
            rates = add_bound(rates, lower, u, True)
            if rates is None:
                return None
    if upper is not None:
        for l in lowers:
            rates = add_bound(rates, l, upper, True)
            if rates is None:
                return None
    return rates


def find_witness(options, reference):
    """Intersect each allowed piece, preserving strict endpoints at ties."""
    singles = [pieces[0] for pieces in options if len(pieces) == 1]
    unions = [pieces for pieces in options if len(pieces) > 1]
    lowers, uppers = [], []
    for lower, upper in singles:
        reference = intersect(reference, lowers, uppers, lower, upper)
        if reference is None:
            return None
        if lower is not None:
            lowers.append(lower)
        if upper is not None:
            uppers.append(upper)

    def search(i, rates):
        if i == len(unions):
            min_rate, max_rate = rates
            drift = (min_rate[0] + max_rate[0]) / 2
            before = max(t - n * drift for n, t in lowers)
            after = min(t - n * drift for n, t in uppers)
            return drift, (before + after) / 2
        for lower, upper in unions[i]:
            next_rates = intersect(rates, lowers, uppers, lower, upper)
            if next_rates is None:
                continue
            if lower is not None:
                lowers.append(lower)
            if upper is not None:
                uppers.append(upper)
            witness = search(i + 1, next_rates)
            if witness is not None:
                return witness
            if lower is not None:
                lowers.pop()
            if upper is not None:
                uppers.pop()
        return None

    return search(0, reference)


def model(packet, include_holdout):
    """Keep the polling epoch free of the read cutoff epoch."""
    rows = packet["rows"]
    if not rows or any(not r["complete"] or r["errors"] for r in rows):
        return None
    base = rows[0]["pre"][0][0]
    period = packet["period"]

    def strobe(count, line):
        return 4 * (difference(count, base) - period * line)

    line, previous = 0, base
    targets, edges = [], []
    for i, row in enumerate(rows):
        for j, (lo, _, hi) in enumerate(row["pre"] + row["post"]):
            line += (difference(hi, previous) + period // 2) // period
            previous = hi
            if i == 0 and j < 4 or i == len(rows) - 1 and j >= 4:
                edges.append((line, strobe(lo, line) - 4, strobe(hi, line) + 6))
            if j == 3:
                targets.append(line + 1)
    rates = (None, None)
    for i, (a, lo, hi) in enumerate(edges):
        for b, next_lo, next_hi in edges[i + 1:]:
            rates = add_bound(rates, (a, lo), (b, next_hi), False)
            if rates is not None:
                rates = add_bound(rates, (b, next_lo), (a, hi), False)
            if rates is None:
                return None
    if None in rates:
        return None

    required = []
    marker_bits = [set(), set()]
    for row, n in zip(rows, targets, strict=True):
        arm = row["arm"]
        marker = arm == "cutoff-marker"
        if (row["holdout"] and not include_holdout) or (
                not marker and arm not in ("RI_REFRESH", "RI_SELECT", "VI_CONTROL")):
            continue
        residue = row["phase"] % 3
        stamp = strobe(row["stamp"][0], n) + 2 * (row["halves"][0] + ISSUE) + (residue == 1) - (residue == 2)
        extra = row["clocks"] - (25 + (residue == 1))
        next_bit = row["shot_bank"] != row["expected_old"] if marker or arm == "RI_REFRESH" else None
        if marker:
            marker_bits[row["bank"]].add(next_bit)
        slots = compatible_slots(residue, extra, next_bit, marker)
        if not slots:
            return None
        required.append((n, stamp, slots))
    if any(len(bits) != 2 for bits in marker_bits):
        return None

    options = [[(None if hi is None else (n, stamp - hi), None if lo is None else (n, stamp - lo))
                for lo, hi in slots] for n, stamp, slots in required]
    witness = find_witness(options, rates)
    if witness is None:
        return None
    drift, epoch = witness
    for line, stamp, slots in required:
        age = stamp - line * drift - epoch
        if not any((lo is None or lo <= age) and (hi is None or age < hi) for lo, hi in slots):
            raise ValueError("The fitted epoch violates a timing/value pair")
    rate = (4 * period + drift) / 2
    return dict(observations=len(required), period_cpu=str(rate), epoch_cpu=str(epoch / 2),
                period=round(float(rate), 9), epoch=round(float(epoch / 2), 6))


def upper_envelope(points):
    """Build the convex maximum of affine functions, sorted by slope."""
    distinct = {}
    for slope, intercept in points:
        distinct[slope] = max(distinct.get(slope, intercept), intercept)
    hull = []
    for slope, intercept in sorted(distinct.items()):
        start = None
        while hull:
            earlier_slope, earlier_intercept, earlier_start = hull[-1]
            start = Fraction(earlier_intercept - intercept, slope - earlier_slope)
            if earlier_start is None or start > earlier_start:
                break
            hull.pop()
        hull.append((slope, intercept, start if hull else None))
    return hull


def vertices(hull, rates):
    lo, hi = rates
    rates = [lo, *(x for _, _, x in hull if x is not None and lo < x < hi), hi]
    out = []
    index = 0
    for rate in rates:
        while index + 1 < len(hull) and hull[index + 1][2] <= rate:
            index += 1
        m, b, _ = hull[index]
        out.append((rate, m * rate + b))
    return out


class Clock:
    """An affine epoch and rate bounded by strict-lower, inclusive-upper intervals."""

    def __init__(self, limits, rate_limits=(None, None)):
        lower = [(n, a) for n, a, _ in limits if a is not None]
        upper = [(n, b) for n, _, b in limits if b is not None]
        lo, hi = rate_limits
        for n, a in lower:
            for m, b in upper:
                span = n - m
                if not span:
                    if a >= b:
                        raise ValueError("Incompatible same-line clock bounds")
                    continue
                if span > 0 and (lo is None or (a - b) * lo.denominator > span * lo.numerator):
                    lo = Fraction(a - b, span)
                elif span < 0 and (hi is None or (a - b) * hi.denominator > span * hi.numerator):
                    hi = Fraction(a - b, span)
        if lo is None or hi is None or lo >= hi:
            raise ValueError("No bounded common clock fits the constraints")
        self.rates = lo, hi
        self.lower = vertices(upper_envelope([(-n, a) for n, a in lower]), self.rates)
        self.upper = [(t, -x) for t, x in vertices(upper_envelope([(n, -b) for n, b in upper]), self.rates)]

    def at(self, line):
        return (min(x + line * t for t, x in self.lower), max(x + line * t for t, x in self.upper))

    def age(self, issue, line):
        lo, hi = self.at(line)
        return issue - hi, issue - lo

    def report(self):
        return dict(period_cpu=[float(x / 2) for x in self.rates],
                    rate_half_cpu=[(x.numerator, x.denominator) for x in self.rates],
                    epoch_vertices=[[(str(t), str(x)) for t, x in side] for side in (self.lower, self.upper)])
