#!/usr/bin/env python3
"""Decode RZA1 and compare phase-matched retained depth draws."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">22I")
ROW = Struct(">63I")
TREATMENTS = [
    *((8, shift, shift) for shift in range(0, 64, 8)),
    # Keep the two single-surface identifiers for the archived scouts.
    (1, 0, 0), (2, 0, 0), (16, 0, 0), (8, 32, 0), (8, 0, 32),
]
SHAPES = ((12, 12, 92, 32), (136, 16, 96, 36), (16, 70, 112, 40), (140, 76, 88, 34))
DEVICES = ("sp", "ai_len", "ai_status", "pi", "si", "ri")


def elapsed(end, start):
    return (end - start + 0x80000000) % 0x100000000 - 0x80000000


def interval(end, start):
    return elapsed(end[0], start[1]), elapsed(end[1], start[0])


def signed(a, b):
    return a[0] - b[1], a[1] - b[0]


def alignment_geometry(shape, variant):
    if shape >= len(SHAPES) or variant >= len(TREATMENTS):
        raise ValueError("Invalid RZA1 treatment")
    draws, color_shift, z_shift = TREATMENTS[variant]
    return dict(shape="ABCD"[shape], footprint=SHAPES[shape], draws=draws,
                color_shift=color_shift, z_shift=z_shift)


def decode(raw, *, expected_magic=0x525a4131, geometry=alignment_geometry):
    (magic, version, profile, count, expected, flags, stride, code, live, dpc_list, texture, scan,
     color, depth, split, vi_control, vi_h, vi_v, vi_width, vi_x, vi_y, vi_hsync) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (expected_magic, 1, ROW.size) or profile > 1:
        raise ValueError("Unexpected retained depth packet format")
    if count > expected or len(raw) != HEADER.size + count * ROW.size:
        raise ValueError("Unexpected retained depth visit count or truncated packet")
    rows = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        visit, shape, place, variant, observer, errors, color_addr, z_addr, cmd, prime = w[:10]
        if not (visit < 2 and place < 2 and observer < 2):
            raise ValueError("Invalid retained depth treatment")
        shape_data = geometry(shape, variant)
        x = shape_data["footprint"][0]
        s = w[35:]
        edge, draw = s[6:8], s[17:19]
        below, positive = s[19:22], s[22:25]
        has_positive = s[25] and elapsed(positive[1], positive[0]) > 0
        event = (draw[0] if s[25] == 1 else below[0], positive[1]) if has_positive else None
        rows.append(shape_data | dict(
            visit=visit, place=("shared", "split")[place],
            variant=variant, observer=("current", "irq")[observer], flags=errors, color=color_addr, z=z_addr,
            color_left_phase=(color_addr + x * 2) % 64,
            z_left_phase=(z_addr + x * 2) % 64,
            command_hash=cmd, prime_hash=prime, color_hash=w[10], z_hash=w[11],
            painted_words=w[12], depth_words=w[13], anchor_color=w[14], anchor_z=w[15], guard_errors=w[16],
            pending=w[17], ack=w[18], status=w[19], final_current=w[20], final_end=w[21], final_start=w[22],
            before=dict(zip(DEVICES, w[23:29])), after=dict(zip(DEVICES, w[29:35])),
            start=s[0], setup_end=s[1], draw_end=s[2], port=s[3], mask=s[4], match=s[5], edge=edge,
            start_offer=s[8:10], setup_offer=s[10:12], pre_current=s[12], pre_status=s[13], pre_mi=s[14],
            pre=s[15:17], draw_offer=draw, last_negative=below if s[25] > 1 else None,
            first_positive=positive, polls=s[25], beam_before=s[26], beam_after=s[27],
            start_age=interval(s[8:10], edge), setup_age=interval(s[10:12], edge),
            draw_age=interval(draw, edge), event=event, draw_elapsed=interval(event, draw) if event else None,
        ))
    return dict(
        sha256=sha256(raw).hexdigest(), profile=profile, count=count, expected=expected, flags=flags,
        code=code, live=live, list=dpc_list, texture=texture, scan=scan, color=color, depth=depth, split=split,
        vi=[vi_control, vi_h, vi_v, vi_width, vi_x, vi_y, vi_hsync], rows=rows,
    )


def key(r):
    return r["visit"], r["shape"], r["place"], r["variant"], r["observer"]


def paired(*rows):
    if any(r["flags"] or not r["event"] for r in rows):
        return None
    ranges = [r["start_age"] for r in rows], [r["setup_age"] for r in rows], [r["draw_age"] for r in rows]
    common = [(max(a[0] for a in stamps), min(a[1] for a in stamps)) for stamps in ranges]
    return common if all(lo <= hi for lo, hi in common) else None


def compare(a, b):
    phase = paired(a, b)
    if phase is None:
        return None
    return dict(base=key(a), comparison=key(b), phase=phase, delta=signed(b["draw_elapsed"], a["draw_elapsed"]))


def contrasts(data):
    rows = {key(r): r for r in data["rows"]}
    matches = []
    for k, r in rows.items():
        v, shape, place, variant, observer = k
        controls = []
        if variant in range(1, 8) or variant in (11, 12):
            controls.append(("shift-minus-original", (v, shape, place, 0, observer)))
        if variant in (0, 9, 10):
            prior = {0: 9, 9: 8, 10: 0}[variant]
            controls.append(("length-minus-shorter", (v, shape, place, prior, observer)))
        if place == "split":
            controls.append(("split-minus-shared", (v, shape, "shared", variant, observer)))
        if observer == "irq":
            controls.append(("irq-minus-current", (v, shape, place, variant, "current")))
        if shape != "A":
            controls.append(("shape-minus-A", (v, "A", place, variant, observer)))
        for label, control in controls:
            if control in rows and (match := compare(rows[control], r)):
                matches.append(dict(contrast=label, **match))
    return matches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    data = decode(args.raw.read_bytes())
    data["paired"] = contrasts(data)
    data["references"] = []
    for path in args.reference:
        ref = decode(path.read_bytes())
        if any(data[k] != ref[k] for k in ("profile", "code", "live", "list", "color", "depth", "split", "vi")):
            raise ValueError(f"Incompatible RZA1 reference {path}")
        base = {key(r): r for r in ref["rows"]}
        data["references"].append(dict(sha256=ref["sha256"], differences=[
            m for r in data["rows"] if key(r) in base and (m := compare(base[key(r)], r))
        ]))
    print(f"RZA1 profile {data['profile']} {data['count']}/{data['expected']} visits, "
          f"flags 0x{data['flags']:x}, {len(data['paired'])} phase-matched comparisons")
    for ref in data["references"]:
        print(f"Matched {len(ref['differences'])} visits against {ref['sha256']}")
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    return 1 if data["flags"] or data["count"] != data["expected"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
