#!/usr/bin/env python3
"""Check the fixed-address sustained DMEM DMA matrix and compare signed progress."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

MASK = 0xffffffff
HEADER = struct.Struct(">18I")
TRIAL = struct.Struct(">100I")
CUTS = (32768, 106496, 155648, 243712)
WIDTH, STRIDE, LOCAL = 4096, 8184, 0x380
PAYLOAD = 256 * WIDTH
ARMS = ("blank_cached", "blank_uncached", "visible_cached", "visible_uncached")
VISITS = 4
CURSOR = ("lo", "hi", "status", "dram_before", "mem", "rd", "wr", "full", "busy", "dram_after",
          "status_after", "beam", "dpc_status", "dpc_end", "dpc_current", "mi", "loads", "checksum")
CPU_WORD = 0x7491bd35
CROSSING = 0x300000
LOW_RING = 0x2b5840
HIGH_RING = 0x335840
CROSSING_CUTS = {
    "blank_cached": (32768, 69000, 73000, 77000, 137000, 141000, 145000, 155648),
    "blank_uncached": (32768, 92000, 96000, 100000, 137000, 141000, 145000, 155648),
    "visible_cached": (32768, 82000, 86000, 90000, 174000, 178000, 182000, 196608),
    "visible_uncached": (32768, 119000, 123000, 127000, 174000, 178000, 182000, 196608),
}


def minus(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def decode_position(dram, source):
    row, byte = divmod(dram - source, STRIDE)
    if 0 <= row < 256 and byte <= WIDTH and byte % 8 == 0:
        return row * WIDTH + byte
    return None


def cursor(words, source, span):
    s = dict(zip(CURSOR, words, strict=True))
    first, last = [decode_position(s[k], source) for k in ("dram_before", "dram_after")]
    s["position"] = None
    s["state"] = "mixed"
    if s["status"] & 0xf == 4 and s["status_after"] & 0xf == 4 and s["busy"] == 1 and not s["full"]:
        if (first is not None and last is not None and first <= last and s["mem"] < WIDTH
                and ((s["mem"] - LOCAL - first) & (WIDTH - 1)) <= last - first):
            s["state"], s["position"] = "active", [first, last]
        else:
            s["state"] = "incoherent"
    elif (s["status"] & 0xf == s["status_after"] & 0xf == 3 and not (s["busy"] or s["full"])
          and s["mem"] == LOCAL and s["dram_before"] == s["dram_after"] == source + span
          and s["rd"] == s["wr"] == 0xff800ff8):
        s["state"], s["position"] = "drained", [PAYLOAD, PAYLOAD]
    return s


def interval(a, b):
    # A terminal sample bounds an endpoint but cannot supply an active slope.
    time = minus([b["lo"], b["hi"]], [a["lo"], a["hi"]])
    data = minus(b["position"], a["position"]) if a["position"] and b["position"] else None
    rate = ([data[0] / time[1], data[1] / time[0]]
            if data and time[0] > 0 and a["state"] == b["state"] == "active" else None)
    return dict(count=time, bytes=data, bytes_per_count=rate, cpu_loads=b["loads"] - a["loads"])


def seam_bracket(samples, seam=CROSSING):
    """Conservative Count cut for crossing the physical address, even inside a snapshot."""
    prior, later = None, None
    for s in samples:
        if not s["position"]:
            continue
        if s["dram_before"] < seam:
            prior = s["lo"]
        if s["dram_after"] >= seam:
            later = s["hi"]
            break
    return [prior, later]


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Short sustained DMA report of {len(raw)} bytes")
    (magic, version, ready, failed, tv, ram, completed, source, span, cpu, scanout, local,
     vi, dp_end, ri_before, ri_after, prior_mi, prior_ack) = HEADER.unpack_from(raw)
    crossing = magic == 0x53534432
    if magic not in (0x53534431, 0x53534432) or (version, ready) != (1, 1):
        raise ValueError("Missing complete sustained DMA report")
    rings = (cpu, cpu + LOW_RING - HIGH_RING) if crossing else (cpu,)
    trial = struct.Struct(">173I") if crossing else TRIAL
    if len(raw) != HEADER.size + VISITS * len(rings) * len(ARMS) * trial.size:
        raise ValueError(f"Unexpected sustained DMA report length {len(raw)}")
    rows = []
    for (visit, ring, arm), w in zip(product(range(VISITS), rings, ARMS),
                                     trial.iter_unpack(raw[HEADER.size:]), strict=True):
        hstart, beam, errors, pc, ack, first, last, wrong, release_lo, release_hi = w[:10]
        offset = 11 if crossing else 10
        samples = [cursor(w[i:i + 18], source, span) for i in range(offset, len(w), 18)]
        targets = CROSSING_CUTS[arm] if crossing else CUTS
        cuts = dict(zip(targets, samples[:-1], strict=True))
        # If the first sample has already drained, launch remains the lower bound.
        active = [s for s in cuts.values() if s["state"] == "active"]
        drained = [s for s in samples if s["state"] == "drained"]
        first_drained = min((s["hi"] for s in drained), default=None)
        done = [max((s["lo"] for s in active), default=release_lo), first_drained] if first_drained else None
        rows.append(dict(visit=visit, arm=arm, hstart=hstart, beam=beam, errors=errors, pc=pc, ack=ack,
                         tags=[first, last], wrong=wrong, release=[release_lo, release_hi], cuts=cuts,
                         terminal=samples[-1], observed_drain=done,
                         common=interval(cuts[targets[0]], cuts[targets[1]]),
                         late=interval(cuts[targets[-2]], cuts[targets[-1]])))
        if crossing:
            rows[-1].update(cpu=w[10], expected_cpu=ring, seam_bracket=seam_bracket(samples, CROSSING + cpu - HIGH_RING),
                            first_window=interval(cuts[targets[1]], cuts[targets[2]]),
                            second_window=interval(cuts[targets[2]], cuts[targets[3]]),
                            late_first_window=interval(cuts[targets[4]], cuts[targets[5]]),
                            late_second_window=interval(cuts[targets[5]], cuts[targets[6]]))
    return dict(sha256=sha256(raw).hexdigest(), failed=failed, tv=tv, ram=ram, completed=completed,
                source=source, span=span, cpu=cpu, scanout=scanout, local=local, vi_control=vi,
                dp_end=dp_end, ri=[ri_before, ri_after], prior_mi=prior_mi, prior_ack=prior_ack, rows=rows)


def tag(word):
    return 0x217bcead ^ ((word * 0x16ca4205) & MASK)


def valid_placement(source, cpu, scanout):
    return (source, cpu, scanout) in ((0x1d40e8, 0x335840, 0x3d8000), (0x3d40e8, 0x535840, 0x5d8000))


def functional(report):
    expected_arms = len(report["rows"])
    if (report["failed"], report["tv"], report["ram"], report["completed"]) != (0, 1, 0x800000, expected_arms):
        return [f"Setup or guest failure {report['failed']:#x}, {report['completed']}/{expected_arms} arms"]
    errors = []
    if (not valid_placement(report["source"], report["cpu"], report["scanout"])
            or (report["span"], report["local"]) != (255 * STRIDE + WIDTH, LOCAL)):
        errors.append("Fixed DMA, CPU and scanout placement")
    if report["vi_control"] != 0x13016 or not report["prior_mi"] & 0x20 or report["prior_ack"] & 0x20:
        errors.append("VI setup or prior DP/ACK")
    tags = [tag(255 * WIDTH // 4 + ((byte - LOCAL) & (WIDTH - 1)) // 4) for byte in (0, WIDTH - 4)]
    for row in report["rows"]:
        name = f"{row['visit']}/{row['arm']}"
        if "cpu" in row:
            name += f"/{row['expected_cpu']:06x}"
            if row["cpu"] != row["expected_cpu"]:
                errors.append(f"{name}: CPU ring address")
        horizontal = 0x006c02ec if row["arm"].startswith("visible") else 0
        if row["errors"] or row["wrong"] or row["tags"] != tags or row["pc"] != 0x54c or row["ack"] & 0x21:
            errors.append(f"{name}: terminal data, guards or SP ACK")
        if row["beam"] & 0x3fe != 192 or row["hstart"] != horizontal or not row["release"][1]:
            errors.append(f"{name}: launch phase and scanout")
        last = 0
        loads = 0
        for target, s in row["cuts"].items():
            if (s["lo"] < target or s["hi"] <= s["lo"] or s["loads"] <= loads or
                    s["checksum"] != (CPU_WORD if s["loads"] & 1 else 0)):
                errors.append(f"{name}/{target}: Count or CPU progress")
            loads = s["loads"]
            if s["state"] == "incoherent" or s["position"] and s["position"][0] < last:
                errors.append(f"{name}/{target}: live cursor coherence")
            if s["position"]:
                last = s["position"][1]
        for s in (*row["cuts"].values(), row["terminal"]):
            if s["mi"] & 0x20 or s["dpc_status"] & 0x742 or s["dpc_end"] != report["dp_end"] or s["dpc_current"] != s["dpc_end"]:
                errors.append(f"{name}/{s['lo']}: DPC idle")
        if row["terminal"]["state"] != "drained" or not row["terminal"]["mi"] & 1:
            errors.append(f"{name}: terminal cursor and raw MI.SP")
    return errors


def windows(reports):
    values = {}

    def add(key, value):
        if value is not None:
            values.setdefault(key, []).extend(value)

    for report in reports:
        if "cpu" in report["rows"][0]:
            for key, value in crossing_windows(report):
                add(key, value)
            continue
        rows = {(r["visit"], r["arm"]): r for r in report["rows"]}
        for (visit, arm), row in rows.items():
            add(f"{arm}/observed_drain", row["observed_drain"])
            for label in ("common", "late"):
                r = row[label]
                add(f"{arm}/{label}/rate", r["bytes_per_count"])
                add(f"{arm}/{label}/bytes", r["bytes"])
                add(f"{arm}/{label}/cpu_loads", [r["cpu_loads"]])
            for target, s in row["cuts"].items():
                add(f"{arm}/{target}/position", s["position"])
            for control in (arm.replace("visible", "blank"), arm.replace("uncached", "cached")):
                if control == arm:
                    continue
                other = rows[(visit, control)]
                for target, s in row["cuts"].items():
                    c = other["cuts"][target]
                    if s["position"] and c["position"]:
                        add(f"{arm}-minus-{control}/{target}/bytes", minus(s["position"], c["position"]))
                    add(f"{arm}-minus-{control}/{target}/cpu_loads", [s["loads"] - c["loads"]])
    return {key: [min(v), max(v)] for key, v in sorted(values.items())}


def crossing_windows(report):
    rows = {(r["visit"], r["cpu"], r["arm"]): r for r in report["rows"]}
    offset = report["cpu"] - HIGH_RING
    for (visit, ring, arm), row in rows.items():
        label = f"{arm}/{ring - offset:06x}"
        if None not in row["seam_bracket"]:
            yield f"{label}/seam_count", row["seam_bracket"]
        for target, sample in row["cuts"].items():
            yield f"{label}/{target}/position", sample["position"]
            if ring == LOW_RING + offset:
                control = rows[(visit, HIGH_RING + offset, arm)]["cuts"][target]
                key = f"{arm}/low-minus-high/{target}"
                if sample["position"] and control["position"]:
                    yield f"{key}/bytes", minus(sample["position"], control["position"])
                yield f"{key}/cpu_loads", [sample["loads"] - control["loads"]]
        for window in ("first_window", "second_window", "late_first_window", "late_second_window"):
            r = row[window]
            yield f"{label}/{window}/rate", r["bytes_per_count"]
            yield f"{label}/{window}/cpu_loads", [r["cpu_loads"]]
        for prefix in ("", "late_"):
            first, second = (row[prefix + key]["bytes_per_count"] for key in ("first_window", "second_window"))
            if first and second:
                yield f"{label}/{prefix}second-minus-first/rate", minus(second, first)


def comparisons(observed, physical):
    return {k: dict(physical=p, observed=a, signed=minus(a, p) if a else None,
                    overlaps=bool(a and a[0] <= p[1] and a[1] >= p[0]))
            for k, p in physical.items() for a in (observed.get(k),)}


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
        errors = functional(result)
        result["functional_issues"] = errors
        result["windows"] = windows([result]) if not errors else {}
        if args.reference:
            refs = [decode(p.read_bytes()) for p in args.reference]
            if any(functional(x) for x in refs) or len({x["sha256"] for x in refs}) != len(refs):
                raise ValueError("References must be distinct and functionally complete")
            crossing = "cpu" in result["rows"][0]
            if any(("cpu" in r["rows"][0]) != crossing for r in refs):
                raise ValueError("References must use the same sampling matrix")
            if not crossing and any(row["late"]["bytes_per_count"] is None for r in refs for row in r["rows"]
                   if row["arm"] == "visible_uncached"):
                raise ValueError("References lack a live sustained-contention window")
            comparison = comparisons(result["windows"], windows(refs))
            result["comparison"] = comparison
            if crossing:
                keys = (
                    "blank_uncached/low-minus-high/96000/bytes",
                    "blank_uncached/low-minus-high/96000/cpu_loads",
                    "visible_uncached/low-minus-high/123000/bytes",
                    "visible_uncached/low-minus-high/123000/cpu_loads",
                )
                if any(key not in comparison for key in keys):
                    raise ValueError("References lack the paired relocation cuts")
            else:
                keys = ("visible_uncached/late/rate", "visible_uncached/243712/position")
            result["timing_issues"] = [key for key in keys if not comparison[key]["overlaps"]]
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2, sort_keys=True))
    return bool(errors or args.check_timing and result["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
