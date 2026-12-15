#!/usr/bin/env python3
"""Decode CLA1 and compare reciprocal cached LWC1-to-arithmetic spacings."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

from check_ifetch_row13 import triple

HEADER = struct.Struct(">35I")
ROW = struct.Struct(">36I")
CASES = ((1, 0, 0, 0), (4, 0, 0, 0)) + tuple(
    (loads, op, source, right)
    for op, right in product((1, 2), (0, 1))
    for loads, source in ((1, 0), (1, 2), (4, 0), (4, 1), (4, 2))
)
OP = ("nop", "mul.s", "add.s")
SOURCE = ("preloaded", "first", "last")
RIGHT = ("65536.0", "2.5")


def elapsed(close, open_):
    return (close - open_) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated CLA1 header")
    (magic, version, complete, flags, stride, repeats, code, open_, body, arithmetic, close,
     data, live, h_start, v_start, ai_before, ai_after, *devices) = HEADER.unpack_from(raw)
    if (magic, version, stride, repeats) != (0x434c4131, 1, ROW.size, 64):
        raise ValueError("Invalid CLA1 header")
    cells = tuple(product(CASES, (0, 1)))
    expected = [(0, *case, spaced) for case, spaced in cells]
    expected += [(1, *case, spaced) for case, spaced in reversed(cells)]
    if (complete > len(expected) or len(raw) != HEADER.size + complete * ROW.size or
            (complete != len(expected) and not flags)):
        raise ValueError("Invalid CLA1 packet length or completion")
    if (open_, body, arithmetic, close) != tuple(code + n for n in (0x100, 0x120, 0x134, 0x148)):
        raise ValueError("Invalid CLA1 instruction addresses")
    rows = []
    for words, key in zip(ROW.iter_unpack(raw[HEADER.size:]), expected[:complete], strict=True):
        (visit, loads, op, source, right, spaced, errors) = words[:7]
        if tuple(words[:6]) != key or errors & ~flags:
            raise ValueError(f"Invalid CLA1 visit metadata {words[:7]}")
        start, end = words[7:10], words[10:13]
        count = elapsed(end[0], start[-1])
        start_half = triple(*start, (3, 3))
        end_half = triple(*end, (3, 3))
        clocks = None if None in (start_half, end_half) else 2 * count + end_half - start_half
        rows.append(dict(visit=visit, loads=loads, op=OP[op], source=SOURCE[source], right=RIGHT[right],
                         spaced=bool(spaced), flags=errors, open=start, close=end, count=count,
                         cpu_clocks=clocks, open_half=start_half, close_half=end_half,
                         result=words[13], values=words[14:18], loops=words[18], fcsr=words[19],
                         d_before=words[20:24], d_after=words[24:28], i_before=words[28:32],
                         i_after=words[32:36]))
    return dict(complete=complete, flags=flags, repeats=repeats, code=code, open_pc=open_,
                body_pc=body, arithmetic_pc=arithmetic, close_pc=close, data=data, live=live,
                h_start=h_start, v_start=v_start, ai_before=ai_before, ai_after=ai_after,
                devices_before=devices[:9], devices_after=devices[9:], rows=rows)


def contrasts(packet):
    result = []
    for pair in range(0, packet["complete"] - 1, 2):
        a, b = packet["rows"][pair:pair + 2]
        if a["spaced"]:
            a, b = b, a
        if a["flags"] or b["flags"]:
            continue
        difference = a["count"] - b["count"]
        exact = None if None in (a["cpu_clocks"], b["cpu_clocks"]) else a["cpu_clocks"] - b["cpu_clocks"]
        result.append({field: a[field] for field in ("visit", "loads", "op", "source", "right")} |
                      dict(adjacent=a["count"], spaced=b["count"], signed_count=difference,
                           count_per_iteration=difference / packet["repeats"], signed_cpu_clocks=exact,
                           clocks_per_iteration=None if exact is None else exact / packet["repeats"]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    packet = decode(raw)
    print(json.dumps(packet | dict(sha256=sha256(raw).hexdigest(), comparisons=contrasts(packet)), indent=2))


if __name__ == "__main__":
    main()
