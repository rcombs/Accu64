#!/usr/bin/env python3
"""Decode DSR1 single-store prefixes and intersect continuous BANK brackets."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

import scope_mailbox
from raw_text import unwrap

HEADER = Struct(">53I")
ROW = Struct(">66I")
HEADER_FIELDS = ("magic version parameter flags complete expected stride elapsed code store "
                 "target victim primer origin stamp boot_horizontal boot_vertical initial_ri final_ri "
                 "busy_before busy_after").split()
LEADS = (*range(192, 195), 1856, *range(1926, 1981))
KINDS = ("first", "short", "plus32", "plus64")
BANK = 1 << 16
Q = 1 << 24


def relative(stamp, origin):
    return ((stamp - origin + (1 << 31)) & 0xffffffff) - (1 << 31)


def half(triplet):
    return relative(triplet[1], triplet[0]) - 1


def bank_read(words):
    return dict(lo=words[0], hi=words[1], ri=words[2])


def transitions(words):
    return [dict(previous=bank_read(words[i:i+3]), next=bank_read(words[i+3:i+6]))
            for i in range(0, len(words), 6)]


def decode(packet):
    packet = unwrap(packet)
    mailbox = None
    if packet.startswith(scope_mailbox.MAILBOX_MAGIC):
        mailbox, packet = scope_mailbox.decode(packet)
    if len(packet) < HEADER.size:
        raise ValueError("short single-store DSR1 header")
    values = HEADER.unpack_from(packet)
    header = dict(zip(HEADER_FIELDS, values))
    schedule = [(k, l, p, d) for k in range(len(KINDS)) for l in LEADS
                for p in range(2) for d in range(2)]
    if header["parameter"] == 0x1a:
        schedule.reverse()
    if (header["magic"] != 0x44535231 or header["version"] != 12 or
            header["parameter"] not in (0x19, 0x1a) or header["stride"] != ROW.size or
            header["expected"] != len(schedule) or header["complete"] > len(schedule) or
            len(packet) != HEADER.size + header["complete"] * ROW.size):
        raise ValueError("unsupported single-store DSR1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2467, header["parameter"], 0):
        raise ValueError("mailbox selection differs from DSR1 prefix")
    # Preserve the raw VI words in their hardware snapshot order.
    for n, key in enumerate(("saved", "before", "after", "restored")):
        first = len(HEADER_FIELDS) + 8 * n
        header[key] = values[first:first+8]
    rows = []
    for n, w in enumerate(ROW.iter_unpack(packet[HEADER.size:])):
        lead, dirty, kind, falling, goal, primer_count, primer_value, stage = w[:8]
        if (kind, lead, falling, dirty) != schedule[n]:
            raise ValueError(f"unexpected DSR1 prefix row {n}")
        opening, closing = w[8:11], w[11:14]
        row = dict(index=n, kind=KINDS[kind], lead=lead, falling=falling, dirty=dirty,
                   goal=goal, primer_count=primer_count, primer_value=primer_value, stage=stage,
                   open=opening, close=closing, pre=transitions(w[14:32]),
                   initial=bank_read(w[32:35]), post=transitions(w[35:53]), before_tags=w[53:55],
                   after_tags=w[55:58], cached=w[58:60], backing=w[60:64], flags=w[64], clocks=w[65])
        if stage == 2:
            row.update(phase=2 * ((opening[2] - header["origin"]) % 3) + half(opening),
                       closing_half=half(closing))
        rows.append(row)
    header["magic"] = "DSR1"
    return dict(header=header, mailbox=mailbox, rows=rows)


def timeline(rows):
    """Assign opportunity ordinals from the local Count gaps."""
    origin = rows[0]["pre"][0]["previous"]["lo"]
    last_mid, ordinal = None, 0
    polarity_disagreements = 0
    last_bank = None
    edges = []
    for row in rows:
        for group in ("pre", "post"):
            for number, edge in enumerate(row[group]):
                lo = relative(edge["previous"]["lo"], origin)
                hi = relative(edge["next"]["hi"], origin)
                bank = bool(edge["next"]["ri"] & BANK)
                midpoint = (hi + lo) / 2
                if last_mid is not None:
                    gap = midpoint - last_mid
                    steps = round(gap / 1972)
                    if steps <= 0 or abs(gap - 1972 * steps) > 260:
                        raise ValueError(f"BANK edge path is ambiguous at row {row['index']} {group} {number}")
                    ordinal += steps
                    polarity_disagreements += (steps & 1) != (last_bank != bank)
                last_mid, last_bank = midpoint, bank
                holdout = group == "post" and number == 2
                edges.append((ordinal, lo, hi, holdout))
                if group == "pre" and number == 2:
                    row["opportunity"] = ordinal + 1
    return origin, edges, polarity_disagreements


def rate_bounds(edges):
    """Intersect all observed intervals without averaging edge stamps."""
    def gap(rate):
        return (max(lo * Q - n * rate for n, lo, _ in edges) -
                min(hi * Q - n * rate for n, _, hi in edges))

    start, end = 1970 * Q, 1974 * Q
    lo, hi = start, end
    while lo < hi:
        mid = (lo + hi) // 2
        if gap(mid) <= gap(mid + 1):
            hi = mid
        else:
            lo = mid + 1
    best = lo
    if gap(best) > 0:
        return None
    lo, hi = start, best
    while lo < hi:
        mid = (lo + hi) // 2
        if gap(mid) <= 0:
            hi = mid
        else:
            lo = mid + 1
    lower = lo
    lo, hi = best, end
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if gap(mid) <= 0:
            lo = mid
        else:
            hi = mid - 1
    return lower, lo


def project(edges, rate, queries):
    """Project a conservative envelope for each requested ordinal."""
    lower, upper = rate
    nodes = sorted(set(queries) | {n for n, _, _ in edges})
    observations = {n: (lo, hi) for n, lo, hi in edges}
    bounds = defaultdict(dict)
    for indices, rate_lo, rate_hi in ((nodes, lower, upper), (reversed(nodes), upper, lower)):
        lo, hi = float("-inf"), float("inf")
        for n in indices:
            if n in observations:
                left, right = observations[n]
                lo = max(lo, left * Q - n * rate_lo)
                hi = min(hi, right * Q - n * rate_hi)
            bounds[n].setdefault("lo", []).append(lo + n * rate_lo)
            bounds[n].setdefault("hi", []).append(hi + n * rate_hi)
    return {n: (max(bounds[n]["lo"]), min(bounds[n]["hi"])) for n in queries}


def fit(rows):
    origin, edges, polarity_disagreements = timeline(rows)
    training = [(n, lo, hi) for n, lo, hi, holdout in edges if not holdout]
    validation = [(n, lo, hi) for n, lo, hi, holdout in edges if holdout]
    rates = rate_bounds(training)
    if not rates:
        return dict(fit=False, first=rows[0]["index"], visits=len(rows), observations=len(training))
    queries = {row["opportunity"] for row in rows} | {n for n, _, _ in validation}
    estimates = project(training, rates, queries)
    misses = [n for n, lo, hi in validation if estimates[n][0] > hi * Q or estimates[n][1] < lo * Q]
    for row in rows:
        lo, hi = estimates[row["opportunity"]]
        offer = relative(row["open"][2], origin) * Q + (half(row["open"]) + 1) * Q // 2
        # The read bracket is in Count ticks. The final Count value can
        # describe either half, so retain that uncertainty at the edge.
        row["edge_from_store"] = [(2 * (lo - offer)) / Q, (2 * (hi - offer)) / Q + 1]
    return dict(fit=True, first=rows[0]["index"], visits=len(rows), observations=len(training),
                rates=[r / Q for r in rates], held_out=len(validation), incompatible=misses,
                polarity_disagreements=polarity_disagreements,
                widest=max((hi - lo) / Q for lo, hi in estimates.values()))


def analyze(report):
    rows = [row for row in report["rows"] if row["stage"] == 2]
    if not rows:
        return []
    full = fit(rows)
    if full["fit"] and not full["incompatible"]:
        return [full]
    blocks = [[row for row in rows if row["kind"] == kind] for kind in KINDS]
    return [full] + [fit(block) for block in blocks if block]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a completed fixture and passing ROM result")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        try:
            report["continuity"] = analyze(report)
        except ValueError as error:
            report["continuity"] = {"fit": False, "error": str(error)}
        print(json.dumps(report, indent=2))
        if args.check:
            header, mailbox = report["header"], report["mailbox"]
            if header["flags"] or header["complete"] != header["expected"] or any(r["flags"] for r in report["rows"]):
                raise ValueError("incomplete or invalid DSR1 single-store fixture")
            if mailbox:
                kind, value, lo, hi = mailbox["result"]
                if kind not in (1, 8) or not lo <= value <= hi:
                    raise ValueError("DSR1 single-store guest row did not pass")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
