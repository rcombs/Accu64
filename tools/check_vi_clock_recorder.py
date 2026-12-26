#!/usr/bin/env python3
"""Decode the on-demand CPU/VI drift recorder, Accu64 #4000."""

import argparse
import csv
from hashlib import sha256
import json
import math
from pathlib import Path
from struct import Struct

if __package__:
    from .raw_text import unwrap
    from .scope_mailbox import decode as decode_mailbox
else:
    from raw_text import unwrap
    from scope_mailbox import decode as decode_mailbox

TEST = 4000
HEADER = Struct(">70I4i3I")
ROW = Struct(">4I")
KEYS = ("magic version id flags count gaps reason limit_seconds "
        "tv vi_hz count_hz lines line_clocks fields cadence serial "
        "start_hi start_lo elapsed_hi elapsed_lo rom_crc1 rom_crc2 reset wraps").split()
FIT_KEYS = ("bins order flags duration_ms initial_ppb settled_ppb a_ppb b_ppb "
            "tau1_ms tau2_ms rms_ppb").split()
TIMES = (4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192,
         256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144, 8192, 12288)
STOP = {1: "cap", 2: "controller B", 3: "USB STOP", 4: "interrupted"}


def decode(data):
    data = unwrap(data, TEST)
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"]) != (TEST, 0):
            raise ValueError("wrong recorder mailbox")
    if len(data) < HEADER.size:
        raise ValueError("short VDR1 header")
    words = HEADER.unpack_from(data)
    packet = dict(zip(KEYS, words[:24], strict=True))
    p = packet
    if data[:4] != b"VDR1" or p["version"] != 1 or p["id"] != TEST:
        raise ValueError("unsupported VDR1 format")
    clocks = {0: 49656530, 1: 48681818}
    if (p["tv"] not in clocks or p["vi_hz"] != clocks[p["tv"]] or
            (p["count_hz"], p["lines"], p["line_clocks"], p["fields"], p["cadence"])
            != (46875000, 263, 3094, 7, 23437500)):
        raise ValueError("invalid CPU or VI reference geometry")
    if (not 1 <= p["limit_seconds"] <= 7200 or p["count"] > 2 * p["limit_seconds"] or
            len(data) != HEADER.size + p["count"] * ROW.size or p["reason"] not in STOP):
        raise ValueError("invalid VDR1 length or stop reason")
    if mailbox and p["limit_seconds"] != (mailbox["parameter"] or 7200):
        raise ValueError("VDR1 duration differs from mailbox")
    start = (p["start_hi"] << 32) | p["start_lo"]
    elapsed = (p["elapsed_hi"] << 32) | p["elapsed_lo"]
    if ((start + elapsed) >> 32) - p["start_hi"] != p["wraps"]:
        raise ValueError("VDR1 rollover count differs from the retained clock span")
    if not p["flags"] and p["reason"] == 1 and (
            p["count"] != 2 * p["limit_seconds"] or
            not p["limit_seconds"] * p["count_hz"] <= elapsed < (p["limit_seconds"] + 1) * p["count_hz"]):
        raise ValueError("VDR1 cap differs from the retained clock span")
    p.update(start_ticks=start, elapsed_ticks=elapsed, stop=STOP[p["reason"]],
             boot_seconds=start / p["count_hz"], duration_seconds=elapsed / p["count_hz"],
             programmed=list(words[24:38]), final=list(words[38:52]), restored=list(words[52:66]),
             rom_fit=dict(zip(FIT_KEYS, words[66:], strict=True)), mailbox=mailbox,
             sha256=sha256(data).hexdigest())
    if not p["flags"]:
        expected = {0: 0x13016, 2: 320, 3: 1023, 6: 525, 7: 3093, 8: 0x0c150c15,
                    9: 0, 10: 0x002501ff, 12: 512, 13: 1024}
        if any(p[name][reg] != value for name in ("programmed", "final") for reg, value in expected.items()):
            raise ValueError("VDR1 recorded geometry drifted during acquisition")
    samples = []
    gaps = 0
    last = -1
    scale = p["vi_hz"] * 1e9 / (p["fields"] * p["lines"] * p["line_clocks"] * p["count_hz"])
    for i, (opening, low, high, tag) in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        slot = i * p["cadence"]
        delay = (opening - slot) & 0xffffffff
        aperture = tag & 0xffff
        gap = tag >> 17
        if gap:
            if gap not in (1, 2) or opening != (slot & 0xffffffff) or low or high or aperture:
                raise ValueError(f"invalid VDR1 gap at sample {i}")
            main = dict(slot=i, fields=0, gap="missing edge" if gap == 1 else "missed window", ticks=slot,
                        opening_count=(start + slot) & 0xffffffff, aperture_ticks=0,
                        low_ticks=None, high_ticks=None, low_ppb=None, high_ppb=None, ppb=None, disjoint=False)
            gaps += 1
        else:
            absolute = slot + delay
            if delay >= p["cadence"] or absolute <= last or absolute + high > elapsed:
                raise ValueError(f"invalid VDR1 timestamp at sample {i}")
            if not 0 < low <= high < (1 << 24) or aperture >= 1024:
                raise ValueError(f"invalid VDR1 Count span at sample {i}")
            last = absolute
            main = dict(slot=i, fields=p["fields"], gap=None, ticks=absolute,
                        opening_count=(start + absolute) & 0xffffffff, aperture_ticks=aperture,
                        low_ticks=low, high_ticks=high, low_ppb=low * scale - 1e9, high_ppb=high * scale - 1e9,
                        ppb=(low + high) * 0.5 * scale - 1e9, disjoint=bool(tag & 0x10000))
        main["seconds"] = (main["ticks"] + 0.5 * aperture) / p["count_hz"]
        main["boot_seconds"] = p["boot_seconds"] + main["seconds"]
        samples.append(main)
    if gaps != p["gaps"] or (not p["flags"] and (not samples or gaps)):
        raise ValueError("VDR1 gap counter differs from the retained samples")
    return p, samples


def fit_series(samples):
    """Fit constant and separated exponential responses to 96 time bins."""
    bins = [[] for _ in range(96)]
    for row in samples:
        if not row["gap"]:
            bins[row["slot"] * len(bins) // len(samples)].append(row)
    valid = [b for b in bins if b]
    n = len(valid)
    if not n:
        return {"selected": None, "limitations": ["no complete windows"], "models": []}
    t = [sum(row["seconds"] for row in b) / len(b) for b in valid]
    y = [sum(row["ppb"] for row in b) / len(b) for b in valid]
    radius = sum(sum((row["high_ppb"] - row["low_ppb"]) / 2 for row in b) / len(b)
                 for b in valid) / n
    duration = t[-1] - t[0]
    limitations = []
    if duration < 120 or n < 24:
        limitations.append("short capture")
    if max(y) - min(y) <= 2 * radius + 1:
        limitations.append("flat within window resolution")
    mean = sum(y) / n
    centered = [v - mean for v in y]
    yy = sum(v * v for v in centered)

    def model(initial, tau, gains, squared):
        return dict(order=len(tau), initial_ppb=initial, settled_ppb=initial + sum(gains),
                    change_ppb=sum(a * -math.expm1(-t[-1] / q) for a, q in zip(gains, tau)),
                    tau_seconds=tau, amplitude_ppb=gains, rms_ppb=math.sqrt(max(0, squared) / n),
                    bic=n * math.log(max(0.25, squared / n)) + (2 * len(tau) + 1) * math.log(n))

    constant = model(mean, [], [], yy)
    best = constant
    models = [constant]
    if not limitations:
        bases = {}
        for tau in TIMES:
            if tau > 2 * duration:
                break
            x = [-math.expm1(-sec / tau) for sec in t]
            avg = sum(x) / n
            x = [value - avg for value in x]
            ss = sum(v * v for v in x)
            ys = sum(v * w for v, w in zip(x, centered))
            bases[tau] = (x, avg, ss, ys)
        one = []
        for tau, (_, avg, ss, ys) in bases.items():
            a = ys / ss
            one.append(model(mean - a * avg, [tau], [a], yy - a * ys))
        if one:
            first = min(one, key=lambda m: m["bic"])
            models.append(first)
            if first["bic"] + 6 < constant["bic"]:
                best = first
        if duration >= 240:
            two = []
            for j, (x, avg_x, ss_x, ys_x) in bases.items():
                for k, (z, avg_z, ss_z, ys_z) in bases.items():
                    if k < 4 * j:
                        continue
                    xz = sum(a * b for a, b in zip(x, z))
                    det = ss_x * ss_z - xz * xz
                    if det <= ss_x * ss_z * 1e-5:
                        continue
                    a = (ss_z * ys_x - xz * ys_z) / det
                    b = (ss_x * ys_z - xz * ys_x) / det
                    two.append(model(mean - a * avg_x - b * avg_z, [j, k], [a, b], yy - a * ys_x - b * ys_z))
            if two:
                second = min(two, key=lambda m: m["bic"])
                models.append(second)
                if second["bic"] + 6 < best["bic"]:
                    best = second
    if best["tau_seconds"] and duration < 2 * max(best["tau_seconds"]):
        limitations.append("settled extrapolation exceeds the observed warm-up")
    if best["tau_seconds"] and min(best["tau_seconds"]) <= max(TIMES[0], 1.5 * duration / (n - 1)):
        limitations.append("fast term approaches the fit's time resolution")
    return {"bins": n, "sampled_span_seconds": duration, "selected": best, "models": models,
            "limitations": limitations}


def baseline_samples(packet, samples):
    """Use opening brackets at the same beam line to measure longer spans."""
    step = 10
    if len(samples) < 2:
        return []
    prefixes = [0]
    discontinuities = [0]
    aperture_scale = 100 * packet["fields"]
    for a, b in zip(samples, samples[1:]):
        fields = None
        if not a["gap"] and not b["gap"]:
            observed = b["ticks"] - a["ticks"]
            # Each poll starts immediately after the gate at line 16.
            # Infer the integer field count only if adjacent windows
            # still give a unique count after widening their period
            # envelope by 1%. This is a host assumption about clock
            # continuity between windows, independent of the fit.
            low = observed - a["aperture_ticks"] - 1
            high = observed + b["aperture_ticks"] + 1
            fast = 99 * min(a["low_ticks"], b["low_ticks"])
            slow = 101 * max(a["high_ticks"], b["high_ticks"])
            at_least = (low * aperture_scale + slow - 1) // slow
            at_most = high * aperture_scale // fast
            if at_least == at_most and at_least > 0:
                fields = at_least
        prefixes.append(prefixes[-1] + (fields or 0))
        discontinuities.append(discontinuities[-1] + (fields is None))

    result = []
    for begin in range(0, len(samples) - 1, step):
        end = min(begin + step, len(samples) - 1)
        first, last = samples[begin], samples[end]
        seconds = (first["seconds"] + last["seconds"]) / 2
        row = dict(slot=len(result), first_slot=begin, last_slot=end, seconds=seconds)
        fields = prefixes[end] - prefixes[begin]
        if discontinuities[begin] != discontinuities[end] or fields <= 0:
            row.update(gap="unresolved field separation")
        else:
            span = last["ticks"] - first["ticks"]
            lo = span - first["aperture_ticks"] - 1
            hi = span + last["aperture_ticks"] + 1
            scale = packet["vi_hz"] * 1e9 / (
                fields * packet["lines"] * packet["line_clocks"] * packet["count_hz"])
            low, high = lo * scale - 1e9, hi * scale - 1e9
            row.update(gap=None, fields=fields, low_ticks=lo, high_ticks=hi, low_ppb=low, high_ppb=high,
                       ppb=(low + high) / 2)
        result.append(row)
    return result


def analyze(packet, samples):
    packet["host_fit"] = fit_series(samples)
    baselines = baseline_samples(packet, samples)
    packet["baseline_fit"] = fit_series(baselines)
    packet["baseline_fit"]["unresolved_spans"] = sum(row["gap"] is not None for row in baselines)
    return baselines


def summary(data):
    packet, samples = decode(data)
    analyze(packet, samples)
    return packet


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="raw packet, mailbox or USB/ISViewer RAW text")
    parser.add_argument("--csv", type=Path, help="write the complete time series")
    parser.add_argument("--baseline-csv", type=Path, help="write the diagnostic five-second intervals")
    parser.add_argument("--check", action="store_true", help="require acquisition and export invariants")
    args = parser.parse_args()
    packet, samples = decode(args.capture.read_bytes())
    baselines = analyze(packet, samples)
    for path, values in ((args.csv, samples), (args.baseline_csv, baselines)):
        if path and values:
            columns = dict.fromkeys(k for row in values for k in row)
            with path.open("w", newline="") as out:
                writer = csv.DictWriter(out, fieldnames=columns)
                writer.writeheader()
                writer.writerows(values)
    print(json.dumps(packet, indent=2))
    if args.check and packet["flags"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
