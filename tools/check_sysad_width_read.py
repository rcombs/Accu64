#!/usr/bin/env python3
"""Decode SWR1 fixed cached store-to-read timing and factorial controls."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">34I")
ROW = struct.Struct(">35I")
SINKS = ("DMEM", "RDRAM")
WIDTHS = ("NOP", "SW", "SD")
READS = ("ALU", "MI_VERSION", "open RAM", "closed RAM")
GAPS = range(17)


def elapsed(new, old):
    return (new - old) & 0xffffffff


def half(stamps):
    return elapsed(stamps[1], stamps[0]) - 1


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4061, 0, "SWR1"):
            raise ValueError("Expected an SWR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWR1 header")
    fields = ("magic version stride expected count flags profile origin code store slots elapsed "
              "pending_before pending_after").split()
    header = dict(zip(fields, HEADER.unpack_from(raw)[:len(fields)], strict=True))
    if ((header["magic"], header["version"], header["stride"]) != (0x53575231, 2, ROW.size)
            or header["profile"] not in (0, 1, 2)
            or header["count"] > header["expected"]
            or len(raw) != HEADER.size + header["count"] * ROW.size
            or mailbox and mailbox["parameter"] != header["profile"]):
        raise ValueError("Invalid SWR1 packet layout")
    rows = []
    for offset in range(HEADER.size, len(raw), ROW.size):
        values = ROW.unpack_from(raw, offset)
        sink, gap, width, read, flags, origin, phase, address, successor = values[:9]
        if sink >= len(SINKS) or gap not in GAPS or width >= len(WIDTHS) or read >= len(READS) or phase >= 6:
            raise ValueError(f"Invalid SWR1 key at byte {offset}")
        low, high, before, after = values[11:15]
        stamp = values[15:21]
        clocks = 2 * elapsed(stamp[3], stamp[0]) + half(stamp[3:]) - half(stamp)
        rows.append(dict(sink=SINKS[sink], gap=gap, width=WIDTHS[width], read=READS[read], flags=flags,
                         origin=origin, phase=phase, address=address, successor=successor,
                         bank=(low, high, before, after),
                         bank_age=(elapsed(stamp[0], high), elapsed(stamp[0], low)),
                         stamps=stamp, halves=(half(stamp), half(stamp[3:])), clocks=clocks,
                         value=values[21], primers=values[22:24], tags=values[24:29], settled=values[29:]))
    return dict(header=header, mailbox=mailbox, rows=rows)


def matched(rows):
    edges = [r["bank_age"] for r in rows]
    return (all(r["bank"][2] == rows[0]["bank"][2] for r in rows)
            and max(x[0] for x in edges) <= min(x[1] for x in edges))


def compare(packet):
    cells = defaultdict(dict)
    for row in packet["rows"]:
        cell = (row["sink"], row["gap"], row["phase"])
        arm = (row["width"], row["read"])
        if arm in cells[cell]:
            raise ValueError(f"Duplicate SWR1 arm {cell} {arm}")
        cells[cell][arm] = row
    comparisons = []
    for (sink, gap, phase), rows in sorted(cells.items()):
        for read in READS[1:3]:
            for width in WIDTHS[1:]:
                arms = (("NOP", "ALU"), (width, "ALU"), ("NOP", read), (width, read))
                if not all(key in rows for key in arms):
                    continue
                fixtures = [rows[key] for key in arms]
                sham, store, load, both = (r["clocks"] for r in fixtures)
                comparisons.append(dict(sink=sink, gap=gap, phase=phase, read=read, width=width,
                                        matched=matched(fixtures), clocks=(sham, store, load, both),
                                        interaction=both - store - load + sham))
    return comparisons


def first_zero(interactions):
    grouped = defaultdict(lambda: defaultdict(dict))
    for cell in interactions:
        if cell["matched"]:
            key = cell["sink"], cell["read"], cell["width"]
            grouped[key][cell["gap"]][cell["phase"]] = cell["interaction"]
    return [
        dict(sink=key[0], read=key[1], width=key[2],
             by_phase=[next((gap for gap, phases in sorted(cuts.items()) if phases.get(phase) == 0), None)
                       for phase in range(6)],
             all_phases=next((gap for gap, phases in sorted(cuts.items())
                              if len(phases) == 6 and all(value == 0 for value in phases.values())), None))
        for key, cuts in sorted(grouped.items())
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packets = []
    for file in args.packets:
        packet = decode(file.read_bytes())
        head, mailbox = packet["header"], packet["mailbox"]
        packet["interactions"] = compare(packet)
        packet["first_zero"] = first_zero(packet["interactions"])
        packets.append(packet)
        print(f"{file}: SWR1 {head['count']}/{head['expected']} visits, "
              f"flags {head['flags']:#x}, result {mailbox['result'] if mailbox else 'raw only'}")
        if args.check and (head["flags"] or head["count"] != head["expected"] or
                           any(not r["matched"] for r in packet["interactions"]) or
                           mailbox is None or not passing_result(mailbox)):
            return 1
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
