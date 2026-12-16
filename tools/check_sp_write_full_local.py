#!/usr/bin/env python3
"""Decode SWF1 individual RSP-local BUSY and FULL observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from scope_mailbox import decode as decode_mailbox

HEADER = """
magic version count complete flags stride per_visit first_rdram second_rdram first_local
second_local second_bytes sample_local scan scan_hash dpc line release_age rsp_start
first_offer early_offer late_offer save_pc break_pc cpu cpu_release cpu_irq vi_control
vi_origin vi_h vi_v vi_width vi_x vi_y
""".split()
ROW = """
visit arm width gap active reg slot errors value dpc_current dpc_status
previous beam edge_lo edge_hi release_lo release_hi irq_last_lo irq_last_hi irq_lo irq_hi cause
ri_before ri_after status pc mem dram rd wr pending ack ram_first_hash ram_second_hash
local_first_hash local_second_hash
""".split()
HEAD = Struct(f">{len(HEADER)}I")
ENTRY = Struct(f">{len(ROW)}I")
REGS = ("full", "busy", "sham")


def cases(broad=False):
    if broad:
        full = {gap: tuple(gap + i for i in (*range(1, 29), 36, 48, 64)) for gap in (8, 16)}
        pair = {gap: (*range(gap + 1, 57), 64, 80, 95) for gap in (8, 16)}
        first = {
            8: (*range(2, 6), *range(9, 41), 48, 64, 95),
            16: (2, 5, 8, 12, 13, 17, 20, 24, 28, 32, 36, 40, 48, 64, 95),
        }
        inert = (1, 4, 8, 16, 28, 64)
    else:
        full = {
            8: (9, 10, 11, 12, 13, 14, 15, 16, 23, 32, 56, 95),
            16: (17, 18, 19, 20, 21, 22, 26, 36, 56, 95),
        }
        pair = {
            8: (9, 13, 17, 23, 27, 29, 30, 31, 32, 33, 39, 40, 41, 42, 43, 44, 45, 48, 56, 72, 95),
            16: (17, 21, 25, 30, 32, 33, 34, 35, 36, 37, 38, 39, 40, 44, 56, 72, 95),
        }
        first = {
            8: (2, 5, 9, 13, 17, 19, *range(20, 32), 36, 56, 95),
            16: (2, 5, 8, 12, 13, 17, 19, *range(20, 32), 36, 56, 95),
        }
        inert = (1, 5, 12, 48)
    for width in (128, 136, 152, 176):
        for gap in (8, 16):
            for slot in full[gap]:
                yield width, gap, 1, 0, slot
            for slot in pair[gap]:
                yield width, gap, 1, 1, slot
            for slot in first[gap]:
                yield width, gap, 0, 1, slot
            for offset in inert:
                yield width, gap, 0, 0, gap + offset
            for active in (0, 1):
                yield width, gap, active, 2, gap + 1


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 52, 0, "SWF1"):
            raise ValueError("expected the #1510 SWF1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWF1 header")
    data = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    planned = list(cases(broad=data["per_visit"] == 904))
    n = len(planned)
    if (data["magic"], data["version"], data["count"], data["per_visit"], data["stride"]) != (
        0x53574631, 1, 2 * n, n, ENTRY.size
    ):
        raise ValueError("wrong SWF1 format")
    if data["complete"] > data["count"] or len(raw) != HEAD.size + data["complete"] * ENTRY.size:
        raise ValueError("wrong SWF1 payload length")

    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        r = dict(zip(ROW, values, strict=True))
        visit, index = divmod(i, n)
        arm = n - index - 1 if visit else index
        actual = tuple(r[k] for k in ("width", "gap", "active", "reg", "slot"))
        if r["visit"] != visit or r["arm"] != arm or actual != planned[arm]:
            raise ValueError(f"wrong reciprocal order at row {i + 1}")
        r["register"] = REGS[r["reg"]]
        r["sample_pc"] = data["first_offer"] + 4 * r["slot"]
        if r["release_hi"]:
            r["release"] = interval(r["release_lo"], r["release_hi"], r["edge_lo"], r["edge_hi"])
        if r["irq_hi"]:
            r["irq_from_release"] = interval(r["irq_last_lo"], r["irq_hi"], r["release_lo"], r["release_hi"])
        rows.append(r)
    cohorts = reduce_rows(rows)
    return dict(data, rows=rows, sha256=sha256(raw).hexdigest(), cohorts=cohorts,
                drop_comparisons=compare_drops(cohorts))


def reduce_rows(rows):
    register_rows = {}
    shams = {}
    for row in rows:
        if row["errors"] or "irq_from_release" not in row:
            continue
        key = (row["visit"], row["width"], row["gap"], row["active"])
        if row["register"] == "sham":
            shams[key] = row
        else:
            register_rows.setdefault((*key, row["register"]), []).append(row)
    cohorts = []
    for (visit, width, gap, active, reg), samples in sorted(register_rows.items()):
        samples.sort(key=lambda row: row["slot"])
        transitions = []
        for a, b in zip(samples, samples[1:]):
            if a["value"] != b["value"]:
                transitions.append(dict(
                    previous=a["value"], value=b["value"], slots=[a["slot"] + 1, b["slot"]],
                    support=[a["slot"], b["slot"]], release=shared(a["release"], b["release"]),
                    opening_ri=[a["ri_before"], b["ri_before"]],
                ))
        highs = [r["slot"] for r in samples if r["value"]]
        first_zero = next((r["slot"] for r in samples if not r["value"]), None)
        falls = [t for t in transitions if t["value"] == 0]
        final_fall = falls[-1] if falls and samples[-1]["value"] == 0 else None
        sham = shams.get((visit, width, gap, active))
        sham_pairs = [delta(r["irq_from_release"], sham["irq_from_release"]) for r in samples
                      if sham is not None and shared(r["release"], sham["release"])]
        cohorts.append(dict(
            visit=visit, width=width, gap=gap, active=active, register=reg,
            first_sample=[samples[0]["slot"], samples[0]["value"]],
            last_sample=[samples[-1]["slot"], samples[-1]["value"]],
            first_zero_slot=first_zero, high_slots=highs, transitions=transitions,
            final_fall=final_fall, sham_irq=sham["irq_from_release"] if sham else None,
            observer_minus_sham_irq=[min(p[0] for p in sham_pairs), max(p[1] for p in sham_pairs)]
            if sham_pairs else None,
        ))
    return cohorts


def compare_drops(cohorts):
    labels = {(c["visit"], c["width"], c["gap"], c["active"], c["register"]): c for c in cohorts}
    comparisons = []
    for key, c in labels.items():
        if key[3:] != (1, "full"):
            continue
        results = {
            "pair_full": c["final_fall"],
            "first_only_busy": labels.get((*key[:3], 0, "busy"), {}).get("final_fall"),
            "pair_busy": labels.get((*key[:3], 1, "busy"), {}).get("final_fall"),
        }
        record = dict(visit=key[0], width=key[1], gap=key[2])
        record.update({name: value["slots"] if value else None for name, value in results.items()})
        for name in ("first_only_busy", "pair_busy"):
            a, b = results["pair_full"], results[name]
            match = shared(a["release"], b["release"]) if a and b and a["release"] and b["release"] else None
            record[f"full_minus_{name}"] = delta(a["slots"], b["slots"]) if match else None
            record[f"{name}_shared_release"] = match
        comparisons.append(record)
    return comparisons


def check(data):
    if data["flags"] or data["complete"] != data["count"] or any(r["errors"] for r in data["rows"]):
        bad = [(r["visit"], r["arm"], r["errors"]) for r in data["rows"] if r["errors"]]
        raise ValueError(f"SWF1 {data['complete']}/{data['count']} with flags {data['flags']:#x}, errors {bad[:12]}")
    if (data["first_rdram"], data["second_rdram"], data["first_local"], data["second_local"],
        data["second_bytes"], data["line"], data["vi_h"], data["dpc"]) != (
            0x470000, 0x470200, 0x200, 0x400, 88, 192, 0, 0x500000):
        raise ValueError("SWF1 placement or beam differs")
    if data["early_offer"] - data["first_offer"] != 32 or data["late_offer"] - data["first_offer"] != 64:
        raise ValueError("SWF1 offer gap differs")
    hashes = {}
    for row in data["rows"]:
        key = row["width"], row["active"]
        payload = tuple(row[k] for k in ("ram_first_hash", "ram_second_hash", "local_first_hash", "local_second_hash"))
        if (row["status"] & 15 != 3 or row["pc"] != data["break_pc"] + 4 or
            row["dpc_current"] != data["dpc"] or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            row["beam"] & 0x3fe != data["line"] or row["value"] not in (
                (0x6ce2,) if row["register"] == "sham" else (0, 1)) or hashes.setdefault(key, payload) != payload):
            raise ValueError(f"SWF1 guard mismatch at visit {row['visit']} arm {row['arm']}")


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
