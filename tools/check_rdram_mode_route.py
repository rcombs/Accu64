#!/usr/bin/env python3
"""Check #1504 reciprocal manual-current data routing and decode both halves."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_rdram_mode_auto import AUTO, CURRENT, code, command, distance
    from .check_rdram_mode_manual import FIELDS, MASK, PATTERNS, REFRESH_BANK, ROW, aperture, decode_row, quiet
else:
    from check_rdram_mode_auto import AUTO, CURRENT, code, command, distance
    from check_rdram_mode_manual import FIELDS, MASK, PATTERNS, REFRESH_BANK, ROW, aperture, decode_row, quiet

BASE, PEER = 2, 1
WINDOWS = (0x401080, 0x501080, 0x235080, 0x335080)
HEADER = struct.Struct(">4s9I32I")
ROUTING = struct.Struct(">164I")
ROLES = tuple(product(range(2), (BASE, PEER)))
PARTIAL = tuple(product(range(2), range(2), range(len(PATTERNS)), (9, 10)))


def mode(raw):
    return dict(raw=raw, reported_code=code(raw), bit_28=bool(raw & 0x10000000))


def decode_route(w, key, restore, faults, verify, sham):
    visit, slot = key
    sequence = range(4) if visit == 0 else range(3, -1, -1)
    expected_addresses = [WINDOWS[i] | 0xa0000000 for i in sequence]
    selected = restore[0 if slot == BASE else 1]
    if tuple(w[:2]) != key or w[2]:
        faults.append(f"{key}: row identity or guest failure {w[2]:#x}")
    if verify and (w[3] != (selected if sham else command(selected, 0) & 0x7fffffff)
            or w[4] != selected or list(w[5:9]) != expected_addresses):
        faults.append(f"{key}: staged command or guest failure {w[2]:#x}")
    tagged, original, observed, restored = [
        [list(w[start + i:start + i + 8]) for i in range(0, 32, 8)]
        for start in (35, 67, 99, 131)
    ]
    offer, weak, recover, late = [list(w[i:i + 2]) for i in (9, 27, 30, 32)]
    samples = []
    timeline = offer.copy()
    for j, i in enumerate(sequence):
        start = 11 + 4 * j
        count = list(w[start:start + 2])
        raw = list(w[start + 2:start + 4])
        expected_tag = [(0x195dce32 ^ (8 * i + k) * 0x1721f6d5) & MASK for k in range(8)]
        if verify and (tagged[i] != expected_tag or observed[i] != tagged[i] or restored[i] != original[i]):
            faults.append(f"{key}: scratch and surrounding guards at {WINDOWS[i]:06x}")
        weak_chip = not sham and WINDOWS[i] >> 21 == slot
        expected = [0, 0] if weak_chip else expected_tag[2:4]
        if verify and raw != expected:
            faults.append(f"{key}: routing at {WINDOWS[i]:06x}, got {raw}, expected {expected}")
        samples.append(dict(address=WINDOWS[i] + 8, weak_chip=weak_chip, raw=raw, expected=expected,
                            bracket=count, since_write=aperture(count, offer), tagged=tagged[i],
                            original=original[i], after_current_restore=observed[i], restored=restored[i]))
        timeline.extend(count)
    timeline.extend(weak + recover + late)
    ticks = [distance(t, offer[0]) for t in timeline]
    if verify and (ticks != sorted(ticks) or ticks[-1] >= 25000 or samples[0]["since_write"][0] < 512
            or aperture(late, recover)[0] < 4096 or distance(recover[1], offer[0]) >= 5000):
        faults.append(f"{key}: Count apertures")
    if verify and (not w[34] & 0x02000000 or not w[163] & 0x02000000):
        faults.append(f"{key}: MODE restoration or peer output enable")
    return dict(visit=visit, selected_slot=slot, command=w[3], restore=w[4], offer=offer, samples=samples,
                weak_mode=dict(bracket=weak, **mode(w[29])), restore_write=recover,
                restored_mode=dict(bracket=late, **mode(w[34])), peer_mode_after=mode(w[163]),
                exposure=aperture(recover, offer))


def decode(raw):
    offset = HEADER.size + len(ROLES) * ROUTING.size
    if len(raw) != offset + len(PARTIAL) * ROW.size or raw[:4] != b"RMR1":
        raise ValueError(f"Invalid routing packet size or magic ({len(raw)} bytes)")
    _, version, ready, failed, complete, partial_complete, *fields = HEADER.unpack_from(raw)
    types, restore = fields[:2], fields[2:4]
    before, after = [dict(zip(FIELDS, fields[i:i + 16], strict=True)) for i in (4, 20)]
    sham = version == 3
    verify = version in (1, 3)
    faults = []
    if version not in (1, 2, 3) or (ready, failed, complete, partial_complete) != (
            1, 0, len(ROLES), 0 if sham else len(PARTIAL)):
        faults.append(f"Guest result {failed:#x}, {complete} routing and {partial_complete} partial complete")
    if verify and (any(t & ~0x01000000 != 0xb4190010 for t in types) or any(r & ~CURRENT != AUTO for r in restore)
            or not quiet(before) or not quiet(after)
            or any(before[k] != after[k] for k in ("ri_mode", "ri_select", "mi_mode", "mi_intr"))
            or (before["refresh"] ^ after["refresh"]) & ~REFRESH_BANK):
        faults.append("Device selection or quiet-state restoration")
    routing = [decode_route(w, key, restore, faults, verify, sham)
               for key, w in zip(ROLES, ROUTING.iter_unpack(raw[HEADER.size:offset]), strict=True)]
    partial = {}
    if sham:
        return dict(sha256=sha256(raw).hexdigest(), types=types, restore=restore, before=before, after=after,
                    faults=faults, routing=routing, partial=[], comparisons=[], sham=True)
    for i, (key, w) in enumerate(zip(PARTIAL, ROW.iter_unpack(raw[offset:]), strict=True)):
        visit, half, pattern, seed = key
        seq = i + 1 if visit == 0 else len(PARTIAL) * 3 // 2 - i
        row = decode_row(w, (visit, 0, pattern, seed), seq, WINDOWS[half], before["mi_mode"] & 0x7f,
                         restore[0], faults, version == 1)
        if row is not None:
            partial[key] = dict(row, half=("lower", "upper")[half])
    contrasts = []
    for visit, pattern, seed in product(range(2), range(len(PATTERNS)), (9, 10)):
        lower = partial.get((visit, 0, pattern, seed))
        upper = partial.get((visit, 1, pattern, seed))
        if lower is None or upper is None:
            continue
        a, b = lower["since_write"], upper["since_write"]
        overlap = [max(a[0], b[0]), min(a[1], b[1])]
        contrasts.append(dict(visit=visit, pattern=pattern, seed=seed, overlap=overlap if overlap[0] <= overlap[1] else None,
                              upper_minus_lower={k: upper["data"][k]["survivor_bits"] - v["survivor_bits"]
                                                 for k, v in lower["data"].items()}))
    return dict(sha256=sha256(raw).hexdigest(), types=types, restore=restore, before=before, after=after,
                faults=faults, routing=routing, partial=list(partial.values()), comparisons=contrasts)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    args = p.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        p.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))
    if report["faults"]:
        p.exit(1, "\n".join(report["faults"][:10]) + "\n")


if __name__ == "__main__":
    main()
