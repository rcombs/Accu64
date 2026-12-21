#!/usr/bin/env python3
"""Decode #1402 AOC1 CPU brackets and single-read AI_LEN apertures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import interval, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">29I")
ROW = Struct(">40I")
HEAD = ("magic version stride profile expected complete failed elapsed code offer_pc pad_pc "
        "source near remote rate depth guard_errors vi_control vi_h_start vi_v_start vi_h_sync "
        "sp_before dp_before pi_before si_before sp_after dp_after pi_after si_after").split()
FIELDS = ("visit lead gap kind tap_age bytes failed clock_lead clock_bytes probe clock_tap edge_lo edge_hi ri0 ri1 "
          "dac_lo dac_hi dac_status prime_near prime_remote write_lo write_hi load_lo load_hi load_value "
          "len_lo len_hi len_value ri_after done settled_lo settled_hi settled_status settled_len "
          "settled_confirmed settled_beam settled_mi ack_lo ack_hi mi_after").split()
GAPS = (0, 2, 4, 6, 8, 10, 12, 16, 20, 24, 28, 32, 34, 36, 38, 40, 48, 56, 64, 80, 96, 128)
TAP_GAPS = (0, 4, 16, 32, 48, 64, 96)
TAPS = (1, 12, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38, 40, 48, 56, 72, 96, 160)
KINDS = ("same-bank", "other-bank", "zero-same-bank", "zero-other-bank", "ai-alone")


def schedule(profile):
    cpu = [(gap, kind, 0) for gap in GAPS for kind in range(4)]
    cuts = [(0, 4, age) for age in TAPS]
    cuts += [(gap, kind, age) for gap in TAP_GAPS for kind in (0, 1) for age in TAPS]
    cells = [(lead, *arm) for lead in (384, 1024) for arm in cpu + cuts]
    for visit in (0, 1):
        yield from ((visit, *arm) for arm in (reversed(cells) if bool(visit) ^ (profile == 7) else cells))


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1402, 0, "AOC1"):
            raise ValueError("Expected the #1402 AOC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated AOC1 header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True), mailbox=mailbox)
    if ((p["magic"], p["version"], p["stride"]) != (0x414F4331, 1, ROW.size)
            or p["profile"] not in (6, 7) or (mailbox and p["profile"] != mailbox["parameter"])):
        raise ValueError("Unexpected AOC1 layout or profile")
    expected = list(schedule(p["profile"]))
    if (p["expected"] != len(expected) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("Unexpected AOC1 schedule length")

    p["rows"] = rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, words, strict=True), sequence=i)
        if tuple(r[k] for k in ("visit", "lead", "gap", "kind", "tap_age")) != expected[i]:
            raise ValueError(f"Unexpected AOC1 arm {i}")
        r["treatment"] = KINDS[r["kind"]]
        if r["done"]:
            r["write_from_bank"] = interval(r["write_lo"], r["write_hi"], r["edge_lo"], r["edge_hi"])
            r["load_from_write"] = interval(r["load_lo"], r["load_hi"], r["write_lo"], r["write_hi"])
            r["load_open"] = signed(r["load_lo"], r["write_hi"])
            r["load_duration"] = signed(r["load_hi"], r["load_lo"])
            if r["tap_age"]:
                r["len_from_write"] = interval(r["len_lo"], r["len_hi"], r["write_lo"], r["write_hi"])
                r["len_after_load"] = signed(r["len_lo"], r["load_hi"])
        rows.append(r)
    return p


def cpu_contrasts(p):
    groups = defaultdict(dict)
    for r in p["rows"]:
        if not r["tap_age"] and r["done"]:
            groups[r["visit"], r["lead"], r["gap"]][r["kind"]] = r
    for (visit, lead, gap), arms in groups.items():
        if len(arms) != 4:
            continue
        rows = [arms[k] for k in range(4)]
        points = [r["load_duration"] for r in rows]
        lower = max(r["write_from_bank"][0] for r in rows)
        upper = min(r["write_from_bank"][1] for r in rows)
        yield dict(visit=visit, lead=lead, gap=gap, rows=[r["sequence"] for r in rows], durations=points,
                   launch_intersection=[lower, upper] if lower <= upper else None,
                   dma_minus_zero=[points[0] - points[2], points[1] - points[3]])


def len_cuts(p):
    groups = defaultdict(list)
    for r in p["rows"]:
        if "len_from_write" in r:
            groups[r["visit"], r["lead"], r["gap"], r["kind"]].append(r)
    for (visit, lead, gap, kind), rows in groups.items():
        for value in (120, 112):
            prior = max((r for r in rows if r["len_value"] > value),
                        key=lambda r: r["len_from_write"][0], default=None)
            later = min((r for r in rows if r["len_value"] <= value),
                        key=lambda r: r["len_from_write"][1], default=None)
            yield dict(visit=visit, lead=lead, gap=gap, treatment=KINDS[kind], length=value,
                       last_old=prior["sequence"] if prior else None, first_new=later["sequence"] if later else None,
                       lower=prior["len_from_write"][0] if prior else None,
                       upper=later["len_from_write"][1] if later else None)


def check(p):
    if (p["failed"] or p["guard_errors"] or p["complete"] != p["expected"] or
            any(r["failed"] for r in p["rows"])):
        failure = [(r["sequence"], r["failed"]) for r in p["rows"] if r["failed"]]
        raise ValueError(f"AOC1 guest flags {p['failed']:#x}, {p['complete']}/{p['expected']} rows, first failures {failure[:16]}")
    for r in p["rows"]:
        if (not r["done"] or not (r["settled_mi"] & 4) or r["mi_after"] & 4 or
                r["settled_len"] or (r["settled_status"] | r["settled_confirmed"]) & 0xC0000000 or
                (r["clock_lead"], r["clock_bytes"], r["clock_tap"]) != (r["lead"], r["bytes"], r["tap_age"])):
            raise ValueError(f"Incomplete AOC1 hardware witnesses in row {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.capture.read_bytes())
        if args.check:
            check(p)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    p["cpu_contrasts"] = list(cpu_contrasts(p))
    p["len_cuts"] = list(len_cuts(p))
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
