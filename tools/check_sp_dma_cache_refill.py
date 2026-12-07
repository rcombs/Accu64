#!/usr/bin/env python3
"""Decode matched clean D-cache refills during an RSP-issued wrapping DMEM DMA."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_sp_dma_sustained import (
    CPU_WORD, HEADER, LOCAL, MASK, STRIDE, WIDTH, comparisons, cursor, decode_position, minus, tag,
)

MAGIC = 0x53435231
CASE = struct.Struct(">107I")
VISITS = 4
LINES = 48
PHASES = (16384, 106496)
SPACING = 16384
ARMS = ("blank_warm", "blank_cold", "visible_warm", "visible_cold")
CUTS = ("before", "after", "common_first", "common_second", "terminal")


def aperture(sample):
    return [sample["lo"], sample["hi"]]


def difference(cold, warm):
    if cold["state"] == warm["state"] == "active":
        return minus(cold["position"], warm["position"])
    return None


def decode(raw):
    if len(raw) != HEADER.size + VISITS * len(ARMS) * CASE.size:
        raise ValueError(f"Unexpected refill packet length {len(raw)}")
    (magic, version, ready, failed, tv, ram, completed, source, span, cpu, scanout, local,
     vi, dp_end, ri_before, ri_after, prior, ack) = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1):
        raise ValueError("Missing complete refill packet")
    if (failed, tv, ram, completed) != (0, 1, 0x800000, VISITS * len(ARMS)):
        raise ValueError(f"Setup or guest failure {failed:#x}, {completed}/16 arms")
    if (source, span, cpu, scanout, local, vi) != (0x1d40e8, 255 * STRIDE + WIDTH, 0x335840,
                                                  0x3d8000, LOCAL, 0x13016):
        raise ValueError("Unexpected DMA, CPU or video geometry")
    if not prior & 0x20 or ack & 0x20 or not (ri_before & ri_after & (1 << 17)):
        raise ValueError("Drained DP/ACK or enabled refresh guard")
    rows = []
    checksum = LINES * CPU_WORD & MASK
    tags = [tag(255 * WIDTH // 4 + ((offset - LOCAL) & (WIDTH - 1)) // 4) for offset in (0, WIDTH - 4)]
    for index, words in enumerate(CASE.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(index, len(ARMS))
        hstart, beam, errors, pc, sp_ack, first, last, wrong, release_lo, release_hi = words[:10]
        mode, cache = ARMS[arm].split("_")
        name = f"{visit}/{ARMS[arm]}"
        phase = PHASES[visit >> 1]
        if (hstart != (0x6c02ec if mode == "visible" else 0) or beam & 0x3fe != 192
                or errors or pc != 0x54c or sp_ack & 0x21 or [first, last] != tags or wrong
                or release_lo != 0 or not release_hi):
            raise ValueError(f"{name}: launch, guards or terminal SP ACK")
        samples = [cursor(words[i:i + 18], source, span) for i in range(10, 100, 18)]
        before, after, common_first, common_second, terminal = samples
        if any(s["state"] == "incoherent" or s["hi"] <= s["lo"] or s["mi"] & 0x20
               or s["dpc_status"] & 0x742 or s["dpc_current"] != dp_end or s["dpc_end"] != dp_end
               for s in samples):
            raise ValueError(f"{name}: incoherent cursor or active DPC")
        lo0, dram0, hi0, lo1, dram1, hi1, observed = words[100:]
        if not (0 < release_hi < phase <= before["lo"] <= before["hi"] <= lo0 < hi0 < lo1 < hi1
                <= after["lo"] < after["hi"] <= common_first["lo"] < common_first["hi"]
                <= common_second["lo"] < common_second["hi"] <= terminal["lo"]
                and common_first["lo"] >= phase + SPACING and common_second["lo"] >= phase + 2 * SPACING):
            raise ValueError(f"{name}: Count aperture order")
        if (observed != checksum or before["loads"] != 0 or before["checksum"] != 0
                or any((s["loads"], s["checksum"]) != (LINES, checksum) for s in samples[1:])):
            raise ValueError(f"{name}: CPU load count or checksum")
        if terminal["state"] != "drained" or not terminal["mi"] & 1:
            raise ValueError(f"{name}: terminal cursor and raw MI.SP")
        begin, end = (decode_position(address, source) for address in (dram0, dram1))
        active = (before["state"] == after["state"] == "active" and begin is not None and end is not None
                  and before["position"][1] <= begin <= end <= after["position"][0])
        payload = end - begin if active else None
        elapsed = [lo1 - hi0, hi1 - lo0]
        regions = [dram0 >> 20, dram1 >> 20]
        relation = ("crossing" if regions[0] != regions[1]
                    else "same" if regions[0] == cpu >> 20 else "different")
        rows.append(dict(visit=visit, phase=phase, mode=mode, cache=cache, hstart=hstart, launch_beam=beam,
                         release=[release_lo, release_hi], pc=pc, ack=sp_ack, tags=[first, last], checksum=observed,
                         samples=dict(zip(CUTS, samples, strict=True)),
                         cursor_count=[[lo0, hi0], [lo1, hi1]], cursor_dram=[dram0, dram1],
                         loop_count=elapsed[0], cursor_interval_count=elapsed, active_burst=active,
                         source_region=relation if active else None, burst_payload=payload,
                         burst_bytes_per_count=[payload / elapsed[1], payload / elapsed[0]] if active else None))
    return dict(sha256=sha256(raw).hexdigest(), tv=tv, ram=ram, completed=completed, source=source, span=span,
                cpu=cpu, scanout=scanout, local=local, vi_control=vi, dp_end=dp_end, ri=[ri_before, ri_after],
                prior_mi=prior, prior_ack=ack, rows=rows, pairs=pairs(rows))


def pairs(rows):
    output = []
    for warm, cold in zip(rows[::2], rows[1::2], strict=True):
        w, c = warm["samples"], cold["samples"]
        active = warm["active_burst"] and cold["active_burst"]
        initial = difference(c["before"], w["before"]) if active else None
        cuts = []
        for i, key in enumerate(("common_first", "common_second"), start=1):
            delta = difference(c[key], w[key]) if active else None
            cuts.append(dict(deadline=warm["phase"] + i * SPACING,
                             warm_count=aperture(w[key]), cold_count=aperture(c[key]),
                             cold_minus_warm_count=minus(aperture(c[key]), aperture(w[key])),
                             cold_minus_warm_bytes=delta,
                             adjusted_bytes=minus(delta, initial) if initial is not None and delta is not None else None))
        output.append(dict(visit=warm["visit"], phase=warm["phase"], mode=warm["mode"], both_active=active,
                           order=["cold", "warm"] if warm["visit"] & 1 else ["warm", "cold"],
                           cold_minus_warm_loop_count=cold["loop_count"] - warm["loop_count"],
                           initial_payload_delta=initial, cuts=cuts))
    return output


def windows(reports):
    values = {}
    for report in reports:
        for row in report["rows"]:
            name = f"{row['phase']}/{row['mode']}/{row['cache']}"
            values.setdefault(f"{name}/loop_count", []).append(row["loop_count"])
            if row["active_burst"]:
                values.setdefault(f"{name}/burst_rate", []).extend(row["burst_bytes_per_count"])
        for pair in report["pairs"]:
            name = f"{pair['phase']}/{pair['mode']}"
            values.setdefault(f"{name}/cold_minus_warm_count", []).append(pair["cold_minus_warm_loop_count"])
            for index, cut in enumerate(pair["cuts"]):
                if cut["adjusted_bytes"] is not None:
                    label = f"{name}/{cut['deadline']}"
                    values.setdefault(f"{label}/adjusted_bytes", []).extend(cut["adjusted_bytes"])
                    if index == 0:
                        order = pair["order"][0]
                        values.setdefault(f"{label}/{order}_first/adjusted_bytes", []).extend(cut["adjusted_bytes"])
    return {key: [min(v), max(v)] for key, v in sorted(values.items())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    if args.check_timing and len(args.reference) < 2:
        parser.error("--check-timing requires two independent cold console packets")
    try:
        result = decode(args.packet.read_bytes())
        result["windows"] = windows([result])
        if args.reference:
            refs = [decode(p.read_bytes()) for p in args.reference]
            if len({r["sha256"] for r in refs}) != len(refs):
                raise ValueError("References must be distinct console packets")
            expected = windows(refs)
            compare = comparisons(result["windows"], expected)
            result["comparison"] = compare
            if args.check_timing and any(
                not pair["both_active"] or pair["cuts"][0]["adjusted_bytes"] is None
                for ref in refs for pair in ref["pairs"]
            ):
                raise ValueError("A cold reference lacks a live pair at the first common cut")
            result["timing_issues"] = dict(
                cpu=[key for key, r in compare.items()
                     if key.endswith("/cold_minus_warm_count") and not r["overlaps"]],
                residency=[f"{p['visit']}/{p['mode']}" for p in result["pairs"] if not p["both_active"]],
                payload=[key for key, r in compare.items()
                         if "_first/adjusted_bytes" in key and not r["overlaps"]],
            )
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2, sort_keys=True))
    return bool(args.check_timing and any(result["timing_issues"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
