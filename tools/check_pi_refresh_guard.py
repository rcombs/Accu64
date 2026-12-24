#!/usr/bin/env python3
"""Decode PRA1 dependent guard reads, including their RI projections."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_refresh_drain import BANK_COUNT, FIELDS, HEAD, POISON
from check_rdp_triangle_pipeline import signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s29I")
ROW = Struct(">39I2i19I")
EXTRA = ("extra0_lo", "extra0_hi", "extra0_ri", "extra1_lo", "extra1_hi", "extra1_ri",
         "open0", "open1", "close1", "cause_at_tap")
ARMS = ((128, 132), (0, 132), (136, 140), (0, 140))
AGES = (5856, *range(5888, 5949), 5968, 6080)
COMPACT = (5856, 5968, 6080)


def schedule(profile):
    if profile not in (0, 13, 14):
        raise ValueError("unknown PRA1 profile")
    arms = [(bank, age, size, offset) for bank in (0, 1)
            for age in (AGES if profile else COMPACT) for size, offset in ARMS]
    for visit in range(2 if profile else 1):
        reverse = bool(visit) ^ (profile == 14)
        yield from ((visit, *arm) for arm in (reversed(arms) if reverse else arms))


def project(r, edges):
    launch = r["issue_lo"]
    bounds = []
    for edge in edges:
        from_anchor = signed(r[edge + "_hi"], r["anchor_hi"])
        steps = 1 - round(from_anchor / BANK_COUNT)
        shift = steps * BANK_COUNT
        margin = abs(steps) * 4
        bounds.append((signed(r[edge + "_lo"], launch) + shift - margin,
                       signed(r[edge + "_hi"], launch) + shift + margin))
    return max(lo for lo, _ in bounds), min(hi for _, hi in bounds)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"]) not in ((2513, 13), (2513, 14), (2865, 0)) or mailbox["status"]:
            raise ValueError("expected a PRA1 scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PRA1 header")
    p = dict(zip((*HEAD, "origin"), HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (b"PRA1", 1, ROW.size):
        raise ValueError("unexpected PRA1 layout")
    expected = list(schedule(p["profile"]))
    if (p["expected"] != len(expected) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size
            or (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("incorrect PRA1 schedule or size")

    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip((*FIELDS, *EXTRA), words, strict=True))
        visit, bank, age, size, offset = expected[i]
        if tuple(r[key] for key in ("visit", "bank", "tap_age", "bytes")) != (visit, bank, age, size):
            raise ValueError(f"wrong PRA1 arm at row {i}")
        r.update(sequence=i, tap_offset=offset)
        if r["done"]:
            launch_half = signed(r["phase1"], r["phase0"])
            open_half = signed(r["open1"], r["open0"]) - 1
            close_half = signed(r["close1"], r["tap_hi"]) - 1
            r["launch_phase"] = 2 * (((r["issue_lo"] - p["origin"]) & 0xffffffff) % 3) + launch_half
            r["opening_cpu"] = 2 * signed(r["tap_lo"], r["anchor_hi"]) + open_half
            r["return_cpu"] = 2 * signed(r["tap_hi"], r["anchor_hi"]) + close_half
            r["duration_cpu"] = r["return_cpu"] - r["opening_cpu"]
            issue_to_tap = 2 * signed(r["tap_lo"], r["issue_lo"]) + open_half
            r["bank_to_open_cpu"] = [issue_to_tap - 2 * r["edge_hi"] - 1, issue_to_tap - 2 * r["edge_lo"]]
            r["original_edge"] = project(r, ("prior", "anchor", "follow"))
            r["extended_edge"] = project(r, ("prior", "extra0", "extra1", "anchor", "follow"))
        rows.append(r)
    p.update(magic="PRA1", mailbox=mailbox, rows=rows)
    return p


def summarize(p):
    groups = defaultdict(list)
    for r in p["rows"]:
        if r["done"]:
            groups[r["visit"], r["bank"], r["bytes"], r["tap_offset"]].append(r)
    result = []
    for (visit, bank, size, offset), rows in sorted(groups.items()):
        free_max = 36 if size else 44
        fast = [r for r in rows if r["duration_cpu"] <= free_max]
        stalled = [r for r in rows if r["duration_cpu"] >= 50]
        dense_fast = [r for r in fast if r["tap_age"] != AGES[-1]]
        result.append(dict(visit=visit, bank=bank, bytes=size, tap_offset=offset,
                           last_fast=max((r["opening_cpu"] for r in dense_fast), default=None),
                           first_stall=min((r["opening_cpu"] for r in stalled), default=None),
                           fast=len(fast), stalled=len(stalled)))
    return result


def check(p):
    if (p["flags"] or p["complete"] != p["expected"] or
            (p["mailbox"] and p["mailbox"]["result"][0] not in (1, 8))):
        failures = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"PRA1 flags {p['flags']:#x}, {p['complete']}/{p['expected']} complete, rows {failures[:20]}")
    for r in p["rows"]:
        if (not r["done"] or r["launch_phase"] or r["opening_cpu"] != r["tap_age"]
                or tuple(r[k] for k in ("edge_lo", "edge_hi")) != r["extended_edge"]
                or r["tap_address"] != 0xa0000000 + p["destination"] + r["tap_offset"]
                or r["tap_data"] != POISON or r["guards"] or r["mismatches"]):
            raise ValueError(f"invalid PRA1 capture at row {r['sequence']}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if args.check:
            check(p)
        p["onset"] = summarize(p)
        if args.summary:
            del p["rows"]
        print(json.dumps(p))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
