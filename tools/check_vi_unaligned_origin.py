#!/usr/bin/env python3
"""Decode #2708 VUO1 origin, beam brackets and stopped line-buffer maps."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from check_vi_replicate import REGISTERS, snapshot
from scope_mailbox import decode as decode_mailbox

ID = 2708
HEADER = struct.Struct(">12I4I2Q4IQ2I286I")
ROW = struct.Struct(">284I")


def elapsed(last, first):
    return (last - first) & 0xFFFFFFFF


def groups(slots, seed, frame, aligned):
    records = []
    for group in range(32):
        i = group * 4
        positions = []
        for word in slots[i:i + 2]:
            for halfword in (word >> 16, word & 0xFFFF):
                positions.append(frame + (halfword & 0x7FFE)
                                 if (halfword & 0x8001) == 0x8001 and halfword < 0xD000 else None)
        relative = [position - aligned if position is not None else None for position in positions]
        records.append(dict(bank=group // 16, group=group % 16, source_halfwords=positions,
                            from_aligned=relative,
                            source_blocks=sorted({offset // 128 for offset in relative if offset is not None}),
                            aux=slots[i + 2], seed_aux=seed[i + 2], zero=slots[i + 3],
                            changed=slots[i:i + 4] != seed[i:i + 4]))
    return records


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short VUO1 header")
    values = HEADER.unpack_from(raw)
    magic, version, test, parameter, count, expected, owned, complete, frame, origin, code = values[:11]
    checks, failures, arm, field, actual, wanted = values[12:18]
    saved = values[25:]
    if (magic, version, test, values[23]) != (0x56554F31, 1, ID, ID) or parameter not in (1, 2):
        raise ValueError("invalid VUO1 identity")
    if (origin != frame + 4096 or origin & 7 or code & 31 or expected != 40 or count > expected
            or len(raw) != HEADER.size + expected * ROW.size):
        raise ValueError("invalid VUO1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, parameter, 0):
        raise ValueError("VUO1 packet differs from the selected mailbox")

    rows = []
    for i in range(count):
        words = ROW.unpack_from(raw, HEADER.size + ROW.size * i)
        span, programmed, aligned, started, completed, ri_before, ri_after = words[:7]
        cell = i if parameter == 1 else expected - i - 1
        round_number = cell // 10
        index = (cell + 2 * round_number) % 10
        case = 9 - index if round_number & 1 else index
        address = origin + 2 * (case // 2)
        if (span, programmed, aligned) != ((320 if case & 1 else 252), address, address & ~7):
            raise ValueError(f"invalid VUO1 schedule at visit {i}")
        registers = dict(zip(REGISTERS[:-1], words[7:21], strict=True))
        first_lo, first_hi, last_lo, last_hi, armed, quiet_end, quiet_current = words[21:28]
        seed, line = words[28:156], words[156:]
        period = [elapsed(last_lo, first_hi) - 1, elapsed(last_hi, first_lo) + 1] if completed else None
        rows.append(dict(visit=i, span=span, displacement=programmed - origin, programmed=programmed,
                         readback=registers["origin"], aligned=aligned, registers=registers,
                         started=started, completed=completed, ri=[ri_before, ri_after], armed=armed,
                         first_edge=[first_lo, first_hi], last_edge=[last_lo, last_hi],
                         quiet_end=quiet_end, quiet_current=quiet_current, nine_lines_count=period,
                         seed=snapshot(seed), line=snapshot(line), groups=groups(line, seed, frame, aligned)))
    return dict(id=test, parameter=parameter, count=count, expected=expected, complete=complete, owned=owned,
                frame=frame, origin=origin, code=code, checks=checks, failures=failures, elapsed_count=values[24],
                first_failure=dict(arm=arm, field=field, actual=actual, expected=wanted) if failures else None,
                saved=dict(zip(REGISTERS, saved[:15], strict=True)),
                restored=dict(zip(REGISTERS, saved[15:30], strict=True)),
                original=snapshot(saved[30:158]), restored_line=snapshot(saved[158:286]),
                mailbox=mailbox, rows=rows)


def passed(report):
    mailbox = report["mailbox"]
    return (report["count"] == report["expected"] and report["complete"] and not report["owned"]
            and not report["failures"] and (mailbox is None or mailbox["result"][0] == 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="save raw slots, source positions and timing")
    parser.add_argument("--check", action="store_true", help="require a complete passing guest verdict")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (ValueError, OSError) as error:
        parser.error(str(error))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"VUO1 {report['count']}/{report['expected']} visits, {report['failures']} failed checks")
    if report["first_failure"]:
        print(report["first_failure"])
    for row in report["rows"]:
        bank_blocks = [Counter(block for group in row["groups"] if group["bank"] == bank
                               for block in group["source_blocks"]) for bank in (0, 1)]
        print(f"{row['visit']:>2} +{row['displacement']} H={row['span']} "
              f"origin={row['readback']:#x} aligned={row['aligned']:#x} "
              f"groups lower/upper={list(map(dict, bank_blocks))} "
              f"nine lines={row['nine_lines_count']} Count")
    return int(args.check and not passed(report))


if __name__ == "__main__":
    raise SystemExit(main())
