#!/usr/bin/env python3
"""Decode the fine SIE1 instruction refill and SP parcel phase sweep."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_instruction_miss import (
    HEAD, HEADER, MODES, ROW, TRANSFERS, check as check_sim, contrasts as compare_sim, elapsed, timing,
)
from scope_mailbox import decode as decode_mailbox

EXTRA = "prior_address prior_lo prior_hi prior_value".split()
ENTRY = Struct(f">{len(ROW + EXTRA)}I")
SLOTS = tuple(range(88, 137))
TAPS = (88, 96, 104, 112, 120, 128, 136)
PRIOR_SLOTS = (44, 48, 52, 68, 72, 76)
NEAR = 0xa0440100
FAR = 0xa0440900
PLANS = (
    tuple((slot, dma, mode, 0) for slot in SLOTS for dma in range(3) for mode in (0, 1))
    + tuple((slot, dma, mode, 0) for slot in TAPS for dma in (1, 2) for mode in (3, 4))
    + tuple((slot, dma, 1, prior) for slot in PRIOR_SLOTS for dma in range(3) for prior in (NEAR, FAR))
)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (
            1510, 58, 0, "SIE1"):
        raise ValueError("expected the #1510 SIE1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SIE1 header")
    h = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    per_visit = len(PLANS)
    if (h["magic"], h["version"], h["count"], h["stride"], h["per_visit"]) != (
            0x53494531, 1, 2 * per_visit, ENTRY.size, per_visit):
        raise ValueError("unexpected SIE1 format")
    if h["complete"] > h["count"] or len(raw) != HEAD.size + h["complete"] * ENTRY.size:
        raise ValueError("invalid SIE1 packet length")
    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW + EXTRA, values, strict=True))
        visit, arm = divmod(i, per_visit)
        if visit:
            arm = per_visit - 1 - arm
        if (row["visit"], row["arm"], (row["slots"], row["transfer"], row["mode"])) != (
                visit, arm, PLANS[arm][:3]):
            raise ValueError(f"wrong SIE1 reciprocal order at row {i + 1}")
        prior = PLANS[arm][3]
        row["prior_page"] = "same" if prior == NEAR else "other" if prior else None
        row.update(transfer_name=TRANSFERS[row["transfer"]], mode_name=MODES[row["mode"]])
        if row["release_hi"]:
            s = row
            row["release_window"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
            row["opening"] = interval(s["open"], s["open"], s["release_lo"], s["release_hi"])
            row["beam_opening"] = interval(s["open"], s["open"], s["edge_lo"], s["edge_hi"])
            row["arrival"] = interval(s["entered"], s["entered"], s["release_lo"], s["release_hi"])
            row["operand_bracket"] = interval(s["entered_after"], s["close"], s["release_lo"], s["release_hi"])
            timing(row)
        if row["cause"] & 0x400 and row["negative_hi"]:
            row["irq"] = interval(row["negative_lo"], row["positive_hi"], row["release_lo"], row["release_hi"])
        if row["mode"] == 3:
            row["progress"] = row["value"] - h["source"] if row["value"] != row["before_dram"] else None
        if row["prior_address"]:
            row["prior_from_release"] = interval(
                row["prior_lo"], row["prior_hi"], row["release_lo"], row["release_hi"])
            row["prior_count"] = elapsed(row["prior_hi"], row["prior_lo"])
            row["prior_return_to_open"] = elapsed(row["open"], row["prior_hi"])
        rows.append(row)
    regular = [row for row in rows if not row["prior_page"]]
    pairs, quartets = compare_sim(regular)
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=pairs, interactions=quartets,
                adjacent_steps=compare_steps(regular), predecessor_contrasts=compare_predecessors(rows))


def compare_steps(rows):
    demands = {(r["visit"], r["slots"], r["transfer"], r["mode"]): r
               for r in rows if r["mode"] < 2 and "irq" in r and not r["flags"]}
    comparisons = []
    for (visit, slot, dma, mode), r in demands.items():
        previous = demands.get((visit, slot - 1, dma, mode))
        if previous is None:
            continue
        comparisons.append(dict(visit=visit, slots=[slot - 1, slot], transfer=r["transfer_name"],
                                mode=r["mode_name"], **difference(r, previous)))
    return comparisons


def difference(r, ref):
    return dict(arms=[r["arm"], ref["arm"]], entry_count=r["entry_count"] - ref["entry_count"],
                entry_clocks=r["entry_clocks"] - ref["entry_clocks"]
                if r["entry_clocks"] is not None and ref["entry_clocks"] is not None else None,
                busy_polls=r["busy_polls"] - ref["busy_polls"], irq=delta(r["irq"], ref["irq"]),
                release_overlap=shared(r["release_window"], ref["release_window"]),
                opening_overlap=shared(r["opening"], ref["opening"]),
                equal_ri_before=r["ri_before"] == ref["ri_before"],
                halves=[r["open_half"], ref["open_half"]])


def compare_predecessors(rows):
    priors = {(r["visit"], r["slots"], r["transfer"], r["prior_page"]): r
              for r in rows if r["prior_page"] and "irq" in r and not r["flags"]}
    output = []
    for (visit, slot, dma, page), row in priors.items():
        if page != "same":
            continue
        for ref_slot in PRIOR_SLOTS:
            ref = priors.get((visit, ref_slot, dma, "other"))
            if ref is None or (ref_slot != slot and not shared(row["opening"], ref["opening"])):
                continue
            output.append(dict(
                visit=visit, slots=[slot, ref_slot], transfer=row["transfer_name"],
                prior_addresses=[row["prior_address"] & 0x1fffffff, ref["prior_address"] & 0x1fffffff],
                predecessor_count=row["prior_count"] - ref["prior_count"],
                return_ages=[row["prior_return_to_open"], ref["prior_return_to_open"]],
                **difference(row, ref)))
    return output


def check(data):
    check_sim(data)
    for r in data["rows"]:
        prior = PLANS[r["arm"]][3]
        if r["prior_address"] != prior:
            raise ValueError(f"SIE1 predecessor address at visit {r['visit']} arm {r['arm']}")
        if prior:
            after = elapsed(r["open_before"], r["prior_hi"])
            if r["prior_value"] != 0x5de239a8 or not 0 <= r["prior_count"] < 128 or not 0 <= after < 32:
                raise ValueError(f"SIE1 predecessor bracket at visit {r['visit']} arm {r['arm']}")
        elif any(r[field] for field in EXTRA):
            raise ValueError(f"SIE1 unexpected predecessor in visit {r['visit']} arm {r['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
