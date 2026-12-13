#!/usr/bin/env python3
"""Decode short-SP interlock and CPU-local-port packets."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import itertools
import json
from pathlib import Path
import struct

from check_sp_retirement import FIELDS, OBSERVERS, signed

HEADER = struct.Struct(">4s10I")
ROW = struct.Struct(">44I")
KEY_FIELDS = ("admission", "before_status", "kind", "observer", "local_slot", "cpu_cut")
ADMISSION = ("adjacent", "spaced_nop", "spaced_sig0")
KINDS = ("local", "marker", "cpu_dmem", "cpu_sham", "cpu_status")
PROFILES = {b"ISD1": (1422, 0x69784219), b"ISR1": (1128, 0xA2DF90C4)}


def interval(lo, hi, zero):
    return [signed(lo - zero), signed(hi - zero)]


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def envelope(spans):
    return [min(a for a, _ in spans), max(b for _, b in spans)] if spans else None


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("Truncated SP interlock packet")
    magic, version, total, complete, flags, stride, offer, sample, dest, line, cpu_pc = HEADER.unpack_from(data)
    if magic not in PROFILES or version != 1 or stride != ROW.size:
        raise ValueError("Unknown SP interlock layout")
    count, old = PROFILES[magic]
    if total != count or complete > count or len(data) != HEADER.size + total * stride:
        raise ValueError("Invalid SP interlock record count")
    rows, keys = [], set()
    for index, values in enumerate(ROW.iter_unpack(data[HEADER.size:]), 1):
        if index > complete:
            break
        r = dict(zip(FIELDS, values[:36], strict=True))
        key = dict(zip(KEY_FIELDS, values[36:42], strict=True))
        if (r["sequence"] != index or r["observer"] != key["observer"] or
                not 0 <= key["admission"] < len(ADMISSION) or key["before_status"] not in (0, 1) or
                not 0 <= key["kind"] < len(KINDS) or not 0 <= key["observer"] < len(OBSERVERS)):
            raise ValueError(f"Invalid SP interlock row {index}")
        identity = (r["visit"], *key.values())
        if identity in keys:
            raise ValueError(f"Duplicate SP interlock row {index}")
        keys.add(identity)
        r["key"] = key
        r["kind"] = KINDS[key["kind"]]
        r["admission"] = ADMISSION[key["admission"]]
        r["tap"] = OBSERVERS[key["observer"]]
        r["relative"] = {}
        for span in ("beam", "release", "start", "end_offer", "cpu_tap"):
            lo, hi = r[f"{span}_lo"], r[f"{span}_hi"]
            if lo or hi:
                r["relative"][span] = interval(lo, hi, r["epoch"])
        if values[42] or values[43]:
            r["relative"]["marker_last_negative"] = interval(*values[42:], r["epoch"])
        if key["kind"] < 2 and key["observer"] < 5:
            r["data"] = {old: "old", r["expected"]: "new"}.get(r["word"], "other")
        if key["observer"] < 4:
            mask = 1 if key["observer"] < 2 else 4
            r["busy_first"] = bool(r["first"] & mask)
            r["busy_last"] = bool(r["last"] & mask)
            r["new_then_busy"] = r["data"] == "new" and (
                r["busy_last"] or (key["observer"] in (1, 3) and r["busy_first"])
            )
        if r["tap"] == "dram":
            r["cursor_advance"] = signed(r["word"] - r["source"])
        if r["kind"] == "cpu_dmem":
            r["cpu_word"] = {old: "old", r["expected"]: "new"}.get(r["cpu_value"], "other")
        if r["kind"] == "cpu_status":
            r["cpu_busy"] = bool(r["cpu_value"] & 4)
        if r["kind"] == "marker":
            if magic == b"ISD1":
                r["marker_set"] = bool(r["cpu_value"] & 0x200)
            elif "marker_last_negative" in r["relative"] and r["cpu_value"] & 0x400:
                absolute = [r["relative"]["marker_last_negative"][0], r["relative"]["cpu_tap"][1]]
                r["marker_from_release"] = subtract(absolute, r["relative"]["release"])
        rows.append(r)
    return dict(magic=magic.decode(), version=version, count=count, complete=complete, flags=flags,
                offer_pc=offer, sample_pc=sample, destination=dest, line=line, cpu_pc=cpu_pc,
                sha256=sha256(data).hexdigest(), rows=rows)


def launch_overlap(a, b):
    """Use pre-tap brackets. Parked START/END shams can run after the tap."""
    if a["beam_line"] != b["beam_line"]:
        return False
    for span in ("beam", "release"):
        left, right = (row["relative"].get(span) for row in (a, b))
        if not left or not right or max(left[0], right[0]) > min(left[1], right[1]):
            return False
    return True


def summarize(packet):
    counts = defaultdict(Counter)
    marker_edges = defaultdict(list)
    cpu_arms = defaultdict(list)
    for row in packet["rows"]:
        key = row["key"]
        group = f'{row["admission"]}/{key["before_status"]}/{row["tap"]}'
        if row["kind"] == "local":
            value = row.get("data", row.get("cursor_advance"))
            counts[group][key["local_slot"], value] += 1
        if "marker_set" in row:
            counts[group + "/signal"][key["cpu_cut"], row["marker_set"]] += 1
        if "marker_from_release" in row:
            marker_edges[group, key["local_slot"]].append(row["marker_from_release"])
        if row["kind"].startswith("cpu_"):
            cpu_arms[row["visit"], key["cpu_cut"]].append(row)

    cpu_pairs = []
    for (visit, cut), arms in sorted(cpu_arms.items()):
        for a, b in itertools.combinations(arms, 2):
            clock_a, clock_b = (row["relative"].get("cpu_tap") for row in (a, b))
            if not clock_a or not clock_b or not launch_overlap(a, b):
                continue
            elapsed = [clock[1] - clock[0] for clock in (clock_a, clock_b)]
            cpu_pairs.append(dict(visit=visit, cut=cut, arms=[a["kind"], b["kind"]],
                                  opening_delta=clock_b[0] - clock_a[0],
                                  tap_apertures_overlap=max(clock_a[0], clock_b[0]) <= min(clock_a[1], clock_b[1]),
                                  elapsed=elapsed, signed_delta=elapsed[1] - elapsed[0],
                                  cpu_dmem=a.get("cpu_word", b.get("cpu_word")),
                                  busy=a.get("cpu_busy", b.get("cpu_busy"))))
    return dict(
        cuts={group: [dict(slot=slot, value=value, visits=n)
                      for (slot, value), n in sorted(table.items())]
              for group, table in sorted(counts.items())},
        marker_from_release=[dict(group=g, slot=slot, bracket=envelope(spans))
                             for (g, slot), spans in sorted(marker_edges.items())],
        cpu_pairs=cpu_pairs,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path, help="write raw records and grouped observations")
    parser.add_argument("--check", action="store_true", help="require all guest checks to pass")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    print(f'{p["magic"]} {p["complete"]}/{p["count"]} flags {p["flags"]:#x}, '
          f'{sum(r.get("new_then_busy", False) for r in p["rows"])} new-word/later-BUSY observations')
    if args.json:
        args.json.write_text(json.dumps({**p, "summary": summarize(p)}, indent=2) + "\n")
    return int(args.check and (p["flags"] != 0 or p["complete"] != p["count"] or
                              any(r["flags"] for r in p["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
