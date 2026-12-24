#!/usr/bin/env python3
"""Decode phased outbound PI source-chunk and interrupt observations."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_pi_read_source import HEADER, ROW, decode_row, elapsed
from scope_mailbox import decode as decode_mailbox

SHAPES = ("aligned-8", "aligned-128", "aligned-136", "aligned-256",
          "plus-2", "row-last-8", "aligned-129")
WIDTH_SHAPES = (*SHAPES, *(f"aligned-{size}" for size in (16, 32, 56, 64, 72, 80, 96, 112)))
OBSERVERS = ("load", "mi", "cause")
DMEM_WORDS = 68
EXTRA = Struct(f">{2 + 2 * len(SHAPES) + 2 * DMEM_WORDS}I")
WIDTH_EXTRA = Struct(f">{2 + 2 * len(WIDTH_SHAPES) + 2 * DMEM_WORDS}I")
CHUNK_ROW = Struct(">37I")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        selector = mailbox["id"], mailbox["parameter"]
        scoped = selector[0] == 2524 and 5 <= selector[1] <= 10
        if mailbox["status"] or (selector != (2867, 0) and not scoped):
            raise ValueError("expected a PRC3 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PRC3 packet")
    (magic, version, parameter, count, expected, stride, flags, code, offer_pc, load_pc,
     cpu, _same, _other, _remote, sink, rom, initial_ri, final_ri, control, h_start, v_start,
     rom_first, rom_last, *_legacy_dmem) = HEADER.unpack_from(raw)
    names, extra_layout = (WIDTH_SHAPES, WIDTH_EXTRA) if version == 2 else (SHAPES, EXTRA)
    row_start = HEADER.size + extra_layout.size
    selectors = (0, 5, 6, 7, 8, 9, 10) if version == 2 else (0, 5, 6)
    if (magic != 0x50524333 or version not in (1, 2) or stride != CHUNK_ROW.size or parameter not in selectors
            or count > expected or len(raw) != row_start + count * stride
            or (mailbox and mailbox["parameter"] != parameter)):
        raise ValueError("inconsistent PRC3 layout")

    origin, duration, *extra = extra_layout.unpack_from(raw, HEADER.size)
    details = [dict(name=name, source=extra[2 * i], length=extra[2 * i + 1]) for i, name in enumerate(names)]
    saved, restored = extra[-2 * DMEM_WORDS:-DMEM_WORDS], extra[-DMEM_WORDS:]
    rows = []
    for sequence, fields in enumerate(CHUNK_ROW.iter_unpack(raw[row_start:])):
        shape, opening, cause = fields[ROW.size // 4:]
        observer = fields[4]
        if shape >= len(names) or observer >= len(OBSERVERS) or fields[2] >= 2:
            raise ValueError(f"invalid PRC3 treatment at row {sequence}")
        row = decode_row(fields[:ROW.size // 4], irq_mask=0x400 if observer == 2 else 0x10)
        row.update(sequence=sequence, shape=names[shape], observer=OBSERVERS[observer],
                   opening_cpu=opening if observer == 0 else None, cause=cause, **{
                       field: details[shape][field] for field in ("source", "length")})
        offer = row["offer"]
        if row["done"]:
            row["offer_from_ri"] = [elapsed(offer[2], row["edge"][1]), elapsed(offer[3], row["edge"][0])]
            row["launch_phase"] = (2 * (elapsed(offer[2], origin) % 3) + elapsed(offer[1], offer[0]) - 1) % 6
        rows.append(row)
    return dict(magic="PRC3", version=version, parameter=parameter, count=count, expected=expected, flags=flags,
                code=code, offer_pc=offer_pc, load_pc=load_pc, cpu=cpu, sink=sink, rom=rom,
                origin=origin, elapsed=duration, initial_ri=initial_ri, final_ri=final_ri,
                control=control, h_start=h_start, v_start=v_start, rom_words=[rom_first, rom_last],
                saved=saved, restored=restored, shapes=details, mailbox=mailbox, rows=rows)


def summarize(packet):
    pairs = defaultdict(dict)
    for row in packet["rows"]:
        key = tuple(row[k] for k in ("visit", "shape", "observer", "delay_cpu"))
        group = pairs[key]
        if row["mode"] in group:
            raise ValueError("duplicate PRC3 treatment")
        group[row["mode"]] = row
    for (visit, shape, observer, opening), group in sorted(pairs.items()):
        arms = list(group.values())
        matched = (len(arms) == 2 and all(row["done"] and row["launch_phase"] == visit for row in arms)
                   and max(row["offer_from_ri"][0] for row in arms) <= min(row["offer_from_ri"][1] for row in arms))
        pair = dict(visit=visit, shape=shape, observer=observer, opening=opening, matched=matched,
                    rows={mode: r["sequence"] for mode, r in group.items()})
        if observer == "load":
            if matched and all(r["opening_cpu"] == opening for r in arms):
                pair["rd_minus_sham"] = group["rd-len"]["clocks"] - group["sham"]["clocks"]
        elif "rd-len" in group:
            pair["irq_age"] = group["rd-len"]["irq_age"]
        yield pair


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["pairs"] = list(summarize(p))
        if args.summary:
            del p["rows"]
        print(json.dumps(p))
        if args.check and (p["flags"] or p["count"] != p["expected"] or p["saved"] != p["restored"]
                           or not all(pair["matched"] for pair in p["pairs"]) or not passing_result(p["mailbox"])):
            raise ValueError(f"PRC3 flags {p['flags']:#x}, completed {p['count']}/{p['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
