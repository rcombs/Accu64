"""Decode PAS1 and compare posted PI commands with phase-matched controls."""

import argparse
import json
from itertools import product
from pathlib import Path
import struct

from check_icache_victim_prime import phase, relative


HEADER = struct.Struct(">25I")
ROW = struct.Struct(">34I")
COMMANDS = ("launch-sham", "length", "ack-sham", "ack")
GAPS = (None, 0, 1, 3, 12)
PROBES = ("quiet", "early", "late")
COHORT = ("pass_index", "command", "probe", "phase")


def schedule(full):
    cells = list(product(COMMANDS, GAPS, PROBES, range(6) if full else (0, 3)))
    for pass_index in range(2):
        yield from ((pass_index, *cell) for cell in (reversed(cells) if pass_index else cells))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PAS1 header")
    h = HEADER.unpack_from(raw)
    magic, version, complete, expected, flags, stride, full, elapsed = h[:8]
    if (magic, version, stride) != (0x50415331, 1, ROW.size) or full not in (0, 1):
        raise ValueError("Unknown PAS1 packet layout")
    visits = list(schedule(full))
    if expected != len(visits) or complete > expected or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Incorrect PAS1 packet length or schedule")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, command, predecessor, probe, requested, row_flags = words[:6]
        if not (command < len(COMMANDS) and predecessor < len(GAPS) and probe < len(PROBES)):
            raise ValueError(f"Unknown PAS1 arm at row {i}")
        key = (visit, COMMANDS[command], GAPS[predecessor], PROBES[probe], requested)
        if key != visits[i]:
            raise ValueError(f"Incorrect PAS1 visit at row {i}")
        w = words[18:]
        stamps, edge = w[4:8], w[13:15]
        early, late = w[8:10], w[10:12]
        bracket = late if probe == 2 else early
        rows.append(dict(zip(("pass_index", "command", "gap", "probe", "requested"), key)) | dict(
            flags=row_flags, phase=phase(stamps[:3]), stamps=stamps, ri_edge=edge,
            age=(relative(stamps[2], edge[1]), relative(stamps[2], edge[0])) if any(edge) else None,
            admission=relative(stamps[3], stamps[2]), early=early, late=late, tap_value=w[12],
            tap_age=(relative(bracket[0], stamps[2]), relative(bracket[1], stamps[2])),
            ri=(w[15], words[8]), beam=words[6:8], status_before=words[9], mi_before=words[10],
            status_after=words[11], mi_after=words[12], dram_after=words[13], cart_after=words[14],
            ram_value=words[15], completion=words[16:18], target=w[1], store_word=w[2], probe_addr=w[3],
        ))
    return dict(complete=complete, expected=expected, flags=flags, elapsed_count=elapsed,
                full=full, runner=h[8], open=h[9], offer=h[10], early=h[11], late=h[12],
                ram=h[13], source=h[14], dest=h[15], bytes=h[16], video=h[17:21],
                domain=h[21:25], rows=rows)


def compare(control, candidate, predecessor_pair=False):
    """Return candidate minus control across intersecting RI-relative openings."""
    keys = COHORT if predecessor_pair else (*COHORT, "gap")
    by_key = {tuple(r[k] for k in keys): r for r in control
              if not r["flags"] and r["phase"] is not None and r["age"] is not None}
    for r in candidate:
        key = tuple(r[k] for k in keys)
        c = by_key.get(key)
        if c is None or r["flags"] or r["phase"] is None or r["age"] is None or r["ri"][0] != c["ri"][0]:
            continue
        opening = max(c["age"][0], r["age"][0]), min(c["age"][1], r["age"][1])
        if opening[0] > opening[1]:
            continue
        yield dict(zip(keys, key)) | dict(
            gap=r["gap"], opening=opening, admission=r["admission"] - c["admission"],
            tap_age=(c["tap_age"], r["tap_age"]), tap_value=(c["tap_value"], r["tap_value"]),
        )


def paired(data):
    rows = data["rows"]
    return list(compare((r for r in rows if r["gap"] is None),
                        (r for r in rows if r["gap"] is not None), predecessor_pair=True))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    reference = decode(args.reference.read_bytes()) if args.reference else None
    for path in args.packet:
        data = decode(path.read_bytes())
        data["predecessor_pairs"] = paired(data)
        if reference:
            data["comparison"] = list(compare(reference["rows"], data["rows"]))
        if not args.rows:
            del data["rows"]
        print(json.dumps(dict(path=str(path), **data)))


if __name__ == "__main__":
    main()
