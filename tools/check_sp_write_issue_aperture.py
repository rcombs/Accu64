#!/usr/bin/env python3
"""Decode SWP1 address-port issue positions, local BUSY and independent BREAK."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_write_full_local import ENTRY, HEAD, HEADER, ROW
from scope_mailbox import decode as decode_mailbox

PLANS = tuple(("pair", start) for start in (6, *range(10, 20))) + (
    ("neither", 6), ("mem", 13), ("mem", 14), ("mem", 15),
)


def cases():
    for width in (136, 176):
        for plan, (_, start) in enumerate(PLANS):
            for slot in (start - 1 if start >= 15 else 16, 32 if start == 19 else 20, *range(21, 32), 36):
                yield width, plan, 1, slot, 0
            for pad in range(8):
                yield width, plan, 2, 36, pad


def paired_irq(a, b):
    return dict(
        arms=[a["arm"], b["arm"]], release=shared(a["release"], b["release"]),
        equal_ri=a["ri_before"] == b["ri_before"],
        irq_delta=delta(a["irq_from_release"], b["irq_from_release"]),
        first_positive_delta=a["first_positive_from_open"] - b["first_positive_from_open"],
    )


def reduce_rows(rows):
    taps, shams = defaultdict(list), defaultdict(dict)
    for row in rows:
        if row["errors"] or "irq_from_release" not in row:
            continue
        key = row["visit"], row["width"], row["plan"]
        if row["reg"] == 1:
            taps[key].append(row)
        else:
            shams[key][row["break_pad"]] = row
    cohorts = {}
    for key, readings in sorted(taps.items()):
        visit, width, plan = key
        writes, start = PLANS[plan]
        readings.sort(key=lambda r: r["slot"])
        high = next((r for r in reversed(readings) if r["value"]), None)
        low = next((r for r in readings if not r["value"]), None)
        controls = shams.get(key, {})
        base = controls.get(0)
        cohorts[key] = dict(
            visit=visit, width=width, plan=plan, writes=writes, start=start if writes != "neither" else None,
            samples=[[r["slot"], r["value"]] for r in readings],
            busy=[high["slot"] + 1 if high else None, low["slot"] if low else None],
            supporting_arms=[r["arm"] if r else None for r in (high, low)],
            busy_release=shared(high["release"], low["release"]) if high and low else None,
            busy_equal_ri=high["ri_before"] == low["ri_before"] if high and low else None,
            break_zero=base["irq_from_release"] if base else None,
            padding=[dict(pad=pad, irq=r["irq_from_release"], **paired_irq(r, base))
                     for pad, r in sorted(controls.items()) if pad] if base else [],
        )
    contrasts = []
    for (visit, width, plan), group in cohorts.items():
        writes, start = PLANS[plan]
        if writes == "neither":
            continue
        controls = [("write_minus_neither", PLANS.index(("neither", 6)))]
        if writes == "pair" and start > 6:
            controls.append(("pair_minus_early", PLANS.index(("pair", 6))))
        if writes == "pair" and start > 10:
            controls.append(("pair_minus_previous", PLANS.index(("pair", start - 1))))
        if writes == "mem":
            controls.append(("mem_minus_pair", PLANS.index(("pair", start))))
        for label, ref_plan in controls:
            ref_key = visit, width, ref_plan
            ref = cohorts.get(ref_key)
            if ref is None:
                continue
            a, b = shams[visit, width, plan], shams[ref_key]
            edge, control_edge = group["busy"], ref["busy"]
            bracketed = None not in (*edge, *control_edge) and edge[0] <= edge[1] and control_edge[0] <= control_edge[1]
            contrasts.append(dict(
                contrast=label, visit=visit, width=width, plan=plan, reference=ref_plan,
                busy_delta=delta(edge, control_edge) if bracketed else None,
                busy_release=shared(group["busy_release"], ref["busy_release"])
                if group["busy_release"] and ref["busy_release"] else None,
                break_deltas=[dict(pad=pad, **paired_irq(a[pad], b[pad])) for pad in sorted(a.keys() & b.keys())],
            ))
    return list(cohorts.values()), contrasts


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 76, 0, "SWP1"):
            raise ValueError("expected the #1510 SWP1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWP1 header")
    data = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    plans = tuple(cases())
    n = len(plans)
    if (data["magic"], data["version"], data["count"], data["per_visit"], data["stride"]) != (
            0x53575031, 1, 2 * n, n, ENTRY.size):
        raise ValueError("wrong SWP1 format")
    if data["complete"] > data["count"] or len(raw) != HEAD.size + data["complete"] * ENTRY.size:
        raise ValueError("wrong SWP1 payload length")
    rows = []
    for index, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW, values, strict=True))
        visit, arm = divmod(index, n)
        if visit:
            arm = n - 1 - arm
        width, plan, reg, slot, pad = plans[arm]
        writes, start = PLANS[plan]
        if tuple(row[k] for k in ("visit", "arm", "width", "gap", "active", "reg", "slot")) != (
                visit, arm, width, start + 2, 0, reg, slot):
            raise ValueError(f"wrong SWP1 reciprocal order at row {index + 1}")
        row.pop("gap")
        row.update(plan=plan, writes=writes, break_pad=pad,
                   mem_slot=start if writes != "neither" else None,
                   dram_slot=start + 1 if writes == "pair" else None,
                   tap_pc=data["first_offer"] + 4 * slot)
        if row["release_hi"]:
            row["release"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
        if row["irq_hi"]:
            row["irq_from_release"] = interval(row["irq_last_lo"], row["irq_hi"], row["release_lo"], row["release_hi"])
            row["first_positive_from_open"] = interval(row["irq_lo"], row["irq_lo"], row["release_lo"], row["release_lo"])[0]
        rows.append(row)
    cohorts, comparisons = reduce_rows(rows)
    return dict(data, scope="SWP1", rows=rows, sha256=sha256(raw).hexdigest(),
                cohorts=cohorts, comparisons=comparisons, mailbox_result=info["result"] if info else None)


def check(data):
    bad = [(r["visit"], r["arm"], r["errors"]) for r in data["rows"] if r["errors"]]
    if data["flags"] or data["complete"] != data["count"] or bad:
        raise ValueError(f"SWP1 {data['complete']}/{data['count']} with flags {data['flags']:#x}: {bad[:12]}")
    if (data["first_rdram"], data["second_rdram"], data["first_local"], data["second_local"],
        data["second_bytes"], data["vi_h"], data["line"], data["dpc"], data["first_offer"]) != (
            0x470000, 0x470200, 0x200, 0x400, 0, 0, 192, 0x500000, 0x5f0):
        raise ValueError("SWP1 placement or beam differs")
    hashes = {}
    for row in data["rows"]:
        width = row["width"]
        mem, dram = {data["first_local"] + width}, {data["first_rdram"] + width}
        if row["mem_slot"] is not None:
            mem.add(data["second_local"])
        if row["dram_slot"] is not None:
            dram.add(data["second_rdram"])
        payload = tuple(row[k] for k in ("ram_first_hash", "ram_second_hash", "local_first_hash", "local_second_hash"))
        if (row["status"] & 0x18f != 0x183 or row["pc"] != data["break_pc"] + 4 or
            row["mem"] not in mem or row["dram"] not in dram or (row["rd"], row["wr"]) != (0xff8, 0xff8) or
            row["dpc_current"] != data["dpc"] or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            row["beam"] & 0x3fe != data["line"] or not row["cause"] & 0x400 or
            row["value"] not in ((0x6ce2,) if row["reg"] == 2 else (0, 1)) or
            hashes.setdefault(width, payload) != payload):
            raise ValueError(f"SWP1 guard mismatch in visit {row['visit']} arm {row['arm']}")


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
