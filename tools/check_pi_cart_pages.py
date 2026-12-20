"""Decode PCS1 and pair PI page placements by actual CPU and refresh opening."""

import argparse
from itertools import combinations, product
import json
from pathlib import Path
import struct

try:
    from .check_pi_buffer_drain import decode_row, delta, difference
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_buffer_drain import decode_row, delta, difference
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">37I")
ROW = struct.Struct(">52I")
LENGTHS = (128, 256, 512, 1168, 4096)
OFFSETS = (0, 0x80, 0x180)
AGES = (512, 1536, 2880)
TAP_SHIFTS = (-48, -16, 0, 16, 48, 80, 112)
AXES = ("visit", "length", "launch", "repeat", "offset", "probe")


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2463, 0, "PCS1"):
            raise ValueError("Expected the #2463 PCS1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PCS1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, full = h[:8]
    if (magic, version, stride) != (0x50435331, 1, ROW.size) or full not in (0, 1):
        raise ValueError("Unknown PCS1 packet layout")
    if mailbox is not None and mailbox["parameter"] != full:
        raise ValueError("PCS1 mailbox profile mismatch")
    lengths, offsets = LENGTHS, range(len(OFFSETS))
    if full:
        cells = [(length, launch, repeat, offset, "poll")
                 for length, launch, offset, repeat in product(lengths, range(3), offsets, range(2))]
        cells.extend((4096, 0, tap, offset, "cart") for offset, tap in product(offsets, range(len(TAP_SHIFTS))))
    else:
        cells = [(length, 0, 0, offset, "poll") for length, offset in product(lengths, offsets)]
        cells.extend((4096, 2, 0, offset, "poll") for offset in offsets)
    order = [(visit, *cell) for visit in range(2) for cell in (reversed(cells) if visit else cells)]
    if expected != len(order) or complete > expected or len(raw) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid PCS1 packet length")

    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = decode_row(words)
        offset, launch, repeat, edge_lo, edge_hi = words[47:]
        if (r["visit"], r["length"], launch, repeat, offset, r["probe"]) != order[i] or r["prime"] != 0:
            raise ValueError(f"Unexpected PCS1 visit at row {i}")
        distance = OFFSETS[offset]
        age = (delta(r["issue"][0], edge_hi), delta(r["issue"][0], edge_lo)) if edge_lo or edge_hi else None
        r.update(offset=distance, launch=launch, repeat=repeat, ri_edge=(edge_lo, edge_hi), age=age,
                 source=h[9] + distance, pages=1 + (distance + r["length"] - 1) // 512)
        if r["tap"] is not None:
            r["tap"]["cursor"] = r["tap"]["value"] - r["source"]
        rows.append(r)
    names = ("asset", "source", "dest", "prime_same", "prime_other", "code", "offer", "poll", "cause_tap", "cursor_tap")
    return dict(zip(names, h[8:18])) | dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags,
        full=bool(full), elapsed_count=elapsed, domain=h[18:22], initial=h[22:31], ages=h[31:34],
        tap_center=h[34:37], rows=rows)


def common_opening(a, b):
    if a["flags"] or b["flags"] or a["age"] is None or b["age"] is None:
        return None
    if a["issue_phase"] != b["issue_phase"] or a["ri"][0] != b["ri"][0]:
        return None
    lo, hi = max(a["age"][0], b["age"][0]), min(a["age"][1], b["age"][1])
    return (lo, hi) if lo <= hi else None


def paired(packet):
    cohorts = {}
    for r in packet["rows"]:
        if r["probe"] == "poll":
            key = tuple(r[k] for k in AXES[:4])
            cohorts.setdefault(key, {})[r["offset"]] = r
    pairs = []
    for key, cohort in cohorts.items():
        for left, right in combinations(OFFSETS, 2):
            a, b = cohort.get(left), cohort.get(right)
            if a and b and (age := common_opening(a, b)) is not None:
                pairs.append(dict(zip(AXES, key)) | dict(start=left, end=right,
                    opening=age, pages=b["pages"] - a["pages"], irq=difference(b["irq_age"], a["irq_age"]),
                    end_banks=[r["ri"][1] >> 16 & 1 for r in (a, b)]))
    return pairs


def compare(reference, candidate):
    before = {tuple(r[k] for k in AXES): r for r in reference["rows"]}
    rows = []
    for r in candidate["rows"]:
        key = tuple(r[k] for k in AXES)
        a = before.get(key)
        if a and (age := common_opening(a, r)) is not None:
            rows.append(dict(zip(AXES, key)) | dict(opening=age, irq=difference(r["irq_age"], a["irq_age"]),
                cursor=r["tap"]["cursor"] - a["tap"]["cursor"] if r["tap"] else None))
    return rows


def bounds(intervals):
    return min(a for a, _ in intervals), max(b for _, b in intervals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reference = None
    for path in args.packet:
        data = decode(path.read_bytes())
        matches = paired(data)
        cross = compare(reference, data) if reference is not None else []
        if reference is None:
            reference = data
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=matches, minus_first=cross)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']} flags {data['flags']:#x}, {len(matches)} matched pairs")
        for launch, length in product(range(3), LENGTHS):
            quiet = [r for r in data["rows"] if (r["launch"], r["length"], r["probe"]) == (launch, length, "poll")]
            if not quiet:
                continue
            absolute = [bounds([r["irq_age"] for r in quiet if r["offset"] == base]) for base in OFFSETS]
            signed = []
            for first, last in combinations(OFFSETS, 2):
                cohort = [r["irq"] for r in matches if (r["launch"],r["length"],r["start"],r["end"]) ==
                          (launch, length, first, last)]
                signed.append(bounds(cohort) if cohort else None)
            print(f"age {data['ages'][launch]:4} bytes {length:4}   IRQ {absolute}   signed {signed}")
        print(f"{len(cross)} matched openings vs first packet")


if __name__ == "__main__":
    main()
