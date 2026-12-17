#!/usr/bin/env python3
"""Decode CMR1 COP1 issue and dependent-use timing from the Accu64 raw packet."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
VECTOR = struct.Struct(">24s4I4i5Q")
ROW = struct.Struct(">8I14Q26I")
MASK = 0xffffffff
MODES = ("independent", "immediate", "spaced")
BRANCH_KINDS = (6, 7)


def elapsed(start, end):
    return (end - start) & MASK


def cycles(stamp):
    a, b = elapsed(stamp[0], stamp[1]), elapsed(stamp[1], stamp[2])
    c, d = elapsed(stamp[3], stamp[4]), elapsed(stamp[4], stamp[5])
    if a in (1, 2) and b in (2, 3) and a + b == 4 and c in (1, 2) and c + d == 3:
        return 2 * elapsed(stamp[2], stamp[3]) + c - a
    return None


def decode(data):
    magic, revision, count, stride, expected, complete, flags, duration, *setup = HEADER.unpack_from(data)
    if (magic, revision, stride) != (0x434d5231, 1, ROW.size) or expected != 24 * count or complete > expected:
        raise ValueError("unsupported CMR1 header or arm count")
    start = HEADER.size + count * VECTOR.size
    if len(data) != start + complete * ROW.size:
        raise ValueError("incorrect CMR1 packet length")
    vectors = [dict(
        name=w[0].partition(b"\x00")[0].decode("ascii"), producer=w[1], consumer=w[2], kind=w[3], fcsr=w[4],
        producer_clocks=w[5], consumer_clocks=w[6], interlock=w[7], inputs=w[9:13], output=w[13],
    ) for w in VECTOR.iter_unpack(data[HEADER.size:start])]
    rows = []
    for ordinal, w in enumerate(ROW.iter_unpack(data[start:])):
        visit, test, mode, half, repeats, clocks, row_flags, _ = w[:8]
        cell_count = 12 * count
        cell = ordinal % cell_count
        if ordinal >= cell_count:
            cell = cell_count - 1 - cell
        if (visit, test, mode, half, repeats) != (
            ordinal // cell_count, cell // 12, cell // 4 % 3, cell % 2, 512 if cell // 2 % 2 else 1
        ):
            raise ValueError(f"unexpected CMR1 row {ordinal}")
        words = w[22:]
        stamps = words[:6]
        rows.append(dict(
            visit=visit, test=vectors[test]["name"], mode=MODES[mode], half=half, repeats=repeats,
            flags=row_flags, clocks=clocks, reconstructed_clocks=cycles(stamps), stamps=stamps,
            count=elapsed(stamps[2], stamps[3]), drain=words[6],
            fcsr=words[7], initial_fcsr=words[24], gpr=words[8], delay_slots=words[9], fallthrough=words[10],
            guard=w[8], store=w[9], guard_after=w[10], inputs=w[12:16], output=w[16:22],
            i_pre=words[11:16], i_post=words[16:21], d_pre=words[21], d_post=words[22],
        ))
    return dict(
        magic="CMR1", complete=complete, expected=expected, flags=flags, elapsed=duration,
        sha256=sha256(data).hexdigest(), vectors=vectors, rows=rows,
        **dict(zip(("code", "body", "scratch", "saved_fcsr", "vi_control", "vi_h", "vi_v", "busy"), setup)),
    )


def comparisons(packet):
    rows = {(r["test"], r["repeats"], r["visit"], r["half"], r["mode"]): r for r in packet["rows"]}
    pairs = []
    for (test, repeats, visit, half, mode), row in rows.items():
        if mode == "independent":
            continue
        control = rows.get((test, repeats, visit, half, "independent"))
        if control is not None and not (row["flags"] or control["flags"]):
            pairs.append(dict(
                test=test, mode=mode, repeats=repeats, visit=visit, half=half,
                clocks=row["clocks"] - control["clocks"], count=row["count"] - control["count"],
            ))
    return pairs


def timing_residuals(packet):
    vectors = {v["name"]: v for v in packet["vectors"]}
    residuals = []
    for row in packet["rows"]:
        v = vectors[row["test"]]
        use = v["interlock"] if row["mode"] == "immediate" else 0
        if v["producer_clocks"] < 0 or use < 0:
            continue
        taken = v["kind"] in BRANCH_KINDS
        expected = 2 + row["repeats"] * (6 - taken + v["producer_clocks"] + v["consumer_clocks"] + use)
        if row["clocks"] != expected:
            residuals.append(dict(
                test=row["test"], mode=row["mode"], half=row["half"], repeats=row["repeats"],
                visit=row["visit"], clocks=row["clocks"], expected=expected,
            ))
    return residuals


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require a complete packet and matching calibrated timing")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    packet["signed"] = comparisons(packet)
    packet["timing_residuals"] = timing_residuals(packet)
    invalid = any(r["clocks"] != r["reconstructed_clocks"] for r in packet["rows"])
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))
    return int(args.check and bool(
        packet["flags"] or invalid or packet["complete"] != packet["expected"] or packet["timing_residuals"]
    ))


if __name__ == "__main__":
    raise SystemExit(main())
