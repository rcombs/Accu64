#!/usr/bin/env python3
"""Decode the #1355 BCD1 v5 automatic MODE search and Count cuts."""

import argparse
import json
from pathlib import Path
from struct import Struct

from analyze_boot_refresh import count_report
from check_boot_current import decode as decode_current
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

REPORT = Struct(">4sII")
HEADER = Struct(">4s6I")
SLOT = Struct(">18I64B")
CURRENT_AT = 96
TRACE_AT = CURRENT_AT + 96
CUT_FIELDS = ("entry", "issue", "spin_begin", "spin_end", "readback")
# BCD1 v5 packets from the submitted scoped ROM used selectors 09 and 0a.
INTERIOR_CODES = {0x09: 8, 0x0a: 24, 0x0b: 8, 0x0c: 24, 0x20: 24, 0x21: 24}


def cut(stamps):
    if not any(stamps):
        return None
    entry, issue, spin_begin, spin_end, readback = stamps
    return dict(stamps=dict(zip(CUT_FIELDS, stamps, strict=True)), prepare=issue - entry,
                mode_write=spin_begin - issue, spin=spin_end - spin_begin,
                mode_reads=readback - spin_end, round_trip=readback - entry,
                ordered=entry < issue < spin_begin < spin_end < readback)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1355, "BCD1"):
            raise ValueError("expected a completed #1355 BCD1 mailbox")
    size = TRACE_AT + HEADER.size + 4 * SLOT.size
    if len(data) != size or REPORT.unpack_from(data)[:2] != (b"BCD1", 5):
        raise ValueError("expected a BCD1 v5 automatic MODE packet")
    tag, profile, interior_code, address, pre_reset, reset, enable = HEADER.unpack_from(data, TRACE_AT)
    if (tag != b"AUO1" or INTERIOR_CODES.get(profile) != interior_code
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid automatic MODE trace header")
    current = decode_current(data[CURRENT_AT:TRACE_AT])
    count_data = count_report(data[12:CURRENT_AT])
    rows = []
    previous = reset
    for fields, trial in zip(SLOT.iter_unpack(data[TRACE_AT + HEADER.size:]), current["slots"], strict=True):
        if not trial["valid"]:
            continue
        chip_id, manufacturer, device_type, launch, next_entry, stop_read, stop, restored = fields[10:18]
        count = trial["auto_trials"]
        readbacks = fields[18:18 + count]
        target = trial["weighted_target"]
        interior = cut(fields[:5])
        restore = cut(fields[5:10])
        if interior and next_entry:
            interior["after_read_to_next"] = next_entry - interior["stamps"]["readback"]
            interior["iteration_total"] = next_entry - interior["stamps"]["entry"]
        below = [(code, value) for code, value in enumerate(readbacks) if value < target]
        equality = [code for code, value in enumerate(readbacks) if value == target]
        first_exceeding = next(((code, value) for code, value in enumerate(readbacks) if value > target), None)
        observed_winner = min(range(len(readbacks)), key=lambda code: abs(readbacks[code] - target), default=None)
        sequence_ok = (0 < count <= 64 and all(v <= 63 for v in readbacks)
                       and all(v == 255 for v in fields[18 + count:])
                       and first_exceeding == ((count - 1, readbacks[-1]) if trial["auto_crossed"] else None)
                       and (trial["auto_crossed"] or count == 64)
                       and readbacks[-1] == trial["auto_terminal"]
                       and (readbacks[-2] if count > 1 else None) == trial["auto_prior"]
                       and observed_winner == trial["winning_seed"]
                       and restored == trial["restored_readback"])
        order_ok = (restore and restore["ordered"]
                    and previous < launch < stop_read < stop < fields[5] < fields[9] < count_data["stage2_offer"])
        if count > interior_code:
            order_ok = (order_ok and interior and interior["ordered"] and launch < fields[0]
                        and (fields[4] < next_entry < stop_read if count > interior_code + 1
                             else fields[4] == stop_read and not next_entry))
        else:
            order_ok = order_ok and not interior and not next_entry
        previous = fields[9]
        rows.append(dict(chip_id=chip_id, manufacturer=manufacturer, device_type=device_type,
                         trial=trial, readbacks=readbacks, last_below=below[-1] if below else None,
                         equality=equality, first_exceeding=first_exceeding,
                         sequence_ok=sequence_ok, order_ok=bool(order_ok),
                         start=launch, interior=interior, next_entry=next_entry, stop_read=stop_read,
                         stop=stop, restore=restore, search=stop - launch, stop_decision=stop - stop_read,
                         stop_to_restore=restore["stamps"]["entry"] - stop if restore else None))
    return dict(profile=profile, interior_code=interior_code, code=address,
                pre_reset_count=pre_reset, reset=reset, enable=enable,
                failed=REPORT.unpack_from(data)[2], count=count_data,
                installed=current["installed"], slots=rows, mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(packet, indent=2))
    passed = (not packet["failed"] and packet["slots"]
              and all(row["sequence_ok"] and row["order_ok"] for row in packet["slots"])
              and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"])))
    return int(args.check and not passed)


if __name__ == "__main__":
    raise SystemExit(main())
