#!/usr/bin/env python3
"""Decode the Accu64 #589 SED1 packet and compare signed Count intervals."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct


DELAYS = (0, 1, 2, 4, 8, 16)
MODES = ("raw", "hot", "hot-ack", "wait", "wait-ack")
GAPS = (12288, 34816)
COMMANDS = (0, 4)
ARMS = len(DELAYS) * len(MODES) * len(GAPS) * len(COMMANDS)
VISITS = 2 * ARMS
HEADER = 1088
ROW = struct.Struct(">99I")
STAMP = """mode masked slide resume_pc end_pc direction deadline gate issue_lo issue_hi work
raw_lo raw_hi raw_mi entry cause epc handler_status ack_lo ack_hi clear_lo clear_hi clear_mi
 eret resume foreground sum exit_status""".split()
BUS = "lo hi cursor status mi".split()


def count(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode_dma(words):
    s = dict(zip(STAMP, words[:28]))
    issue = [s["issue_lo"], s["issue_hi"]]
    origin = issue[0]
    is_raw = s["mode"] == 0
    valid = bool(s["raw_mi"] & 2) if is_raw else bool(s["cause"] & 0x400)
    metrics = {}
    if valid:
        edges = {"raw_irq": [s["raw_lo"], s["raw_hi"]]} if is_raw else {
            "handler": [s["entry"]] * 2, "ack_store": [s["ack_lo"], s["ack_hi"]],
            "first_after_eret": [s["resume"]] * 2, "foreground": [s["foreground"]] * 2,
        }
        if not is_raw and s["mode"] in (2, 4):
            edges["ack_clear"] = [s["clear_lo"], s["clear_hi"]]
        for name, edge in edges.items():
            metrics[f"issue_to_{name}"] = [count(edge[0], issue[1]), count(edge[1], issue[0])]
        if not is_raw:
            metrics.update({
                "entry_to_ack_store": [count(s["ack_lo"], s["entry"]), count(s["ack_hi"], s["entry"])],
                "eret_stamp_to_resume": [count(s["resume"], s["eret"])] * 2,
                "resume_to_foreground": [count(s["foreground"], s["resume"])] * 2,
                "entry_to_foreground": [count(s["foreground"], s["entry"])] * 2,
            })
            if s["mode"] in (2, 4):
                metrics["ack_store_to_clear"] = [max(0, count(s["clear_lo"], s["ack_hi"])),
                                                  count(s["clear_hi"], s["ack_lo"])]
    drained = dict(zip(BUS, words[28:33]))
    cleared = dict(zip(BUS, words[33:38]))
    return {"stamp": s, "drained": drained, "cleared": cleared, "metrics": metrics,
            "gate_lateness": count(s["gate"], s["deadline"]), "issue_after_gate": count(origin, s["gate"])}


def decode(data):
    if len(data) != HEADER + ROW.size * VISITS:
        raise ValueError(f"Invalid SED1 size {len(data)}")
    head = struct.unpack_from(">4s15I", data)
    magic, version, ready, test, completed, planned, failed, tv = head[:8]
    if (magic, version, ready, test, planned) != (b"SED1", 1, 1, 589, VISITS) or completed > planned:
        raise ValueError(f"Invalid SED1 header {head[:8]}")
    rows = []
    for i in range(completed):
        w = ROW.unpack_from(data, HEADER + i * ROW.size)
        arm = min(i, VISITS - 1 - i)
        arm, requested_mode = divmod(arm, len(MODES))
        arm, requested_delay = divmod(arm, len(DELAYS))
        requested_command, requested_gap = divmod(arm, len(GAPS))
        visit, delay, mode, gap, command, block, bad = w[:7]
        expected = (i // ARMS, DELAYS[requested_delay], requested_mode,
                    GAPS[requested_gap], COMMANDS[requested_command], 0x30)
        if w[:6] != expected:
            raise ValueError(f"Unexpected visit coordinates {w[:6]} at row {i}")
        wr, rd = (decode_dma(w[start:start + 38]) for start in (7, 45))
        rows.append({"visit": visit, "delay": delay, "mode": MODES[mode], "gap": gap,
                     "command": command, "block": block, "failed": bad, "wr": wr, "rd": rd,
                     "wr_to_rd": count(rd["stamp"]["issue_lo"], wr["stamp"]["issue_hi"]),
                     "reply": data[HEADER + i * ROW.size + 332:HEADER + (i + 1) * ROW.size].hex()})
    return {"completed": completed, "planned": planned, "failed": failed, "tv": tv,
            "code_pc": head[8], "handler_pc": head[9], "resume_pc": head[10],
            "tx": head[11], "rx": head[12], "mi_mask": head[13], "status": head[14],
            "save_before": data[64:576].hex(), "save_after": data[576:1088].hex(), "rows": rows}


def coordinates(r):
    return tuple(r[field] for field in ("visit", "delay", "mode", "gap", "command"))


def summarize(report):
    groups = defaultdict(list)
    raw = {coordinates(r): r for r in report["rows"] if r["mode"] == "raw" and not r["failed"]}
    for row in report["rows"]:
        if row["failed"]:
            continue
        key = coordinates(row)
        control = raw.get((*key[:2], "raw", *key[3:]))
        for side in ("wr", "rd"):
            metrics = row[side]["metrics"].copy()
            if row["mode"] != "raw" and control:
                metrics["handler_minus_independent_raw"] = difference(
                    metrics["issue_to_handler"], control[side]["metrics"]["issue_to_raw_irq"])
            for field, bounds in metrics.items():
                groups["/".join(map(str, (row["command"], row["gap"], row["mode"], side, field)))].append(bounds)
    return {key: [min(a for a, _ in values), max(b for _, b in values)] for key, values in groups.items()}


def compare(observed, reference):
    ref = {coordinates(row): row for row in reference["rows"] if not row["failed"]}
    pairs = []
    for row in observed["rows"]:
        key = coordinates(row)
        other = ref.get(key)
        if row["failed"] or not other:
            continue
        for side in ("wr", "rd"):
            a, b = row[side], other[side]
            pairs.append({"key": key, "dma": side,
                          "launch_after_gate": [a["issue_after_gate"], b["issue_after_gate"]],
                          "gate_lateness": [a["gate_lateness"], b["gate_lateness"]],
                          "offer_gaps": [row["wr_to_rd"], other["wr_to_rd"]],
                          "signed": {field: difference(a["metrics"][field], b["metrics"][field])
                                     for field in a["metrics"].keys() & b["metrics"].keys()}})
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["bounds"] = summarize(report)
    report["comparisons"] = {str(path): compare(report, decode(path.read_bytes())) for path in args.reference}
    print(f"#589 SED1 {report['completed']}/{report['planned']} visits, failures {report['failed']:#x}, "
          f"save unchanged {report['save_before'] == report['save_after']}")
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    return int(bool(report["failed"] or report["completed"] != report["planned"] or
                    report["save_before"] != report["save_after"]))


if __name__ == "__main__":
    raise SystemExit(main())
