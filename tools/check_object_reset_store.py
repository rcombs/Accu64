"""Decode OMS1 and compare store runs at intersecting launch brackets."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct


HEADER_V1 = struct.Struct(">33I")
HEADER = struct.Struct(">34I")
ROW_V2 = struct.Struct(">39I")
ROW = struct.Struct(">41I")
MODES = "closed", "visible"
FORMS = "mixed", "same-offset SW", "contiguous SW"
STATES = "resident", "clean", "dirty"
LENGTHS = 1, 8, 16
DEFAULT = (
    (0, 1, 2), (0, 8, 2), (1, 1, 2), (1, 8, 2),
)


def relative(a, b):
    return (a - b) & 0xffffffff


def decode(raw):
    if len(raw) < HEADER_V1.size:
        raise ValueError("Truncated OMS1 header")
    packet_version = struct.unpack_from(">I", raw, 4)[0]
    legacy = packet_version == 1
    header = HEADER_V1 if legacy else HEADER
    row_layout = ROW if packet_version == 3 else ROW_V2
    if len(raw) < header.size:
        raise ValueError("Truncated OMS1 profile header")
    h = header.unpack_from(raw)
    magic, version, stride, complete, flags, elapsed = h[:6]
    code, body, target, victim, screen, record_bytes, body_slots = h[6:13]
    if (magic != 0x4f4d5331 or version not in (1, 2, 3) or
            (stride, record_bytes, body_slots) != (row_layout.size, 0x260, 184)):
        raise ValueError("Unknown OMS1 layout")
    full = 1 if legacy else h[13]
    cells = tuple(product(range(len(FORMS)), LENGTHS, range(len(STATES)))) if full else DEFAULT
    expected = [(visit, mode ^ visit, *cell) for visit in range(2 if full else 1) for mode in range(len(MODES))
                for cell in (reversed(cells) if visit else cells)]
    if full not in (0, 1) or complete > len(expected) or header.size + row_layout.size * complete != len(raw):
        raise ValueError("Invalid OMS1 packet length")

    rows = []
    for index, words in enumerate(row_layout.iter_unpack(raw[header.size:])):
        visit, mode, form, records, state, phase, cycles, row_flags = words[:8]
        if (visit, mode, form, records, state) != expected[index]:
            raise ValueError(f"Unexpected OMS1 visit at row {index}")
        s = words[15:]
        stamp, edge = s[:6], s[10:12]
        rows.append(dict(visit=visit, mode=mode, form=form, records=records, state=state, phase=phase,
                         cycles=cycles, flags=row_flags, pre_tags=words[8:10], post_tags=words[10:12],
                         settled_target=words[12:14], data_errors=words[14],
                         stamp=stamp, first=s[6], last_open=s[7], last_close=s[8], ordered=s[9],
                         edge=edge, beam=s[12:14], ri=s[14:16], prime=s[16], stack=s[17],
                         old_victim=s[18:20], new_victim=s[20:22], old_target=s[22:24],
                         age=(relative(stamp[2], edge[1]), relative(stamp[2], edge[0])),
                         first_count=relative(s[6], stamp[2]), last_count=relative(s[8], s[7]),
                         tail_count=relative(stamp[3], s[8]), sync_count=relative(s[9], stamp[5])))
        if packet_version == 3:
            close, data = words[39:]
            rows[-1].update(drain_close=close, drain_word=data, drain_count=relative(close, s[9]))
    names = "control", "origin", "width", "v_sync", "h_sync", "leap", "h_start", "v_start", "x_scale", "y_scale"
    video_start = 13 if legacy else 14
    return dict(complete=complete, expected=len(expected), full=full, flags=flags, elapsed_count=elapsed,
                code=code, body=body, target=target, victim=victim, screen=screen,
                record_bytes=record_bytes, body_slots=body_slots,
                video=[dict(zip(names, h[i:i+10])) for i in (video_start, video_start + 10)], rows=rows)


def contrast(rows, axis, base, alternate):
    keys = tuple(k for k in ("visit", "mode", "form", "records", "state", "phase") if k != axis)
    reference = {tuple(r[k] for k in keys): r for r in rows if r[axis] == base and not r["flags"]}
    pairs = []
    for r in rows:
        if r[axis] != alternate or r["flags"]:
            continue
        key = tuple(r[k] for k in keys)
        a = reference.get(key)
        if a is None or a["beam"][0] != r["beam"][0]:
            continue
        lo, hi = max(a["age"][0], r["age"][0]), min(a["age"][1], r["age"][1])
        if lo <= hi:
            cycles = r["cycles"] - a["cycles"]
            first_count = r["first_count"] - a["first_count"]
            pairs.append(dict(zip(keys, key)) | dict(age=(lo, hi), cycles=cycles, first_count=first_count,
                final_tail_cycles=cycles - 2 * first_count, last_count=r["last_count"] - a["last_count"],
                sync_count=r["sync_count"] - a["sync_count"]))
            if "drain_count" in r:
                pairs[-1]["drain_count"] = r["drain_count"] - a["drain_count"]
    return pairs


def contrasts(rows):
    return {
        "mixed minus same-offset SW": contrast(rows, "form", 1, 0),
        "contiguous SW minus same-offset SW": contrast(rows, "form", 1, 2),
        "dirty minus clean": contrast(rows, "state", 1, 2),
        "visible minus closed": contrast(rows, "mode", 0, 1),
        "8 minus 1 records": contrast(rows, "records", 1, 8),
        "16 minus 8 records": contrast(rows, "records", 8, 16),
    }


def span(numbers):
    lo, hi = min(numbers), max(numbers)
    return str(lo) if lo == hi else f"{lo}..{hi}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        rows = data["rows"]
        pairs = contrasts(rows)
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=pairs)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}, "
              f"{data['elapsed_count']} Count")
        if rows and "drain_count" in rows[0]:
            print(f"Last-victim read bracket: {span([r['drain_count'] for r in rows])} Count")
        print("mode     form                records  resident       clean       dirty  (CPU cycles)")
        for m, f, length in product(range(len(MODES)), range(len(FORMS)), LENGTHS):
            print(f"{MODES[m]:8} {FORMS[f]:19} {length:>7}", end="")
            for s in range(len(STATES)):
                timed = [r["cycles"] for r in rows if (r["mode"], r["form"], r["records"], r["state"]) ==
                         (m, f, length, s)]
                print(f" {span(timed) if timed else '-':>11}", end="")
            print()
        for label, matches in pairs.items():
            line = span([r["cycles"] for r in matches]) if matches else "no aperture matches"
            print(f"{label}: {line} ({len(matches)} pairs)")


if __name__ == "__main__":
    main()
