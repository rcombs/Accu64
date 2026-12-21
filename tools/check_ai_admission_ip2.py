#!/usr/bin/env python3
"""Decode AIP1 one-shot AI admission, pending and ACK observations."""

import argparse
import json
from collections import defaultdict
from pathlib import Path
from struct import Struct

from check_ai_admission_epc import delta


HEADER = Struct(">24I")
ROWS = {1: Struct(">38I"), 2: Struct(">40I")}
FULL_ROWS = 698
COMPACT_ROWS = 32
MODES = ("enabled", "masked", "queued", "pending-unmask")
TAPS = ("cause", "mi", "status", "ack", "sham")
HEADER_FIELDS = """
magic version ready complete flags scope tv elapsed code offer close ack_code
pcm bytes rate bit_rate vi saved_status saved_mask row_words kind value lower upper
""".split()
ROW_FIELDS = """
mode tap gap delivery flags pre_mask pre_mi pre_cause pre_status pre_len
pre tap_close runway resume entry cause epc status saved_after handler_mi_lo
handler_mi handler_mi_hi handler_acked before_eret tap_open tap_word
post_mi post_cause post_status post_len
ack_lo ack_hi first_ack_cause first_ack_close last_ack_pending ack_clear final_ack_cause ack_mi
""".split()


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated AIP1 packet")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    layout = ROWS.get(report["version"])
    if (report["magic"] != 0x41495031 or layout is None or report["row_words"] != layout.size // 4
            or not 0 <= report["scope"] <= 1 or report["complete"] > FULL_ROWS
            or len(data) != HEADER.size + report["complete"] * layout.size):
        raise ValueError("unexpected AIP1 packet header or length")
    rows = []
    for words in layout.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, words[:len(ROW_FIELDS)], strict=True))
        if report["version"] == 2:
            row["ri"] = words[-2:]
        if row["mode"] >= len(MODES) or row["tap"] >= len(TAPS) or row["gap"] > 32 or row["delivery"] > 1:
            raise ValueError("unexpected AIP1 treatment")
        rows.append(row)
    report["rows"] = rows
    return report


def pending_edges(rows, expected):
    edges = []
    for order in range(2):
        groups = defaultdict(list)
        half = expected // 2
        for row in rows[order * half:(order + 1) * half]:
            if row["tap"] < len(TAPS) - 2:
                groups[row["mode"], row["tap"]].append(row)
        for (mode, tap), visits in sorted(groups.items()):
            bit = (0x400, 4, 0x80000000 if mode == 2 else 0x40000000)[tap]
            clear = [r for r in visits if not r["tap_word"] & bit]
            pending = [r for r in visits if r["tap_word"] & bit]

            def aperture(row):
                return {"gap": row["gap"], "count": [delta(row[key], row["pre"])
                                                     for key in ("tap_open", "tap_close")]}

            edges.append(dict(order=order, mode=MODES[mode], tap=TAPS[tap], bit=bit,
                              last_clear=aperture(max(clear, key=lambda r: r["gap"])) if clear else None,
                              first_set=aperture(min(pending, key=lambda r: r["gap"])) if pending else None))
    return edges


def summarize(report, details=False):
    groups = defaultdict(list)
    for row in report["rows"]:
        key = (MODES[row["mode"]], TAPS[row["tap"]], row["gap"], row["delivery"])
        irq = bool(row["epc"])
        spans = {name: delta(row[name], row["pre"]) for name in ("tap_open", "tap_close", "runway")}
        ack = {name: delta(row[name], row["ack_lo"]) for name in ("ack_hi", "first_ack_close", "ack_clear")}
        values = dict(
            row if details else {}, flags=row["flags"], open=spans["tap_open"], close=spans["tap_close"],
            value=row["tap_word"], epc_slot=delta(row["epc"], report["offer"]) // 4 if irq else None,
            entry=delta(row["entry"], row["pre"]) if irq else None,
            entry_to_resume=delta(row["resume"], row["entry"]) if irq else None,
            first_ack_cause=row["first_ack_cause"], final_ack_cause=row["final_ack_cause"],
            ack=ack, post_cause=row["post_cause"], post_mi=row["post_mi"], ack_mi=row["ack_mi"],
        )
        if details and row["last_ack_pending"]:
            values["last_pending_from_ack"] = delta(row["last_ack_pending"], row["ack_lo"])
        groups["/".join(map(str, key))].append(values)
    return dict({key: val for key, val in report.items() if key != "rows"}, groups=groups,
                sampled_edges=pending_edges(report["rows"], FULL_ROWS if report["scope"] else COMPACT_ROWS))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Include the original Count stamps and status words.")
    parser.add_argument("--check", action="store_true", help="Check the selected fixture and its functional flags.")
    parser.add_argument("--check-timing", action="store_true", help="Require the in-ROM timing verdict to pass.")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(report, details=args.raw), indent=2))
    expected = FULL_ROWS if report["scope"] else COMPACT_ROWS
    if (args.check or args.check_timing) and (report["ready"], report["complete"], report["flags"]) != (1, expected, 0):
        parser.exit(1, f"AIP1 flags {report['flags']:#x}, {report['complete']}/{expected} visits\n")
    if args.check_timing:
        value, lo, hi = (delta(report[name], 0) for name in ("value", "lower", "upper"))
        if report["kind"] != 8 or not lo <= value <= hi:
            parser.exit(1, f"AIP1 timing result {value} Count, expected {lo}…{hi}\n")


if __name__ == "__main__":
    main()
