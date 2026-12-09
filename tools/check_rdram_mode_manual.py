#!/usr/bin/env python3
"""Decode manual RDRAM current writes, per-word survival and scratch recovery."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_rdram_mode_auto import AUTO, CURRENT, code, command, distance
else:
    from check_rdram_mode_auto import AUTO, CURRENT, code, command, distance

CODES = (*range(19), 24, 64)
PATTERNS = ((0xaaaa5555, 0x5555aaaa), (0xf0f00f0f, 0x0f0ff0f0), (0xffffffff, 0x33cc33cc))
ADDRESSES = (0x501080, 0x501880)
CASES = tuple(product(range(2), range(2), range(len(PATTERNS)), CODES))
HEADER, ROW = struct.Struct(">44I"), struct.Struct(">98I")
FIELDS = "vi h_start beam ai_len ai_status sp_status sp_full sp_busy dp_status pi si ri_mode ri_select refresh mi_mode mi_intr".split()
MASK, ANCHOR = 0xffffffff, 0xf1e20db4
GUARDS = tuple((0x195dce32 ^ i * 0x1721f6d5) & MASK for i in range(4))
REFRESH_BANK = 0x10000


def quiet(d):
    return (not (d["vi"] or d["h_start"] or d["ai_len"] or d["ai_status"] & 0xc0000000)
            and d["sp_status"] & 0xd == 1 and not (d["sp_full"] or d["sp_busy"] or d["dp_status"] & 0x742)
            and not (d["pi"] | d["si"]) & 3 and d["refresh"] & 0x20000 and not d["mi_mode"] & 0x300)


def span_pair(raw, expected):
    return dict(raw=raw, survived=[a & b for a, b in zip(raw, expected, strict=True)],
                missing=[~a & b for a, b in zip(raw, expected, strict=True)],
                extra=[a & ~b for a, b in zip(raw, expected, strict=True)],
                survivor_bits=sum((a & b).bit_count() for a, b in zip(raw, expected, strict=True)))


def aperture(event, base):
    # A transaction occurs somewhere within each Count bracket.
    return [distance(event[0], base[1]), distance(event[1], base[0])]


def decode_row(w, key, expected_seq, address, active_mi, restore, faults, legacy=False):
    visit, placement, pattern, seed = key
    seq, actual_seed, actual_row, actual_pattern, bus, failure, mi0, mi1, ri0, ri1 = w[:10]
    if not seq:
        return None
    written, restoration, *expected = w[10:14]
    cut = {name: list(w[j:j + 2]) for name, j in (
        ("mode_write", 14), ("anchor", 16), ("weak_preseed", 19), ("data_write", 23), ("weak_written", 25),
        ("weak_mode", 29), ("restore_write", 32), ("restore_first", 34), ("restore_second", 37),
        ("restored_preseed", 40), ("restored_written", 44), ("restore_late", 48))}
    mode = {name: dict(raw=w[j], reported_code=code(w[j]), bit_28=bool(w[j] & (1 << 28)))
            for name, j in (("weak", 31), ("first", 36), ("second", 39), ("late", 50))}
    data = {name: span_pair(list(w[j:j + 2]), expected) for name, j in (
        ("weak_preseed", 21), ("weak_written", 27), ("restored_preseed", 42), ("restored_written", 46))}
    guards, peer_before, peer_after, peer_restored = (list(w[51:55]), list(w[55:63]),
                                                      list(w[63:71]), list(w[71:79]))
    original, restored = list(w[79:87]), list(w[87:95])
    anchor_original, anchor_restored, anchor_after = w[95:98]
    if (seq, actual_seed, actual_row, actual_pattern, bus, tuple(expected)) != (
            expected_seq, seed, placement, pattern, address, PATTERNS[pattern]):
        faults.append(f"{key}: packet row identity")
    if failure:
        faults.append(f"{key}: guest failure {failure:#x}")
    since_weak = aperture(cut["weak_preseed"], cut["mode_write"])
    since_restore = aperture(cut["restored_preseed"], cut["restore_write"])
    if legacy:
        should_write = restore if seed == 64 else command(restore, seed) & ~0x80000000
        if (written, restoration) != (should_write, restore):
            faults.append(f"{key}: staged MODE command")
        if ((mi0, mi1) != (active_mi, active_mi) or (ri0 ^ ri1) & ~REFRESH_BANK or not ri1 & 0x20000 or
                not mode["late"]["raw"] & 0x02000000):
            faults.append(f"{key}: MODE, MI or RI restoration")
        if (tuple(guards) != GUARDS or peer_before != peer_after or peer_before != peer_restored or
                original != restored or anchor_after != ANCHOR or anchor_original != anchor_restored):
            faults.append(f"{key}: scratch and peer guards")
        start = cut["mode_write"][0]
        timeline = [distance(t, start) for sample in cut.values() for t in sample]
        if (timeline != sorted(timeline) or timeline[-1] >= 25000 or not 512 <= since_weak[0] or
                not 4096 <= since_restore[0] or distance(cut["restore_write"][1], start) >= 5000):
            faults.append(f"{key}: Count apertures")
        if seed == 64 and (w[18] != ANCHOR or any(v["raw"] != expected for v in data.values())):
            faults.append(f"{key}: restored AUTO control")
    old = [~v & MASK for v in expected]
    classes = [
        "new" if value == wanted else "previous" if value == prev else "partial"
        for value, wanted, prev in zip(data["restored_written"]["raw"], expected, old, strict=True)
    ]
    return dict(
        sequence=seq, visit=visit, placement=placement, address=bus, seed=seed if seed != 64 else "auto",
        pattern=expected, command=written, restore=restoration, mi=[mi0, mi1], ri_refresh=[ri0, ri1],
        count=cut, since_write=since_weak, since_restore=since_restore,
        anchor_raw=w[18], mode=mode, data=data, stored_after_restore=classes,
        guards=guards, peer=[peer_before, peer_after, peer_restored], scratch=[original, restored],
        anchor=[anchor_original, anchor_after, anchor_restored])


def decode(raw):
    if len(raw) != HEADER.size + len(CASES) * ROW.size or raw[:4] != b"RMM2":
        raise ValueError(f"Invalid manual MODE packet size or magic ({len(raw)} bytes)")
    _, version, ready, failed, tv, size, slot, address, device_type, restore, completed, active_mi, *dev = (
        HEADER.unpack_from(raw))
    before, after = [dict(zip(FIELDS, dev[i:i + 16], strict=True)) for i in (0, 16)]
    faults = []
    if version not in (2, 3):
        raise ValueError(f"Unsupported manual MODE packet version {version}")
    # Keep the archived v2 packet audits. In v3 the ROM scores the full fixture.
    legacy = version == 2
    if (ready, failed, tv, size, slot, address, completed) != (1, 0, 1, 0x800000, 2, 0xa3f0100c, len(CASES)):
        faults.append(f"Guest result {failed:#x}, {completed}/{len(CASES)} complete")
    if legacy and (not device_type or restore & ~CURRENT != AUTO or active_mi != before["mi_mode"] & 0x7f
                   or not quiet(before) or not quiet(after)
                   or any(before[k] != after[k] for k in ("ri_mode", "ri_select", "mi_mode", "mi_intr"))
                   or (before["refresh"] ^ after["refresh"]) & ~REFRESH_BANK):
        faults.append("Device selection or quiet-state restoration")
    rows = {}
    for i, (key, w) in enumerate(zip(CASES, ROW.iter_unpack(raw[HEADER.size:]), strict=True)):
        visit, placement, _, _ = key
        expected = i + 1 if not visit else len(CASES) * 3 // 2 - i
        if (row := decode_row(w, key, expected, ADDRESSES[placement], active_mi, restore, faults, legacy)) is not None:
            rows[key] = row
    if not faults and len(rows) != completed:
        faults.append(f"Packet contains {len(rows)}/{completed} completed arms")
    return dict(sha256=sha256(raw).hexdigest(), complete=completed, slot=slot, device_type=device_type,
                mode_address=address, restore=restore, before=before, after=after, faults=faults, rows=rows)


def contrasts(rows):
    for visit, pattern, seed in product(range(2), range(len(PATTERNS)), CODES):
        same, far = (rows[visit, placement, pattern, seed] for placement in (0, 1))
        a, b = same["since_write"], far["since_write"]
        pair = [max(a[0], b[0]), min(a[1], b[1])]
        yield dict(visit=visit, pattern=pattern, seed=same["seed"], overlap=pair if pair[0] <= pair[1] else None,
                   far_minus_near={k: far["data"][k]["survivor_bits"] - v["survivor_bits"]
                                   for k, v in same["data"].items()})


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    args = p.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if report["faults"]:
            raise ValueError("\n".join(report["faults"][:10]))
        rows = report.pop("rows")
        report.update(rows=list(rows.values()), comparisons=list(contrasts(rows)))
    except (OSError, ValueError) as exc:
        p.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
