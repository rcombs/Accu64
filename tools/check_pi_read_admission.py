#!/usr/bin/env python3
"""Decode PRC2 outbound CPU response and PI interrupt timing."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_source import HEADER, MODES, ROW, decode_row, elapsed
from scope_mailbox import decode as decode_mailbox

ACCESS = ("word", "refill", "hit")
OBSERVERS = ("load", "mi", "cause")
PADS = (0, 1, 7, 8, 9, 13, 14, 15, 16, 17, 24)
CONTROLS = (0, 8, 16)
COMPACT = (0, 8, 13, 14, 16)
EXTENSION = Struct(">2I")
TIMING = Struct(">4I")
ADMISSION_ROW = Struct(">37I")


def count_phase(origin, stamp, witness):
    return (2 * (elapsed(stamp, origin) % 3) + witness) % 6


def schedule(parameter):
    full = parameter != 0
    cells = [(site, mode, pad, 0, access)
             for site, pads in enumerate((PADS if full else COMPACT, CONTROLS if full else (0,)))
             for pad in pads for access in range(len(ACCESS)) for mode in range(len(MODES))]
    cells += [(site, mode, 0, observer, 0)
              for observer in (1, 2) for site in range(2) for mode in range(len(MODES))]
    for visit in (1, 0) if parameter == 4 else (0, 1):
        yield from ((visit, *cell) for cell in (reversed(cells) if visit else cells))


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"]) not in ((2524, 3), (2524, 4), (2866, 0)) or mailbox["status"]:
            raise ValueError("expected an outbound admission mailbox")
    timing_start = HEADER.size + EXTENSION.size
    if len(raw) < timing_start:
        raise ValueError("truncated PRC2 header")
    (magic, version, parameter, count, expected, stride, flags, code, offer_pc, load_pc,
     cpu, same, other, remote, sink, rom, initial_ri, final_ri, control, h_start, v_start,
     rom_first, rom_last, saved_first, saved_last, restored_first, restored_last) = HEADER.unpack_from(raw)
    origin, duration = EXTENSION.unpack_from(raw, HEADER.size)
    if magic != 0x50524332 or version not in (1, 2) or stride != ADMISSION_ROW.size or parameter not in (0, 3, 4):
        raise ValueError("inconsistent PRC2 header")
    row_start = timing_start + (2 * TIMING.size if version == 2 else 0)
    visits = list(schedule(parameter))
    if (expected != len(visits) or count > expected or len(raw) != row_start + count * stride
            or (mailbox and parameter != mailbox["parameter"])):
        raise ValueError("incorrect PRC2 schedule size")

    rows = []
    for sequence, values in enumerate(ADMISSION_ROW.iter_unpack(raw[row_start:])):
        visit, site, mode, pad, observer = values[:5]
        access, opening, cause = values[ROW.size // 4:]
        if (visit, site, mode, pad, observer, access) != visits[sequence]:
            raise ValueError(f"incorrect PRC2 schedule at row {sequence}")
        r = decode_row(values[:ROW.size // 4], irq_mask=0x400 if observer == 2 else 0x10)
        launch = r["offer"]
        r.update(sequence=sequence, access=ACCESS[access], observer=OBSERVERS[observer],
                 opening_cpu=opening if observer == 0 else None, cause=cause)
        if r["done"]:
            r["launch_phase"] = count_phase(origin, launch[2], elapsed(launch[1], launch[0]) - 1)
            r["offer_from_ri"] = [elapsed(launch[2], r["edge"][1]), elapsed(launch[3], r["edge"][0])]
            if observer == 0:
                r["opening_phase"] = count_phase(origin, r["tap"][2], r["tap_halves"][0])
                r["return_phase"] = count_phase(origin, r["tap"][3], r["tap_halves"][1])
        rows.append(r)
    report = dict(magic="PRC2", version=version, parameter=parameter, count=count, expected=expected, flags=flags,
                  code=code, offer_pc=offer_pc, load_pc=load_pc, cpu=cpu, sources=[same, other, remote],
                  sink=sink, rom=rom, initial_ri=initial_ri, final_ri=final_ri, control=control,
                  h_start=h_start, v_start=v_start, rom_words=[rom_first, rom_last],
                  saved_dmem=[saved_first, saved_last], restored_dmem=[restored_first, restored_last],
                  origin=origin, elapsed=duration, mailbox=mailbox, rows=rows)
    if version == 2:
        report["timing"] = dict(load=TIMING.unpack_from(raw, timing_start),
                                irq=TIMING.unpack_from(raw, timing_start + TIMING.size))
    return report


def summarize(packet):
    groups = defaultdict(dict)
    for row in packet["rows"]:
        key = tuple(row[k] for k in ("visit", "site", "delay_cpu", "access", "observer"))
        groups[key][row["mode"]] = row
    for (visit, site, pad, access, observer), group in sorted(groups.items()):
        arms = list(group.values())
        matched = (len(arms) == len(MODES) and all(r["done"] and r["launch_phase"] == visit for r in arms)
                   and max(r["offer_from_ri"][0] for r in arms) <= min(r["offer_from_ri"][1] for r in arms))
        result = dict(visit=visit, site=site, pad=pad, access=access, observer=observer,
                      matched=matched, rows={key: row["sequence"] for key, row in group.items()})
        if observer == "load":
            result["opening_cpu"] = {mode: row["opening_cpu"] for mode, row in group.items()}
            result["opening_phase"] = {mode: row.get("opening_phase") for mode, row in group.items()}
            result["return_phase"] = {mode: row.get("return_phase") for mode, row in group.items()}
            result["spans"] = {mode: row["clocks"] for mode, row in group.items()}
            if matched and len(set(result["opening_cpu"].values())) == 1:
                for mode in ("rd-len", "wr-len"):
                    result[f"{mode}_minus_sham"] = group[mode]["clocks"] - group["sham"]["clocks"]
        else:
            result["irq_age"] = {mode: row["irq_age"] for mode, row in group.items()}
        yield result


def passing_result(result):
    """Check a result row or the optional mailbox that contains it."""
    if result is None:
        return True
    if isinstance(result, dict):
        result = result["result"]
    kind, observed, lower, upper = result
    if kind == 1:
        return observed == lower
    observed, lower, upper = [(value ^ 0x80000000) - 0x80000000 for value in (observed, lower, upper)]
    return kind == 8 and lower <= observed <= upper


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["cohorts"] = list(summarize(p))
        if args.summary:
            del p["rows"]
        print(json.dumps(p))
        if args.check:
            if p["flags"] or p["count"] != p["expected"]:
                raise ValueError(f"PRC2 flags {p['flags']:#x}, completed {p['count']}/{p['expected']}")
            for group, result in p.get("timing", {}).items():
                if not passing_result(result):
                    raise ValueError(f"PRC2 {group} timing result {result}")
            if p["mailbox"] and not passing_result(p["mailbox"]["result"]):
                raise ValueError(f"PRC2 mailbox result {p['mailbox']['result']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
