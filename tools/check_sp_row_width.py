#!/usr/bin/env python3
"""Decode RWS1 row-width, CPU-refill and RSP BUSY-phase comparisons."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_sustained_rsp import CLOCK_FIELDS
from check_rdp_triangle_pipeline import delta, interval, shared
from check_rsp_descriptor_contention import ROW_FIELDS
from scope_mailbox import decode as decode_mailbox

FIELDS = """
magic version completed errors count stride source step max_bytes local code live
sp_start sp_issue sp_poll sp_break beam end_age release_age scan scan_hash command
cpu_first cpu_hot cpu_alias cpu_sink issue_to_poll poll_period phases repetitions
profiles singles
""".split()
EXTRA = "arm width direction phase repetitions local_hash".split()
PROFILES = ((0, 320), *((1, n) for n in (32, 64, 72, 80, 128, 136, 200, 216, 232, 256, 320)),
            *((2, n) for n in (32, 80, 272, 544)))
SINGLES = (0, 1, 4, 7, 11, 15)
STIMULUS = ("dry", "read", "write")
HEADER = Struct(f">{len(FIELDS)}I")
ROW = Struct(f">{len(ROW_FIELDS) + len(CLOCK_FIELDS) + len(EXTRA) + 64}I")
PHASES = 3
REPETITIONS = 64
ARMS = len(PROFILES) * (1 + PHASES) + len(SINGLES)


def decode(raw):
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
        if (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 51, 0, "RWS1"):
            raise ValueError("expected the #1510 RWS1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short RWS1 header")
    h = dict(zip(FIELDS, HEADER.unpack_from(raw), strict=True))
    if (h["magic"], h["version"], h["count"], h["stride"], h["phases"], h["repetitions"],
        h["profiles"], h["singles"]) != (0x52575331, 1, 2 * ARMS, ROW.size, PHASES, REPETITIONS,
                                         len(PROFILES), len(SINGLES)):
        raise ValueError("unexpected RWS1 format")
    if h["completed"] > h["count"] or len(raw) != HEADER.size + h["completed"] * ROW.size:
        raise ValueError("invalid RWS1 packet length")
    rows = []
    clock_end = len(ROW_FIELDS) + len(CLOCK_FIELDS)
    extra_end = clock_end + len(EXTRA)
    for index, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, values[:len(ROW_FIELDS)], strict=True))
        s = dict(zip(CLOCK_FIELDS, values[len(ROW_FIELDS):clock_end], strict=True))
        r.update(zip(EXTRA, values[clock_end:extra_end], strict=True))
        r["clock"] = s
        visit, arm = divmod(index, ARMS)
        if visit:
            arm = ARMS - 1 - arm
        group, profile = divmod(arm, len(PROFILES))
        single = group > PHASES
        if single:
            profile = SINGLES[profile]
        direction, width = PROFILES[profile]
        phase = max(0, group - 1) if not single else 0
        repetitions = 1 if single else REPETITIONS
        descriptors = repetitions if direction else 0
        if (r["visit"], r["arm"], r["profile"], r["mode"], r["direction"], r["width"],
            r["phase"], r["repetitions"], r["descriptors"], r["bytes"]) != (
                visit, arm, profile, int(group == 1), direction, width, phase,
                repetitions, descriptors, descriptors * width):
            raise ValueError(f"wrong RWS1 reciprocal order at row {index + 1}")
        r["stimulus"] = f"{STIMULUS[direction]}{width}" if direction else "dry"
        r["cpu"] = "clean" if r["mode"] else "warm"
        r["polls"] = list(values[extra_end:])
        if s["stage"] & 2:
            r["offer"] = interval(s["offer_lo"], s["offer_hi"], s["edge_lo"], s["edge_hi"])
            r["release"] = interval(s["release_lo"], s["release_hi"], s["edge_lo"], s["edge_hi"])
        if s["stage"] == 3:
            r["sp_complete"] = interval(s["sp_last_lo"], s["sp_first_hi"], s["release_lo"], s["release_hi"])
            r["cpu_loads"] = 8 * s["iterations"]
            counts = r["polls"][:repetitions]
            r["poll_histogram"] = dict(sorted(Counter(counts).items()))
            first_slot = h["issue_to_poll"] + phase
            r["first_clear_slots"] = [first_slot + (n - 1) * h["poll_period"] if n else None for n in counts]
        rows.append(r)
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=contrasts(rows))


def contrasts(rows):
    cohorts = {(r["visit"], r["repetitions"], r["phase"], r["mode"], r["profile"]): r for r in rows}
    records = []

    def compare(label, a, b):
        if not b or any(r["errors"] or "sp_complete" not in r for r in (a, b)):
            return
        records.append(dict(
            contrast=label, visit=a["visit"], arms=[a["arm"], b["arm"]], stimulus=a["stimulus"],
            phase=a["phase"], cpu=a["cpu"], repetitions=a["repetitions"],
            release=shared(a["release"], b["release"]), offer=shared(a["offer"], b["offer"]),
            equal_ri_before=a["ri_before"] == b["ri_before"],
            count=delta(a["sp_complete"], b["sp_complete"]),
            loads=a["cpu_loads"] - b["cpu_loads"],
        ))

    for key, a in cohorts.items():
        visit, repetitions, phase, cpu, profile = key
        if a["direction"]:
            compare("minus_local", a, cohorts.get((visit, repetitions, phase, cpu, 0)))
        if cpu:
            compare("clean_minus_warm", a, cohorts.get((visit, repetitions, phase, 0, profile)))
        if phase:
            compare("phase_minus_zero", a, cohorts.get((visit, repetitions, 0, cpu, profile)))
    return records


def check(data):
    if data["errors"] or data["completed"] != data["count"] or any(r["errors"] for r in data["rows"]):
        bad = [(r["arm"], r["visit"], r["errors"]) for r in data["rows"] if r["errors"]]
        raise ValueError(f"RWS1 completed {data['completed']}/{data['count']}, flags {data['errors']:#x}, rows {bad}")
    if (data["source"], data["step"], data["max_bytes"], data["local"], data["beam"],
        data["issue_to_poll"], data["poll_period"]) != (0x460040, 1024, 544, 0x400, 192, 3, 3):
        raise ValueError("RWS1 placement or poll layout differs")
    hashes = {}
    for row in data["rows"]:
        s = row["clock"]
        n = row["repetitions"]
        key = row["profile"], n
        payload = row["output_hash"], row["local_hash"], row["sum"]
        if (row["setup"] != 3 or s["stage"] != 3 or not s["iterations"] or row["groups"] != n or
            row["bad_payload"] or row["pending"] & 0x21 != 1 or row["ack"] & 0x21 or
            row["vi_h"] or row["vi_control"] != 0x13016 or row["vi_origin"] != data["scan"] or
            {row["dpc_start"], row["dpc_end"], row["dpc_current"]} != {data["command"]} or
            not all(row["polls"][:n]) or any(row["polls"][n:]) or
            (not row["direction"] and set(row["polls"][:n]) != {1}) or
            hashes.setdefault(key, payload) != payload):
            raise ValueError(f"RWS1 witness mismatch in visit {row['visit']} arm {row['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        print(json.dumps(report, indent=2))
        check(report)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
