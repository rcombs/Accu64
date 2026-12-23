"""Decode MIM1 and compare MI read/use timings at shared CPU and beam phases."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
import struct

from check_icache_victim_prime import phase, relative, span
from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">43I")
ROW = struct.Struct(">42I")
SCOUT_ROW = struct.Struct(">41I")
ORIGIN = struct.Struct(">I")
CELLS = (
    "NOP", "VERSION", "INTR", "MASK", "NOP/use", "VERSION/use", "INTR/use", "MASK/use",
    "NOP/context", "MASK/independent SW", "MASK/context", "zero/NOP", "zero/MASK", "zero/MASK/use",
    "NOP/MASK", "MASK/MASK",
)
CONTRASTS = {
    "VERSION added": ((1, 0), (1, -1)),
    "INTR added": ((2, 0), (1, -1)),
    "MASK added": ((3, 0), (1, -1)),
    "MASK minus VERSION": ((3, 1), (1, -1)),
    "MASK minus INTR": ((3, 2), (1, -1)),
    "VERSION immediate use": ((5, 1, 4, 0), (1, -1, -1, 1)),
    "INTR immediate use": ((6, 2, 4, 0), (1, -1, -1, 1)),
    "MASK immediate use": ((7, 3, 4, 0), (1, -1, -1, 1)),
    "MASK context load": ((10, 8), (1, -1)),
    "MASK dependent delay-slot SW": ((10, 9), (1, -1)),
    "zero command added": ((11, 0), (1, -1)),
    "zero before MASK": ((12, 3), (1, -1)),
    "zero before MASK/use": ((13, 7), (1, -1)),
    "zero/MASK interaction": ((12, 11, 3, 0), (1, -1, -1, 1)),
    "adjacent MASK interaction": ((15, 14, 3, 0), (1, -1, -1, 1)),
}


def ordered(full):
    phases = range(6) if full else (0, 3)
    schedule = list(product(range(2), range(len(CELLS)), phases))
    for visit in range(2):
        for mode, cell, requested in reversed(schedule) if visit else schedule:
            yield visit, mode, cell, requested


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated MIM1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    legacy = version == 1 and stride in (ROW.size, SCOUT_ROW.size) and profile in (0, 1)
    guarded = version == 2 and stride == ROW.size and profile == 2
    if magic != 0x4d494d31 or not (legacy or guarded):
        raise ValueError("Invalid MIM1 layout")
    schedule = list(ordered(profile))
    end = HEADER.size + complete * stride
    if expected != len(schedule) or complete > expected or len(raw) != end + (ORIGIN.size if guarded else 0):
        raise ValueError("Invalid MIM1 visit count")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (2458, profile, "MIM1"):
        raise ValueError("Invalid MIM1 mailbox selection")
    origin = ORIGIN.unpack_from(raw, end)[0] if guarded else None
    keys = ("code", "open_pc", "load_pc", "branch_pc", "sink", "mi_version", "mask_saved", "mask_live",
            "mask_restored", "vi_control", "vi_width", "horizontal", "vertical", "status", "vi_compare")
    gate = [h[i:i + 5] for i in range(23, 43, 5)]
    rows = []
    row_format = ROW if stride == ROW.size else SCOUT_ROW
    for index, w in enumerate(row_format.iter_unpack(raw[HEADER.size:end])):
        visit, mode, cell, requested, cycles, row_flags = w[:6]
        if (visit, mode, cell, requested) != schedule[index]:
            raise ValueError(f"Unexpected MIM1 visit at row {index}")
        s = w[17:]
        stamp, edge = s[5:11], s[13:15]
        raw_phase = phase(stamp)
        actual = raw_phase
        if guarded and raw_phase is not None:
            # A 32-bit Count wrap adds two CPU clocks modulo six.
            actual = (raw_phase + 2 * (stamp[2] < origin) - 2 * (origin % 3)) % 6
        rows.append(dict(visit=visit, mode=mode, cell=cell, requested=requested, cycles=cycles, flags=row_flags,
                         before=w[6:10], after=w[10:14], backing=w[14:16], guards=w[16], close_pc=s[0],
                         prefix=s[4], stamp=stamp, values=s[11:13], edge=edge, beam=s[15:17], itags=s[17:19],
                         dtags=s[21:23], context=s[23], worker_backing=s[24] if len(s) > 24 else None,
                         actual_phase=actual, raw_phase=raw_phase, raw_request=s[3],
                         age=(relative(stamp[2], edge[1]), relative(stamp[2], edge[0])),
                         count=relative(stamp[3], stamp[2])))
    return dict(zip(keys, h[8:23])) | dict(rows=rows, complete=complete, expected=expected, flags=flags,
                elapsed_count=elapsed, full=int(bool(profile)), profile=profile, phase_origin=origin,
                gate=gate, mailbox=mailbox)


def opening(rows):
    lo = max(r["age"][0] for r in rows)
    hi = min(r["age"][1] for r in rows)
    return (lo, hi) if lo <= hi else None


def compare(rows):
    openings = defaultdict(lambda: defaultdict(list))
    for r in rows:
        if not r["flags"] and r["actual_phase"] is not None:
            openings[r["visit"], r["mode"], r["actual_phase"]][r["cell"]].append(r)
    signed = []
    for (visit, mode, actual), cells in openings.items():
        for name, (slots, signs) in CONTRASTS.items():
            for samples in product(*(cells[slot] for slot in slots)):
                aperture = opening(samples)
                if aperture is not None:
                    signed.append(dict(contrast=name, visit=visit, mode=mode, actual_phase=actual,
                        age=aperture, cycles=sum(s * r["cycles"] for s, r in zip(signs, samples)),
                        count=sum(s * r["count"] for s, r in zip(signs, samples))))
    return signed


def pending_differences(rows):
    matches = defaultdict(lambda: defaultdict(list))
    for r in rows:
        if not r["flags"] and r["actual_phase"] is not None:
            matches[r["visit"], r["cell"], r["actual_phase"]][r["mode"]].append(r)
    signed = []
    for (visit, cell, actual), states in matches.items():
        for clear, pending in product(states[0], states[1]):
            aperture = opening((clear, pending))
            if aperture is not None:
                signed.append(dict(visit=visit, cell=cell, actual_phase=actual, age=aperture,
                    cycles=pending["cycles"]-clear["cycles"], count=pending["count"]-clear["count"]))
    return signed


def check(data, signed, differences):
    phases = 6 if data["full"] else 2
    if data["complete"] != data["expected"] or data["flags"] or data["mask_restored"] != data["mask_saved"]:
        raise ValueError("MIM1 setup, visits or cleanup failed")
    if any(r["flags"] or r["actual_phase"] is None for r in data["rows"]):
        raise ValueError("MIM1 row acquisition failed")
    if data["profile"] == 2 and any(r["actual_phase"] != r["requested"] for r in data["rows"]):
        raise ValueError("MIM1 missed a DPC-referenced opening phase")
    if len(signed) != 4 * phases * len(CONTRASTS) or len(differences) != 2 * phases * len(CELLS):
        raise ValueError("MIM1 openings do not cover all matched apertures")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require complete visits and matching apertures")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        signed = compare(data["rows"])
        differences = pending_differences(data["rows"])
        if args.check:
            check(data, signed, differences)
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=signed,
                                  pending_minus_clear=differences)))
        else:
            print(f"{path}: {data['complete']}/{data['expected']} visits, flags {data['flags']:#x}, "
                  f"{data['elapsed_count'] / 46875:.3f} ms")
            if data["phase_origin"] is not None:
                print(f"  DPC Count origin {data['phase_origin']:#010x}")
            for mode, title in enumerate(("VI clear", "VI pending")):
                print(f"  {title}")
                for cell, name in enumerate(CELLS):
                    rows = [r for r in data["rows"] if (r["mode"], r["cell"]) == (mode, cell)]
                    if rows:
                        print(f"    {name:20} {span([r['cycles'] for r in rows]):>7} CPU clocks "
                              f"{span([r['count'] for r in rows]):>6} Count, "
                              f"flags {','.join(hex(x) for x in sorted({r['flags'] for r in rows}))}")
            print(f"  {len(signed)} matched contrasts")


if __name__ == "__main__":
    main()
