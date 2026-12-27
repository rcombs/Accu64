#!/usr/bin/env python3
"""Decode CFR1 pre-field clean refill trains and their BANK apertures."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_icache_index_restart import cycles, launch_phase, relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s40I")
ROWS = {1: Struct(">3I4i41I"), 2: Struct(">3I4i47I"), 3: Struct(">3I4i47I")}
PROFILES = (0x21, 0x22)
PERIOD = 1972
BANK = 0x10000
SAME, CROSS, PRIMER = 0x801b8040, 0x801b87c0, 0xa01b8020
SHORT = (1, 4, 5, 8)
COLD = (1, 2, 3, 4, 5, 8, 31, 32, 33, 34, 35, 36, 96, 256)
WARM = (1, 4, 256)
LEADS = tuple(PERIOD - 69 + 3 * step for step in range(25))
TAP_LINES = (1, 2, 3, 32, 33, 34)
QUIET = tuple((lines, 640, warm, address, phase) for phase in range(6)
              for address in (SAME, CROSS) for warm in (0, 1) for lines in SHORT)
SAME_SWEEP = tuple((lines, LEADS[step], warm, SAME, 2 + 3 * (step & 1))
                   for step in range(0, 25, 6) for lines in SHORT for warm in (0, 1))
OBSERVED = (tuple((8, 640, warm, CROSS, phase) for phase in range(6) for warm in (0, 1))
            + tuple((256, lead, 0, CROSS, 2 + 3 * (step & 1)) for step, lead in enumerate(LEADS)))


def schedule(version):
    cold = COLD if version >= 2 else COLD[:6] + (28, 29, 30) + COLD[6:]
    sweep = tuple((lines, lead, warm, CROSS, 2 + 3 * (step & 1))
                  for warm, lengths in ((0, cold), (1, WARM))
                  for step, lead in enumerate(LEADS) for lines in lengths)
    bare = QUIET + sweep + SAME_SWEEP
    observed = OBSERVED if version >= 2 else ()
    return [(bank, *case, active) for bank in (0, 1)
            for active, cases in ((False, bare), (True, observed)) for case in cases]


def word(address):
    return 0x71bd326a ^ ((address & 0x1fffffff) * 0x23 & 0xffffffff)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2467, "CFR1"):
            raise ValueError("Expected a #2467 CFR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CFR1 header")
    (magic, version, profile, flags, complete, expected, stride, elapsed, code, stream, origin,
     boot_stamp, boot_ri, ri, final_ri, busy_before, busy_after, *video) = HEADER.unpack_from(data)
    layout = ROWS.get(version)
    plan = schedule(version)
    if (magic != b"CFR1" or layout is None or profile not in PROFILES or expected != len(plan)
            or complete > expected or stride != layout.size or len(data) != HEADER.size + complete * layout.size
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid CFR1 layout or selector")
    rows = []
    for i, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        cell, errors, clocks, start, stop, period_lo, period_hi = w[:7]
        address, end, lead, warm, bank, phase, anchor = w[7:14]
        if cell != (i if profile == PROFILES[0] else len(plan) - 1 - i):
            raise ValueError(f"Unexpected CFR1 cell at row {i}")
        num = (end - address) // 16
        *expected_case, observed = plan[cell]
        if (bank, num, lead, warm, address, phase) != tuple(expected_case) and not errors:
            raise ValueError(f"Unexpected CFR1 coordinates at row {i}")
        stamps = w[32:38]
        edges = [w[k:k + 3] for k in range(14, 32, 3)]
        prime_count, prime, before, after, pre_errors, post_errors, checksum, last, goal, done = w[38:48]
        taps = [(line, tap) for line, tap in zip(TAP_LINES, w[48:]) if observed and line <= num and done]
        returns = [(line, (tap - stamps[2]) & 0x7fffffff if version >= 3 else relative(tap, stamps[2]))
                   for line, tap in taps]
        half = stamps[1] - stamps[0] - 1
        returned = [(line, 2 * elapsed + (tap >> 31) - half)
                    for (line, tap), (_, elapsed) in zip(taps, returns, strict=True)] if version >= 3 else []
        chosen = returned if version >= 3 else returns
        return_gaps = [(a, b, y - x) for (a, x), (b, y) in zip(chosen, chosen[1:])]
        rows.append(dict(cell=cell, flags=errors, clocks=clocks, next_clocks=(start, stop),
                         period_q8=(period_lo, period_hi), address=address, end=end, lines=num,
                         lead=lead, warm=warm, bank=bank, phase=phase, origin=anchor, stamps=stamps,
                         edges=edges, prime_count=prime_count, prime=prime, before_tag=before, after_tag=after,
                         cache_errors=(pre_errors, post_errors), checksum=checksum, last=last, goal=goal,
                         done=done, observed=observed, return_taps=w[48:], return_count=returns, return_clocks=returned,
                         return_gaps=return_gaps))
    return dict(version=version, profile=profile, flags=flags, complete=complete, expected=expected, elapsed=elapsed,
                code=code, stream=stream, origin=origin, boot_stamp=boot_stamp, boot_ri=boot_ri,
                ri=ri, final_ri=final_ri, busy=(busy_before, busy_after), saved=video[:8],
                before=video[8:16], restored=video[16:24], rows=rows, mailbox=mailbox)


def check(p):
    if (p["flags"] or p["complete"] != p["expected"] or any(p["busy"])
            or p["saved"] != p["restored"] or not passing_result(p["mailbox"])
            or (p["ri"] ^ p["final_ri"]) & ~BANK or (p["ri"] ^ p["boot_ri"]) & ~BANK
            or p["before"][:3] != [0, 0, 2047]):
        raise ValueError(f"CFR1 incomplete or rejected by ROM, flags {p['flags']:#x}")
    for r in p["rows"]:
        stamps = r["stamps"]
        if (r["flags"] or r["done"] != 1 or any(r["cache_errors"])
                or r["origin"] != p["origin"] or stamps[2] != r["goal"]
                or launch_phase(stamps, p["origin"]) != r["phase"] or cycles(stamps) != r["clocks"]
                or relative(r["prime_count"], r["goal"] - 112) > 80 or r["prime"] != word(PRIMER)
                or r["checksum"] != sum(word(a) for a in range(r["address"], r["end"], 4)) & 0xffffffff
                or r["last"] != word(r["end"] - 4) or (r["edges"][2][2] & BANK != r["bank"] * BANK)
                or any(not 0 < relative(hi, lo) <= 128 or (value ^ p["ri"]) & ~BANK for lo, hi, value in r["edges"])
                or any(not 0 < ticks < relative(stamps[3], stamps[2]) for _, ticks in r["return_count"])
                or any(not 0 < clocks < r["clocks"] for _, clocks in r["return_clocks"])
                or any(gap <= 0 for _, _, gap in r["return_gaps"])
                or (r["warm"] and r["clocks"] != 88 * r["lines"] + 1)):
            raise ValueError(f"CFR1 visit {r['cell']} failed")


def independent_clock(rows):
    """Fit a common Count cadence with each visit's last edge withheld."""
    scale = 65536
    base = rows[0]["edges"][0][0]
    previous, slot = 0, 0
    training, held = [], []
    anchors = []
    for row in rows:
        for i, (lo, hi, _) in enumerate(row["edges"]):
            lo, hi = relative(lo, base), relative(hi, base)
            gap = hi - previous
            slot += (gap + PERIOD // 2) // PERIOD
            previous = hi
            # A transition can occupy either half of the upper Count.
            point = (slot, lo * scale, (hi + 1) * scale)
            (held if i == 5 else training).append(point)
            if i == 2:
                anchors.append(slot)

    def epoch_bounds(period):
        lower = max((lo - n * period, n) for n, lo, _ in training)
        upper = min((hi - n * period, n) for n, _, hi in training)
        return lower, upper

    left, right = (PERIOD - 16) * scale, (PERIOD + 16) * scale
    lo, hi = left, right
    while lo <= hi:
        mid = (lo + hi) // 2
        a, b = epoch_bounds(mid)
        if a[0] <= b[0]:
            break
        if a[1] > b[1]:
            lo = mid + 1
        else:
            hi = mid - 1
    else:
        return {"fit": False}

    def feasible(period):
        a, b = epoch_bounds(period)
        return a[0] <= b[0]

    lo, hi = left, mid
    while lo < hi:
        cut = (lo + hi) // 2
        if feasible(cut):
            hi = cut
        else:
            lo = cut + 1
    pmin = lo - 1
    lo, hi = mid, right
    while lo < hi:
        cut = (lo + hi + 1) // 2
        if feasible(cut):
            lo = cut
        else:
            hi = cut - 1
    pmax = lo + 1

    # Use a distributed subset as a conservative projection. All
    # training brackets still constrain the fitted period above.
    witnesses = training[::max(1, len(training) // 128)]

    def project(slot):
        lo = max(a + (slot - n) * (pmin if slot >= n else pmax) for n, a, _ in witnesses)
        hi = min(b + (slot - n) * (pmax if slot >= n else pmin) for n, _, b in witnesses)
        return lo, hi

    missed = sum(hi < project(n)[0] or lo > project(n)[1] for n, lo, hi in held)
    for row, n in zip(rows, anchors, strict=True):
        origin = relative(row["stamps"][2], base) * scale
        row["clock_next_count"] = tuple((x - origin) / scale for x in project(n + 1))
    return dict(fit=True, period_count=(pmin / scale, pmax / scale),
                heldout=len(held), disjoint_heldout=missed)


def reciprocal(forward, reverse):
    if (forward["profile"], reverse["profile"]) != PROFILES or forward["version"] != reverse["version"]:
        raise ValueError("Expected CFR1 forward and reverse of the same version")
    other = {row["cell"]: row for row in reverse["rows"]}
    for a in forward["rows"]:
        b = other.get(a["cell"])
        if b is None:
            continue
        lo = max(a["next_clocks"][0], b["next_clocks"][0])
        hi = min(a["next_clocks"][1], b["next_clocks"][1])
        yield dict(cell=a["cell"], common_next=(lo, hi) if lo <= hi else None,
                   delta=b["clocks"] - a["clocks"],
                   return_delta=[(line, new - old)
                                 for (line, old), (_, new) in zip(a["return_clocks"], b["return_clocks"], strict=True)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reverse", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--clock", action="store_true", help="Project a boot-wide clock from independent BANK brackets")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if args.check:
            check(p)
        if args.clock and p["rows"]:
            p["clock"] = independent_clock(p["rows"])
        if args.reverse:
            reverse = decode(args.reverse.read_bytes())
            p["reciprocal"] = list(reciprocal(p, reverse))
            if args.check:
                check(reverse)
                if any(x["delta"] or any(d for _, d in x["return_delta"])
                       for row, x in zip(p["rows"], p["reciprocal"], strict=True)
                       if row["warm"] or row["lead"] == 640):
                    raise ValueError("CFR1 warm or separated quiet timings differ in the reciprocal order")
        print(json.dumps(p, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
