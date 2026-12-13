#!/usr/bin/env python3
"""Decode DCR1 CPU DPC response and independent RSP CURRENT observations."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

DEVICE = ("vi_control vi_origin vi_width vi_h vi_v vi_hsync beam ri "
          "ai_len ai_status pi si mi_mask").split()
HEADER = struct.Struct(f">4s{12 + 2 * len(DEVICE)}I")
FIELDS = (
    "visit flags group state tap age slot release_early release_open release_close end_open end_close "
    "tap_early tap_open tap_close tap_tail value negative_open negative_close beam ri_before ri_after "
    "sample current status sp_status sp_dram sp_mem sp_pc irq ack"
).split()
ROW = struct.Struct(f">{len(FIELDS)}I")
STATES = ("idle", "fetch", "completed", "sp-only", "sp-and-fetch")
TAPS = ("dry", "current", "start", "end", "status", "mi-intr", "sp-status", "rsp-current", "rsp-dry")


def signed(a, b):
    return ((a - b + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def span(samples):
    return [min(samples), max(samples)]


def controls(rows):
    cohorts = defaultdict(list)
    for row in rows:
        if row["group"] == 0 and "half" in row:
            cohorts[row["visit"], row["state"], row["phase"], row["half"], row["tap"]].append(row["elapsed_cpu"])
    groups = defaultdict(list)
    for (visit, state, phase, half, tap), clocks in cohorts.items():
        key = (state, tap)
        dry = cohorts.get((visit, state, phase, half, 0), [])
        groups[key].append(dict(visit=visit, phase=phase, half=half, clocks=span(clocks),
                                minus_dry=span([a - b for a in clocks for b in dry]) if dry else None))
    return [dict(state=STATES[state], tap=TAPS[tap], cohorts=values)
            for (state, tap), values in sorted(groups.items())]


def cursor_windows(rows):
    groups = defaultdict(list)
    for row in rows:
        if row["group"] and row["tap"] in (1, 7) and "cursor_bytes" in row:
            groups[row["visit"], row["state"], row["tap"], row["cursor_bytes"]].append(row)
    output = []
    for (visit, state, tap, cursor), visits in sorted(groups.items()):
        stamps = [r["from_end_offer"] for r in visits]
        output.append(dict(visit=visit, state=STATES[state], tap=TAPS[tap], cursor_bytes=cursor,
                           observations=len(stamps), open=span([s[0] for s in stamps]),
                           close=span([s[1] for s in stamps])))
    return output


def decode(raw):
    fields = HEADER.unpack_from(raw)
    (magic, version, count, complete, flags, stride, cpu, cpu_lw, cpu_end,
     rsp_probe, source, command, end) = fields[:13]
    if (magic != b"DCR1" or version != 1 or stride != ROW.size or complete > count or
            len(raw) != HEADER.size + count * stride):
        raise ValueError("Invalid DCR1 header or length")

    rows = []
    keys = set()
    phase_origin = None
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if i >= complete:
            break
        row = dict(zip(FIELDS, values))
        key = tuple(row[f] for f in ("visit", "group", "state", "tap", "age", "slot"))
        if key in keys or row["state"] >= len(STATES) or row["tap"] >= len(TAPS) or row["group"] > 2:
            raise ValueError("Invalid or duplicate DCR1 visit")
        keys.add(key)
        row["elapsed_count"] = signed(row["tap_close"], row["tap_open"])
        low = row["tap_open"]
        if row["group"] == 2:
            # The RSP signals immediately after MFC0. Cause brackets that signal.
            low = row["negative_open"] or row["release_open"]
        if row["group"] != 2 and not row["flags"]:
            row["half"] = 3 - signed(row["tap_open"], row["tap_early"])
            end_half = signed(row["tap_tail"], row["tap_close"])
            row["elapsed_cpu"] = 2 * row["elapsed_count"] + end_half - row["half"]
            if phase_origin is None:
                phase_origin = row["release_open"]
            row["release_half"] = 3 - signed(row["release_open"], row["release_early"])
            row["opening_cpu_clocks_from_release"] = (
                2 * signed(row["tap_open"], row["release_open"]) + row["half"] - row["release_half"]
            )
            # Count stays unwritten during a scope. Subtract modulo Count
            # rollover before labeling the three relative CPU/RCP classes.
            row["phase"] = (2 * signed(row["tap_open"], phase_origin) + row["half"]) % 3
        row["from_release"] = [signed(low, row["release_close"]), signed(row["tap_close"], row["release_open"])]
        row["from_end_offer"] = [signed(low, row["end_close"]), signed(row["tap_close"], row["end_open"])]
        if row["tap"] in (1, 7) and command <= row["sample"] <= end:
            row["cursor_bytes"] = row["sample"] - command
        rows.append(row)

    good = [r for r in rows if not r["flags"]]
    return dict(sha256=sha256(raw).hexdigest(), count=count, complete=complete, flags=flags,
                layout=dict(cpu=cpu, cpu_lw=cpu_lw, cpu_end=cpu_end, rsp_probe=rsp_probe,
                            source=source, command=command, end=end),
                before=dict(zip(DEVICE, fields[13:])), after=dict(zip(DEVICE, fields[13 + len(DEVICE):])),
                phase_count_origin=phase_origin, controls=controls(good),
                cursor_windows=cursor_windows(good), rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true", help="Omit individual visits")
    parser.add_argument("--check", action="store_true", help="Require complete visits and all functional guards")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    failed = packet["complete"] != packet["count"] or packet["flags"] or any(r["flags"] for r in packet["rows"])
    if args.summary:
        del packet["rows"]
    print(json.dumps(packet, indent=2))
    return int(args.check and bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
