#!/usr/bin/env python3
"""Verify matched dirty-victim reads and compare SP payload at common Count cuts."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_sp_dma_cache_refill import aperture, difference
from check_sp_dma_sustained import (
    CPU_WORD, HEADER, LOCAL, MASK, STRIDE, WIDTH, comparisons, cursor, decode_position, minus, tag,
)

MAGIC = 0x53435631
TRIAL = struct.Struct(">111I")
MODES = ("blank", "visible")
STATES = ("resident", "clean", "dirty")
LINES = 48
LAUNCH_LINE, BURST_LINE = 68, 140
BASELINE, BURST_AT, CUT_SPACING = 106496, 108544, 8192
CUTS = ("before", "after", "common_first", "common_second", "terminal")


def decode(raw):
    if len(raw) != HEADER.size + 2 * len(MODES) * len(STATES) * TRIAL.size:
        raise ValueError(f"Invalid cache-victim packet length {len(raw)}")
    (magic, version, ready, failed, tv, ram, completed, source, span, cpu, scanout, local,
     vi, dp_end, ri_before, ri_after, prior, ack) = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1):
        raise ValueError("Missing ready cache-victim report")
    if (failed, tv, ram, completed) != (0, 1, 0x800000, 12):
        errors = [(i, w[2], w[100:102]) for i, w in enumerate(TRIAL.iter_unpack(raw[HEADER.size:])) if w[2]]
        raise ValueError(f"Guest setup or guard failure {failed:#x}, {completed}/12 arms, {errors}")
    if (source, span, cpu, scanout, local, vi) != (0x1d40e8, 255 * STRIDE + WIDTH, 0x335840,
                                                  0x3d8000, LOCAL, 0x13016):
        raise ValueError("Unexpected DMA, CPU or video geometry")
    if not prior & 0x20 or ack & 0x20 or not ri_before & ri_after & (1 << 17):
        raise ValueError("Missing drained DP/ACK or enabled refresh")
    checksum = CPU_WORD * LINES & MASK
    tags = [tag(255 * WIDTH // 4 + ((offset - LOCAL) & (WIDTH - 1)) // 4) for offset in (0, WIDTH - 4)]

    rows = []
    for index, words in enumerate(TRIAL.iter_unpack(raw[HEADER.size:])):
        visit, arm = divmod(index, len(MODES) * len(STATES))
        mode, state = MODES[arm // 3], STATES[arm % 3]
        name = f"{visit}/{mode}/{state}"
        hstart, beam, errors, pc, sp_ack, first, last, wrong, release_lo, release_hi = words[:10]
        resident, updated = words[100:102]
        if (hstart != (0x6c02ec if mode == "visible" else 0) or beam & 0x3fe != LAUNCH_LINE
                or errors or pc != 0x54c or sp_ack & 0x21 or [first, last] != tags or wrong
                or release_lo != 0 or not release_hi or resident != LINES or updated != (LINES if state == "dirty" else 0)):
            raise ValueError(f"{name}: launch, cache witnesses or terminal guards")

        samples = [cursor(words[i:i + 18], source, span) for i in range(10, 100, 18)]
        before, after, common_first, common_second, terminal = samples
        if any(s["state"] == "incoherent" or s["hi"] <= s["lo"] or s["mi"] & 0x20
               or s["dpc_status"] & 0x742 or s["dpc_current"] != dp_end or s["dpc_end"] != dp_end for s in samples):
            raise ValueError(f"{name}: incoherent cursor or active DPC")
        lo0, dram0, beam0, hi0, lo1, dram1, beam1, hi1, observed = words[102:]
        if not (0 < release_hi < BASELINE <= before["lo"] <= before["hi"] <= lo0 < hi0 < lo1 < hi1
                <= after["lo"] < after["hi"] <= common_first["lo"] < common_first["hi"]
                <= common_second["lo"] < common_second["hi"] <= terminal["lo"]
                and lo0 >= BURST_AT and common_first["lo"] >= BASELINE + CUT_SPACING
                and common_second["lo"] >= BASELINE + 2 * CUT_SPACING):
            raise ValueError(f"{name}: Count aperture order")
        if (observed != checksum or before["loads"] or before["checksum"]
                or any((s["loads"], s["checksum"]) != (LINES, checksum) for s in samples[1:])):
            raise ValueError(f"{name}: CPU load count or checksum")
        if terminal["state"] != "drained" or not terminal["mi"] & 1:
            raise ValueError(f"{name}: terminal cursor and raw MI.SP")

        begin, end = (decode_position(address, source) for address in (dram0, dram1))
        active = (before["state"] == after["state"] == "active" and begin is not None and end is not None
                  and before["position"][1] <= begin <= end <= after["position"][0])
        same_region = active and dram0 >> 20 == dram1 >> 20 == cpu >> 20
        ticks = [lo1 - hi0, hi1 - lo0]
        payload = end - begin if active else None
        rows.append(dict(visit=visit, mode=mode, cache=state, release=[release_lo, release_hi],
                         samples=dict(zip(CUTS, samples, strict=True)), hstart=hstart, launch_beam=beam,
                         burst_beam=[beam0, beam1], cursor_count=[[lo0, hi0], [lo1, hi1]],
                         cursor_dram=[dram0, dram1], count=ticks, active_burst=active, same_region=same_region,
                         payload=payload, bytes_per_count=[payload / ticks[1], payload / ticks[0]] if active else None,
                         resident=resident, backing_updates=updated, checksum=observed, tags=[first, last],
                         pc=pc, ack=sp_ack))
    return dict(sha256=sha256(raw).hexdigest(), source=source, span=span, cpu=cpu, alias=cpu + 0x2000,
                scanout=scanout, prior_mi=prior, prior_ack=ack, dp_end=dp_end, ri=[ri_before, ri_after],
                rows=rows, pairs=pairs(rows))


def aperture_overlap(a, b):
    lo, hi = max(a["lo"], b["lo"]), min(a["hi"], b["hi"])
    return [lo, hi] if lo <= hi else None


def pairs(rows):
    output = []
    for clean, dirty in zip(rows[1::3], rows[2::3], strict=True):
        c, d = clean["samples"], dirty["samples"]
        active = clean["same_region"] and dirty["same_region"]
        matched_beam = all(r["burst_beam"][0] & 0x3fe == BURST_LINE for r in (clean, dirty))
        baseline = difference(d["before"], c["before"]) if active else None
        cuts = []
        for i, key in enumerate(("common_first", "common_second"), start=1):
            delta = difference(d[key], c[key]) if active else None
            cuts.append(dict(deadline=BASELINE + i * CUT_SPACING, clean=aperture(c[key]), dirty=aperture(d[key]),
                             count_overlap=aperture_overlap(c[key], d[key]), dirty_minus_clean=delta,
                             adjusted_bytes=minus(delta, baseline) if delta is not None and baseline is not None else None))
        output.append(dict(visit=clean["visit"], mode=clean["mode"], order=["dirty", "clean"] if clean["visit"] else
                           ["clean", "dirty"], same_active_region=active, beam_matched=matched_beam,
                           baseline=baseline, baseline_overlap=aperture_overlap(c["before"], d["before"]),
                           dirty_minus_clean_count=minus(dirty["count"], clean["count"]), cuts=cuts))
    return output


def usable_first(pair):
    cut = pair["cuts"][0]
    return (pair["same_active_region"] and pair["beam_matched"] and pair["baseline_overlap"] is not None
            and cut["count_overlap"] is not None and cut["adjusted_bytes"] is not None)


def windows(reports):
    values = defaultdict(list)
    for report in reports:
        for row in report["rows"]:
            name = f"{row['mode']}/{row['cache']}"
            values[f"{name}/burst_count"].extend(row["count"])
            if row["bytes_per_count"] is not None:
                values[f"{name}/burst_rate"].extend(row["bytes_per_count"])
        for pair in report["pairs"]:
            name = f"{pair['mode']}/{pair['order'][0]}_first"
            values[f"{name}/dirty_minus_clean_count"].extend(pair["dirty_minus_clean_count"])
            for cut in pair["cuts"]:
                if cut["adjusted_bytes"] is not None:
                    values[f"{name}/{cut['deadline']}/adjusted_bytes"].extend(cut["adjusted_bytes"])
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
            refs = [decode(path.read_bytes()) for path in args.reference]
            if len({r["sha256"] for r in refs}) != len(refs):
                raise ValueError("References must be distinct console packets")
            if args.check_timing and any(not usable_first(p) for ref in refs for p in ref["pairs"]):
                raise ValueError("References lack phase-matched active pairs at the first common cut")
            compare = comparisons(result["windows"], windows(refs))
            result["comparison"] = compare
            timing = dict(unmeasured=[], unresolved_direction=[], outside_reference=[])
            for pair in result["pairs"]:
                key = f"{pair['mode']}/{pair['order'][0]}_first/{BASELINE + CUT_SPACING}/adjusted_bytes"
                if not usable_first(pair) or key not in compare:
                    timing["unmeasured"].append(key)
                    continue
                observed = compare[key]["observed"]
                expected = compare[key]["physical"]
                if (expected[1] < 0 <= observed[1]) or (expected[0] > 0 >= observed[0]):
                    timing["unresolved_direction"].append(key)
                if not compare[key]["overlaps"]:
                    timing["outside_reference"].append(key)
            result["timing_issues"] = timing
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2, sort_keys=True))
    return bool(args.check_timing and any(result["timing_issues"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
