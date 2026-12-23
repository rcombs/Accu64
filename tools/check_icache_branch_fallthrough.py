"""Decode BFT1 and compare timings at common beam-relative issue phases."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_icache_victim_prime import phase, relative, span


HEADER = struct.Struct(">36I")
ROWS = {1: struct.Struct(">32I"), 2: struct.Struct(">32I"), 3: struct.Struct(">35I")}
PATHS = ("beq-taken", "beq-untaken", "bne-taken", "bne-untaken",
         "j", "jal", "jr", "beq-same-line", "beq-next-line")
SLOTS = ("nop", "addiu")
PRIMES = ("alias", "follower")
OFFSETS = (16, 20, 24, 28)
KEYS = ("visit", "offset", "path", "slot", "phase")
VIDEO = ("control", "origin", "width", "h_start", "v_start", "h_sync", "v_sync",
         "leap", "x_scale", "y_scale", "busy")


def issue_phases(full, version, offset, path):
    if full:
        return range(6)
    if version == 1:
        return (0, 3)
    if offset == 28 or path.endswith("-untaken"):
        follower = 5 + (28 - offset) // 4
    elif path == "beq-next-line":
        follower = 6
    else:
        return (0, 3)
    fast = -follower % 3
    return fast, fast + 1


def schedule(full, version=1):
    cells = [
        (offset, path, slot, prime, requested)
        for offset, path, slot in product(OFFSETS, PATHS, SLOTS)
        if full or slot == "nop" or offset in (20, 24)
        for requested, prime in product(issue_phases(full, version, offset, path), PRIMES)
    ]
    for visit in range(2):
        yield from ((visit, *cell) for cell in (reversed(cells) if visit else cells))


def alias_timing(sample):
    if len(sample) < 27:
        return {}
    before, after = sample[24:26]
    opening, closing = sample[15:17]
    branch_half = relative(sample[4], sample[3]) - 1
    open_half = 1 - relative(opening, before)
    close_half = relative(after, closing)
    record = dict(alias_phase_stamps=[before, after])
    if all(half in (0, 1) for half in (branch_half, open_half, close_half)):
        record.update(alias_setup_cycles=2 * relative(opening, sample[3]) + open_half - branch_half,
                      alias_cycles=2 * relative(closing, opening) + close_half - open_half)
    return record


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated BFT1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, flags, elapsed, full = h[:7]
    layout = ROWS.get(version)
    if magic != 0x42465431 or layout is None or stride != layout.size or full not in (0, 1):
        raise ValueError("Unknown BFT1 packet layout")
    expected = list(schedule(full, version))
    header_bytes = HEADER.size + (4 if version >= 2 else 0)
    if complete > len(expected) or len(raw) != header_bytes + layout.size * complete:
        raise ValueError("Invalid BFT1 packet length")
    origin = struct.unpack_from(">I", raw, HEADER.size)[0] if version >= 2 else None
    runner, opening, close, source, follower, target, witness = h[7:14]
    rows = []
    for index, row in enumerate(layout.iter_unpack(raw[header_bytes:])):
        visit, offset, path, slot, prime, requested, cycles, row_flags = row[:8]
        if not (path < len(PATHS) and slot < len(SLOTS) and prime < len(PRIMES)):
            raise ValueError(f"Unknown BFT1 arm at record {index}")
        cell = (visit, offset, PATHS[path], SLOTS[slot], PRIMES[prime], requested)
        if cell != expected[index]:
            raise ValueError(f"Unexpected BFT1 arm at record {index}")
        s = row[8:]
        stamp, edge = s[:6], s[20:22]
        age = (relative(stamp[2], edge[1]), relative(stamp[2], edge[0]))
        measured = phase(stamp)
        if measured is not None and origin is not None:
            measured = 2 * (relative(stamp[2], origin) % 3) + measured % 2
        rows.append(dict(zip((*KEYS[:-1], "prime", "requested"), cell)) | dict(
            phase=measured, age=age, cycles=cycles, flags=row_flags, stamp=stamp,
            tags=s[6:12], marker=s[12], slot_value=s[13], link=s[14], witness_stamps=s[15:17],
            witness_count=relative(s[16], s[15]), witness_marker=s[17], beam=s[18:20],
            edge=edge, ri=s[22:24], displaced=(s[8] & ~63) != (s[9] & ~63),
        ) | alias_timing(s))
    return dict(complete=complete, expected=len(expected), flags=flags, elapsed_count=elapsed,
                full=full, version=version, phase_origin=origin,
                runner=runner, open=opening, close=close, source=source,
                follower=follower, target=target, witness=witness,
                video=[dict(zip(VIDEO, h[start:start+11])) for start in (14, 25)], rows=rows)


def compare(a, b, placement_pair=False):
    """Report b minus a. Keep incorrect post-branch tags in matched cohorts."""
    keys = KEYS if placement_pair else (*KEYS, "prime")
    indexed = {tuple(r[key] for key in keys): r for r in a
               if r["phase"] is not None and not r["flags"] & ~64}
    for hi in b:
        tag = tuple(hi[key] for key in keys)
        lo = indexed.get(tag)
        if lo is None or hi["flags"] & ~64 or hi["phase"] is None:
            continue
        opening = max(lo["age"][0], hi["age"][0]), min(lo["age"][1], hi["age"][1])
        if opening[0] > opening[1]:
            continue
        comparison = dict(zip(keys, tag)) | dict(
            opening=opening, cycles=hi["cycles"] - lo["cycles"],
            witness_count=hi["witness_count"] - lo["witness_count"],
            tags=(lo["tags"][3:5], hi["tags"][3:5]),
            displaced=(lo["displaced"], hi["displaced"]),
            lines=(lo["beam"][0], hi["beam"][0]),
            ri_bank_match=(lo["ri"][0] & 0x10000) == (hi["ri"][0] & 0x10000),
        )
        if "alias_cycles" in hi and "alias_cycles" in lo:
            comparison["alias_cycles"] = hi["alias_cycles"] - lo["alias_cycles"]
        yield comparison


def paired(data):
    rows = data["rows"]
    return list(compare((r for r in rows if r["prime"] == "follower"),
                        (r for r in rows if r["prime"] == "alias"), placement_pair=True))


def summary(data, pairs):
    print(f"{data['complete']}/{data['expected']} visits, flags {data['flags']:#x}, "
          f"{data['elapsed_count']} Count")
    witness = "alias_cycles" if data["version"] >= 3 else "witness_count"
    unit = "CPU cycles" if data["version"] >= 3 else "Count"
    print(f"offset path             slot      alias branch / witness   follower branch / witness   alias displaced ({unit})")
    for offset, path, slot in product(OFFSETS, PATHS, SLOTS):
        arms = [[r for r in data["rows"] if (r["offset"], r["path"], r["slot"], r["prime"])
                 == (offset, path, slot, prime)] for prime in PRIMES]
        if not all(arms):
            continue
        ranges = []
        for arm in arms:
            branch_range = span([row["cycles"] for row in arm])
            witness_values = [row[witness] for row in arm if witness in row]
            witness_range = span(witness_values) if witness_values else "?"
            ranges.append(f"{branch_range} / {witness_range}")
        print(f"{offset:>6} {path:16} {slot:6} {ranges[0]:>21} {ranges[1]:>27}"
              f"   {sum(r['displaced'] for r in arms[0])}/{len(arms[0])}")
    if pairs:
        print(f"{len(pairs)} intersecting same-phase pairs, alias-prepared minus follower-prepared")
        for offset in OFFSETS:
            group = [p for p in pairs if p["offset"] == offset]
            values = [p[witness] for p in group if witness in p]
            if values:
                print(f"  +{offset}: {span([p['cycles'] for p in group])} CPU cycles, "
                      f"{span(values)} witness {unit}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--reference", type=Path, help="Match each packet against this physical packet")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = decode(args.reference.read_bytes()) if args.reference else None
    for path in args.packet:
        data = decode(path.read_bytes())
        pairs = paired(data)
        matches = list(compare(reference["rows"], data["rows"])) if reference else []
        if args.json:
            print(json.dumps(dict(path=str(path), **data, paired=pairs, comparison=matches)))
        else:
            print(path)
            summary(data, pairs)
            if reference:
                print(f"{len(matches)} phase-matched comparisons to {args.reference}")


if __name__ == "__main__":
    main()
