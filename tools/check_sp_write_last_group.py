#!/usr/bin/env python3
"""Decode SWG1 single-write BUSY and matched first-offer phase controls."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_write_full_local import ENTRY, HEAD, HEADER, ROW
from scope_mailbox import decode as decode_mailbox

WIDTHS = tuple(range(120, 201, 8))
SWEEPS = tuple((width, shift)
               for shift in range(3) for width in (WIDTHS[:7] if shift else WIDTHS))


def cases():
    for width, shift in SWEEPS:
        center = 6 + 4 * ((width + 31) // 32)
        for slot in (2, *range(center - 6, center + 9), center + 12):
            yield width, shift, 1, slot
        yield width, shift, 2, 2


def cohorts(rows):
    groups = defaultdict(list)
    for row in rows:
        if not row["errors"] and "irq_from_release" in row:
            groups[row["visit"], row["width"], row["offer_shift"]].append(row)
    reduced = {}
    for (visit, width, shift), group in sorted(groups.items()):
        taps = sorted((r for r in group if r["reg"] == 1), key=lambda r: r["slot"])
        sham = next((r for r in group if r["reg"] == 2), None)
        first_low = next((r for r in taps if not r["value"]), None)
        last_high = next((r for r in reversed(taps) if r["value"]), None)
        fall = [last_high["slot"] + 1 if last_high else None, first_low["slot"] if first_low else None]
        brackets = [r["release"] for r in (last_high, first_low, sham) if r]
        transitions = [[a["slot"], b["slot"], a["value"], b["value"]]
                       for a, b in zip(taps, taps[1:]) if a["value"] != b["value"]]
        reduced[visit, width, shift] = dict(
            visit=visit, width=width, offer_shift=shift,
            samples=[[r["slot"], r["value"]] for r in taps], fall=fall, transitions=transitions,
            support_arms=[r["arm"] if r else None for r in (last_high, first_low, sham)],
            release=shared(*brackets) if brackets else None,
            sham_irq=sham["irq_from_release"] if sham else None,
            sham_ri=sham["ri_before"] if sham else None,
        )
    comparisons = []
    for (visit, width, shift), group in reduced.items():
        base = reduced.get((visit, width, 0))
        if shift and base:
            a, b = group["fall"], base["fall"]
            comparisons.append(dict(
                visit=visit, width=width, shift=shift,
                release=shared(group["release"], base["release"]) if group["release"] and base["release"] else None,
                equal_sham_ri=group["sham_ri"] == base["sham_ri"],
                signed_slots=delta(a, b) if None not in (*a, *b) and a[0] <= a[1] and b[0] <= b[1] else None,
                signed_irq=delta(group["sham_irq"], base["sham_irq"]) if group["sham_irq"] and base["sham_irq"] else None,
            ))
    return list(reduced.values()), comparisons


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 74, 0, "SWG1"):
            raise ValueError("expected the #1510 SWG1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWG1 header")
    data = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    plans = tuple(cases())
    n = len(plans)
    if (data["magic"], data["version"], data["count"], data["per_visit"], data["stride"]) != (
            0x53574731, 1, 2 * n, n, ENTRY.size
    ):
        raise ValueError("wrong SWG1 format")
    if data["complete"] > data["count"] or len(raw) != HEAD.size + data["complete"] * ENTRY.size:
        raise ValueError("wrong SWG1 payload length")
    rows = []
    for index, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        r = dict(zip(ROW, values, strict=True))
        visit, arm = divmod(index, n)
        if visit:
            arm = n - 1 - arm
        if (r["visit"], r["arm"], r["active"]) != (visit, arm, 0) or tuple(
            r[k] for k in ("width", "gap", "reg", "slot")
        ) != plans[arm]:
            raise ValueError(f"wrong SWG1 reciprocal order at row {index + 1}")
        r["offer_shift"] = r.pop("gap")
        r["offer_pc"] = data["first_offer"] + 4 * r["offer_shift"]
        r["tap_pc"] = r["offer_pc"] + 4 * r["slot"]
        if r["release_hi"]:
            r["release"] = interval(r["release_lo"], r["release_hi"], r["edge_lo"], r["edge_hi"])
        if r["irq_hi"]:
            r["irq_from_release"] = interval(r["irq_last_lo"], r["irq_hi"], r["release_lo"], r["release_hi"])
        rows.append(r)
    reductions, comparisons = cohorts(rows)
    return dict(data, scope="SWG1", rows=rows, sha256=sha256(raw).hexdigest(),
                cohorts=reductions, phase_deltas=comparisons, mailbox_result=info["result"] if info else None)


def check(data):
    bad = [(r["visit"], r["arm"], r["errors"]) for r in data["rows"] if r["errors"]]
    if data["flags"] or data["complete"] != data["count"] or bad:
        raise ValueError(f"SWG1 {data['complete']}/{data['count']} with flags {data['flags']:#x}: {bad[:12]}")
    if (data["first_rdram"], data["first_local"], data["second_bytes"], data["vi_h"], data["line"],
        data["dpc"], data["early_offer"] - data["first_offer"], data["late_offer"] - data["first_offer"]) != (
            0x470000, 0x200, 0, 0, 192, 0x500000, 4, 8
    ):
        raise ValueError("SWG1 placement or beam differs")
    hashes = {}
    for row in data["rows"]:
        width = row["width"]
        payload = tuple(row[k] for k in ("ram_first_hash", "ram_second_hash", "local_first_hash", "local_second_hash"))
        if (row["status"] & 15 != 3 or row["pc"] != data["break_pc"] + 4 or
            (row["mem"], row["dram"], row["rd"], row["wr"]) != (0x200 + width, 0x470000 + width, 0xff8, 0xff8) or
            row["dpc_current"] != data["dpc"] or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            row["beam"] & 0x3fe != data["line"] or not row["cause"] & 0x400 or
            row["value"] not in ((0x6ce2,) if row["reg"] == 2 else (0, 1)) or
            hashes.setdefault(width, payload) != payload):
            raise ValueError(f"SWG1 guard mismatch in visit {row['visit']} arm {row['arm']}")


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
