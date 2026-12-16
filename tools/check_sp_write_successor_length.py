#!/usr/bin/env python3
"""Decode the SWS1 outgoing SP DMA successor-length BUSY sweep."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_write_full_local import ENTRY, HEAD, HEADER, ROW
from scope_mailbox import decode as decode_mailbox


LENGTHS = (0, 64, 80, 88, 96, 112, 128)
SHAPES = tuple(
    (first, second)
    for first, choices in ((136, LENGTHS), (176, LENGTHS), (128, (0, 80, 88, 128)))
    for second in choices
)
TAPS = (9, *range(21, 55), 72)


def reduce_rows(rows):
    groups = defaultdict(list)
    for row in rows:
        if not row["errors"] and "release" in row:
            groups[row["visit"], row["width"], row["successor_bytes"]].append(row)
    cohorts = {}
    for (visit, first, second), group in groups.items():
        taps = sorted(group, key=lambda row: row["slot"])
        first_low = next((row for row in taps if row["value"] == 0), None)
        last_high = next((row for row in reversed(taps) if row["value"] == 1), None)
        fall = [last_high["slot"] + 1 if last_high else None, first_low["slot"] if first_low else None]
        support = [row for row in (last_high, first_low) if row]
        cohorts[visit, first, second] = dict(
            visit=visit, first=first, second=second, total=first + second, fall=fall,
            release=shared(*(row["release"] for row in support)) if support else None,
            support_arms=[row["arm"] for row in support],
            transitions=[[a["slot"], b["slot"], a["value"], b["value"]]
                         for a, b in zip(taps, taps[1:]) if a["value"] != b["value"]],
        )
    comparisons = []
    for visit, first, second in sorted(cohorts):
        if not second:
            continue
        for baseline in (0, 80) if second == 88 else (0,):
            a = cohorts[visit, first, second]
            b = cohorts.get((visit, first, baseline))
            if b is None:
                continue
            opening = shared(a["release"], b["release"]) if a["release"] and b["release"] else None
            bounded = all(None not in c["fall"] and c["fall"][0] <= c["fall"][1] for c in (a, b))
            comparisons.append(dict(visit=visit, first=first, second=second, baseline=baseline,
                                    paired_release=opening, signed_slots=delta(a["fall"], b["fall"]) if bounded else None))
    return list(cohorts.values()), comparisons


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 77, 0, "SWS1"):
            raise ValueError("expected the #1510 SWS1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWS1 header")
    data = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    per_visit = len(SHAPES) * len(TAPS)
    if (data["magic"], data["version"], data["count"], data["per_visit"], data["stride"]) != (
            0x53575331, 1, 2 * per_visit, per_visit, ENTRY.size
    ):
        raise ValueError("wrong SWS1 format")
    if data["complete"] > data["count"] or len(raw) != HEAD.size + data["complete"] * ENTRY.size:
        raise ValueError("wrong SWS1 payload length")

    rows = []
    for index, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW, values, strict=True))
        visit, arm = divmod(index, per_visit)
        if visit:
            arm = per_visit - 1 - arm
        shape, tap = divmod(arm, len(TAPS))
        first, second = SHAPES[shape]
        if tuple(row[key] for key in ("visit", "arm", "width", "active", "gap", "reg", "slot")) != (
                visit, arm, first, second, 8, 1, TAPS[tap]
        ):
            raise ValueError(f"wrong SWS1 reciprocal order at row {index + 1}")
        row["successor_bytes"] = row.pop("active")
        row["tap_pc"] = data["first_offer"] + 4 * row["slot"]
        if row["release_hi"]:
            row["release"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
        if row["irq_hi"]:
            row["irq_from_release"] = interval(row["irq_last_lo"], row["irq_hi"], row["release_lo"], row["release_hi"])
        rows.append(row)
    cohorts, comparisons = reduce_rows(rows)
    return dict(data, scope="SWS1", rows=rows, sha256=sha256(raw).hexdigest(), cohorts=cohorts,
                comparisons=comparisons, mailbox_result=info["result"] if info else None)


def check(data):
    bad = [(r["visit"], r["arm"], r["errors"]) for r in data["rows"] if r["errors"]]
    if data["flags"] or data["complete"] != data["count"] or bad:
        raise ValueError(f"SWS1 {data['complete']}/{data['count']} with flags {data['flags']:#x}: {bad[:12]}")
    if (data["first_rdram"], data["second_rdram"], data["first_local"], data["second_local"],
        data["second_bytes"], data["vi_h"], data["line"], data["dpc"], data["first_offer"],
        data["early_offer"], data["save_pc"], data["break_pc"]) != (
            0x470000, 0x470200, 0x200, 0x400, 0, 0, 192, 0x500000, 0x5f0, 0x610, 0x780, 0x784
    ):
        raise ValueError("SWS1 placement or beam differs")
    first_hashes, second_hashes = {}, {}
    for row in data["rows"]:
        first, second = row["width"], row["successor_bytes"]
        mem = (data["second_local"] + second,) if second else (data["first_local"] + first, data["second_local"])
        dram = (data["second_rdram"] + second,) if second else (data["first_rdram"] + first, data["second_rdram"])
        first_payload = (row["ram_first_hash"], row["local_first_hash"])
        second_payload = (row["ram_second_hash"], row["local_second_hash"])
        if (row["status"] & 0x18f != 0x183 or row["pc"] != data["break_pc"] + 4 or
            row["mem"] not in mem or row["dram"] not in dram or (row["rd"], row["wr"]) != (0xff8, 0xff8) or
            row["dpc_current"] != data["dpc"] or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            row["previous"] & 0x3fe != data["line"] - 2 or row["beam"] & 0x3fe != data["line"] or
            not row["cause"] & 0x400 or not row["ri_before"] & row["ri_after"] & 0x20000 or row["value"] not in (0, 1) or
            first_hashes.setdefault(first, first_payload) != first_payload or
            second_hashes.setdefault(second, second_payload) != second_payload
        ):
            raise ValueError(f"SWS1 guard mismatch in visit {row['visit']} arm {row['arm']}")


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
