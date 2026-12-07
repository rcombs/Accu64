#!/usr/bin/env python3
"""Decode the standalone I4 FillRect scissor witness."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import subtract

HEADER = struct.Struct(">28I")
RUN = struct.Struct(">29I")
VARIANTS = ("inverted", "quarter", "equal", "ordered", "rgba16", "unsupported")
COVERAGE_VARIANTS = ("coverage-ordered", "coverage-x-empty", "coverage-one-row",
                     "coverage-two-rows", "coverage-two-rows-half")
COVERAGE = struct.Struct(">10I")
HASHES = ("target", "depth", "successor", "guards")
SCISSORS = dict(zip(COVERAGE_VARIANTS, (
    (0xed010014, 0x000f0024), (0xed070014, 0x000f0024), (0xed010014, 0x000f0018),
    (0xed010014, 0x000f001c), (0xed010014, 0x0004801c),
), strict=True))
LISTS = ("primer", "target", "successor")
MI_DP = 0x20


def snapshot(words):
    lo, hi, start, end, current, status, mi = words
    return dict(count=[lo, hi], start=start, end=end, current=current, status=status, mi=mi)


def decode(raw):
    base_size = HEADER.size + len(LISTS) * RUN.size
    if len(raw) not in (base_size, base_size + COVERAGE.size):
        raise ValueError("Wrong I4 FillRect packet size")
    h = HEADER.unpack_from(raw)
    coverage = len(raw) == base_size + COVERAGE.size
    version = 2 if coverage else 1
    variants = (VARIANTS + COVERAGE_VARIANTS) if coverage else VARIANTS
    if (h[:3] != (0x46345332, version, 1) or h[5] != 3750000
            or not (len(VARIANTS) if coverage else 0) <= h[3] < len(variants)):
        raise ValueError("Invalid I4 FillRect header")
    stages = {}
    for name, a in zip(LISTS, RUN.iter_unpack(raw[HEADER.size:base_size]), strict=True):
        issue, fetch, irq = (list(a[i:i + 2]) for i in (0, 2, 4))
        stages[name] = dict(
            end_write=issue, fetched=fetch, irq=irq, ack=a[6], guard_errors=a[7],
            end_to_fetched=subtract(fetch, issue) if fetch[1] else None,
            end_to_irq=subtract(irq, issue) if irq[1] else None,
            **{key: snapshot(a[i:i + 7]) for key, i in (
                ("opening", 8), ("first_irq", 15), ("settled", 22))})
    data = dict(variant=variants[h[3]], failed=h[4], hold=h[5], y_bounds=list(h[6:8]),
                image_size=h[8], mode=h[9], original_sp=h[10], original_dp=h[11],
                vi_control=h[12], ai_status=h[13], color_changed=h[14], depth_changed=h[15],
                target_color_errors=h[16], prime_color_errors=h[17], successor_color_errors=h[18],
                depth_guards=h[19], offered=dict(zip(LISTS, h[20:23], strict=True)),
                framebuffer=dict(zip(LISTS, h[23:26], strict=True)),
                depth_address=h[26], stages=stages)
    if coverage:
        a = COVERAGE.unpack_from(raw, base_size)
        data["target_scissor"] = list(a[:2])
        data["hashes"] = dict(after_hold=dict(zip(HASHES, a[2:6], strict=True)),
                              after_successor=dict(zip(HASHES, a[6:10], strict=True)))
    return data


def functional(data):
    errors = []
    variant = data["variant"]
    if data["failed"] or data["original_sp"] & 0xd != 1 or data["original_dp"] & 0x742:
        errors.append("quiet setup or primer failed")
    if variant in SCISSORS:
        scissor = SCISSORS[variant]
        if (data["target_scissor"] != list(scissor) or data["y_bounds"] != [20, scissor[1] & 0xfff]
                or data["image_size"] != 0 or data["mode"] != 0x40):
            errors.append("coverage variant configuration")
        hold, after = (data["hashes"][name] for name in ("after_hold", "after_successor"))
        if any(hold[name] != after[name] for name in ("target", "depth", "guards")):
            errors.append("target, depth or guards changed during successor")
    else:
        v = VARIANTS.index(variant)
        if (data["y_bounds"] != [20, (8, 19, 20, 36, 36, 36)[v]]
                or data["image_size"] != (2 if v == 4 else 0)
                or data["mode"] != (0 if v == 4 else 0x40 if v == 5 else 0x50)):
            errors.append("variant configuration")
    addresses = [*data["offered"].values(), *data["framebuffer"].values(), data["depth_address"]]
    if len(set(addresses)) != len(addresses) or any(a & 63 or not 0 < a < 0x400000 for a in addresses):
        errors.append("surface or command placement")
    prime, target, following = (data["stages"][n] for n in LISTS)
    if not prime["irq"][1] or prime["settled"]["status"] != 0x80 or data["prime_color_errors"]:
        errors.append("primer FullSync or RGBA16 marker")
    if target["settled"]["count"][0] - target["end_write"][1] < data["hold"]:
        errors.append("target's 80 ms observation incomplete")
    if bool(following["end_write"][1]) != bool(target["irq"][1]):
        errors.append("successor submitted out of order")
    for name in LISTS:
        r = data["stages"][name]
        if r["guard_errors"]:
            errors.append(f"{name} framebuffer guards")
        if not r["end_write"][1]:
            continue
        start = data["offered"][name]
        o, s, irq = (r[k] for k in ("opening", "settled", "first_irq"))
        if (o["start"] != s["start"] or s["start"] != start or s["end"] != start + 64
                or not r["end_write"][0] <= r["end_write"][1] <= o["count"][0] <= o["count"][1]
                <= s["count"][1] or s["current"] & 7):
            errors.append(f"{name} offered range or Count bracket")
        if (bool(s["mi"] & MI_DP) != bool(r["irq"][1]) or r["ack"] & MI_DP
                or (r["irq"][1] and (not irq["mi"] & MI_DP
                                     or not r["end_write"][0] <= r["irq"][0] <= irq["count"][0]
                                     <= r["irq"][1] == irq["count"][1] <= s["count"][1]))):
            errors.append(f"{name} raw IRQ bracket or ACK")
    if data["depth_guards"]:
        errors.append("depth guards")
    return errors


def outcome(data):
    t, s = (data["stages"][n] for n in ("target", "successor"))
    result = dict(raw_dp=bool(t["irq"][1]), first_irq_status=t["first_irq"]["status"] if t["irq"][1] else None,
                  current=t["settled"]["current"] - data["offered"]["target"],
                  status=t["settled"]["status"], color_changed=data["color_changed"],
                  depth_changed=data["depth_changed"], target_color_errors=data["target_color_errors"],
                  successor_dp=bool(s["irq"][1]), successor_color_errors=data["successor_color_errors"])
    if "hashes" in data:
        result["hashes"] = data["hashes"]
    return result


def differences(observed, expected):
    return {key: dict(observed=got, expected=expected[key])
            for key, got in observed.items() if got != expected[key]}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--reference", type=Path)
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    data["functional_issues"] = functional(data)
    data["outcome"] = outcome(data)
    data["differences"] = {}
    if args.reference:
        ref = json.loads(args.reference.read_text())
        data["differences"] = differences(data["outcome"], ref[data["variant"]])
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    print(json.dumps(dict(variant=data["variant"], outcome=data["outcome"],
                          target_end_to_irq=data["stages"]["target"]["end_to_irq"],
                          issues=data["functional_issues"], differences=data["differences"])))
    return bool(data["functional_issues"] or data["differences"])


if __name__ == "__main__":
    raise SystemExit(main())
