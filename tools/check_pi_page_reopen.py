"""Decode PCS1 parameter 2 and measure signed page-open and row contrasts."""

import argparse
from collections import defaultdict
from fractions import Fraction
from itertools import combinations
import json
from pathlib import Path
import struct

try:
    from .check_pi_buffer_drain import decode_row, delta, difference
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_buffer_drain import decode_row, delta, difference
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">33I")
ROW = struct.Struct(">55I")
ARMS = ((128, 7, 0), (128, 6, 0), (128, 5, 0), (512, 7, 0), (1024, 7, 0),
        (2048, 7, 0), (2048, 6, 0), (2048, 5, 0), (2048, 7, 1),
        (4096, 7, 0), (4096, 6, 0), (4096, 5, 0), (4096, 7, 1))
CELLS = [(delay, *arm) for delay in range(4) for arm in ARMS]


def pages(length, pgs):
    return 1 + ((length - 1) >> (pgs + 2))


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2463, 2, 0):
            raise ValueError("Expected a #2463 parameter-2 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PPR1 header")
    h = HEADER.unpack_from(raw)
    magic, version, stride, complete, expected, flags, elapsed, profile = h[:8]
    if (magic, version, stride, profile) != (0x50505231, 1, ROW.size, 2):
        raise ValueError("Unknown PPR1 packet layout")
    schedule = [(visit, *cell) for visit in range(2) for cell in (reversed(CELLS) if visit else CELLS)]
    if expected != len(schedule) or complete > expected or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Invalid PPR1 packet size")

    rows = []
    origin, lead = h[31:33]
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = decode_row(words)
        pgs, delay, opened, terminal, restored, edge_lo, edge_hi, paused_ri = words[47:55]
        if (row["visit"], delay, row["length"], pgs, row["prime"]) != schedule[i] or row["probe"] != "poll":
            raise ValueError(f"Unexpected PPR1 visit at row {i}")
        issue = row["issue"][0]
        if row["issue_phase"] is not None:
            row["issue_phase"] = 2 * (delta(issue, origin) % 3) + (row["issue_phase"] & 1)
        rows.append(dict(row, pgs=pgs, delay=delay, domain_pgs=(opened, terminal, restored),
                         pages=pages(row["length"], pgs), ri_edge=(edge_lo, edge_hi), paused_ri=paused_ri,
                         age=(delta(issue, edge_hi), delta(issue, edge_lo)),
                         from_open=tuple(delta(t, issue) for t in row["irq"])))
    return dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags, elapsed_count=elapsed,
                source=h[9], dest=h[10], primes=h[11:13], offer=h[14], poll=h[15], domain=h[18:22],
                origin=origin, lead=lead, rows=rows)


def intersection(bands):
    return max(lo for lo, _ in bands), min(hi for _, hi in bands)


def timing(packet):
    grouped = defaultdict(list)
    for r in packet["rows"]:
        if not r["flags"]:
            grouped[r["visit"], r["length"], r["pgs"], r["prime"]].append(r)
    summaries = []
    signed = []
    residuals = []
    for visit in range(2):
        bands = {}
        for length, pgs, prime in ARMS:
            rows = grouped.get((visit, length, pgs, prime), [])
            if len(rows) != 4:
                continue
            band = intersection([r["from_open"] for r in rows])
            summaries.append(dict(visit=visit, length=length, pgs=pgs, prime=prime, band=band,
                                  issue_widths=sorted({r["issue_width"] for r in rows}),
                                  opening=intersection([r["age"] for r in rows])))
            if band[0] <= band[1]:
                bands[length, pgs, prime] = band
        for n in (128, 2048, 4096):
            for first, last in combinations((7, 6, 5), 2):
                before, after = bands.get((n, first, 0)), bands.get((n, last, 0))
                if before is not None and after is not None:
                    extra = pages(n, last) - pages(n, first)
                    signed.append(dict(visit=visit, length=n, pgs=(first, last), extra_opens=extra,
                                       count=difference(after, before)))
        for n in (2048, 4096):
            same, other = bands.get((n, 7, 0)), bands.get((n, 7, 1))
            if same is not None and other is not None:
                residuals.append(dict(visit=visit, length=n, prime_count=difference(other, same)))
        one, four = bands.get((512, 7, 0)), bands.get((2048, 7, 0))
        if one and four:
            for n, step in ((1024, 1), (4096, 7)):
                observed = bands.get((n, 7, 0))
                if observed is None:
                    continue
                # Project T(512) plus step thirds of T(2048) - T(512).
                terms = [(3, observed), (step - 3, one), (-step, four)]
                endpoints = [sorted((weight * lo, weight * hi)) for weight, (lo, hi) in terms]
                residuals.append(dict(visit=visit, length=n, residual_count_thirds=tuple(map(sum, zip(*endpoints)))))
    return dict(bands=summaries, signed=signed, rows_and_primes=residuals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require complete and passing packets")
    args = parser.parse_args()
    failed = False
    for path in args.packet:
        data = decode(path.read_bytes())
        details = timing(data)
        failed |= bool(data["complete"] != data["expected"] or data["flags"] or any(r["flags"] for r in data["rows"]))
        if mailbox := data["mailbox"]:
            kind, value, lower, upper = mailbox["result"]
            failed |= kind not in (1, 3, 8) or not lower <= value <= upper
        if args.json:
            print(json.dumps(dict(path=str(path), **data, **details)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']} visits, flags {data['flags']:#x}")
        for item in details["bands"]:
            print(item)
        for item in details["signed"]:
            clocks = tuple(str(Fraction(4 * t, 3 * item["extra_opens"])) for t in item["count"]) if item["extra_opens"] else ()
            print(dict(item, rcp_clocks_per_reopen=clocks))
        for item in details["rows_and_primes"]:
            print(item)
    return bool(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
