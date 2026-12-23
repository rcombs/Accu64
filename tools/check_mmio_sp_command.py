#!/usr/bin/env python3
"""Decode PSC1 single-register visits and match their measured launch apertures."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_mmio_sp_return import elapsed, intersecting_phase, opening_apertures, phase_key, relative

HEADER = Struct(">12I")
ROW = Struct(">30Ii7I")
SHAPES = ("read-8", "read-128", "write-8", "write-128")
PROBES = ("dry-a", "SP_STATUS", "MI_INTR", "DPC_CLOCK", "VI_CURRENT", "dry-b")
TAPS = ("none", "head", "tail", "busy")
FULL_COUNTS = {1: 1440, 2: 1698, 3: 1713, 4: 1713}


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("truncated PSC1 header")
    magic, version, count, stride, flags, pc, entry, offer, source, vi, h, v = HEADER.unpack_from(data)
    if (magic != 0x50534331 or version not in FULL_COUNTS or count > FULL_COUNTS[version] or stride != ROW.size
            or len(data) != HEADER.size + count * stride):
        raise ValueError("invalid PSC1 framing")
    rows = []
    for fields in ROW.iter_unpack(data[HEADER.size:]):
        (target, phase, edge_lo, edge_hi, ri_lo, ri_hi, release_lo, release_hi, opening, close, value,
         cause_before, cause_after, irq_lo, irq_hi, cause_lo, cause_hi, runway, _, _, source_ptr,
         prime_lo, prime_hi, prime_word, gate, shape, active, probe, tap, slot, shift,
         clocks, errors, ri_after, status, cursor, mi, observed) = fields
        if shape >= len(SHAPES) or probe >= len(PROBES) or tap >= len(TAPS) or active > 1:
            raise ValueError("invalid PSC1 visit")
        open_half = 2 - elapsed(cause_lo, opening)
        close_half = elapsed(close, cause_hi) - 1
        row = dict(
            shape=SHAPES[shape], active=bool(active), probe=PROBES[probe], tap=TAPS[tap], slot=slot,
            shift=shift, target=target, phase=phase, edge=[edge_lo, edge_hi], ri=[ri_lo, ri_hi, ri_after],
            release=[release_lo, release_hi], prime=[prime_lo, prime_hi], prime_word=prime_word,
            source_ptr=source_ptr, runway=runway, gate=gate,
            cpu=[opening, close], opening=elapsed(release_lo, opening), halves=[open_half, close_half],
            opening_phase=2 * (opening % 3) + open_half, clocks=clocks, value=value,
            cause=[cause_before, cause_after], cause_bracket=[cause_lo, cause_hi], irq=[irq_lo, irq_hi],
            flags=errors, status=status, cursor=cursor, mi=mi, observed=observed,
        )
        row["apertures"] = opening_apertures(row)
        # Count ticks are four master clocks and nominal RSP scalar slots
        # are three. This uses the CPU release bracket as the origin. The
        # first RSP issue and the DMA grant are not timestamped here.
        row["programmed_rsp_offer_slot"] = offer + shift
        row["opening_minus_nominal_offer_master"] = [
            4 * relative(release_hi, opening) + 2 * open_half - 1 - 3 * (offer + shift),
            4 * relative(release_lo, opening) + 2 * open_half - 3 * (offer + shift),
        ]
        rows.append(row)
    return dict(sha256=sha256(data).hexdigest(), version=version, count=count, flags=flags, access_pc=pc, entry=entry,
                base_offer_slot=offer, source=source, video=[vi, h, v], rows=rows)


def key(row):
    return tuple(row[k] for k in ("shape", "phase", "shift", "tap", "slot", "probe", "active"))


def comparison(a, b):
    matched = not (a["flags"] or b["flags"]) and intersecting_phase(a, b)
    return dict(test=key(a), control=key(b), matched=matched,
                exact_phase=matched and phase_key(a) == phase_key(b),
                cpu_delta=a["clocks"] - b["clocks"] if matched else None,
                observations=[a["observed"], b["observed"]], openings=[a["apertures"], b["apertures"]])


def contrasts(packet):
    rows = packet["rows"]
    table = {key(r): r for r in rows}
    results = []
    for r in rows:
        shape, phase, shift, tap, slot, probe, active = key(r)
        cohort = (shape, phase, shift, tap, slot)
        if tap != "none":
            ref_key = (*cohort, "dry-a", active) if probe != "dry-a" else None
        else:
            ref_key = (*cohort, probe, False) if active else None
        if ref_key in table:
            results.append(comparison(r, table[ref_key]))
        if tap == "none" and probe == "dry-b" and (*cohort, "dry-a", active) in table:
            results.append(comparison(r, table[(*cohort, "dry-a", active)]))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(path.read_bytes()) for path in args.packets]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    for packet in packets:
        pairs = contrasts(packet)
        print(f"{packet['sha256']} {packet['count']} visits, guest flags {packet['flags']:#x}")
        print("Matched CPU and progress contrasts", dict(sorted(Counter(
            (p["test"][3], p["test"][5], p["cpu_delta"])
            for p in pairs if p["matched"]).items())))
        print(f"{sum(not p['matched'] for p in pairs)} unmatched comparisons")
        packet["contrasts"] = pairs
    result = dict(packets=packets)
    if len(packets) == 2:
        first, second = [{key(r): r for r in p["rows"]} for p in packets]
        result["reciprocal"] = [comparison(row, second[k]) for k, row in first.items() if k in second]
        result["unpaired_keys"] = sorted(first.keys() ^ second.keys())
        print(f"{sum(p['matched'] for p in result['reciprocal'])}/{len(result['reciprocal'])} matched reciprocal apertures")
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    if args.check:
        return int(any(p["flags"] or p["count"] not in (FULL_COUNTS[p["version"]], 4 if p["version"] == 4 else 12)
                       for p in packets))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
