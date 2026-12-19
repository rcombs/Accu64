#!/usr/bin/env python3
"""Decode SPC2 and reconstruct matched CPU and SP contrasts."""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from scope_mailbox import decode as mailbox

MASK = (1 << 32) - 1
BANK = 0x10000
SIG0 = 0x80
SLOTS = (40, 64, 76, *range(84, 105, 2), 120)
MARKS = (60, 64, 68, 72, 76, 80, 84, 88)
SCORE_SLOTS = (88, 96)
MODES = ("dry", "read8", "read16", "write8", "marker")
TAGS = ("resident", "clean")
SOURCES = (0x522840, 0x722840)
HEADER = struct.Struct(">4s41I")
ROW = struct.Struct(">58I")
HEADER_KEYS = """version expected complete stride flags code demand_pc release_pc live_address
                 sp_start offer marker sp_break demand alias local scan command beam control h_start
                 v_start h_sync leap mi_version mapping elapsed""".split()
DEVICE_KEYS = "type id delay address_select maker bank_before bank_after".split()
SP_KEYS = "status pc mem dram rd wr".split()
CLOCK_KEYS = """address seed entry release_word expect_irq previous beam edge_lo edge_hi
                release_lo release_hi load_lo load_hi value
                negative_lo negative_hi positive_lo positive_hi cause
                tag_before tag_after saved_lo saved_hi reserved""".split()
CELLS = len(SLOTS) * (len(MODES) - 1) * len(TAGS)
PER_PLACE = CELLS + len(MARKS)
PER_VISIT = len(SOURCES) * PER_PLACE


def fields(keys, values):
    return dict(zip(keys, values, strict=True))


def expected_arm(index, compact):
    if compact:
        phase, cell = divmod(index, 4)
        mode, tag = divmod(cell, 2)
        return 0, 0, phase, SCORE_SLOTS[phase], mode, tag
    order, position = divmod(index, PER_VISIT)
    if order:
        position = PER_VISIT - 1 - position
    place, local = divmod(position, PER_PLACE)
    if local >= CELLS:
        phase = local - CELLS
        return order, place, phase, MARKS[phase], 4, 0
    group, tag = divmod(local, len(TAGS))
    phase, mode = divmod(group, len(MODES) - 1)
    return order, place, phase, SLOTS[phase], mode, tag


def decode(data):
    parameter = None
    if data[:4] == b"ASMB":
        info, data = mailbox(data)
        parameter = info["parameter"]
        if (info["status"], info["id"]) != (0, 1596) or parameter not in (0, 1):
            raise ValueError("Expected the #1596 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SPC2 header")
    magic, *words = HEADER.unpack_from(data)
    report = fields(HEADER_KEYS, words[:27])
    if (magic, report["version"], report["stride"]) != (b"SPC2", 1, ROW.size):
        raise ValueError("Unexpected SPC2 layout")
    compact = report["expected"] == 8
    if (not compact and report["expected"] != 2 * PER_VISIT) or (parameter is not None and parameter != int(not compact)):
        raise ValueError("Unexpected SPC2 layout")
    if report["complete"] > report["expected"] or len(data) != HEADER.size + ROW.size * report["complete"]:
        raise ValueError("Invalid SPC2 packet length")
    report["devices"] = [fields(DEVICE_KEYS, words[27:34]), fields(DEVICE_KEYS, words[34:41])]
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if raw[:6] != expected_arm(index, compact):
            raise ValueError(f"Unexpected SPC2 reciprocal order at record {index}")
        order, place, phase, slots, mode, tag, flags, before_ri, after_ri = raw[:9]
        rows.append(dict(visit=order, place=place, source=SOURCES[place], phase=phase, slots=slots,
                         mode=MODES[mode], tag=TAGS[tag], flags=flags,
                         ri_before=before_ri, ri_after=after_ri,
                         before=fields(SP_KEYS, raw[9:15]), after=fields(SP_KEYS, raw[15:21]),
                         pending=raw[21], ack=raw[22], mi=raw[23:25], polls=raw[25],
                         dpc=raw[26:30], clock=fields(CLOCK_KEYS, raw[30:54]),
                         prime=fields(("lo", "hi", "source", "demand"), raw[54:58])))
    report["rows"] = rows
    return report


def delta(end, start):
    return (end - start) & MASK


def duration(row):
    clock = row["clock"]
    return delta(clock["load_hi"], clock["load_lo"])


def cpu_open(row):
    c = row["clock"]
    return delta(c["load_lo"], c["release_hi"]), delta(c["load_lo"], c["release_lo"])


def beam_age(row):
    c = row["clock"]
    return delta(c["release_lo"], c["edge_hi"]), delta(c["release_hi"], c["edge_lo"])


def retirement(row):
    c = row["clock"]
    lower = delta(c["negative_lo"], c["release_hi"]) if c["negative_hi"] else 0
    return lower, delta(c["positive_hi"], c["release_lo"])


def intersect(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def common_interval(a, b):
    return (max(a[0], b[0]), min(a[1], b[1])) if intersect(a, b) else None


def difference(a, b):
    return a[0] - b[1], a[1] - b[0]


def compare(a, b):
    launch_a = a["clock"]["reserved"] or a["ri_before"]
    launch_b = b["clock"]["reserved"] or b["ri_before"]
    return dict(
        flags=(a["flags"], b["flags"]),
        open_a=cpu_open(a), open_b=cpu_open(b),
        age_a=beam_age(a), age_b=beam_age(b),
        opening_overlap=intersect(cpu_open(a), cpu_open(b)),
        beam_overlap=intersect(beam_age(a), beam_age(b)),
        same_field=(a["clock"]["beam"] & 1) == (b["clock"]["beam"] & 1),
        ri_at_launch=(launch_a, launch_b),
        same_ri=(launch_a, a["ri_after"]) == (launch_b, b["ri_after"]),
        same_start_bank=((launch_a ^ launch_b) & BANK) == 0,
        cpu_count=duration(a) - duration(b),
        sp_count=difference(retirement(a), retirement(b)),
        busy_polls=a["polls"] - b["polls"],
    )


def contrasts(rows):
    paired = {}
    markers = []
    for row in rows:
        if row["mode"] == "marker":
            c = row["clock"]
            markers.append(dict(visit=row["visit"], place=row["place"], slots=row["slots"],
                                read_lo=cpu_open(row),
                                read_hi=(delta(c["load_hi"], c["release_hi"]),
                                         delta(c["load_hi"], c["release_lo"])),
                                signal=bool(c["value"] & SIG0), status=c["value"], flags=row["flags"]))
            continue
        paired[row["visit"], row["place"], row["phase"], row["mode"], row["tag"]] = row

    comparisons = []
    for (visit, place, phase, mode, tag), row in paired.items():
        common = dict(visit=visit, place=place, phase=phase, slots=row["slots"], mode=mode, tag=tag)
        dry = paired.get((visit, place, phase, "dry", tag))
        hot = paired.get((visit, place, phase, mode, "resident"))
        sibling = paired.get((visit, 0, phase, mode, tag))
        reciprocal_hot = paired.get((1 - visit, place, phase, mode, "resident"))
        short_read = paired.get((visit, place, phase, "read8", tag))
        pairs = (("live-minus-dry", dry if mode != "dry" else None),
                 ("clean-minus-resident", hot if tag == "clean" else None),
                 ("clean-minus-reciprocal-resident", reciprocal_hot if tag == "clean" else None),
                 ("read16-minus-read8", short_read if mode == "read16" else None),
                 ("remote-minus-sibling", sibling if place == 1 else None))
        for name, other in pairs:
            if other:
                comparisons.append(dict(common, comparison=name, **compare(row, other)))
    return dict(markers=markers, comparisons=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--contrasts", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    rows = result.pop("rows")
    result["row_flags"] = Counter(row["flags"] for row in rows)
    if args.rows:
        result["rows"] = rows
    if args.contrasts:
        result.update(contrasts(rows))
    print(json.dumps(result, indent=2))
    return args.check and (result["flags"] or result["complete"] != result["expected"] or any(r["flags"] for r in rows))


if __name__ == "__main__":
    raise SystemExit(bool(main()))
