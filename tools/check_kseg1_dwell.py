#!/usr/bin/env python3
"""Check and compare the #1473 KSEG1 page-prime dwell profile."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

DWELLS = (4096, 550000, 575000, 600000, 650000, 700000, 750000, 768000, 800000)
PAGES = ("same", "adjacent")
MODES = ("enabled", "excluded")
CASES = tuple(product(range(2), DWELLS, PAGES, MODES))
HEADER = struct.Struct(">4s20I")
ROW = struct.Struct(">24I")
RI_ENABLE, RI_BANK = 0x20000, 0x10000
TARGET, PRIME_TAGS = 0x71946a1d, (0x93af4705, 0x28c6539b)


def elapsed(end, start):
    return (end - start) & 0xffffffff


def decode(raw):
    if len(raw) != HEADER.size + len(CASES) * ROW.size:
        raise ValueError(f"Unexpected #1473 dwell packet length {len(raw)}")
    magic, version, ready, tv, completed, failed, target, same, adjacent, *devices = HEADER.unpack_from(raw)
    if ((magic, version, ready, tv) != (b"ZXD1", 1, 1, 1)
            or target % 0x800 or same != target + 64 or adjacent != target - 0x800 + 64
            or (target ^ adjacent) >= 0x100000):
        raise ValueError("Invalid #1473 dwell packet or prime addresses")
    errors = []
    if completed != len(CASES) or failed:
        errors.append(f"Guest {completed}/{len(CASES)} arms, failure mask {failed:#x}")
    for state in (devices[:6], devices[6:]):
        control, hstart, vstart, status, _, busy = state
        if (control, hstart, vstart, status & 1, busy) != (0, 0, 0x03ff0000, 0, 0):
            errors.append(f"Device guards {state}")
    if devices[4] != devices[10]:
        errors.append("Raw MI changed")
    rows = {}
    for i, (key, words) in enumerate(zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True)):
        visit, deadline, page, mode = key
        (sequence, requested, prime, guest, pause, ri_before, p0, p1, value,
         gate_start, previous, t0, t1, loaded, consumed, ri_during, gate_end, ri_after,
         b0, beam_start, b1, e0, beam_end, e1) = words
        expected_sequence = i + 1 if not visit else len(CASES) + len(CASES) // 2 - i
        dwell = elapsed(t0, p1)
        lead = elapsed(t0, gate_start)
        half = elapsed(t0, previous)
        duration = elapsed(t1, t0)
        if (guest & ~32 or sequence != expected_sequence or requested != deadline
                or prime != (same if page == "same" else adjacent) or pause != (mode == "excluded")):
            errors.append(f"{key}: setup, order, or guest guards {guest:#x}")
        if (value, loaded, consumed) != (PRIME_TAGS[PAGES.index(page)], TARGET, TARGET ^ 0x5e37):
            errors.append(f"{key}: prime, target, or dependent value")
        if (not ri_before & ri_after & RI_ENABLE or bool(ri_during & RI_ENABLE) == bool(pause)
                or (ri_before ^ ri_after) & ~RI_BANK or (ri_before ^ ri_during) & ~(RI_ENABLE | RI_BANK)):
            errors.append(f"{key}: refresh gate or restore")
        if (not deadline - 1024 <= dwell <= deadline + 3072 or not 93 <= lead < 6000
                or not 0 < elapsed(p1, p0) < 512 or not 0 < duration < 512
                or half > 1 or not lead < elapsed(gate_end, gate_start) < 6000
                or not 0 < elapsed(p0, b1) < 2048 or not 0 < elapsed(e0, gate_end) < 2048
                or beam_start != beam_end or not 0 < elapsed(b1, b0) < 512
                or not 0 < elapsed(e1, e0) < 512):
            errors.append(f"{key}: Count or video bracket")
        band = (17, 18) if page == "same" else (21, 22)
        if not band[0] <= duration <= band[1]:
            errors.append(f"{key}: {duration} Count outside {band}")
        rows[key] = dict(visit=visit, requested=deadline, page=page, refresh=mode,
                         sequence=sequence, prime=prime, guest=guest,
                         ri=[ri_before, ri_during, ri_after], prime_count=[p0, p1],
                         prime_value=value, gate_count=[gate_start, gate_end],
                         load_count=[t0, t1], adjacent_count=previous, adjacent_delta=half,
                         loaded=loaded, consumed=consumed, dwell=dwell, duration=duration,
                         aperture_before=[b0, beam_start, b1], aperture_after=[e0, beam_end, e1])
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, target=target, same=same, adjacent=adjacent,
                devices_before=devices[:6], devices_after=devices[6:], rows=rows, errors=errors)


def contrasts(rows):
    for visit, dwell in product(range(2), DWELLS):
        same_on, same_off, other_on, other_off = (
            rows[visit, dwell, page, mode] for page, mode in product(PAGES, MODES)
        )
        a, b, c, d = (row["duration"] for row in (same_on, same_off, other_on, other_off))
        yield dict(visit=visit, requested=dwell, durations=[a, b, c, d],
                   different_minus_same_enabled=c - a, different_minus_same_excluded=d - b,
                   excluded_minus_enabled_same=b - a, excluded_minus_enabled_different=d - c,
                   page_refresh_interaction=(d - b) - (c - a),
                   actual_dwells=[row["dwell"] for row in (same_on, same_off, other_on, other_off)],
                   adjacent_deltas=[row["adjacent_delta"] for row in (same_on, same_off, other_on, other_off)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", action="append", type=Path, default=[])
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    rows = report["rows"]
    references = []
    for path in args.reference:
        ref = decode(path.read_bytes())
        references.append(dict(sha256=ref["sha256"], errors=ref["errors"], residuals=[
            dict(visit=key[0], requested=key[1], page=key[2], refresh=key[3],
                 count=row["duration"] - ref["rows"][key]["duration"],
                 dwell=row["dwell"] - ref["rows"][key]["dwell"],
                 adjacent_delta=[row["adjacent_delta"], ref["rows"][key]["adjacent_delta"]])
            for key, row in rows.items()
        ]))
    report.update(rows=list(rows.values()), contrasts=list(contrasts(rows)), references=references)
    print(json.dumps(report, indent=2))
    return bool(report["failed"])


if __name__ == "__main__":
    raise SystemExit(main())
