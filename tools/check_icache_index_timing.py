#!/usr/bin/env python3
"""Decode #1524 Index Invalidate I timings, paired controls and raw tags."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

PREFIX = struct.Struct(">4s8I")
DEVICE = struct.Struct(">16I")
ARM = struct.Struct(">1032I")
BODY = 0x801d0000
WRAPPER = 0xa01d0040
TARGET = 0x801dc000
LINES = 512
DISJOINT, MATCHED_SELF, FULL_SELF = range(3)
DEVICE_KEYS = ("vi_status vi_origin vi_width vi_beam h_start v_start h_sync v_sync "
               "ai_status ai_len sp_status dpc_status pi_status si_status mi refresh").split()


def delta(end, start):
    return (end - start) & 0xffffffff


def expected_tag(value, address, valid):
    state = value & 0xc0
    tag = (address & 0x1ffff000) >> 4
    return state == 0x80 and value & 0x0fffff00 == tag if valid else state == 0


def decode(packet):
    if len(packet) < PREFIX.size:
        raise ValueError(f"Unexpected packet length {len(packet)}")
    magic, version, ready, failed, completed, tv, body, wrapper, target = PREFIX.unpack_from(packet)
    if version not in (1, 2, 3) or (magic, ready, tv, body, wrapper, target) != (b"ICI1", 1, 1, BODY, WRAPPER, TARGET):
        raise ValueError("Unexpected header or I-cache placement")
    sweeps = (DISJOINT, FULL_SELF) if version == 1 else (DISJOINT, MATCHED_SELF, FULL_SELF)
    keys = tuple(product(range(2), range(2), sweeps, range(2), range(2)))
    device_count = 4 if version == 1 else 8
    arm_offset = PREFIX.size + device_count * DEVICE.size
    if len(packet) != arm_offset + len(keys) * ARM.size:
        raise ValueError(f"Unexpected packet length {len(packet)}")
    devices = DEVICE.iter_unpack(packet[PREFIX.size:arm_offset])
    device_snapshots = [dict(zip(DEVICE_KEYS, device, strict=True)) for device in devices]
    rows = {}
    pairs = []
    issues = []
    if failed or completed != len(keys):
        issues.append(f"Guest mask {failed:#x}, {completed}/{len(keys)} arms")
    for key, words in zip(keys, ARM.iter_unpack(packet[arm_offset:]), strict=True):
        visit, closed, sweep, valid, op = key
        start, end, beam, anchor_lo, anchor_hi, cursor, timeout, errors = words[:8]
        before, after = words[8:8 + LINES], words[8 + LINES:]
        tag_errors = []
        if not timeout and (start or end):
            for index, (pre, post) in enumerate(zip(before, after, strict=True)):
                address = TARGET + 32 * index if index else BODY
                if not expected_tag(pre, address, not index or valid):
                    tag_errors.append(dict(index=index, stage="before", value=pre))
                untouched = sweep == MATCHED_SELF and index == LINES - 1
                if not expected_tag(post, address, not index or (valid and (not op or untouched))):
                    tag_errors.append(dict(index=index, stage="after", value=post))
        if errors or tag_errors or timeout:
            issues.append(f"{key}: guest {errors:#x}, timeout {timeout}, {len(tag_errors)} tag mismatches")
        rows[key] = dict(visit=visit, closed=closed, sweep=sweep, valid=valid, operation=op,
                         count=[start, end], duration=delta(end, start), beam=beam,
                         anchor=[anchor_lo, anchor_hi], launch=[delta(start, anchor_hi), delta(start, anchor_lo)],
                         cursor=cursor, timeout=timeout, guest=errors, before=before, after=after,
                         tag_errors=tag_errors)
        if version >= 3 and not closed:
            rows[key].update(beam=0, refresh=beam, anchor_kind="RI BANK")
    for key, sham in rows.items():
        if key[-1]:
            continue
        cache = rows[(*key[:-1], 1)]
        pairs.append(dict(key=key[:-1], cache=cache["duration"], sham=sham["duration"],
                          cache_minus_sham=cache["duration"] - sham["duration"],
                          launch_delta=[cache["launch"][0] - sham["launch"][1],
                                        cache["launch"][1] - sham["launch"][0]]))
    deltas = {tuple(pair["key"]): pair["cache_minus_sham"] for pair in pairs}
    self_contrasts = [dict(visit=visit, closed=closed, valid=valid,
                           extra_self_cost=deltas[visit, closed, MATCHED_SELF, valid] -
                                           deltas[visit, closed, DISJOINT, valid])
                      for visit, closed, valid in product(range(2), repeat=3)] if version >= 2 else []
    return dict(sha256=sha256(packet).hexdigest(), version=version, completed=completed, failed=failed,
                target=target, body=body, wrapper=wrapper, devices=device_snapshots, issues=issues,
                rows=rows, pairs=pairs, self_contrasts=self_contrasts)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    args = p.parse_args()
    record = decode(args.packet.read_bytes())
    rows = record.pop("rows")
    comparisons = []
    for path in args.reference:
        ref = decode(path.read_bytes())
        pairs = {tuple(row["key"]): row["cache_minus_sham"] for row in ref["pairs"]}
        comparisons.append(dict(sha256=ref["sha256"],
                                absolute_deltas=[dict(key=key, signed_count=row["duration"] - ref["rows"][key]["duration"])
                                                 for key, row in rows.items() if key in ref["rows"]],
                                paired_deltas=[dict(key=row["key"], signed_count=row["cache_minus_sham"] - pairs[tuple(row["key"])])
                                               for row in record["pairs"] if tuple(row["key"]) in pairs]))
    print(json.dumps(record | dict(rows=list(rows.values()), comparisons=comparisons), indent=2))
    return bool(record["issues"])


if __name__ == "__main__":
    raise SystemExit(main())
