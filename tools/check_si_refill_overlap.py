"""Decode SFO1's phase-matched first load and second-miss spacing cuts."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_index_restart import cycles, launch_phase, relative
    from .check_si_serial_sp_fetch import decode as decode_sp_fetch
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_index_restart import cycles, launch_phase, relative
    from check_si_serial_sp_fetch import decode as decode_sp_fetch
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s15I")
ROWS = {1: struct.Struct(">42I"), 2: struct.Struct(">43I")}
GAPS = (0, 16, *range(20, 30), 32)
COMPACT_GAPS = (0, 22, 23, 32)
SHAPES = ("dirty", "clean", "hot")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SFO1 header")
    (magic, version, profile, expected, count, flags, origin, stride,
     code, first_pc, second_pc, target, victim, prime, elapsed, status) = HEADER.unpack_from(data)
    row = ROWS.get(version)
    if magic != b"SFO1" or row is None or stride != row.size or profile not in (1, 2, 3):
        raise ValueError("Unknown SFO1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2871, profile, 0):
        raise ValueError("SFO1 mailbox selection mismatch")
    compact = profile == 3
    phases = 3 if compact else 6
    gaps = COMPACT_GAPS if compact else GAPS
    schedule = list(product(range(len(SHAPES)), range(phases), range(2), (None, *gaps)))
    if profile == 2:
        schedule.reverse()
    end = HEADER.size + count * stride
    if expected != len(schedule) or count > expected or len(data) < end:
        raise ValueError("Invalid SFO1 packet length")
    fetch = None
    if len(data) > end:
        if not compact or not data[end:].startswith(b"SFE1"):
            raise ValueError("Unknown SFO1 packet suffix")
        fetch = decode_sp_fetch(data[end:])
    rows = []
    for i, w in enumerate(row.iter_unpack(data[HEADER.size:end])):
        order, phase, shape, arm, cut, bad, clocks, backing, pif_word, settled = w[:10]
        gap = w[40] if cut == 2 else None
        if (shape, phase, arm, gap) != schedule[i] or order != (profile == 2):
            raise ValueError(f"Incorrect SFO1 visit at row {i}")
        if w[11] != origin or cut != (1 if gap is None else 2):
            raise ValueError(f"Incorrect SFO1 origin or cut at row {i}")
        stamps = w[22:28]
        if not bad & 2 and (launch_phase(stamps[:3], origin) != phase or cycles(stamps) != clocks):
            raise ValueError(f"Incorrect SFO1 CPU clocks at row {i}")
        lo, hi = w[16:18]
        rows.append(dict(shape=SHAPES[shape], phase=phase, independent=bool(arm), gap=gap,
                         clocks=clocks, flags=bad, backing=[backing, w[41]], pif_word=pif_word,
                         settled=settled, setup=w[10], prime=w[12], edge=[lo, hi], ri=w[18:20],
                         offer=w[20:22], stamps=stamps, status=w[28:31], values=w[31:34],
                         tags_before=w[34:37], tags_after=w[37:40],
                         cached_first=w[42] if version == 2 else None,
                         age=[relative(stamps[2], hi), relative(stamps[2], lo)]))
    return dict(version=version, profile=profile, phases=phases, gaps=gaps,
                expected=expected, count=count, flags=flags, origin=origin,
                code=code, first_pc=first_pc, second_pc=second_pc, target=target, victim=victim,
                prime=prime, elapsed=elapsed, initial_status=status, mailbox=mailbox, rows=rows, sp_fetch=fetch)


def contrasts(packet):
    rows = {(r["shape"], r["phase"], r["independent"], r["gap"]): r for r in packet["rows"]}
    for shape, phase, gap in product(SHAPES, range(packet["phases"]), packet["gaps"]):
        cohort = [rows.get((shape, phase, independent, cut))
                  for cut in (None, gap) for independent in (False, True)]
        if any(r is None for r in cohort):
            continue
        lo = max(r["age"][0] for r in cohort)
        hi = min(r["age"][1] for r in cohort)
        a, b, c, d = [r["clocks"] for r in cohort]
        yield dict(shape=shape, phase=phase, gap=gap, age=[lo, hi], matched=lo <= hi,
                   first=[a, b], total=[c, d], second=[c - a, d - b],
                   dependent_minus_independent=[a - b, c - d, (c - a) - (d - b)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing console result")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet))
        print(json.dumps(packet, indent=2))
        if args.check:
            if packet["count"] != packet["expected"] or packet["flags"]:
                raise ValueError("SFO1 fixture failed")
            if not all(c["matched"] for c in packet["contrasts"]):
                raise ValueError("SFO1 opening cohorts do not overlap")
            if packet["mailbox"]:
                kind, value, lo, hi = packet["mailbox"]["result"]
                if kind not in (1, 3, 8, 9, 10) or not lo <= value <= hi:
                    raise ValueError("SFO1 guest verdict failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
