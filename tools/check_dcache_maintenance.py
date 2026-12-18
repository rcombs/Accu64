#!/usr/bin/env python3
"""Decode DMT1 CACHE/NOP pairs and report signed CPU-clock costs."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from scope_mailbox import decode as mailbox

HEADER = struct.Struct(">4s54I")
ROW = struct.Struct(">48I")
MASK = (1 << 32) - 1
ID = 2423
VIDEOS = ("stopped", "closed-h")
STATES = ("matching", "invalid", "different")
SHAPES = ("invalidate-train", "tag-load-train", "invalidate-single", "invalidate-delay",
          "invalidate-after-sw", "tag-load-single", "tag-load-gap-1", "tag-load-gap-2", "tag-load-gap-4")


def decode(raw):
    if raw[:4] == b"ASMB":
        selection, raw = mailbox(raw)
        if (selection["id"], selection["parameter"], selection["status"]) != (ID, 0, 0):
            raise ValueError("Unexpected DMT1 mailbox selection")
    magic, version, stride, *meta = HEADER.unpack_from(raw)
    if (magic, version, stride) != (b"DMT1", 1, ROW.size):
        raise ValueError("Unsupported DMT1 packet layout")
    names = ("expected", "complete", "flags", "elapsed", "open", "body", "close", "primary",
             "alternate", "burst", "saved_tag_lo", "saved_tag_hi")
    p = dict(zip(names, meta[:len(names)], strict=True))
    if p["expected"] != 2 * 2 * 3 * 3 * 2 * len(SHAPES):
        raise ValueError("Unexpected DMT1 dimensions")
    if p["complete"] > p["expected"] or len(raw) != HEADER.size + p["complete"] * ROW.size:
        raise ValueError("Unexpected DMT1 packet length")
    bus_fields = ("vi_control", "vi_h", "vi_v", "ri", "busy")
    p["bus"] = [dict(zip(bus_fields, meta[i:i + 5], strict=True)) for i in range(len(names), len(meta), 5)]
    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, remaining = divmod(index, p["expected"] // 2)
        group, cell = divmod(remaining, p["expected"] // 4)
        if visit:
            group = 1 - group
            cell = p["expected"] // 4 - 1 - cell
        shape, within = divmod(cell, 18)
        state, within = divmod(within, 6)
        phase, enabled = divmod(within, 2)
        if words[:6] != (visit, group, state, 2 * phase + visit, shape, enabled):
            raise ValueError(f"Unexpected DMT1 row order at {index}")
        length = words[8]
        if length != (16 if shape < 2 else 1):
            raise ValueError(f"Unexpected DMT1 operation count at {index}")
        start = words[9:12]
        close = words[12:15]
        rows.append(dict(visit=visit, video=VIDEOS[group], state=STATES[state], phase=words[3],
                         shape=SHAPES[shape], enabled=bool(enabled), clocks=words[6], flags=words[7],
                         length=length, start=start, close=close, count=(close[0] - start[-1]) & MASK,
                         consumed=words[15], pre=words[16:16 + length], post=words[32:32 + length]))
    return p | {"rows": rows}


def pairs(p):
    for first, second in zip(p["rows"][::2], p["rows"][1::2]):
        if first["flags"] or second["flags"]:
            continue
        measured, control = (first, second) if first["enabled"] else (second, first)
        yield {k: measured[k] for k in ("video", "state", "phase", "shape", "length", "visit")} | dict(
            sham=control["clocks"], cache=measured["clocks"],
            delta=measured["clocks"] - control["clocks"],
            consumed=measured["consumed"], sham_consumed=control["consumed"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packets:
        p = decode(path.read_bytes())
        bad = [(i, r["flags"]) for i, r in enumerate(p["rows"]) if r["flags"]]
        if args.check and (p["complete"] != p["expected"] or p["flags"] or bad):
            raise SystemExit(f"{path}: {p['complete']}/{p['expected']}, flags {p['flags']:#x}, rows {bad[:12]}")
        matched = list(pairs(p))
        if args.json:
            print(json.dumps(dict(path=str(path), **p, pairs=matched)))
            continue
        print(f"{path}: {p['complete']}/{p['expected']} visits, flags {p['flags']:#x}, "
              f"elapsed {p['elapsed']} Count, {len(bad)} invalid rows")
        groups = defaultdict(list)
        for pair in matched:
            groups[pair["video"], pair["state"], pair["shape"]].append(pair["delta"])
        for key, values in groups.items():
            print(*key, sorted(Counter(values).items()))


if __name__ == "__main__":
    main()
