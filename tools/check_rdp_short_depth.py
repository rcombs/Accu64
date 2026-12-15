#!/usr/bin/env python3
"""Decode SZS1 short-depth raster comparisons with independent endpoints."""

import argparse
import json
from pathlib import Path

from check_rdp_triangle_pipeline import CUT, LANDMARKS, SAMPLE, delta, interval, shared, words
from scope_mailbox import decode as decode_mailbox

HEADER = (
    "magic version completed flags count stride profiles command color depth texture scan sampler live "
    "mode_hi mode_lo pitch phase age step limit tile_x tile_y"
).split()
ROW = (
    "profile visit observer errors bytes command_hash edge width height draws x y slope history tiled "
    "depth clear z_first z_last color_hash depth_hash pixels depth_pixels words full_words first_hue "
    "later_hue mixed_hue guards sp_before sp_after ri_before ri_after start end current status pending "
    "ack vi_control vi_origin vi_width h_start v_start"
).split()
ROWS = 16
SCOPES = (
    "4x6 taper x1", "4x6 taper x8", "4x6 taper x32",
    "4x6 rect x1", "4x6 rect x8", "4x6 rect x32", "1x6 rect x32",
    "4x6 reciprocal x32", "4x9 taper x32",
    "8x9 taper x1", "8x9 taper x8", "8x9 taper x32", "12x9 taper x32", "12x16 taper x32",
    "8x9 X+1 x32", "8x9 X+4 x32", "8x9 equal x32", "8x9 reject x32",
    "8x9 disjoint x32", "8x9 Z+0x800 x32", "4x6 rect equal x32",
)
CONTRASTS = (
    (1, 0, "4x6 taper, increment 1 to 8"),
    (2, 1, "4x6 taper, increment 8 to 32"),
    (4, 3, "4x6 rect, increment 1 to 8"),
    (5, 4, "4x6 rect, increment 8 to 32"),
    (10, 9, "8x9 taper, increment 1 to 8"),
    (11, 10, "8x9 taper, increment 8 to 32"),
    (0, 3, "taper minus matched-word rectangular single"),
    (1, 4, "taper minus matched-word rectangular eight"),
    (2, 5, "taper minus matched-word rectangular train"),
    (2, 6, "taper minus one-pixel rectangular train"),
    (7, 2, "reciprocal major edge"),
    (8, 2, "increase rows at 4 pixels"),
    (11, 8, "increase width from 4 to 8 at 9 rows"),
    (12, 11, "increase width from 8 to 12 at 9 rows"),
    (13, 12, "increase rows at 12 pixels"),
    (14, 11, "translate X by one pixel"),
    (15, 11, "translate X by four pixels"),
    (16, 11, "equal depth minus passing ramp"),
    (17, 11, "near clear minus passing ramp"),
    (18, 11, "disjoint tiles minus repeated tile"),
    (19, 11, "move depth by 0x800"),
    (20, 5, "equal depth minus passing rectangle"),
)


def row_words(mask, x):
    return len({(x + bit) // 4 for bit in range(mask.bit_length()) if mask & (1 << bit)})


def decode_row(raw, row):
    row["masks"] = raw[len(ROW):len(ROW) + ROWS]
    row["x_phase"] = row["x"] % 4
    row["words_by_row"] = [row_words(mask, row["x"]) for mask in row["masks"]]
    row["slope"] = (row["slope"] ^ (1 << 31)) - (1 << 31)
    live = raw[len(ROW) + ROWS:]
    row.update(zip(SAMPLE, live[:len(SAMPLE)], strict=True))
    if row["seen"] > (1 if row["observer"] else len(LANDMARKS)):
        raise ValueError("invalid short-depth landmark count")
    row["phase"] = interval(row["offer_lo"], row["offer_hi"], row["edge_lo"], row["edge_hi"])
    row["reads"] = {}
    for j in range(row["seen"]):
        name = "irq" if row["observer"] else LANDMARKS[j]
        start = len(SAMPLE) + len(CUT) * j
        sample = dict(zip(CUT, live[start:start + len(CUT)], strict=True))
        sample["interval"] = interval(sample["last_lo"] or row["offer_lo"], sample["first_hi"],
                                      row["offer_lo"], row["offer_hi"])
        row["reads"][name] = sample


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1510, 26, 0):
            raise ValueError("expected a #1510 Short depth slopes mailbox")
    header_bytes = len(HEADER) * 4
    if len(data) < header_bytes:
        raise ValueError("short SZS1 header")
    h = dict(zip(HEADER, words(data, 0, len(HEADER)), strict=True))
    if (h["magic"], h["version"], h["stride"], h["profiles"], h["count"]) != (
            0x535a5331, 1, 544, len(SCOPES), 4 * len(SCOPES)):
        raise ValueError("unsupported SZS1 header")
    if h["completed"] > h["count"] or len(data) != header_bytes + h["completed"] * h["stride"]:
        raise ValueError("SZS1 size disagrees with visit count")
    rows = []
    runs = h["profiles"] * 2
    for i in range(h["completed"]):
        raw = words(data, header_bytes + i * h["stride"], h["stride"] // 4)
        row = dict(zip(ROW, raw[:len(ROW)], strict=True))
        arm = i if i < runs else 2 * runs - 1 - i
        if (row["profile"], row["observer"], row["visit"]) != (arm // 2, arm % 2, i // runs):
            raise ValueError(f"unexpected SZS1 arm {i}")
        row["name"] = SCOPES[row["profile"]]
        decode_row(raw, row)
        rows.append(row)
    return h, rows


def compare(rows, contrasts=CONTRASTS):
    indexed = {(r["profile"], r["visit"], r["observer"]): r for r in rows if not r["errors"]}
    endpoints, comparisons = [], []
    for (profile, visit, observer), current in indexed.items():
        if observer:
            continue
        irq = indexed.get((profile, visit, 1))
        if irq is None:
            continue
        launch = shared(current["phase"], irq["phase"]) if current["beam"] == irq["beam"] else None
        terminal = current["reads"]["terminal"]["interval"]
        interrupt = irq["reads"]["irq"]["interval"]
        endpoints.append(dict(profile=profile, name=current["name"], visit=visit, shared_launch=launch,
                              current=terminal, irq=interrupt, drain=delta(interrupt, terminal)))
    by_arm = {(e["profile"], e["visit"]): e for e in endpoints}
    for profile, control, label in contrasts:
        for visit in (0, 1):
            a, b = by_arm.get((profile, visit)), by_arm.get((control, visit))
            if a is None or b is None:
                continue
            beam = indexed[profile, visit, 0]["beam"] == indexed[control, visit, 0]["beam"]
            launch = shared(a["shared_launch"], b["shared_launch"]) if (
                beam and a["shared_launch"] and b["shared_launch"]) else None
            comparisons.append(dict(label=label, visit=visit, profile=profile, control=control,
                                    shared_launch=launch, current=delta(a["current"], b["current"]),
                                    irq=delta(a["irq"], b["irq"]), drain=delta(a["drain"], b["drain"])))
    return dict(endpoints=endpoints, contrasts=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    reports = []
    failed = False
    for packet in args.packets:
        h, rows = decode(packet.read_bytes())
        good = sum(not r["errors"] for r in rows)
        out = compare(rows)
        failed |= good != h["count"] or bool(h["flags"])
        if args.json:
            reports.append(dict(path=str(packet), header=h, rows=rows, comparisons=out))
        else:
            pairs = out["endpoints"]
            print(f'{packet}  {good}/{h["count"]} clean visits, '
                  f'{sum(p["shared_launch"] is not None for p in pairs)}/{len(pairs)} '
                  f'launch-matched endpoints, flags {h["flags"]:#x}')
    if args.json:
        print(json.dumps(reports, indent=2))
    return int(args.require_complete and failed)


if __name__ == "__main__":
    raise SystemExit(main())
