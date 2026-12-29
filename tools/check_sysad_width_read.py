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
SP_WITNESS = struct.Struct(">11I")
SINKS = ("DMEM", "RDRAM")
WIDTHS = ("NOP", "SW", "SD")
READS = ("ALU", "MI_VERSION", "open RAM", "closed RAM", "IMEM", "SP_STATUS",
         "MI_VERSION independent", "IMEM independent", "SP_STATUS independent")
DEPENDENT_READS = ("MI_VERSION", "open RAM", "IMEM", "SP_STATUS")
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
    row_end = HEADER.size + header["count"] * ROW.size
    extended = header["version"] == 3
    trailer = SP_WITNESS.size if extended and (header["count"] or len(raw) != HEADER.size) else 0
    if ((header["magic"], header["stride"]) != (0x53575231, ROW.size)
            or header["version"] not in (2, 3)
            or header["profile"] not in ((0, 3, 4, 5, 6) if extended else (0, 1, 2))
            or header["count"] > header["expected"]
            or len(raw) != row_end + trailer
            or mailbox and mailbox["parameter"] != header["profile"]):
        raise ValueError("Invalid SWR1 packet layout")
    rows = []
    for offset in range(HEADER.size, row_end, ROW.size):
        values = ROW.unpack_from(raw, offset)
        sink, gap, width, read, flags, origin, phase, address, successor = values[:9]
        if (sink >= len(SINKS) or gap not in GAPS or width >= len(WIDTHS)
                or read >= (len(READS) if extended else 4) or phase >= 6):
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
    packet = dict(header=header, mailbox=mailbox, rows=rows)
    if trailer:
        status, final_status, *imem = SP_WITNESS.unpack_from(raw, row_end)
        packet["sp_witness"] = dict(status=status, final_status=final_status,
                                    saved=imem[:3], seeded=imem[3:6], restored=imem[6:])
    return packet


def matched(rows):
    edges = [r["bank_age"] for r in rows]
    return (all(r["bank"][2] == rows[0]["bank"][2] for r in rows)
            and max(x[0] for x in edges) <= min(x[1] for x in edges))


def group_rows(packet):
    cells = defaultdict(dict)
    for row in packet["rows"]:
        cell = (row["sink"], row["gap"], row["phase"])
        arm = (row["width"], row["read"])
        if arm in cells[cell]:
            raise ValueError(f"Duplicate SWR1 arm {cell} {arm}")
        cells[cell][arm] = row
    return cells


def compare(packet):
    comparisons = []
    for (sink, gap, phase), rows in sorted(group_rows(packet).items()):
        for read in DEPENDENT_READS:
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


def read_waits(packet):
    waits = []
    for (sink, gap, phase), rows in sorted(group_rows(packet).items()):
        for read in DEPENDENT_READS:
            keys = (("NOP", "ALU"), ("NOP", read), ("NOP", f"{read} independent"))
            if not all(key in rows for key in keys):
                continue
            shams = [rows[key] for key in keys]
            alu, dependent, independent = (r["clocks"] for r in shams)
            waits.append(dict(sink=sink, gap=gap, phase=phase, read=read, matched=matched(shams),
                              dependent=dependent - alu, before_dependency=independent - alu,
                              dependency_difference=dependent - independent))
    return waits


def translations(interactions):
    """Compare target(gap) to MI_VERSION(gap + shift) over measured gaps."""
    curves = defaultdict(dict)
    for row in interactions:
        if row["matched"]:
            key = row["sink"], row["width"], row["phase"], row["read"]
            curves[key][row["gap"]] = row["interaction"]
    output = []
    for (sink, width, phase, read), target in sorted(curves.items()):
        if read == "MI_VERSION":
            continue
        reference = curves.get((sink, width, phase, "MI_VERSION"), {})
        fits = []
        for shift in range(-max(GAPS), max(GAPS) + 1):
            visits = [(gap, value, reference[gap + shift]) for gap, value in target.items()
                      if gap + shift in reference]
            active = sum(bool(actual or control) for _, actual, control in visits)
            if active and all(actual == control for _, actual, control in visits):
                fits.append(dict(shift=shift, compared=len(visits), active=active))
        output.append(dict(sink=sink, width=width, phase=phase, read=read, fits=fits))
    return output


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
        packet["read_waits"] = read_waits(packet)
        packet["translations"] = translations(packet["interactions"])
        packets.append(packet)
        print(f"{file}: SWR1 {head['count']}/{head['expected']} visits, "
              f"flags {head['flags']:#x}, result {mailbox['result'] if mailbox else 'raw only'}")
        if args.check and (head["flags"] or head["count"] != head["expected"] or
                           any(not r["matched"] for r in packet["interactions"]) or
                           any(not r["matched"] for r in packet["read_waits"]) or
                           mailbox is None or not passing_result(mailbox)):
            return 1
    if args.json:
        args.json.write_text(json.dumps(packets, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
