"""Decode #2419 (CSW1), retaining reciprocal Count and cache witnesses."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_timing_state import continuous_phase


HEADER = struct.Struct(">22I")
ROW = struct.Struct(">27I")
FORMS = (*map(str, range(7)), "four words", "single")


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated CSW1 header")
    (magic, version, stride, complete, flags, elapsed, code, body, demand, alias, prime,
     lines, phases, visits, control, h_start, v_start, h_sync, v_sync, leap,
     busy_start, busy_end) = HEADER.unpack_from(raw)
    if (magic, stride, lines, phases, visits) != (0x43535731, ROW.size, 32, 6, 2) or version not in (1, 2, 3):
        raise ValueError("Unknown CSW1 layout")
    order = list(product(range(len(FORMS)), range(phases), range(2)))
    expected = [(visit, *cell) for visit in range(visits)
                for cell in (reversed(order) if visit else order)]
    header_size = HEADER.size + (4 if version >= 2 else 0)
    if complete > len(expected) or header_size + ROW.size * complete != len(raw):
        raise ValueError("Invalid CSW1 packet length")
    origin = struct.unpack_from(">I", raw, HEADER.size)[0] if version >= 2 else None

    rows = []
    for index, fields in enumerate(ROW.iter_unpack(raw[header_size:])):
        visit, form, phase, cold, row_flags, cycles = fields[:6]
        if (visit, form, phase, cold) != expected[index]:
            raise ValueError(f"Unexpected CSW1 visit at row {index}")
        stamp = fields[6:12]
        half = ((stamp[1] - stamp[0]) & 0xffffffff) - 1
        if origin is not None and not row_flags:
            realized = (2 * (((stamp[2] - origin) & 0xffffffff) % 3) + half if version == 3
                        else continuous_phase(stamp[2], half, origin))
            if realized != phase:
                raise ValueError(f"Inconsistent CSW1 Count phase at row {index}")
        rows.append(dict(visit=visit, form=form, phase=phase, cold=cold, flags=row_flags,
                         cycles=cycles, stamp=stamp, ordered=fields[12],
                         edge=fields[13:15], beam=fields[15:17], ri=fields[17:19],
                         prime=fields[19], control=fields[20], first_tag=fields[21:23],
                         last_tag=fields[23:25], backing_hashes=fields[25:27]))
    return dict(complete=complete, expected=len(expected), flags=flags, elapsed_count=elapsed,
                version=version, phase_origin=origin,
                code=code, body=body, demand=demand, alias=alias, prime=prime,
                lines=lines, vi=dict(control=control, h_start=h_start, v_start=v_start,
                                      h_sync=h_sync, v_sync=v_sync, leap=leap),
                busy=(busy_start, busy_end), rows=rows)


def contrasts(packet):
    rows = {(r["visit"], r["phase"], r["form"], r["cold"]): r["cycles"]
            for r in packet["rows"] if r["cycles"]}
    pairs = []
    for visit, phase in product(range(2), range(6)):
        warm = [rows.get((visit, phase, form, 0)) for form in range(len(FORMS))]
        cold = [rows.get((visit, phase, form, 1)) for form in range(len(FORMS))]
        if None in warm or None in cold:
            continue
        extra = [c - w for w, c in zip(warm, cold)]
        pairs.append(dict(visit=visit, phase=phase, warm=warm, clean_miss=cold,
                          miss_minus_hit=extra, step_minus_step=[b - a for a, b in zip(extra[:6], extra[1:7])],
                          four_minus_gap3_hit=warm[7] - warm[3],
                          four_minus_gap3_miss=cold[7] - cold[3],
                          four_minus_gap3_interaction=extra[7] - extra[3]))
    return pairs


def span(values):
    lo, hi = min(values), max(values)
    return str(lo) if lo == hi else f"{lo}..{hi}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true", help="include raw observations and signed phase pairs")
    args = parser.parse_args()
    for path in args.packet:
        data = decode(path.read_bytes())
        pairs = contrasts(data)
        if args.json:
            print(json.dumps({"path": str(path), **data, "contrasts": pairs}))
            continue
        print(f"{path} ({data['complete']}/{data['expected']}, flags {data['flags']:#x}, "
              f"elapsed {data['elapsed_count']} Count)")
        print(f"  paired CPU cycles over {len(pairs)} reciprocal phase pairs")
        if not pairs:
            continue
        print(f"  {'form':>10} {'hit':>10} {'clean miss':>12} {'miss-hit':>12}")
        for i, name in enumerate(FORMS):
            print(f"  {name:>10} {span([p['warm'][i] for p in pairs]):>10}"
                  f" {span([p['clean_miss'][i] for p in pairs]):>12}"
                  f" {span([p['miss_minus_hit'][i] for p in pairs]):>12}")
        print("  additional gap slot, change in miss-hit: " +
              ", ".join(span([p["step_minus_step"][i] for p in pairs]) for i in range(6)))
        print("  four words minus gap 3, hit / miss / interaction: " +
              " / ".join(span([p[f"four_minus_gap3_{key}"] for p in pairs])
                         for key in ("hit", "miss", "interaction")))


if __name__ == "__main__":
    main()
