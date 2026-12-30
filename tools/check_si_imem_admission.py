#!/usr/bin/env python3
"""Decode the #559 halted-IMEM first PIF slot and recovery capture."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">8I")
WITNESS = Struct(">26I")
META = Struct(">20I")
LIVE = Struct(">188I")
TIMING = Struct(">7I")
STRIDES = {version: META.size + LIVE.size + (TIMING.size if version >= 2 else 0)
           for version in range(1, 15)}
HORIZONTAL_HEADER = Struct(">4I2i6I")
HORIZONTAL_MARKER = Struct(">9I")
HORIZONTAL_LAYOUT = {3: (16, 20), 4: (12, 40), 8: (12, 40), 9: (16, 40),
                     11: (12, 40), 12: (16, 40), 13: (16, 40), 14: (33, 0)}
LONG_HEADER = Struct(">6I")
LONG_MARKS = 48
QUIET_HEADER = Struct(">4I2i")
QUIET_SCOUT_HEADER = Struct(">3I2i")
ATTEMPT = Struct(">13I")
ATTEMPT_SCOUT = Struct(">11I")
ATTEMPTS = 2
INCOMPLETE = 32
REJECTIONS = (None, "BANK did not change", "no recent BANK bracket", "BANK parity", "outside target phase",
              "reference slot")
QUIET_ROWS = 102
MODULO = 2**32
MAGIC = b"IFA1"
ARMS = ("cached", "imem", "imem_sham")
BUS = ("si", "mi", "dram", "mask", "ri", "busy", "sp_pc")


def signed(value):
    return (value + MODULO // 2) % MODULO - MODULO // 2


def half(taps):
    lead, follow, last = taps
    drift = (follow - lead) % MODULO
    return drift - 1 if drift in (1, 2) and (last - lead) % MODULO == 3 else None


def clocks(start, end):
    a, b = half(start), half(end)
    if a is None or b is None:
        return None
    return 2 * ((end[0] - start[0]) % MODULO) + b - a


def decode(raw):
    mailbox = None
    if raw[:4] != MAGIC:
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (559, 0, "IFA1"):
            raise ValueError("Expected a #559 IFA1 mailbox")

    magic, version, profile, stride, count, flags, elapsed, htotal = HEADER.unpack_from(raw)
    start = HEADER.size + 128 + WITNESS.size
    horizontal = version in HORIZONTAL_LAYOUT
    matched = version == 14
    quiet = version in (5, 6, 7, 10)
    searches = version >= 7
    attempt = ATTEMPT if version >= 10 else ATTEMPT_SCOUT
    search_bytes = 4 + ATTEMPTS * attempt.size
    quiet_header = QUIET_SCOUT_HEADER if version == 5 else QUIET_HEADER
    cut_rows, markers = HORIZONTAL_LAYOUT.get(version, (0, 0))
    cut_bytes = QUIET_HEADER.size if matched else HORIZONTAL_HEADER.size + markers * HORIZONTAL_MARKER.size
    if version >= 4:
        cut_bytes += WITNESS.size
    stored_rows = cut_rows if horizontal else QUIET_ROWS if quiet else count
    expected_size = start + stored_rows * stride
    if horizontal:
        expected_size += cut_rows * cut_bytes
    if quiet:
        expected_size += QUIET_ROWS * (quiet_header.size + WITNESS.size)
    search_start = expected_size
    if searches:
        expected_size += stored_rows * search_bytes
    long_start = expected_size
    long_marks = 72 if matched else LONG_MARKS
    long_bytes = LONG_HEADER.size + long_marks * HORIZONTAL_MARKER.size
    if matched:
        expected_size += stored_rows * long_bytes
        profiles = (0x1E0, 0x1E4)
    elif version == 13:
        expected_size += stored_rows * long_bytes
        profiles = (0x1C0, 0x1C4)
    else:
        profiles = (0x1B0, 0x1B4) if version in (9, 12) else (0x1A8, 0x1AC) if horizontal else (0x1A0, 0x1A4)
    if (magic != int.from_bytes(MAGIC, "big") or stride != STRIDES.get(version) or
            profile not in profiles or len(raw) != expected_size or count > stored_rows or
            mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid IFA1 layout")
    pif = Struct(">32I").unpack_from(raw, HEADER.size)
    witness = WITNESS.unpack_from(raw, HEADER.size + 128)
    rows = []
    for i in range(count):
        offset = start + i * stride
        arm, position, age, error, failure, phase, *bus = META.unpack_from(raw, offset)
        payload, steps, history, ri, paused, pause, resume, origin, *words = LIVE.unpack_from(raw, offset + META.size)
        bank_lo, bank_old, bank_next, bank_hi, bank_new, store_close, tag_before, tag_after, entry, use, pc, dependent = words[168:]
        guards = [dict(close=words[4 * j:4 * j + 3], data=words[4 * j + 3])
                  for j in ((steps + k + 1) % 32 for k in range(32))]
        reference = guards[-1]["close"]
        samples = []
        for j in range(5):
            op0, op1, op2, cl0, cl1, cl2, value, _ = words[128 + 8 * j:136 + 8 * j]
            opened, closed = (op0, op1, op2), (cl0, cl1, cl2)
            samples.append(dict(open=opened, close=closed, value=value,
                                relative_open=clocks(reference, opened), relative_close=clocks(reference, closed),
                                opening_half=half(opened), closing_half=half(closed),
                                duration=clocks(opened, closed)))
        cpu_entry, scored_reference_slot, *expected = (
            TIMING.unpack_from(raw, offset + META.size + LIVE.size) if version >= 2 else (None, None)
        )
        rows.append(dict(visit=i, arm=ARMS[arm], position=position, target_age=age, error=error,
                         flags=failure, phase=phase, steps=steps, history=f"{history:07x}",
                         reference_slot=(2 * ((reference[0] - origin) % MODULO % 3) + (half(reference) or 0)) % 3,
                         bus_before=dict(zip(BUS, bus[:7], strict=True)),
                         bus_after=dict(zip(BUS, bus[7:], strict=True)),
                         ri=(ri, paused), bank=(bank_lo, bank_next, bank_hi, bank_old, bank_new),
                         pause_store=(pause, store_close), resume=resume, payload=payload, use=use,
                         tags=(tag_before, tag_after), pc=pc, entry=entry,
                         entry_cpu_age=cpu_entry, scored_reference_slot=scored_reference_slot,
                         expected_close_clocks=expected,
                         worker_entry_count_from_open=(entry - samples[0]["open"][0]) % MODULO,
                         guards=guards, samples=samples))
        if matched:
            cell = stored_rows - 1 - i if profile == 0x1E4 else i
            rows[-1].update(treatment=cell // 3, dependent=dependent,
                            dependent_count_from_open=(dependent - samples[0]["open"][0]) % MODULO)
    if horizontal:
        offset = start + cut_rows * stride
        for i, row in enumerate(rows):
            location = offset + i * cut_bytes
            if matched:
                lo, hi, ri, grade, goal_lo, goal_hi = QUIET_HEADER.unpack_from(raw, location)
                store_lo, confirmed, store_hi, _, _ = row["bank"]
                row["horizontal"] = dict(pre_bank=(lo, hi, ri), target=(goal_lo, goal_hi),
                                         coarse_target=bool(grade & 1), quiet_first_scored=bool(grade & 2),
                                         guard_serial_delay_cpu=None if grade & 4 else grade >> 8,
                                         reused_store_bracket=(not row["error"] and (store_lo, store_hi) == (lo, hi)
                                                               and signed(confirmed - hi) > 0),
                                         witness=WITNESS.unpack_from(raw, location + QUIET_HEADER.size))
                continue
            lo, hi, ri, late, goal_lo, goal_hi, begin, marked, *anchor = HORIZONTAL_HEADER.unpack_from(raw, location)
            if marked > markers:
                raise ValueError("Invalid horizontal marker count")
            marker = location + HORIZONTAL_HEADER.size
            row["horizontal"] = dict(pre_bank=(lo, hi, ri), late=late, target=(goal_lo, goal_hi),
                                     after_begin=begin, after_anchor=anchor,
                                     after=[HORIZONTAL_MARKER.unpack_from(raw, marker + j * HORIZONTAL_MARKER.size)
                                            for j in range(marked)])
            if version >= 4:
                row["horizontal"]["witness"] = WITNESS.unpack_from(raw, location + cut_bytes - WITNESS.size)
    if quiet:
        offset = start + QUIET_ROWS * stride
        for i, row in enumerate(rows):
            location = offset + i * (quiet_header.size + WITNESS.size)
            lo, hi, ri, *scored, goal_lo, goal_hi = quiet_header.unpack_from(raw, location)
            row["quiet_bank"] = dict(observed=(lo, hi, ri), target=(goal_lo, goal_hi),
                                     scored=bool(scored[0]) if scored else not row["flags"],
                                     witness=WITNESS.unpack_from(raw, location + quiet_header.size))
    if searches:
        for i, row in enumerate(rows):
            location = search_start + i * search_bytes
            tried, = Struct(">I").unpack_from(raw, location)
            if tried > ATTEMPTS:
                raise ValueError("Invalid IFA1 acquisition attempt count")
            row["acquisition"] = []
            for j in range(tried):
                offset = location + 4 + j * attempt.size
                steps, error, limit, sparse, origin, a, b, c, bank, suffixes, no_bank, *rejection = attempt.unpack_from(raw, offset)
                record = dict(steps=steps, error=error, limit=limit, sparse=bool(sparse), origin=origin,
                              last_guard=(a, b, c), last_bank=bank, suffixes=suffixes, suffixes_without_bank=no_bank)
                if rejection:
                    reason, stamp = rejection
                    if reason >= len(REJECTIONS):
                        raise ValueError("Invalid acquisition rejection reason")
                    record.update(last_rejection=REJECTIONS[reason], rejected_guard=stamp if reason else None)
                row["acquisition"].append(record)
    if version in (13, 14):
        for i, row in enumerate(rows):
            location = long_start + i * long_bytes
            begin, marked, *anchor = LONG_HEADER.unpack_from(raw, location)
            if marked > long_marks:
                raise ValueError("Invalid long BANK marker count")
            row["horizontal"]["long"] = dict(begin=begin, anchor=anchor,
                group_offsets=(0, 31, 1024) if matched else (0, 1024),
                markers=[HORIZONTAL_MARKER.unpack_from(raw, location + LONG_HEADER.size + j * HORIZONTAL_MARKER.size)
                         for j in range(marked)])
    outcome = "failed" if flags & ~INCOMPLETE else "incomplete" if flags else "complete"
    return dict(profile=profile, version=version, flags=flags, outcome=outcome, elapsed_count=elapsed, htotal=htotal, count=count,
                pif=(pif[:16], pif[16:]), witness=witness, mailbox=mailbox, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--raw", action="store_true", help="Retain partial and failed acquisitions")
    args = parser.parse_args()
    try:
        result = decode(args.packet.read_bytes())
        if not args.raw and (result["flags"] or not result["count"] or
                             result["mailbox"] and not passing_result(result["mailbox"]["result"])):
            raise ValueError(f"IFA1 {result['outcome']} (see --raw for acquisition and measured checks)")
        print(json.dumps(result, indent=2))
    except (ValueError, IndexError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
