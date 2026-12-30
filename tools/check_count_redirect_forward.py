#!/usr/bin/env python3
"""Decode the Count delay-slot forwarding scope and its hardware verdict."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s12I")
ROW = Struct(">32I")
HEAD_KEYS = ("magic version id parameter origin count failures elapsed vi_control hstart vstart "
             "busy_before busy_after").split()
ROW_KEYS = ("source target consumer phase cycles ri_before ri_after failures count0 count1 open close "
            "count4 count5 slot first gap late target_clock edge_lo edge_hi edge_valid pre_first pre_next "
            "post_first post_next taglo taghi cpu_origin gate_phase fill done").split()
TARGETS = ("cached", "displaced successor", "IMEM", "DMEM")
CONSUMERS = ("independent", "immediate", "one gap")


def elapsed(stamp, origin):
    return (stamp - origin) & 0xffffffff


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    report = dict(zip(HEAD_KEYS, HEADER.unpack_from(data)))
    count = report["count"]
    parameter = report["parameter"]
    if (report["magic"] != b"CRF1" or report["version"] != 1 or report["id"] != 4068
            or parameter not in (0, 1) or count > 144 or len(data) != HEADER.size + ROW.size * count
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4068, parameter, 0)):
        raise ValueError("Invalid Count redirect capture")
    report["magic"] = "CRF1"
    report["result"] = mailbox["result"] if mailbox else None
    report["rows"] = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        row = dict(zip(ROW_KEYS, words))
        cell = 143 - i if parameter else i
        expected = (cell // 72, cell // 18 % 4, cell // 6 % 3, cell % 6)
        if tuple(row[k] for k in ("source", "target", "consumer", "phase")) != expected:
            raise ValueError(f"Misordered Count redirect visit {i}")
        row["source_name"] = ("cached", "IMEM")[row["source"]]
        row["target_name"] = TARGETS[row["target"]]
        row["consumer_name"] = CONSUMERS[row["consumer"]]
        opening = row["open"]
        row["open_half"] = elapsed(row["count1"], row["count0"]) - 1
        row["realized_phase"] = (2 * elapsed(opening, report["origin"]) + row["open_half"]) % 6
        row["bank_age"] = [elapsed(opening, row[k]) for k in ("edge_hi", "edge_lo")]
        row["late_age"] = elapsed(row["late"], opening)
        row["target_age"] = elapsed(row["target_clock"], opening)
        row["copy_age"] = elapsed(row["first" if row["consumer"] == 1 else "gap"], opening) if row["consumer"] else None
        report["rows"].append(row)
    return report


def check(report):
    faults = [(i, row["failures"]) for i, row in enumerate(report["rows"]) if row["failures"]]
    if report["count"] != 144 or report["failures"] or faults or report["result"] != [1, 0, 0, 0]:
        raise ValueError(f"CRF1 flags {report['failures']:#x}, verdict {report['result']}, "
                         f"{report['count']} visits, first flagged visits {faults[:8]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(report, indent=2))
    if args.check:
        check(report)


if __name__ == "__main__":
    main()
