#!/usr/bin/env python3
"""Decode AIP1 one-shot AI admission, pending and ACK observations."""

import argparse
import json
from collections import defaultdict
from pathlib import Path
from struct import Struct

from check_ai_admission_epc import delta


HEADER = Struct(">24I")
ROW = Struct(">38I")
FULL_ROWS = 698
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
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if ((report["magic"], report["version"], report["row_words"]) != (0x41495031, 1, ROW.size // 4)
            or not 0 <= report["scope"] <= 1 or report["complete"] > FULL_ROWS
            or len(data) != HEADER.size + report["complete"] * ROW.size):
        raise ValueError("unexpected AIP1 packet header or length")
    rows = []
    for words in ROW.iter_unpack(data[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, words, strict=True))
        if row["mode"] >= len(MODES) or row["tap"] >= len(TAPS) or row["gap"] > 32 or row["delivery"] > 1:
            raise ValueError("unexpected AIP1 treatment")
        rows.append(row)
    report["rows"] = rows
    return report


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
    return dict({key: val for key, val in report.items() if key != "rows"}, groups=groups)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Include the original Count stamps and status words.")
    parser.add_argument("--check", action="store_true", help="Check the completed full fixture and its functional flags.")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(report, details=args.raw), indent=2))
    if args.check and (report["ready"], report["complete"], report["flags"]) != (1, FULL_ROWS, 0):
        parser.exit(1, f"AIP1 flags {report['flags']:#x}, {report['complete']}/{FULL_ROWS} visits\n")


if __name__ == "__main__":
    main()
