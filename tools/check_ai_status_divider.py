#!/usr/bin/env python3
"""Decode AIS2 and infer divider periods and independent bit-19 transitions."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

HEADER = Struct(">19I")
ARM = Struct(">22I")
PAIR = Struct(">5I")
MODES = ((1008, 15), (1520, 15), (2000, 15), (1520, 7))
COUNT_HZ = 46_875_000
TICK_HZ = 2 * 48_681_812
BIT19 = 0x00080000


def ticks(end, start):
    return (end - start) & 0xffffffff


def clock_window(a, b):
    distance = ((b["lo"] - a["hi"] + 0x80000000) & 0xffffffff) - 0x80000000
    lo = max(0, distance - 1)
    hi = ticks(b["hi"], a["lo"]) + 1
    return lo * TICK_HZ - 4 * COUNT_HZ, hi * TICK_HZ + 4 * COUNT_HZ


def clock_fit(samples):
    """Find a tick origin shared by the largest set of timestamp brackets."""
    first, last = samples[0], samples[-1]
    wraps = last["wrap"]
    if wraps < 4:
        return []
    lo, hi = clock_window(first, last)
    residue = first["low"] - last["low"]
    divisor = wraps * COUNT_HZ
    minimum = (lo - residue * COUNT_HZ + divisor - 1) // divisor
    maximum = (hi - residue * COUNT_HZ) // divisor
    if maximum - minimum > 32:
        return []
    highest = max(s["low"] for s in samples)
    observations = [
        (ticks(s["lo"], first["lo"]) * TICK_HZ + s["low"] * COUNT_HZ - 2 * COUNT_HZ,
         (ticks(s["hi"], first["lo"]) + 1) * TICK_HZ + s["low"] * COUNT_HZ + 2 * COUNT_HZ,
         s["wrap"] * COUNT_HZ) for s in samples
    ]
    results = []
    for period in range(max(minimum, highest + 1), maximum + 1):
        windows = [(a - k * period, b - k * period) for a, b, k in observations]
        events = sorted((t, direction) for a, b in windows for t, direction in ((a, -1), (b, 1)))
        hits, best, origin = 0, 0, 0
        for t, sign in events:
            hits -= sign
            if hits > best:
                best, origin = hits, t
        outside = [i for i, (a, b) in enumerate(windows) if not a <= origin <= b]
        results.append(dict(period=period, agreeing=best, outside=outside))
    return results


def threshold_fit(samples, alternating, slack=0):
    lower, upper = [0, 0], [65535, 65535]
    seen = set()
    for s in samples:
        q = s["bit19"] ^ (s["wrap"] % 2 if alternating else 0)
        seen.add(q)
        lower[q ^ 1] = max(lower[q ^ 1], s["low"] + 1 - slack)
        upper[q] = min(upper[q], s["low"] + slack)
    return [dict(phase=q, cutoff=[lower[q], upper[q]]) for q in (0, 1)
            if len(seen) == 2 and lower[q] <= upper[q]]


def analyze(frames, rate):
    samples, transitions, odd_steps, wrap = [], [], [], 0
    for row in frames:
        lo, status, middle, confirmed, hi = row
        for n, (opening, raw, closing) in enumerate(((lo, status, middle), (middle, confirmed, hi))):
            low, bit = raw & 0xffff, int(bool(raw & BIT19))
            old = samples[-1] if samples else None
            genuine_wrap = old and low - old["low"] > (rate + 2) // 2
            if genuine_wrap:
                wrap += 1
            sample = dict(index=len(samples), lo=opening, hi=closing, low=low, bit19=bit, wrap=wrap, pair_word=n)
            if old:
                a, b = clock_window(old, sample)
                travel = ((old["low"] - low) + (rate + 2 if genuine_wrap else 0)) * COUNT_HZ
                if travel < 0 or not a <= travel <= b:
                    odd_steps.append(dict(index=sample["index"], words=[old["low"], low],
                                          clocks=[old["lo"], old["hi"], opening, closing]))
                if old["bit19"] != bit:
                    transitions.append(dict(wrap=wrap, crosses_wrap=bool(genuine_wrap),
                                            low=[low, old["low"]], bit19=[old["bit19"], bit],
                                            clocks=[old["lo"], opening, closing]))
            samples.append(sample)
    fits = clock_fit(samples)
    agreement = max((f["agreeing"] for f in fits), default=0)
    best = [f for f in fits if f["agreeing"] == agreement]
    excluded = set(best[0]["outside"]) if len(best) == 1 else set()
    steady = [s for s in samples if s["wrap"] and s["index"] not in excluded]
    per_parity = [threshold_fit([s for s in steady if s["wrap"] % 2 == parity], False, 2)
                  for parity in (0, 1)]
    return dict(wraps=wrap, span=ticks(samples[-1]["hi"], samples[0]["lo"]),
                low_min=min(s["low"] for s in samples), low_max=max(s["low"] for s in samples),
                period_candidates=[f["period"] for f in best], clock_fit=fits, odd_steps=odd_steps,
                alternating_exact=threshold_fit(steady, True), alternating=threshold_fit(steady, True, 2),
                same_phase=threshold_fit(steady, False, 2), parity_models=per_parity, transitions=transitions,
                near_492=sorted({s["low"] for s in samples if abs(s["low"] - 492) <= 16}))


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Short AIS2 packet")
    h = HEADER.unpack_from(raw)
    magic, count, complete, samples, stride, flags, code, cpu, mask, vi, hs, vs = h[:12]
    if (magic, count, samples) != (0x41495332, 8, 768) or complete > count or (
        stride != ARM.size + samples * PAIR.size or len(raw) != HEADER.size + stride * count
    ):
        raise ValueError("Invalid AIS2 packet layout")
    arms, errors = [], []
    if cpu & 1:
        errors.append("CP0 interrupt delivery enabled")
    for i in range(count):
        offset = HEADER.size + i * stride
        w = ARM.unpack_from(raw, offset)
        seq, rate, bit, delay, bad, wraps, cut_lo, cut_hi = w[:8]
        v, mode = divmod(i, 4)
        if not seq:
            continue
        if (rate, bit) != MODES[mode] or seq != (i + 1 if not v else count - mode):
            errors.append(f"{v}/{mode}: order, rate or bitrate")
        frames = list(PAIR.iter_unpack(raw[offset + ARM.size:offset + stride]))
        arms.append(dict(visit=v, mode=mode, sequence=seq, rate=rate, bitrate=bit,
                         delay=delay, flags=bad, wraps=wraps, guest_cutoff=[cut_lo, cut_hi],
                         before=w[8:13], after=w[13:18], dac_write=w[18:20], bit_write=w[20:22],
                         frames=frames, analysis=analyze(frames, rate)))
        if arms[-1]["analysis"]["wraps"] != wraps:
            errors.append(f"{v}/{mode}: wrap counter")
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, count=count, samples=samples,
                flags=flags, errors=errors, code=code, cpu_status=cpu, mi_mask=mask,
                vi=[vi, hs, vs], entry=h[12:], arms=arms)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--check", action="store_true", help="require complete arms and a passing guest")
    args = p.parse_args()
    d = decode(args.packet.read_bytes())
    print(json.dumps(d, indent=2))
    return bool(args.check and (d["flags"] or d["errors"] or d["complete"] != d["count"]))


if __name__ == "__main__":
    raise SystemExit(main())
