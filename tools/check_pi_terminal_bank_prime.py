#!/usr/bin/env python3
"""Decode the same-phase PI terminal cuts after controlled RAM reads."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_terminal_sample import FIELDS, HEAD, PORTS, decode_observation
from check_rdp_triangle_pipeline import interval, signed
from scope_mailbox import decode as decode_mailbox

TEST_ID = 2864
HEADER = Struct(">4s24I")
ROW = Struct(">35I2i12I")
PRIMES = ("sham", "destination_row", "other_row")
ANCHORS = (2499, 2492, 2511)
ADVANCES = (7, 8, 7)
OUTER = (2416, 2592)


def ages(port, full):
    center = ANCHORS[port]
    if full:
        return (OUTER[0], *range(center - 12, center + 13), OUTER[1])
    early = center - ADVANCES[port]
    return (early - 1, early, center - 1, center)


def schedule(profile):
    cells = [(bank, port, age, prime)
             for bank in range(2) for port in range(len(PORTS))
             for age in ages(port, profile)
             for prime in range(len(PRIMES))]
    for visit in range(2 if profile else 1):
        reverse = bool(visit) ^ (profile == 2)
        yield from ((visit, *cell) for cell in (reversed(cells) if reverse else cells))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if mailbox["id"] != TEST_ID or mailbox["status"]:
            raise ValueError("expected a PTB1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PTB1 header")
    p = dict(zip((*HEAD, "prime_pc", "same_addr", "other_addr"), HEADER.unpack_from(raw), strict=True))
    if p["magic"] != b"PTB1" or p["version"] != 1 or p["stride"] != ROW.size or p["profile"] not in (0, 1, 2):
        raise ValueError("unexpected PTB1 layout")
    expected = list(schedule(p["profile"]))
    if (p["expected"] != len(expected) or p["complete"] > len(expected)
            or len(raw) != HEADER.size + p["complete"] * ROW.size
            or (mailbox and p["profile"] != mailbox["parameter"])):
        raise ValueError("incorrect PTB1 profile or size")
    rows = []
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip((*FIELDS, "prime", "prime_lo", "prime_hi", "prime_word"), values, strict=True))
        if tuple(r[k] for k in ("visit", "bank", "port", "clocks", "prime")) != expected[i]:
            raise ValueError(f"incorrect PTB1 schedule at row {i}")
        r["sequence"] = i
        r["prime"] = PRIMES[r["prime"]]
        r["prime_address"] = r.pop("unused") & 0x1fffffff
        decode_observation(r, p["origin"])
        if r["done"]:
            r["prime_from_issue"] = interval(r["prime_lo"], r["prime_hi"], r["issue_lo"], r["issue_hi"])
            r["prime_count"] = signed(r["prime_hi"], r["prime_lo"])
        rows.append(r)
    p.update(magic="PTB1", mailbox=mailbox, rows=rows)
    return p


def summarize(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        if row["done"] and not row["flags"]:
            groups[row["visit"], row["bank"], row["port"]].append(row)
    summary = []
    for (visit, bank, port), rows in sorted(groups.items()):
        edges = {}
        for prime in PRIMES:
            arms = [r for r in rows if r["prime"] == prime]
            clear = max((r for r in arms if not r["set"]), key=lambda r: r["open_cpu"], default=None)
            seen = min((r for r in arms if r["set"]), key=lambda r: r["open_cpu"], default=None)
            if clear and seen:
                edges[prime] = [clear, seen]
        timing_rows = [r for edge in edges.values() for r in edge]
        if len(edges) != len(PRIMES):
            continue
        matched = (all(r["launch_phase"] == 0 for r in timing_rows)
                   and max(r["launch_from_bank"][0] for r in timing_rows)
                   <= min(r["launch_from_bank"][1] for r in timing_rows)
                   and max(r["edge_lo"] - signed(r["issue_hi"], r["issue_lo"]) for r in timing_rows)
                   <= min(r["edge_hi"] for r in timing_rows))
        brackets = {prime: [clear["open_cpu"] + 1, seen["open_cpu"]] for prime, (clear, seen) in edges.items()}
        deltas = {}
        if matched and all(lo <= hi for lo, hi in brackets.values()):
            for name, prime, control in (("row_turn", "other_row", "destination_row"),
                                         ("same_minus_sham", "destination_row", "sham"),
                                         ("other_minus_sham", "other_row", "sham")):
                lo, hi = brackets[prime]
                control_lo, control_hi = brackets[control]
                deltas[name] = [lo - control_hi, hi - control_lo]
        summary.append(dict(visit=visit, bank=bank, port=port, matched=matched, openings=brackets,
                            reads={prime: [clear["sequence"], seen["sequence"]]
                                   for prime, (clear, seen) in edges.items()}, deltas=deltas))
    return summary


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["thresholds"] = summarize(p)
        if args.summary:
            del p["rows"]
        print(json.dumps(p))
        if args.check and (p["flags"] or p["complete"] != p["expected"] or
                           (p["mailbox"] and p["mailbox"]["result"][0] not in (1, 8))):
            raise ValueError(f"PTB1 flags {p['flags']:#x}, completed {p['complete']}/{p['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
