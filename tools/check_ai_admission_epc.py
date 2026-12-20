#!/usr/bin/env python3
"""Decode AIE1 AI_LEN admission and CPU exception observations."""

import argparse
import json
from pathlib import Path
from struct import Struct


HEADER = Struct(">16I")
ROW = Struct(">26I")
GRADE = Struct(">4I")
EDGE = Struct(">2I")
ROWS = 30
MODES = ("empty", "masked", "queued")
HEADER_FIELDS = (
    "magic", "version", "ready", "complete", "errors", "code", "offer", "close",
    "rate", "bitrate", "pcm", "bytes", "elapsed", "vi_control", "saved_status", "saved_mask",
)
ROW_FIELDS = (
    "mode", "nops", "pc", "error", "before_mi", "before_status", "before_len", "beam",
    "pre", "after", "runway", "resume", "entry", "cause", "epc", "status", "saved_after", "mi_lo",
    "mi", "mi_hi", "acked", "before_eret", "after_mi", "after_status", "after_len", "end_beam",
)


def decode(data):
    cutoff = HEADER.size + ROWS * ROW.size
    sizes = (cutoff, cutoff + GRADE.size, cutoff + GRADE.size + ROWS * EDGE.size)
    if len(data) not in sizes:
        raise ValueError(f"unexpected AIE1 packet size {len(data)}")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if (report["magic"] != 0x41494531 or report["complete"] > ROWS or
            report["version"] != sizes.index(len(data)) + 1):
        raise ValueError("unexpected AIE1 header")
    if report["version"] >= 2:
        kind, value, lower, upper = GRADE.unpack_from(data, cutoff)
        if kind in (3, 8):
            value, lower, upper = (delta(word, 0) for word in (value, lower, upper))
        report["grade"] = dict(kind=kind, value=value, lower=lower, upper=upper)
    report["rows"] = [dict(zip(ROW_FIELDS, row, strict=True))
                      for row in ROW.iter_unpack(data[HEADER.size:cutoff])][:report["complete"]]
    if report["version"] == 3:
        for row, ri in zip(report["rows"], EDGE.iter_unpack(data[cutoff + GRADE.size:])):
            row["ri_edge"] = ri
    if any(row["mode"] >= len(MODES) or row["nops"] > 4 for row in report["rows"]):
        raise ValueError("unexpected AIE1 treatment")
    return report


def delta(value, reference):
    span = (value - reference) & 0xFFFFFFFF
    return span if span < 0x80000000 else span - 0x100000000


def summarize(report, details=False):
    summary = dict(report)
    summary["rows"] = []
    for row in report["rows"]:
        irq = row["epc"] != 0
        fields = ("after", "runway", "entry", "mi_lo", "mi_hi", "before_eret", "resume") if irq else ("after", "runway")
        summary["rows"].append(dict(row if details else {}, mode=MODES[row["mode"]], nops=row["nops"],
                                    error=row["error"], cause=row["cause"], bd=bool(row["cause"] & 0x80000000),
                                    epc_instruction=delta(row["epc"], report["offer"]) // 4 if irq else None,
                                    count_instruction=delta(row["pc"], report["offer"]) // 4,
                                    after_executed_at_entry=(delta(row["epc"], row["pc"]) > 0) if irq else None,
                                    entry_to_resume=delta(row["resume"], row["entry"]) if irq else None,
                                    count_from_pre={key: delta(row[key], row["pre"]) for key in fields},
                                    raw_mi=[row["before_mi"], row["mi"] if irq else None, row["after_mi"]]))
        if any(row.get("ri_edge", ())):
            summary["rows"][-1]["ri_age"] = tuple(delta(row["pre"], t) for t in reversed(row["ri_edge"]))
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Require a complete passing guest capture.")
    parser.add_argument("--raw", action="store_true", help="Include the original timestamps and data.")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(summarize(report, details=args.raw), indent=2))
    if args.check and (report["ready"], report["complete"], report["errors"]) != (1, ROWS, 0):
        parser.exit(1, f"AI admission errors {report['errors']:#x}, completed {report['complete']}/{ROWS}\n")
    if args.check and "grade" in report:
        grade = report["grade"]
        if grade["kind"] != 8 or not grade["lower"] <= grade["value"] <= grade["upper"]:
            parser.exit(1, f"AI admission timing result {grade}\n")


if __name__ == "__main__":
    main()
