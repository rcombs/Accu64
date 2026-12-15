#!/usr/bin/env python3
"""Decode IDL1 demand-fill slopes, prime comparisons and beam-phase controls."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

MASK = 0xffffffff
HEADER = struct.Struct(">256I")
ROW = struct.Struct(">24I")
ROWS = 488
MODES = ("stopped", "empty", "visible")
PLACEMENTS = ("near_24000", "far_80000", "local_10000", "cross_10000")
PRIMES = ("sham", "a", "b", "unrelated")
DEVICES = ("vi_control", "origin", "width", "current", "h_start", "v_start", "h_sync",
           "x_scale", "y_scale", "ai_control", "ai_len", "ai_status", "sp_status",
           "sp_full", "sp_busy", "dpc_status", "mi", "pi", "si", "ri_refresh")
KEY = ("visit", "mode", "placement", "pairs", "age", "prime")


def elapsed(start, end):
    return (end - start) & MASK


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated IDL1 header")
    (magic, version, complete, flags, stride, runner, opening, pair, close, scan, tv, line,
     h_start, v_start, x_scale, y_scale, *states) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x49444c31, 1, ROW.size):
        raise ValueError("Invalid IDL1 header")
    if complete > ROWS or len(raw) != HEADER.size + complete * stride or (complete != ROWS and not flags):
        raise ValueError("Invalid IDL1 packet length")
    cases = []
    keys = set()
    for r in ROW.iter_unpack(raw[HEADER.size:]):
        (visit, mode, placement, pairs, prime, collide, failed, a, b,
         previous, lo, hi, beam, start, end, after, after_count, returned_a, returned_b,
         age, prime_addr, prime_open, prime_close, value) = r
        if (visit > 1 or mode >= len(MODES) or placement >= len(PLACEMENTS) or
                pairs not in (1, 2, 4, 8, 16) or prime >= len(PRIMES) or collide > 1):
            raise ValueError("Invalid IDL1 visit metadata")
        key = visit, MODES[mode], PLACEMENTS[placement], pairs, age, PRIMES[prime]
        if (key, collide) in keys:
            raise ValueError("Duplicate IDL1 visit")
        keys.add((key, collide))
        cases.append(dict(zip(KEY, key, strict=True)) | dict(
            collide=bool(collide), flags=failed, helper_pcs=[a, b],
            beam=[lo, beam, hi], previous=previous, post_beam=[after, after_count],
            count=[start, end], elapsed=elapsed(start, end),
            opening_age=[elapsed(hi, start), elapsed(lo, start)], returns=[returned_a, returned_b],
            prime_address=prime_addr, prime_count=[prime_open, prime_close], prime_word=value,
            prime_elapsed=elapsed(prime_open, prime_close), after_prime=elapsed(prime_close, start)))
    devices = [dict(zip(DEVICES, states[i:i+len(DEVICES)], strict=True))
               for i in range(0, len(states), len(DEVICES))]
    return dict(sha256=sha256(raw).hexdigest(), complete=complete, flags=flags, tv=tv,
                pcs=dict(runner=runner, open=opening, pair=pair, close=close), scan=scan,
                line=line, h_start=h_start, v_start=v_start, x_scale=x_scale, y_scale=y_scale,
                snapshots=devices, rows=cases)


def intersection(*bounds):
    lo = max(bound[0] for bound in bounds)
    hi = min(bound[1] for bound in bounds)
    return [lo, hi] if lo <= hi else None


def contrasts(report):
    by_visit = {tuple(r[k] for k in KEY) + (r["collide"],): r
                for r in report["rows"] if not r["flags"]}
    pairs = {}
    for key, collision in by_visit.items():
        if not key[-1]:
            continue
        control = by_visit.get(key[:-1] + (False,))
        if control is None:
            continue
        a, b = collision["elapsed"], control["elapsed"]
        ages = [collision["opening_age"], control["opening_age"]]
        pairs[key[:-1]] = dict(zip(KEY, key[:-1], strict=True)) | dict(
            collision=a, relocated=b, penalty=a - b, apertures=ages, common_age=intersection(*ages),
            prime_elapsed=[collision["prime_elapsed"], control["prime_elapsed"]],
            prime_to_demand=[collision["after_prime"], control["after_prime"]])
    for key, p in pairs.items():
        visit, mode, placement, count, age, prime = key
        if count > 1:
            first = pairs.get((visit, mode, placement, 1, age, prime))
            previous = pairs.get((visit, mode, placement, count // 2, age, prime))
            if first:
                p["after_first"] = p["penalty"] - first["penalty"]
            if previous:
                p["additional_pairs"] = count // 2
                p["increment"] = p["penalty"] - previous["penalty"]
        if prime != "sham":
            sham = pairs.get((visit, mode, placement, count, age, "sham"))
            if sham:
                p["prime_effect"] = p["penalty"] - sham["penalty"]
        if mode == "visible":
            empty = pairs.get((visit, "empty", placement, count, age, prime))
            if empty:
                p["visible_effect"] = p["penalty"] - empty["penalty"]
                p["visible_collision_effect"] = p["collision"] - empty["collision"]
                p["visible_warm_effect"] = p["relocated"] - empty["relocated"]
                p["visible_common_age"] = intersection(*p["apertures"], *empty["apertures"])
        if placement == "cross_10000":
            local = pairs.get((visit, mode, "local_10000", count, age, prime))
            if local:
                p["cross_minus_local"] = p["penalty"] - local["penalty"]
    return list(pairs.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        report["contrasts"] = contrasts(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
