"""Decode IRG1 read prefixes and project the unobserved BANK opportunities."""

from fractions import Fraction
from math import ceil, floor
from struct import Struct


HEADER = Struct(">33I")
ROW = Struct(">69I")
PERIODS = (1972, 2979)
VARIANTS = ("branch-16", "branch-32", "padded-32")
BANK = 1 << 16
WINDOWS = (
    (0, 3, 192, 15, 17), (0, 3, 192, 31, 33), (0, 3, 192, 64, 64),
    (0, 3, 192, 104, 112), (0, 3, 192, 217, 230), (0, 2, 192, 335, 348),
    (0, 2, 192, 454, 466), (0, 2, 192, 569, 584), (0, 2, 175, 222, 227), (0, 2, 209, 222, 227),
    (0, 3, 109, 111, 115),
    (1, 2, 192, 64, 64), (1, 2, 192, 166, 172),
)
VIDEO = "control h_sync h_start v_start v_sync intr leap".split()
SETUP = ("magic version id profile stride expected attempted flags ring code origin ri_entry ri_exit elapsed").split()
MASK = 0xffffffff


def elapsed(start, end):
    return (end - start) & MASK


def relative(stamp, zero):
    # Brackets can straddle Count rollover. All local offsets are short.
    return ((stamp - zero + (1 << 31)) & MASK) - (1 << 31)


def read(words):
    return dict(lo=words[0], hi=words[1], ri=words[2], bank=bool(words[2] & BANK))


def transitions(words):
    return [dict(previous=read(words[i:i+3]), next=read(words[i+3:i+6]))
            for i in range(0, len(words), 6)]


def project(row):
    """Return conservative intervals over all compatible local line periods."""
    zero = row["pre"][-1]["next"]["hi"]
    nominal = PERIODS[row["line"]]
    bounds = []
    for edge in row["pre"] + row["post"]:
        lo = relative(edge["previous"]["lo"], zero)
        hi = relative(edge["next"]["hi"], zero)
        line = (lo + hi + nominal) // (2 * nominal)
        bounds.append((line, lo, hi))
    minimum, maximum = Fraction(nominal - 2), Fraction(nominal + 2)
    for i, (line, lo, hi) in enumerate(bounds):
        for following, next_lo, next_hi in bounds[i+1:]:
            steps = following - line
            if steps <= 0:
                return None
            minimum = max(minimum, Fraction(next_lo - hi, steps))
            maximum = min(maximum, Fraction(next_hi - lo, steps))
    if minimum > maximum:
        return None
    # The brackets constrain the physical phase and period jointly.
    # Extending each bound to its extreme produces a conservative envelope.
    projected = []
    for n in range(1, bounds[-4][0] + 1):
        lo = max(a + (n - i) * (minimum if n >= i else maximum) for i, a, _ in bounds)
        hi = min(b + (n - i) * (maximum if n >= i else minimum) for i, _, b in bounds)
        projected.append(dict(index=n, opening=[floor(lo), ceil(hi)]))
    return dict(period=[float(minimum), float(maximum)], observed=[n for n, _, _ in bounds],
                inferred=projected)


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("short IRG1 prefix header")
    header = HEADER.unpack_from(data)
    setup = dict(zip(SETUP, header))
    reverse = setup["profile"] == 3
    schedule = [(line, v, n, lead) for line, variants, lead, first, last in WINDOWS
                for v in range(variants) for n in range(first, last + 1)]
    if reverse:
        schedule.reverse()
    if ((setup["magic"], setup["version"], setup["id"], setup["stride"]) != (0x49524731, 2, 2518, ROW.size)
            or setup["profile"] not in (2, 3) or setup["expected"] != len(schedule)
            or setup["attempted"] > setup["expected"] or len(data) != HEADER.size + setup["attempted"] * ROW.size):
        raise ValueError("unsupported IRG1 prefix layout")

    setup.update(magic="IRG1", entry=dict(zip(VIDEO, header[14:21])),
                 restored=dict(zip(VIDEO, header[21:28])), park_line=header[28:31],
                 park_current=header[31:33])
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        line, variant, loads, clocks, flags = w[:5]
        opening, closing = w[5:8], w[8:11]
        final, left, stage, lead, trips, origin = w[11:17]
        if (line, variant, loads, lead) != schedule[index]:
            raise ValueError(f"unexpected IRG1 prefix row {index}")
        row = dict(index=index, line=line, h_sync=(2047, 3093)[line], variant=VARIANTS[variant],
                   loads=loads, clocks=clocks, flags=flags, open=opening, close=closing,
                   final=final, left=left, stage=stage, lead=lead, trips=trips, origin=origin,
                   initial=read(w[17:20]), pre=transitions(w[21:45]), post=transitions(w[45:69]))
        if stage == 2:
            anchor = row["pre"][-1]
            zero = anchor["next"]["hi"]
            width = elapsed(anchor["previous"]["lo"], zero)
            age = elapsed(zero, opening[2])
            half = elapsed(opening[0], opening[1]) - 1
            row.update(open_age=[age, age + width], open_count=age,
                       close_count=elapsed(zero, closing[0]), phase=2 * (elapsed(origin, opening[2]) % 3) + half)
            row["projection"] = project(row)
        rows.append(row)
    return dict(setup=setup, rows=rows)
