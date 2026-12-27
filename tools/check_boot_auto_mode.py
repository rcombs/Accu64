#!/usr/bin/env python3
"""Decode the #1355 BCD1 automatic MODE search and Count cuts."""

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
BOUNDARY_HEADER = Struct(">4s8I")
BOUNDARY_SAMPLE = Struct(">3I")
CURRENT_AT = 96
TRACE_AT = CURRENT_AT + 96
CUT_FIELDS = ("entry", "issue", "spin_begin", "spin_end", "readback")
# BCD1 v5 packets from the submitted scoped ROM used selectors 09 and 0a.
INTERIOR_CODES = {0x09: 8, 0x0a: 24, 0x0b: 8, 0x0c: 24, **dict.fromkeys(range(0x20, 0x26), 24)}
BOUNDARIES = dict(enumerate((
    "untapped", "register-sham", "store-minus-2", "store-minus-1", "store-plus-1", "store-plus-2",
    "wait-delay", "wait-return", "read1-return", "read1-consumed", "read2-return",
    "read2-next", "read2-next2", "read2-consumed",
), start=0x0D))
INTERIOR_CODES.update(dict.fromkeys(BOUNDARIES, 8))


def cut(stamps):
    if not any(stamps):
        return None
    entry, issue, spin_begin, spin_end, readback = stamps
    return dict(stamps=dict(zip(CUT_FIELDS, stamps, strict=True)), prepare=issue - entry,
                mode_write=spin_begin - issue, spin=spin_end - spin_begin,
                mode_reads=readback - spin_end, round_trip=readback - entry,
                ordered=entry < issue < spin_begin < spin_end < readback)


def response(value):
    return ((value >> 30) & 1) | ((value >> 21) & 2) | ((value >> 12) & 4) | (
        (value >> 28) & 8) | ((value >> 19) & 16) | ((value >> 10) & 32)


def boundary_header(data, offset, profile):
    tag, selector, tap_pc, wait_pc, read_pc, sp_status, sp_full, sp_busy, ri = BOUNDARY_HEADER.unpack_from(data, offset)
    valid = (tag == b"AUB1" and selector == profile and sp_status & 1 and not (sp_full or sp_busy or ri & 0x20000)
             and all(0xA4000040 <= pc < 0xA4001000 for pc in (wait_pc, read_pc))
             and (tap_pc == 0 if profile == 0x0D else 0xA4001800 <= tap_pc < 0xA4002000 and not tap_pc & 3))
    return dict(position=BOUNDARIES[profile], tap_pc=tap_pc, wait_pc=wait_pc, read_pc=read_pc,
                sp_status=sp_status, sp_full=sp_full, sp_busy=sp_busy, ri_before=ri, valid=bool(valid))


def boundary_sample(sample, interior, profile, retained):
    tap, first, second = sample
    if interior is None:
        return None, not any(sample)
    stamps = interior["stamps"]
    valid = response(second) == retained
    active = profile >= 0x0F
    if not active:
        valid &= tap == 0
    elif profile <= 0x12:
        valid &= stamps["issue"] < tap < stamps["spin_begin"]
    elif profile == 0x13:
        valid &= stamps["spin_begin"] < tap < stamps["spin_end"]
    else:
        valid &= stamps["spin_end"] < tap < stamps["readback"]
    return dict(tap=tap if active else None, first_raw=first, second_raw=second,
                first_response=response(first), second_response=response(second),
                from_issue=tap - stamps["issue"] if active else None,
                from_wait_return=tap - stamps["spin_end"] if active else None,
                to_close=stamps["readback"] - tap if active else None,
                fixed_span=stamps["readback"] - stamps["issue"]), valid


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1355, "BCD1"):
            raise ValueError("expected a completed #1355 BCD1 mailbox")
    size = TRACE_AT + HEADER.size + 4 * SLOT.size
    if len(data) < REPORT.size:
        raise ValueError("truncated BCD1 automatic MODE packet")
    magic, version, failed = REPORT.unpack_from(data)
    sizes = {5: size, 6: size + BOUNDARY_HEADER.size + 4 * BOUNDARY_SAMPLE.size}
    if magic != b"BCD1" or len(data) != sizes.get(version):
        raise ValueError("expected a BCD1 v5 or v6 automatic MODE packet")
    tag, profile, interior_code, address, pre_reset, reset, enable = HEADER.unpack_from(data, TRACE_AT)
    if (tag != b"AUO1" or INTERIOR_CODES.get(profile) != interior_code
            or (version == 6) != (profile in BOUNDARIES)
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("invalid automatic MODE trace header")
    boundary = boundary_header(data, size, profile) if version == 6 else None
    samples = tuple(BOUNDARY_SAMPLE.iter_unpack(data[size + BOUNDARY_HEADER.size:])) if boundary else (None,) * 4
    current = decode_current(data[CURRENT_AT:TRACE_AT])
    count_data = count_report(data[12:CURRENT_AT])
    rows = []
    previous = reset
    slots = SLOT.iter_unpack(data[TRACE_AT + HEADER.size:size])
    for fields, trial, sample in zip(slots, current["slots"], samples, strict=True):
        if not trial["valid"]:
            if boundary and any(sample):
                boundary["valid"] = False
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
        movable, boundary_ok = boundary_sample(sample, interior, profile, fields[18 + interior_code]) if boundary else (None, True)
        rows.append(dict(chip_id=chip_id, manufacturer=manufacturer, device_type=device_type,
                         trial=trial, readbacks=readbacks, last_below=below[-1] if below else None,
                         equality=equality, first_exceeding=first_exceeding,
                         sequence_ok=sequence_ok, order_ok=bool(order_ok), boundary=movable, boundary_ok=boundary_ok,
                         start=launch, interior=interior, next_entry=next_entry, stop_read=stop_read,
                         stop=stop, restore=restore, search=stop - launch, stop_decision=stop - stop_read,
                         stop_to_restore=restore["stamps"]["entry"] - stop if restore else None))
    return dict(version=version, profile=profile, interior_code=interior_code, code=address, boundary=boundary,
                pre_reset_count=pre_reset, reset=reset, enable=enable,
                failed=failed, count=count_data,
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
              and (not packet["boundary"] or packet["boundary"]["valid"])
              and all(row["sequence_ok"] and row["order_ok"] and row["boundary_ok"] for row in packet["slots"])
              and (not packet["mailbox"] or passing_result(packet["mailbox"]["result"])))
    return int(args.check and not passed)


if __name__ == "__main__":
    raise SystemExit(main())
