#!/usr/bin/env python3
"""Check SLP1 phase, prefix, and sustained-SP receipts."""
import argparse
from collections import Counter
import json
from pathlib import Path
from struct import Struct
import sys

from check_ifetch_sp_local_strobe import MARK, MARKERS, delta, signed, triplets
from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, RI_BANK, RI_ENABLE, ROW_SIZE, decode_row, markers,
)
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

ID = 1457
PROFILES = range(0x142, 0x148)
META = Struct(">5I")
EXTRA = Struct(">27I")
CLOCK_OFFSET = HEADER.size + META.size + (48 + 2 + 8) * 4
ROWS_OFFSET = CLOCK_OFFSET + GROUP.size + MARKERS * MARK.size
TAPS = ("entry", "head", "prefix", "drain_start", "return")


def decode_visit(data, offset, index, include_markers=False):
    row = decode_row(data, offset, index, witnesses=None if include_markers else [])
    words = EXTRA.unpack_from(data, offset + ROW_SIZE)
    form, cut, trips, age, parity, edges, rise = words[:7]
    row.update(form=form, cut=cut, trips=trips, age=age, parity=parity,
               edges=edges, rise=rise, polarity="fall" if (row["line"] - rise) % 2 else "rise",
               data=words[7:15], sp=(words[15:18], words[18:21]),
               expected=signed(words[21]), reset_expected=signed(words[22]),
               last_edge=tuple(map(signed, words[23:25])), period=tuple(map(signed, words[25:27])))
    if row["complete"]:
        elapsed_clocks, opening_half, closing_half = triplets(row["opening"] + row["closing"])
        row.update(recomputed_clocks=elapsed_clocks, opening_half=opening_half, closing_half=closing_half)
        for tap, stamp in zip(TAPS, (row["entry"], *row["interior"], row["terminal"], row["drain"]), strict=True):
            lower = 2 * delta(stamp, row["opening"][2]) - opening_half
            row[f"{tap}_clocks"] = (lower, lower + 1)
    return row


def decode(data, include_markers=False):
    box = None
    if data.startswith(b"ASMB"):
        box, data = decode_mailbox(data)
    if len(data) < ROWS_OFFSET:
        raise ValueError("Truncated SLP1 packet")
    magic, version, profile, flags, _, elapsed, *restored = HEADER.unpack_from(data)
    if (magic, version) != (0x534c5031, 2) or profile not in PROFILES:
        raise ValueError("Incorrect SLP1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (ID, profile, "SLP1"):
        raise ValueError("Incorrect SLP1 mailbox")
    complete, expected, stride, restored_bytes, saved = META.unpack_from(data, HEADER.size)
    if (stride != ROW_SIZE + EXTRA.size or complete > expected or
            ROWS_OFFSET + complete * stride != len(data)):
        raise ValueError("Incorrect SLP1 packet size or row count")

    clock = GROUP.unpack_from(data, CLOCK_OFFSET)
    horizontal, leap, period, ri, base, origin, trained, _, clock_flags, *rates = clock
    if trained > MARKERS:
        raise ValueError("Incorrect SLP1 training count")
    rows = [decode_visit(data, ROWS_OFFSET + index * stride, index, include_markers)
            for index in range(complete)]
    packet = dict(box=box, version=version, profile=profile, flags=flags, elapsed=elapsed,
                  complete=complete, expected=expected, restored=restored, restored_bytes=restored_bytes,
                  saved=saved, horizontal=horizontal, leap=leap, period=period, ri=ri, base=base,
                  origin=origin, trained=trained, clock_flags=clock_flags, rates=rates, rows=rows)
    if include_markers:
        packet["training"] = markers(data, CLOCK_OFFSET + GROUP.size, trained)
    return packet


def check(packet):
    if (packet["flags"] or packet["clock_flags"] or packet["complete"] != packet["expected"] or
            packet["trained"] != MARKERS or not packet["saved"] or not packet["restored_bytes"]):
        raise ValueError(f"Incomplete SLP1 fixture or failed guest flags {packet['flags']:#x}")
    if packet["box"] and not passing_result(packet["box"]):
        raise ValueError(f"SLP1 guest verdict {packet['box']['result']}")
    exact = Counter()
    other = Counter()
    for row in packet["rows"]:
        if not row["complete"] or row["flags"]:
            raise ValueError(f"SLP1 visit {row['index']} did not complete cleanly")
        ri = packet["ri"] & ~(RI_BANK | (0 if row["automatic"] else RI_ENABLE))
        reason = (
            ("opening", row["opening"][2] != row["target"] or row["line"] % 2 != row["parity"]),
            ("phase", row["phase"] != 2 * (delta(row["opening"][2], packet["origin"]) % 3) + row["opening_half"]),
            ("Count half", row["half"] != row["opening_half"] or row["clocks"] != row["recomputed_clocks"]),
            ("guard", row["guard"][2] - row["guard"][0] >= 512 or row["guard"][3] - row["guard"][0] > 600),
            ("refresh", (row["ri_after"] & ~RI_BANK) != ri or row["ri_before"] != (ri | RI_BANK) or
             (row["ri_restored"] ^ packet["ri"]) & ~RI_BANK),
            ("SP status", row["sp"][0][1] != row["sp"][1][1] or
             delta(row["opening"][0], row["sp"][0][2]) <= 0 or
             delta(row["sp"][1][0], row["closing"][2]) <= 0),
            ("exact grade", row["expected"] >= 0 and row["clocks"] != row["expected"]),
        )
        failures = [name for name, bad in reason if bad]
        if failures:
            raise ValueError(f"SLP1 visit {row['index']}: {', '.join(failures)}")
        coverage = (row["form"], row["edges"])
        (exact if row["expected"] >= 0 else other)[coverage] += 1
    return dict(exact=sum(exact.values()), observational=sum(other.values()),
                polarity=dict(Counter(row["polarity"] for row in packet["rows"])),
                phases=sorted({row["phase"] for row in packet["rows"]}),
                closes=sorted({row["closing_half"] for row in packet["rows"]}),
                carry_separations=[
                    row["index"] for row in packet["rows"]
                    if row["reset_expected"] >= 0 and row["expected"] >= 0 and
                    row["reset_expected"] != row["expected"]
                ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true", help="Include visit coordinates and Count bounds")
    args = parser.parse_args()
    results = {}
    try:
        for path in args.packets:
            packet = decode(path.read_bytes())
            if args.check:
                packet["coverage"] = check(packet)
            if not args.rows:
                del packet["rows"]
            results[str(path)] = packet
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(results, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
