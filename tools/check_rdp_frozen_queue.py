#!/usr/bin/env python3
"""Check held #1109 cursors or decode its frozen latch and source-control packet."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

MAGIC = 0x46524C31
HEADER = struct.Struct(">5I")
ROW = struct.Struct(">230I")
PREFILL = 0x18631863
FIRST, LAST = 0x4CB94CB9, 0xB1AD6287
NEW_FIRST, NEW_LAST = 0x3A173A17, 0x07C107C1
COLORS = [0x32953295, 0x689B689B, 0x6B5D6B5D]
PENDING, FREEZE, MI_SP, MI_DP = 0x600, 2, 1, 0x20
MODES = ("sham", "overwrite", "replace")
LEGACY_EDGES = ("old_dp", "old_ack", "active", "freeze_set", "start1", "end1",
                "sp_raw", "sp_ack", "held", "thaw", "released", "dp_ack")
EDGES = ("active", "start1", "end1", "sp_raw", "sp_ack", "rewrite", "start2", "end2",
         "held", "thaw", "dp_raw", "dp_ack", "drained", "done")
STATE = "tick start end current status mi sp pc before after next".split()
FIELDS = """valid failed mode base limit start1 start2 end1 end2 early_offset late_offset
early_source late_source rewrite_lo rewrite_hi thaw_lo thaw_hi irq_lo irq_hi guards""".split()


def legacy(text, generation=None):
    groups = {}
    current = 0
    for line in text.splitlines():
        words = line.split()
        if len(words) < 3 or words[0] != "ACCU64/1":
            continue
        if words[1] == "BEGIN":
            current = int(words[2])
        if words[2] != "1109" or words[1] not in ("RDPFREEZE", "RDPFREEZEEDGE"):
            continue
        arms = groups.setdefault(current, {})
        arm = arms.setdefault(int(words[3]), {"edges": {}})
        if words[1] == "RDPFREEZE":
            names = ("failed", "base", "limit", "start1", "end1")
            arm.update(zip(names, (int(v, 16) for v in words[4:9]), strict=True))
            arm["thaw_to_dp"] = [int(v) for v in words[9:11]]
        else:
            edge = LEGACY_EDGES[int(words[4])]
            arm["edges"][edge] = dict(zip(STATE, [int(words[5]), *(int(v, 16) for v in words[6:])], strict=True))
    if not groups or (generation is not None and generation not in groups):
        raise ValueError("No #1109 legacy samples for the requested generation")
    generation = max(groups) if generation is None else generation
    arms = groups[generation]
    problems = []
    for i, name in enumerate(("open", "healthy", "stalled")):
        if i not in arms:
            problems.append(f"{name}: missing arm")
            continue
        r = arms[i]
        r["name"] = name
        if r["failed"]:
            problems.append(f"{name}: guest result {r['failed']:#04x}")
        if name == "open":
            continue
        expected, color = (0xf0, PREFILL) if name == "healthy" else (0x1e0, FIRST)
        r["held_offsets"] = {}
        for key in LEGACY_EDGES[2:9]:
            s = r["edges"].get(key)
            if not s:
                problems.append(f"{name}: missing {key}")
                continue
            offset = s["current"] - r["base"]
            r["held_offsets"][key] = offset
            if offset != expected:
                problems.append(f"{name}: {key} CURRENT offset {offset:+#x}, expected +{expected:#x}")
            if (s["before"], s["after"], s["next"]) != (color, PREFILL, PREFILL):
                problems.append(f"{name}: {key} marker state")
    return dict(generation=generation, arms=list(arms.values()), issues=problems)


def latch_issues(r):
    issues = []
    mode = r["name"]
    replace = mode == "replace"
    edges = r["edges"]
    selected = r["end2"] if replace else r["end1"]
    needed = set(EDGES) - (set() if replace else {"start2", "end2"})
    if set(edges) != needed:
        return [f"incomplete edges, guest result {r['failed']:#04x}"]
    if r["failed"]:
        issues.append(f"guest result {r['failed']:#04x}")
    if not (r["limit"] - r["base"] == 8192 and
            r["start2"] - r["start1"] == r["end2"] - r["start2"] == r["end1"] - r["end2"] == 56 and
            not (r["start1"] & 7 or r["base"] & 7) and
            0 < r["early_offset"] < 0xf0 < r["late_offset"] < r["limit"] - r["base"]):
        issues.append("mapped endpoint or rewrite geometry")
    prior = 0
    for name in EDGES:
        if name not in edges:
            continue
        s = edges[name]
        if s["tick"] < prior or (s["hi"] and s["hi"] < s["tick"]):
            issues.append(f"{name}: Count order")
        prior = s["hi"] or s["tick"]
    for name in EDGES[:9]:
        if name not in edges:
            continue
        s = edges[name]
        want = 0 if name == "active" else 0x400 if name == "start1" else PENDING
        if (s["current"] != r["base"] + 0xf0 or
                s["status"] & (PENDING | FREEZE) != want | FREEZE or
                s["mi"] & (MI_DP | MI_SP) != (MI_SP if name == "sp_raw" else 0)):
            issues.append(f"{name}: frozen CURRENT, latches or MI")
        if ((s["before"], s["after"]) != (PREFILL, PREFILL) or
                (s["hi"] and s["markers"] != [PREFILL] * 3)):
            issues.append(f"{name}: frozen markers")
        end = {"active": r["limit"], "start1": r["limit"], "end2": selected, "held": selected}.get(name, r["end1"])
        if (s["start"], s["end"]) != (r["base"] if name == "active" else r["start1"], end):
            issues.append(f"{name}: START or END")
    if any((edges[k]["sp"] & 0x3ff, edges[k]["pc"]) != (0x243, 0x634)
           for k in ("sp_raw", "sp_ack")):
        issues.append("independent SP completion")
    if not (edges["sp_ack"]["tick"] <= r["rewrite_lo"] <= r["rewrite_hi"] <= edges["rewrite"]["tick"]
            and edges["held"]["hi"] <= r["thaw_lo"] <= r["thaw_hi"] <= edges["thaw"]["tick"]
            and r["irq_lo"] <= r["irq_hi"] <= edges["dp_raw"]["tick"]):
        issues.append("rewrite, thaw or DP bracket")
    if not edges["dp_raw"]["mi"] & MI_DP or edges["done"]["mi"] & (MI_DP | MI_SP):
        issues.append("raw DP or final ACK")
    source = (NEW_FIRST, NEW_LAST) if mode == "overwrite" else (FIRST, LAST)
    terminal = edges["drained"]
    markers = [*COLORS[:2], PREFILL if replace else COLORS[2]]
    if (r["early_source"], r["late_source"]) != source or (terminal["before"], terminal["after"]) != (FIRST, source[1]):
        issues.append("primary source or retained command effect")
    if terminal["markers"] != markers or terminal["current"] != selected or r["guards"]:
        issues.append("admitted endpoint, marker or guard")
    return issues


def decode(raw):
    if len(raw) != HEADER.size + 6 * ROW.size:
        raise ValueError(f"Unexpected latch packet size {len(raw)}")
    magic, version, ready, count, failed = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1):
        raise ValueError("Missing ready frozen latch packet")
    rows = []
    problems = []
    if count != 6 or failed:
        problems.append(f"{count}/6 arms, guest result {failed:#08x}")
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(FIELDS, words[:20], strict=True))
        row.update(visit=index // 3, name=MODES[index % 3])
        row["edges"] = {}
        for i, edge in enumerate(EDGES):
            if row["valid"] & (1 << i):
                at = 20 + i * 15
                s = dict(zip(STATE, words[at:at + 11], strict=True))
                s.update(hi=words[at + 11], markers=list(words[at + 12:at + 15]))
                row["edges"][edge] = s
        last_clear = row["irq_lo"] or row["edges"].get("held", {}).get("tick", 0)
        row["thaw_to_dp"] = ([last_clear - row["thaw_hi"], row["irq_hi"] - row["thaw_lo"]]
                             if row["irq_hi"] else None)
        row["issues"] = latch_issues(row)
        if row["mode"] != index % 3:
            row["issues"].append("mode tag")
        problems.extend(f"{row['visit']} {row['name']}: {issue}" for issue in row["issues"])
        rows.append(row)
    return dict(sha256=sha256(raw).hexdigest(), count=count, failed=failed, rows=rows, issues=problems)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--legacy", action="store_true", help="Read RDPFREEZE records from a console transcript")
    parser.add_argument("--generation", type=int)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        data = (legacy(args.capture.read_text(), args.generation) if args.legacy
                else decode(args.capture.read_bytes()))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(data, indent=2))
    if args.check and data["issues"]:
        parser.exit(1, "\n".join(data["issues"]) + "\n")


if __name__ == "__main__":
    main()
