#!/usr/bin/env python3
"""Decode SRU1 single-refill interlock and multicycle-overlap brackets."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_timing_state import continuous_phase

HEADER = struct.Struct(">17I")
ROWS = {1: struct.Struct(">40I"), 2: struct.Struct(">44I"), 3: struct.Struct(">44I")}
MASK = (1 << 32) - 1
PATHS = (
    "lw-independent", "lw-immediate", "lw-spaced",
    "lwc1-independent", "lwc1-immediate", "lwc1-spaced",
    "mov-before", "mov-after", "mul-before", "mul-after",
)
CELLS = 4 * len(PATHS)
BAD_ANCHOR = 32


def elapsed(start, finish):
    return (finish - start) & MASK


def cpu_clocks(stamp):
    a, b = elapsed(stamp[0], stamp[1]), elapsed(stamp[1], stamp[2])
    c, d = elapsed(stamp[3], stamp[4]), elapsed(stamp[4], stamp[5])
    if a in (1, 2) and a + b == 4 and c in (1, 2) and c + d == 3:
        return 2 * elapsed(stamp[2], stamp[3]) + c - a
    return None


def decode(data):
    magic, version, stride, expected, complete, flags, duration, *setup = HEADER.unpack_from(data)
    row_format = ROWS.get(version)
    if magic != 0x53525531 or row_format is None or stride != row_format.size or expected % CELLS or complete > expected:
        raise ValueError("unsupported SRU1 header")
    header_size = HEADER.size + (4 if version == 3 else 0)
    if len(data) != header_size + complete * stride:
        raise ValueError("invalid SRU1 packet size")
    origin = struct.unpack_from(">I", data, HEADER.size)[0] if version == 3 else None
    rows = []
    for ordinal, w in enumerate(row_format.iter_unpack(data[header_size:])):
        visit, cell = divmod(ordinal, CELLS)
        if visit & 1:
            cell = CELLS - 1 - cell
        if w[:4] != (visit, cell // 4, cell % 2, cell // 2 % 2):
            raise ValueError(f"invalid SRU1 row {ordinal}")
        stamp = w[8:14]
        if origin is not None and not w[4] and w[6] != continuous_phase(stamp[2], w[2], origin) % 3:
            raise ValueError(f"inconsistent SRU1 Count phase at row {ordinal}")
        rows.append(dict(
            visit=visit, path=PATHS[w[1]], half=w[2], cold=bool(w[3]), flags=w[4],
            clocks=w[5], phase=w[6], backing=w[7], computed_clocks=cpu_clocks(stamp),
            stamp=stamp, count=elapsed(stamp[2], stamp[3]), ordered=w[14],
            ri=w[15:17], gpr=w[17:20], fpr=w[20:25], fcsr=w[25],
            i_pre=w[26:31], i_post=w[31:36], d_pre=w[36], d_post=w[37],
        ))
        if version >= 2:
            rows[-1].update(
                edge=w[40:42], prime=w[42], anchored=bool(w[43]),
                edge_age=(elapsed(w[41], stamp[2]), elapsed(w[40], stamp[2])) if w[43] else None,
            )
    return dict(
        magic="SRU1", version=version, expected=expected, complete=complete, flags=flags, elapsed=duration,
        sha256=sha256(data).hexdigest(), phase_origin=origin, rows=rows,
        **dict(zip(("code", "body", "demand", "scratch", "fcsr", "vi_control", "vi_h", "vi_v", "before", "after"), setup)),
    )


def signed(a, b):
    ages = a.get("edge_age"), b.get("edge_age")
    return dict(
        clocks=a["clocks"] - b["clocks"], count=a["count"] - b["count"],
        cpu_phase_matches=a["phase"] == b["phase"], ri_matches=a["ri"] == b["ri"],
        edge_ages_overlap=all(ages) and max(x[0] for x in ages) <= min(x[1] for x in ages),
    )


def matching_control(sample, rows, path, passes):
    issue_delay = 4 if sample["path"] == "mul-before" else 0
    demand_phase = (sample["phase"] + issue_delay) % 3
    if sample.get("edge_age") is None:
        return None
    lower, upper = (age + issue_delay // 2 for age in sample["edge_age"])
    for offset in range(passes):
        visit = (sample["visit"] + offset) % passes
        ref = rows.get((visit, sample["half"], True, path))
        if ref is None or ref["flags"] or ref["phase"] != demand_phase:
            continue
        if lower <= ref["edge_age"][1] and ref["edge_age"][0] <= upper:
            return dict(control_visit=visit, demand_phase=demand_phase, **signed(sample, ref))
    return None


def comparisons(packet):
    rows = {(r["visit"], r["half"], r["cold"], r["path"]): r for r in packet["rows"]}
    pairs, interactions = [], []
    for (visit, half, cold, path), row in rows.items():
        if row["flags"] & ~BAD_ANCHOR:
            continue
        control = (path.split("-")[0] + "-independent" if path.startswith("lw") else
                   path.replace("mul-", "mov-"))
        ref = rows.get((visit, half, cold, control))
        if ref is not None and ref is not row and not (ref["flags"] & ~BAD_ANCHOR):
            pairs.append(dict(
                visit=visit, half=half, cold=cold, path=path, control=control, **signed(row, ref),
                phase_matched=matching_control(row, rows, control, packet["expected"] // CELLS) if cold else None,
            ))
        if path != "mul-after":
            continue
        controls = [rows.get((visit, half, cold, name)) for name in ("mul-before", "mov-before", "mov-after")]
        if not all(c is not None and not (c["flags"] & ~BAD_ANCHOR) for c in controls):
            continue
        mul_before, mov_before, mov_after = controls
        before, after = signed(mul_before, mov_before), signed(row, mov_after)
        interactions.append(dict(
            visit=visit, half=half, cold=cold, before=before, after=after,
            clocks=after["clocks"] - before["clocks"], count=after["count"] - before["count"],
        ))
    return dict(signed=pairs, overlap=interactions)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require all guest witnesses and valid CPU-clock reconstruction")
    args = parser.parse_args()
    packet = decode(args.raw.read_bytes())
    packet.update(comparisons(packet))
    invalid = any(r["clocks"] != r["computed_clocks"] for r in packet["rows"])
    if not args.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))
    return int(args.check and bool(packet["flags"] or invalid or packet["expected"] != packet["complete"]))


if __name__ == "__main__":
    raise SystemExit(main())
