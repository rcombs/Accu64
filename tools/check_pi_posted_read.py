#!/usr/bin/env python3
"""Decode MAR1 CPU store/return apertures and matched posted-read contrasts."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">20I")
ROW = Struct(">33I")
TARGETS = ("MI_VERSION", "MI_INTR", "MI_MASK", "PI_STATUS", "register sham")
SHAPES = ((0, 0, False), *((n, g, False) for n in (1, 4, 5) for g in (0, 1, 3, 12)),
          (0, 0, True), (5, 0, True))
HEADER_FIELDS = ("magic version stride profile count complete flags elapsed entry origin_pc read_pc late_pc "
                 "ram same_page other_page other_region vi_control vi_h_start mi_version mi_mask").split()
ROW_FIELDS = ("pass target page shape flags ri_after mi_before mi_after pi_after "
              "phase address unused primer ri_lo ri_hi ri_value prime_lo prime_hi prime_word "
              "origin_a origin_b origin store_lo store_hi early_previous early_open early_close early_next "
              "late_previous late_open late_close late_next value").split()


def delta(end, start):
    return (end - start + 0x80000000) % 0x100000000 - 0x80000000


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 2460 or mailbox["raw_magic"] != "MAR1":
            raise ValueError("Expected case #2460 with a MAR1 payload")
    if len(data) < HEADER.size:
        raise ValueError("Truncated MAR1 header")
    p = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (0x4d415231, 1, ROW.size):
        raise ValueError("Unsupported MAR1 layout")
    if p["complete"] > p["count"] or len(data) != HEADER.size + p["complete"] * ROW.size:
        raise ValueError("Incorrect MAR1 record count")
    p["rows"] = [dict(zip(ROW_FIELDS, row, strict=True)) for row in ROW.iter_unpack(data[HEADER.size:])]
    for row in p["rows"]:
        if not 0 <= row["shape"] < len(SHAPES) or not 0 <= row["target"] < len(TARGETS):
            raise ValueError("Unknown MAR1 treatment")
    p["mailbox"] = mailbox
    return p


def metrics(row):
    stores, gap, late = SHAPES[row["shape"]]
    cut = "late" if late else "early"
    start, finish = row[cut + "_open"], row[cut + "_close"]
    start_half = 1 - delta(start, row[cut + "_previous"])
    finish_half = delta(row[cut + "_next"], finish)
    origin_half = delta(row["origin_b"], row["origin_a"]) - 1
    opening = 2 * delta(start, row["origin"]) + start_half - origin_half
    response = 2 * delta(finish, start) + finish_half - start_half
    return dict(stores=stores, gap=gap, late=late, phase=(2 * (start % 3) + start_half + 1) % 6,
                release=[delta(row["origin"], row["ri_hi"]), delta(row["origin"], row["ri_lo"])],
                prime_age=delta(row["store_lo"], row["prime_hi"]),
                issue_span=delta(row["store_hi"], row["store_lo"]),
                opening=opening, response=response, total=opening + response)


def shares_release(a, b):
    return max(a["release"][0], b["release"][0]) <= min(a["release"][1], b["release"][1])


def compare(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        if not row["flags"]:
            sample = metrics(row)
            key = tuple(row[k] for k in ("target", "page", "pass"))
            groups[key].append((row, sample))
    for (target, page, visit), rows in sorted(groups.items()):
        for row, sample in rows:
            if not sample["stores"]:
                continue
            controls = [(r, c) for r, c in rows if not c["stores"] and sample["late"] == c["late"]]
            same_gate = next((c for r, c in controls if r["phase"] == row["phase"] and
                              shares_release(sample, c)), None)
            same_read_phase = next((c for _, c in controls if c["phase"] == sample["phase"] and
                                    shares_release(sample, c)), None)
            paired = dict(visit=visit, target=TARGETS[target], page=page, origin_phase=row["phase"],
                          shape=row["shape"], **sample)
            if same_gate:
                paired.update({k + "_delta": sample[k] - same_gate[k]
                               for k in ("issue_span", "opening", "response", "total")})
            if same_read_phase:
                paired["phase_matched_response_delta"] = sample["response"] - same_read_phase["response"]
            yield paired


def crossovers(packet):
    rows = {(r["pass"], r["phase"], r["target"], r["page"], r["shape"]): metrics(r)
            for r in packet["rows"] if not r["flags"]}
    for (visit, phase, target, page, shape), sample in rows.items():
        controls = (
            ("same page", (visit, phase, target, 0, shape)) if page else None,
            ("MI_VERSION", (visit, phase, 0, page, shape)) if target else None,
        )
        for control in controls:
            if control is None:
                continue
            label, key = control
            reference = rows.get(key)
            if reference and shares_release(sample, reference):
                yield dict(
                    comparison=label, visit=visit, phase=phase, target=TARGETS[target], page=page,
                    shape=shape, read_phase=sample["phase"], reference_read_phase=reference["phase"],
                    **{k + "_delta": sample[k] - reference[k] for k in
                       ("issue_span", "opening", "response", "total")},
                )


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="Require every row and a passing verdict when given a mailbox")
    parser.add_argument("--json", action="store_true", help="Print raw rows and matched contrasts")
    args = parser.parse_args()
    clean = True
    for path in args.packet:
        p = decode(path.read_bytes())
        if p["mailbox"]:
            kind, value, lo, hi = p["mailbox"]["result"]
            clean &= kind in (1, 8) and lo <= value <= hi
        clean &= bool(p["complete"]) and p["complete"] == p["count"] and not p["flags"]
        if args.json:
            print(json.dumps(dict(path=str(path), **p, contrasts=list(compare(p)), crossovers=list(crossovers(p)))))
            continue
        print(f"{path}: {p['complete']}/{p['count']} flags={p['flags']:#x} {p['elapsed'] / 46875:.3f} ms")
        for i, row in enumerate(p["rows"]):
            if row["flags"]:
                print(f"  {i} {TARGETS[row['target']]} page={row['page']} shape={row['shape']} "
                      f"flags={row['flags']:#x} phase={row['phase']} origin={row['origin_a'], row['origin_b'], row['origin']} "
                      f"read={row['value']:#x} PI={row['pi_after']:#x} MI={row['mi_before']:#x}/{row['mi_after']:#x}")
    return int(args.check and not clean)


if __name__ == "__main__":
    raise SystemExit(main())
