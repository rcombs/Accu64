#!/usr/bin/env python3
"""Decode GCI1 grouped conversion timing and signed Count contrasts."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_ifetch_row13 import triple

HEADER = struct.Struct(">36I")
ROW = struct.Struct(">45I")
PACK = ("tight", "grouped", "tail", "load_to_mul", "mul_to_trunc", "trunc_to_mfc1", "mfc1_to_integer",
        "load_train", "mul_train", "trunc_train", "mfc1_train")
FAMILY = ("pack", "mul_to_trunc_pair", "trunc_to_mfc1_pair")
ARMS = tuple((0, schedule, even, 0) for even in range(2) for schedule in range(len(PACK))) + tuple(
    (family, gap, 0, dep) for family in range(1, 3) for dep in range(2) for gap in range(2))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated GCI1 header")
    (magic, version, complete, flags, stride, arms, repeats, code, open_, body, close,
     input_, output, live, vi_h, vi_v, ai_before, ai_after, *devices) = HEADER.unpack_from(raw)
    if (magic, version, stride, arms, repeats) != (0x47434931, 1, ROW.size, len(ARMS), 64):
        raise ValueError("Invalid GCI1 header")
    if complete > 2 * arms or len(raw) != HEADER.size + complete * stride or (complete != 2 * arms and not flags):
        raise ValueError("Invalid GCI1 packet length")
    if (open_ - code, body - code, close - code, output - input_) != (0x178, 0x1a0, 0x234, 1024):
        raise ValueError("Invalid GCI1 instruction or data addresses")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, family, schedule, even, dep, failed, result_hash, tag_errors, data_errors = words[:9]
        group, cell = divmod(i, arms)
        if visit != group or (family, schedule, even, dep) != ARMS[-1-cell if visit else cell] or failed & ~flags:
            raise ValueError(f"Invalid GCI1 visit metadata in row {i}")
        start, end = words[9:12], words[12:15]
        count = (end[0] - start[-1]) & 0xffffffff
        pre, post = triple(*start, (3, 3)), triple(*end, (3, 3))
        cpu_clocks = None if pre is None or post is None else 2 * count + post - pre
        mode = PACK[schedule] if family == 0 else ("adjacent", "spaced")[schedule]
        rows.append(dict(visit=visit, family=FAMILY[family], schedule=mode, even=bool(even), dependent=bool(dep),
                         flags=failed, result_hash=result_hash, tag_errors=tag_errors, data_errors=data_errors,
                         open=start, close=end, count=count, open_half=pre, close_half=post, cpu_clocks=cpu_clocks,
                         fcsr=words[15], result=words[16], converted=words[17], product=words[18],
                         end_input=words[19], end_output=words[20],
                         i_pre=words[21:29], i_post=words[29:37], d_pre=words[37:41], d_post=words[41:45]))
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, repeats=repeats,
                code=code, open_pc=open_, body_pc=body, close_pc=close, input=input_, output=output, live=live,
                vi_h=vi_h, vi_v=vi_v, ai_before=ai_before, ai_after=ai_after,
                devices_before=devices[:9], devices_after=devices[9:], rows=rows)


def difference(name, a, b, repeats):
    delta = a["count"] - b["count"]
    clocks = None if None in (a["cpu_clocks"], b["cpu_clocks"]) else a["cpu_clocks"] - b["cpu_clocks"]
    return {k: a[k] for k in ("visit", "family", "schedule", "even", "dependent")} | dict(
        comparison=name, reference=b["schedule"], count=delta, cpu_clocks=clocks,
        clocks_per_iteration=None if clocks is None else clocks / repeats)


def contrasts(packet):
    index = {(r["visit"], r["family"], r["even"], r["dependent"], r["schedule"]): r
             for r in packet["rows"] if not r["flags"]}
    for (visit, family, even, dep, schedule), row in index.items():
        group = visit, family, even, dep
        if family == "pack":
            base = (index.get(group + ("tight",)) if schedule == "grouped" else
                    index.get(group + ("tail",)) if schedule in PACK[3:] else None)
            if base:
                label = "grouped_minus_tight" if schedule == "grouped" else "relocated_minus_tail"
                yield difference(label, row, base, packet["repeats"])
            if even and (mixed := index.get((visit, family, False, dep, schedule))):
                yield difference("even_minus_mixed", row, mixed, packet["repeats"])
        else:
            if schedule == "adjacent" and (spaced := index.get(group + ("spaced",))):
                yield difference("adjacent_minus_spaced", row, spaced, packet["repeats"])
            if dep and (independent := index.get((visit, family, even, False, schedule))):
                yield difference("dependent_minus_independent", row, independent, packet["repeats"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data | {"contrasts": list(contrasts(data))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(data["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
