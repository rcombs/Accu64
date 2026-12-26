#!/usr/bin/env python3
"""Decode RBS2 CPU/SP handoffs and independent RI refresh-edge visits."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as mailbox


HEADER = struct.Struct(">4s28I")
ROWS = {1: struct.Struct(">42I"), 2: struct.Struct(">43I")}
BASES = (0x235080, 0x435080)
OFFSETS = (0, 0x800, 0x100000)
DIRECTIONS = ("cpu-sp", "sp-cpu")
ARMS = ("handoff", "read-only", "parked-sp")
BANK = 0x10000
SLOT_VISITS = len(BASES) * len(DIRECTIONS) * len(OFFSETS) * len(ARMS)
EDGE_VISITS = len(BASES) * len(DIRECTIONS) * 2 * 2
PER_VISIT = SLOT_VISITS + EDGE_VISITS
FIELDS = (
    "version stride count complete flags elapsed code first_pc second_pc ri_before ri_after "
    "mi_before mi_after vi_before vi_quiet vi_after h_sync window busy_before busy_after"
).split()


def delta(hi, lo):
    return (hi - lo) & 0xffffffff


def fields(names, words):
    return dict(zip(names.split(), words, strict=True))


def expected_arm(index):
    visit, position = divmod(index, PER_VISIT)
    if visit:
        position = PER_VISIT - 1 - position
    if position < SLOT_VISITS:
        placement, arm = divmod(position, len(ARMS))
        direction, offset = divmod(placement, len(OFFSETS))
        device, direction = divmod(direction, len(DIRECTIONS))
        anchor = BASES[device]
        return visit, anchor, anchor + OFFSETS[offset], visit, direction, arm, 0
    device, within_device = divmod(position - SLOT_VISITS, 8)
    half, within_half = divmod(within_device, 4)
    direction, bank = divmod(within_half, 2)
    anchor = BASES[device] + half * 0x100000
    return visit, anchor, anchor, bank, direction, 0, 1


def decode(data):
    if data.startswith(b"ASMB"):
        header, data = mailbox(data)
        if (header["id"], header["parameter"], header["status"]) != (2427, 0, 0):
            raise ValueError("Expected the #2427 RBS2 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RBS2 header")
    magic, *values = HEADER.unpack_from(data)
    report = fields(" ".join(FIELDS), values[:len(FIELDS)])
    row_type = ROWS.get(report["version"])
    if magic != b"RBS2" or row_type is None or (report["stride"], report["count"]) != (row_type.size, 2 * PER_VISIT):
        raise ValueError("Unsupported RBS2 layout")
    if report["complete"] > report["count"] or len(data) != HEADER.size + report["complete"] * row_type.size:
        raise ValueError("Invalid RBS2 packet length")
    report["chips"] = [fields("type id select maker", values[i:i + 4]) for i in (20, 24)]
    report["rows"] = rows = []
    for i, w in enumerate(row_type.iter_unpack(data[HEADER.size:])):
        if w[:7] != expected_arm(i):
            raise ValueError(f"Unexpected or reordered RBS2 visit {i}")
        row = fields("visit anchor target bank direction arm edge_only complete flags", w[:9])
        row["direction"] = DIRECTIONS[row["direction"]]
        row["arm"] = ARMS[row["arm"]]
        row["edge"] = fields("lo before after hi", w[9:13])
        row["before"] = fields("lo ri status hi", w[13:17])
        row["first"] = fields("lo first_busy hi value", w[17:21])
        row["between"] = fields("lo ri status hi", w[21:25])
        row["second"] = fields("lo ri_after hi ri_before" if row["edge_only"] else "lo first_busy hi value",
                               w[25:29])
        row["after"] = fields("lo ri status hi", w[29:33])
        row.update(fields("sp_status sp_mem sp_dram sp_len raw_mi local0 local1 local_guard ram_guard", w[33:42]))
        if report["version"] == 2:
            row["edge_poll_max"] = w[42]
        row["anchor_bit"] = 0x100 << (row["anchor"] >> 20)
        if row["complete"] == 1:
            row["first_count"] = delta(row["first"]["hi"], row["first"]["lo"])
            if row["edge_only"]:
                row["observed_edge_gap"] = (delta(row["second"]["lo"], row["edge"]["hi"]),
                                            delta(row["second"]["hi"], row["edge"]["lo"]))
            else:
                row["second_count"] = delta(row["second"]["hi"], row["second"]["lo"])
        rows.append(row)
    return report


def check(report):
    if report["complete"] != report["count"] or report["flags"]:
        raise ValueError(f"RBS2 flags {report['flags']:#x}, {report['complete']}/{report['count']} visits")
    for r in report["rows"]:
        if r["complete"] != 1 or r["flags"] or r["local_guard"] or r["ram_guard"]:
            raise ValueError("RBS2 invalid visit or corrupted guard")


def summarize(report):
    transitions = defaultdict(Counter)
    for r in report["rows"]:
        if r["complete"] != 1 or r["flags"] & 2:
            continue
        if r["edge_only"]:
            key = f"edge/{r['anchor']:06x}/{r['direction']}/{r['bank']}"
        else:
            key = f"handoff/{r['anchor']:06x}/{r['target'] - r['anchor']:06x}/{r['direction']}/{r['arm']}"
        raw = " → ".join(f"{r[k]['status']:#06x}" for k in ("before", "between", "after"))
        transitions[key][raw] += 1
    return transitions


def paired_counts(report):
    """Compare the second request when the first store is replaced by a read."""
    cohorts = defaultdict(dict)
    for row in report["rows"]:
        if not row["edge_only"] and row["complete"] == 1 and not row["flags"] & 15:
            fields = ("visit", "anchor", "target", "direction", "bank")
            cohorts[tuple(row[key] for key in fields)][row["arm"]] = row
    spans = {}
    for (visit, anchor, target, direction, bank), group in cohorts.items():
        if "handoff" not in group or "read-only" not in group:
            continue
        written, read = group["handoff"], group["read-only"]
        issue = [(delta(r["second"]["lo"], r["edge"]["hi"]), delta(r["second"]["lo"], r["edge"]["lo"]))
                 for r in (written, read)]
        opening = max(lo for lo, _ in issue)
        closing = min(hi for _, hi in issue)
        if opening <= closing:
            spans[f"{visit}/{anchor:06x}/{target:06x}/{direction}"] = {
                "bank": bank, "shared_issue_count": [opening, closing],
                "handoff_count": written["second_count"], "read_only_count": read["second_count"],
                "handoff_minus_read_only": written["second_count"] - read["second_count"],
            }
    return spans


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require the complete, passing matrix")
    parser.add_argument("--rows", action="store_true", help="include all raw Count, RI and data observations")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    packet["transitions"] = summarize(packet)
    packet["paired_counts"] = paired_counts(packet)
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
