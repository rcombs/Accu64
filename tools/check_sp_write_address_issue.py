#!/usr/bin/env python3
"""Decode SWI1 outgoing SP address issue, local BUSY and independent BREAK."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_write_full_local import ENTRY, HEAD, HEADER, REGS, ROW, check as check_payload
from scope_mailbox import decode as decode_mailbox

FIRST_TAPS = (2, 17, *range(20, 33), 34, 38, 48)
PAIR_TAPS = (17, 32, *range(35, 45), 48)
ADDRESS = ("neither", "mem", "dram", "both")


def cases():
    for width in (136, 176):
        for gap in (8, 16):
            for writes in range(4):
                for slot in FIRST_TAPS:
                    yield width, gap, 0, 1, slot, writes, 0
            for slot in PAIR_TAPS:
                yield width, gap, 1, 1, slot, 3, 0
            for writes in range(5):
                yield width, gap, int(writes == 4), 2, gap + 1, min(writes, 3), 0
            for writes in (0, 3):
                for pad in range(1, 8):
                    yield width, gap, 0, 2, gap + 1, writes, pad


def paired(a, b, timing):
    return dict(arms=[a["arm"], b["arm"]],
                release=shared(a["release"], b["release"]),
                equal_ri=a["ri_before"] == b["ri_before"],
                signed=delta(a[timing], b[timing]))


def reduce_rows(rows):
    busy, breaks = defaultdict(list), defaultdict(dict)
    for row in rows:
        if row["errors"] or "irq_from_release" not in row:
            continue
        key = tuple(row[k] for k in ("visit", "width", "gap", "active", "address_writes"))
        if row["register"] == "busy":
            busy[key].append(row)
        else:
            breaks[key][row["break_pad"]] = row
    cohorts = []
    for (visit, width, gap, active, writes), samples in sorted(busy.items()):
        key = visit, width, gap, active, writes
        samples.sort(key=lambda r: r["slot"])
        transitions = [
            dict(slots=[a["slot"] + 1, b["slot"]], before=a["value"], after=b["value"],
                 support=[a["slot"], b["slot"]], release=shared(a["release"], b["release"]),
                 equal_ri=a["ri_before"] == b["ri_before"])
            for a, b in zip(samples, samples[1:]) if a["value"] != b["value"]
        ]
        controls = breaks.get(key, {})
        sham = controls.get(0)
        pad_pairs = []
        if sham:
            pad_pairs = [dict(pad=pad, **paired(r, sham, "irq_from_release"))
                         for pad, r in sorted(controls.items()) if pad]
        cohorts.append(dict(
            visit=visit, width=width, gap=gap, active=active, address_writes=writes,
            samples=[[r["slot"], r["value"]] for r in samples], transitions=transitions,
            first_fall=next((t for t in transitions if not t["after"]), None),
            break_arm=sham["arm"] if sham else None,
            break_from_release=sham["irq_from_release"] if sham else None, pad_pairs=pad_pairs,
            tap_minus_sham=[dict(slot=r["slot"], **paired(r, sham, "irq_from_release"))
                            for r in samples] if sham else [],
        ))
    return cohorts, compare_breaks(breaks)


def compare_breaks(breaks):
    comparisons = []
    for (visit, width, gap, active, writes), samples in sorted(breaks.items()):
        controls = []
        if writes != "neither" and not active:
            controls.append(("address_minus_neither", (visit, width, gap, 0, "neither")))
        if gap == 16:
            controls.append(("late_minus_early", (visit, width, 8, active, writes)))
        if active:
            controls.append(("active_minus_inert", (visit, width, gap, 0, "both")))
        for name, key in controls:
            ref = breaks.get(key, {})
            for pad in sorted(samples.keys() & ref.keys()):
                comparisons.append(dict(contrast=name, visit=visit, width=width, gap=gap, active=active,
                                        address_writes=writes, pad=pad,
                                        **paired(samples[pad], ref[pad], "irq_from_release")))
    return comparisons


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 73, 0, "SWI1"):
            raise ValueError("expected the #1510 SWI1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWI1 header")
    data = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    plans = tuple(cases())
    n = len(plans)
    if (data["magic"], data["version"], data["count"], data["per_visit"], data["stride"]) != (
            0x53574931, 1, 2 * n, n, ENTRY.size
    ):
        raise ValueError("wrong SWI1 format")
    if data["complete"] > data["count"] or len(raw) != HEAD.size + data["complete"] * ENTRY.size:
        raise ValueError("wrong SWI1 payload length")
    rows = []
    for index, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        r = dict(zip(ROW, values, strict=True))
        visit, arm = divmod(index, n)
        if visit:
            arm = n - 1 - arm
        *expected, writes, pad = plans[arm]
        if (r["visit"], r["arm"]) != (visit, arm) or [r[k] for k in ("width", "gap", "active", "reg", "slot")] != expected:
            raise ValueError(f"wrong SWI1 reciprocal order at row {index + 1}")
        r.update(register=REGS[r["reg"]], address_writes=ADDRESS[writes], break_pad=pad,
                 mem_slot=r["gap"] - 2 if writes & 1 else None,
                 dram_slot=r["gap"] - 1 if writes & 2 else None,
                 successor_slot=r["gap"] if r["active"] else None,
                 sample_pc=data["first_offer"] + 4 * r["slot"])
        if r["release_hi"]:
            r["release"] = interval(r["release_lo"], r["release_hi"], r["edge_lo"], r["edge_hi"])
        if r["irq_hi"]:
            r["irq_from_release"] = interval(r["irq_last_lo"], r["irq_hi"], r["release_lo"], r["release_hi"])
        rows.append(r)
    cohorts, comparisons = reduce_rows(rows)
    return dict(data, scope="SWI1", rows=rows, sha256=sha256(raw).hexdigest(),
                cohorts=cohorts, break_comparisons=comparisons)


def check(data):
    check_payload(data)
    for row in data["rows"]:
        active = row["active"]
        mem = data["second_local"] + data["second_bytes"] if active else data["first_local"] + row["width"]
        dram = data["second_rdram"] + data["second_bytes"] if active else data["first_rdram"] + row["width"]
        if (row["mem"] != mem and (active or row["mem_slot"] is None or row["mem"] != data["second_local"]) or
            row["dram"] != dram and (active or row["dram_slot"] is None or row["dram"] != data["second_rdram"]) or
            (row["rd"], row["wr"]) != (0xff8, 0xff8)):
            raise ValueError(f"SWI1 terminal address or length differs at arm {row['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
