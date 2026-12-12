"""Read #1516 RVI1 one-shot RSP vector issue brackets and signed pairs."""

from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import struct

KERNELS = (
    "scalar", "vector", "scalar-vector", "vector-scalar",
    "mac-independent", "mac-dependent", "lqv-immediate", "lqv-spaced",
    "lw-vector", "vector-lw", "alu-sqv", "sqv-alu",
)
EVENTS = ("sig0", "break-irq")
CONTRASTS = (
    (1, 0), (2, 3), (2, 0), (3, 0), (5, 4), (6, 7), (8, 9), (10, 11),
)
HEADER = struct.Struct(">4s12I")
GROUP = struct.Struct(">4I2i4I40H")
TAP = struct.Struct(">22I")
SAMPLE = (
    "target", "flags", "edge_lo", "edge_hi", "stop", "release_lo", "release_hi",
    "tap_lo", "tap_hi", "value", "blocks", "checksum", "polls", "poll_bits",
    "finish_lo", "finish_hi", "mi", "status", "pc", "ack_lo", "ack_hi", "ack_mi",
)


def signed_count(end, start):
    return ((end - start + 0x80000000) & 0xffffffff) - 0x80000000


def difference(left, right):
    return [left[0] - right[1], left[1] - right[0]]


def decode(data):
    (magic, version, count, flags, code, imem, body, signal_pc, break_pc, iterations,
     slots, group_bytes, taps) = HEADER.unpack_from(data)
    if magic != b"RVI1" or version != 1 or (slots, taps) != (16, 13):
        raise ValueError("Unrecognized RVI1 packet")
    words = len(KERNELS) * slots
    group_start = HEADER.size + words * 4
    expected = 2 * 2 * len(KERNELS) * len(EVENTS)
    if (group_bytes != GROUP.size + taps * TAP.size or count > expected or
            len(data) != group_start + count * group_bytes):
        raise ValueError("Inconsistent RVI1 packet length")
    bodies = struct.unpack_from(f">{words}I", data, HEADER.size)
    out = dict(sha256=sha256(data).hexdigest(), flags=flags, complete=count, expected=expected,
               code=code, imem=imem, body=body, signal_pc=signal_pc, break_pc=break_pc,
               iterations=iterations, slots=slots, bodies={}, groups=[], signed=[], issues=[])
    out["bodies"] = {name: bodies[k * slots:(k + 1) * slots] for k, name in enumerate(KERNELS)}
    groups = out["groups"]
    issues = out["issues"]
    for i in range(count):
        start = group_start + i * group_bytes
        visit, phase, k, event, lo, hi, loops, scalar, word, guard, *vectors = GROUP.unpack_from(data, start)
        expected_visit = i // (expected // 2)
        ordinal = i if not expected_visit else expected - 1 - i
        key = (visit, phase, k, event)
        if key != (expected_visit, (256, 384)[ordinal // (2 * len(KERNELS))],
                   ordinal // 2 % len(KERNELS), ordinal % 2):
            issues.append(("reciprocal order", i, key))
        group = dict(visit=visit, phase=phase, kernel=KERNELS[k], event=EVENTS[event],
                     interval=[lo, hi], iterations=loops, scalar=scalar, word=word, guard=guard,
                     lanes=dict(zip(("v5", "v6", "acc_hi", "acc_mid", "acc_lo"),
                                    (vectors[j:j + 8] for j in range(0, 40, 8)))), taps=[])
        groups.append(group)
        lower, upper = [], []
        for j in range(taps):
            t = dict(zip(SAMPLE, TAP.unpack_from(data, start + GROUP.size + j * TAP.size)))
            if not t["blocks"] and not t["flags"]:
                continue
            seen = bool(t["value"] & (1 if event else 0x80))
            bound = [signed_count(t["tap_lo"], t["release_hi"]),
                     signed_count(t["tap_hi"], t["release_lo"])]
            group["taps"].append(dict(**t, seen=seen, age=bound))
            (upper if seen else lower).append(bound[1 if seen else 0])
            if t["flags"] or not t["blocks"] or t["pc"] != break_pc + 4:
                issues.append(("tap", i, j, t["flags"]))
        if len(lower) + len(upper) != taps or not lower or not upper or (lo, hi) != (max(lower), min(upper)):
            issues.append(("derived edge", i))
    by_key = {(g["visit"], g["phase"], g["event"], g["kernel"]): g for g in groups}
    for v in range(2):
        for phase in (256, 384):
            for event in EVENTS:
                for a, b in CONTRASTS:
                    a, b = KERNELS[a], KERNELS[b]
                    left, right = by_key.get((v, phase, event, a)), by_key.get((v, phase, event, b))
                    if left and right and all(g["iterations"] == 2 * iterations for g in (left, right)):
                        out["signed"].append(dict(visit=v, phase=phase, event=event, left=a, right=b,
                                                  counts=difference(left["interval"], right["interval"])))
    if flags or count != expected:
        issues.append(("guest", flags, count, expected))
    return out


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    print(json.dumps(result, indent=2))
    return bool(args.check and result["issues"])


if __name__ == "__main__":
    raise SystemExit(main())
