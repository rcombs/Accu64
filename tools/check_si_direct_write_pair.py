#!/usr/bin/env python3
"""Decode DWP1 direct PIF word admission and completion brackets."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s27I")
ROWS = {1: Struct(">58I"), 2: Struct(">59I"), 3: Struct(">59I")}
ARMS = ("store-store", "sham-store", "store-load", "first-only")
GAPS = (960, 1008, 1056, 1104, 1152, 1200, 1392, 1536, 1632, 1728, 1920, 4080)
CUTS = {1: tuple((gap, 96) for gap in GAPS),
        2: tuple((gap, 96) for gap in sorted((*GAPS, 1680))) + ((960, 64),),
        3: tuple((960, 960 - opening) for opening in range(864, 897))
        + tuple((gap, 96) for gap in (1200, 1392, 1536, 1632, 1680))}
FIXED_MI_LEAD = 36
FIXED_MI = 16
MASK = 0xffffffff

FIELDS = (
    "failed", "flags", "ri_before", "ri_after", "status_before", "mi_before",
    "final_status", "final_mi", "word1", "word2", "bad_words", "ack_status", "ack_mi",
    "edge_lo", "edge_hi", "bank", "ref0", "ref1", "ref2", "marker",
    "first0", "first1", "first2", "after_first",
    "first_status_lo", "first_status_hi", "first_status",
    "pre_status_lo", "pre_status_hi", "pre_status", "pre_mi_lo", "pre_mi_hi", "pre_mi",
    "ack_lo", "ack_hi", "post_ack_mi", "second0", "second1", "second2", "after_second",
    "value", "issued", "poll_first_lo", "poll_first_hi", "poll_first_status", "poll_second",
    "busy_lo", "idle_hi", "mi_lo", "mi_hi", "tail_status", "tail_mi", "polls",
    "gap", "arm", "stagger", "tag1", "tag2",
)


def age(end, start):
    return (end - start) & MASK


def bracket(r, lo, hi):
    return [age(r[k], r["first0"]) if r[k] else None for k in (lo, hi)]


def decode(packet):
    box = None
    if packet.startswith(b"ASMB"):
        box, packet = decode_mailbox(packet)
    (magic, version, parameter, origin, count, failed, start_status, elapsed,
     first_pc, second_pc, pre_status_pc, poll_status_pc, *saved) = HEADER.unpack_from(packet)
    layout = ROWS.get(version)
    parameters = range(4, 8) if version == 3 else (2, 3)
    if (magic != b"DWP1" or layout is None or parameter not in parameters
            or count > 1 + 3 * len(CUTS[version]) or len(packet) != HEADER.size + layout.size * count
            or box and (box["id"], box["parameter"], box["status"]) != (4059, parameter, 0)):
        raise ValueError("Invalid DWP1 packet")
    rows = []
    fields = FIELDS + ("lead",) if version >= 2 else FIELDS
    for words in layout.iter_unpack(packet[HEADER.size:]):
        r = dict(zip(fields, words, strict=True))
        r.setdefault("lead", 96)
        r.update(kind=ARMS[r["arm"]])
        r["reference_phase"] = (2 * (age(r["ref0"], origin) % 3) + age(r["ref1"], r["ref0"]) - 1) % 6
        r["offer_phase"] = (2 * (age(r["first0"], origin) % 3) + age(r["first1"], r["first0"]) - 1) % 6
        r["realized_gap"] = age(r["second0"], r["first0"]) if r["issued"] else None
        r["first_bank_age"] = [age(r["first0"], edge) for edge in (r["edge_hi"], r["edge_lo"])]
        r["pre_status_age"] = bracket(r, "pre_status_lo", "pre_status_hi")
        r["pre_mi_age"] = bracket(r, "pre_mi_lo", "pre_mi_hi")
        r["ack_age"] = bracket(r, "ack_lo", "ack_hi")
        r["idle_age"] = bracket(r, "busy_lo", "idle_hi")
        r["mi_age"] = bracket(r, "mi_lo", "mi_hi")
        r["idle_after_second"] = (
            [x - r["realized_gap"] if x is not None else None for x in r["idle_age"]]
            if r["issued"] and r["arm"] < 2 else [None, None]
        )
        r["poll_open_delta"] = age(r["poll_second"], r["poll_first_lo"]) if r["poll_second"] else None
        r["reply_close"] = age(r["after_second"], r["first0"]) if r["issued"] and r["arm"] == 2 else None
        rows.append(r)
    return dict(version=version, parameter=parameter, origin=origin, count=count, failed=failed,
                start_status=start_status, elapsed=elapsed, saved=saved, result=box["result"] if box else None,
                pcs=dict(first=first_pc, second=second_pc, pre_status=pre_status_pc, poll_status=poll_status_pc),
                rows=rows)


def check(packet):
    cuts = CUTS[packet["version"]]
    if packet["failed"] or packet["count"] != 1 + 3 * len(cuts):
        raise ValueError(f"DWP1 guard flags {packet['failed']:#x}, {packet['count']} rows")
    observed = {}
    for r in packet["rows"]:
        arm = r["arm"]
        key = (r["kind"], r["gap"], r["lead"])
        first = arm != 1
        second_store = r["issued"] and arm in (0, 1)
        admit = arm != 3 and not r["pre_status"] & 3 and bool(r["pre_mi"] & 2) == first
        if (key in observed or r["failed"] or r["bad_words"] or r["marker"] != packet["saved"][3]
                or r["stagger"] != packet["parameter"] & 1
                or r["word1"] != (r["tag1"] if first else packet["saved"][1])
                or r["word2"] != (r["tag2"] if second_store else packet["saved"][2])
                or r["issued"] != admit or r["issued"] and r["realized_gap"] != r["gap"]
                or r["ack_mi"] & 2 or r["ack_status"] & 0x1003):
            raise ValueError(f"DWP1 data or admission guard in {key}")
        if packet["version"] == 3:
            fixed_mi = r["gap"] == 960
            if (bool(r["flags"] & FIXED_MI) != fixed_mi or
                    r["pre_status_age"][0] != r["gap"] - r["lead"] or
                    fixed_mi and r["pre_mi_age"][0] != r["gap"] - FIXED_MI_LEAD or
                    r["issued"] and not r["pre_mi_age"][1] < r["ack_age"][0] <= r["ack_age"][1]):
                raise ValueError(f"DWP1 aperture or ACK guard in {key}")
        observed[key] = r
    expected = {(kind, gap, lead) for gap, lead in cuts for kind in ARMS[:3]} | {("first-only", 864, 96)}
    if observed.keys() != expected:
        raise ValueError("DWP1 missing matrix arms")
    verdict = packet["result"]
    if packet["version"] >= 2:
        for gap in (1200, 1392):
            pair = observed["store-store", gap, 96]
            sham = observed["sham-store", gap, 96]
            if (not pair["issued"] or not sham["issued"] or
                    any(pair[k] != sham[k] for k in ("reference_phase", "offer_phase"))):
                raise ValueError(f"DWP1 matched opening missing at {gap}")
            lower, upper = pair["idle_age"][0], sham["idle_age"][1]
            if lower is None or upper is None or lower <= upper:
                raise ValueError(f"DWP1 paired terminal did not follow matched sham clear at {gap}")
        passing = verdict and verdict[0] == 8 and verdict[2] <= verdict[1] <= verdict[3]
    else:
        passing = verdict == [1, 0, 0, 0]
    if not passing:
        raise ValueError(f"DWP1 ROM verdict {verdict}")


def interval(pair):
    return "–".join("?" if x is None else str(x) for x in pair)


def show(packet):
    print(f"## Selector {packet['parameter']}, ROM result {packet['result']}")
    print()
    print("| Arm | Requested gap | Lead | Actual offer gap | Phase | Status bracket / raw | MI bracket / raw | ACK |"
          " Idle from SW1 | Idle from SW2 | MI.SI from SW1 | LW close | Poll 1→2 | Errors |")
    print("| --- | ---: | ---: | ---: | ---: | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")
    for r in packet["rows"]:
        gap = r["realized_gap"] if r["issued"] else "held" if r["arm"] != 3 else "—"
        reply = r["reply_close"] if r["reply_close"] is not None else "—"
        print(f"| {r['kind']} | {r['gap']} | {r['lead']} | {gap} | {r['offer_phase']} |"
              f" {interval(r['pre_status_age'])} / {r['pre_status']:#x} |"
              f" {interval(r['pre_mi_age'])} / {r['pre_mi']:#x} | {interval(r['ack_age'])} |"
              f" {interval(r['idle_age'])} |"
              f" {interval(r['idle_after_second'])} |"
              f" {interval(r['mi_age'])} | {reply} | {r['poll_open_delta']} | {r['failed']:#x} |")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--table", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.table:
        show(packet)
    else:
        print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
