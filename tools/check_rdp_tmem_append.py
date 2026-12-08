#!/usr/bin/env python3
"""Decode the timed END-only LoadBlock redirect fixture."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_tmem_bank_redirect import (
    FIRST, HEADER, PIXELS, SEED0, SEED1, TEXELS, UPLOAD, WITNESSES, tagged, tagged_ranges,
)

MAGIC = 0x54504131
DELAYS = {1: (0, 96, 192, 384), 2: (0, 96, 288, 384)}
TARGETS = ("same_tile", "texture_image", "other_tile")
APPEND = struct.Struct(">12I")
ROW = WITNESSES.size + UPLOAD.size + APPEND.size + 2 * PIXELS.size
SIZE = HEADER.size + (1 + len(DELAYS[2]) * len(TARGETS)) * ROW


def delta(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def append_observation(fields, delay):
    target, base, prefix_end, current, status, pending, *ticks = fields
    p0, p1, c0, c1, e0, e1 = ticks
    if (target != delay or base & 7 or not 0 < base <= 0x800000 - 96 or prefix_end != base + 48
            or current & ~0xfffff8 or pending & 0x21
            or not p0 <= p1 <= c0 <= c1 <= e0 <= e1 or c0 < p1 + delay):
        raise ValueError(f"Invalid END-only observation at target {delay}: {fields}")
    prefix, cursor, suffix = [p0, p1], [c0, c1], [e0, e1]
    return dict(prefix=prefix, cursor_sample=cursor, append=suffix, current=current - base,
                current_in_prefix=base <= current <= prefix_end, status=f"{status:03x}",
                base=base, prefix_end=prefix_end, current_address=current, raw_mi=pending,
                end_gap=delta(suffix, prefix))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} packet bytes, got {len(raw)}")
    magic, version, ready, failed, done, *addresses, reserved = HEADER.unpack_from(raw)
    if (magic, ready, reserved) != (MAGIC, 1, 0) or version not in DELAYS:
        raise ValueError("Missing a complete END-only TMEM packet")
    schedule = (("bulk", None),) + tuple((target, delay) for delay in DELAYS[version] for target in TARGETS)
    if failed or done != len(schedule):
        raise ValueError(f"Guest stopped with {failed:#x} after {done} arms")
    first, second, seed0, seed1 = addresses
    if (any(address & 63 or not 0 < address <= 0x800000 - PIXELS.size for address in addresses)
            or second != first + PIXELS.size or seed1 != seed0 + PIXELS.size
            or not (second + PIXELS.size <= seed0 or seed1 + PIXELS.size <= first)):
        raise ValueError(f"Unexpected or overlapping RDRAM sources {addresses}")

    arms = []
    for n, (case, delay) in enumerate(schedule):
        offset = HEADER.size + n * ROW
        stage, *checks = WITNESSES.unpack_from(raw, offset)
        if stage != 7 or any(value > TEXELS for value in checks[:10]) or any(value > 224 for value in checks[10:]):
            raise ValueError(f"Malformed witnesses for {case} at target {delay}")
        offset += WITNESSES.size
        length, status, cl, ch, dl, dh = UPLOAD.unpack_from(raw, offset)
        if length != 96 or status & 0x742 or not (cl <= ch and dl <= dh and ch and dh):
            raise ValueError(f"Invalid completion brackets for {case} at target {delay}")
        offset += UPLOAD.size
        fields = APPEND.unpack_from(raw, offset)
        fetched, raw_dp = [cl, ch], [dl, dh]
        terminal = dict(status=f"{status:03x}", fetched=fetched, raw_dp=raw_dp)
        record = dict(case=case, target=delay, stage=stage, checks=checks, terminal=terminal)
        if delay is not None:
            edge = append_observation(fields, delay)
            record["append"] = edge
            terminal["append_to_fetched"] = delta(fetched, edge["append"])
            terminal["append_to_raw_dp"] = delta(raw_dp, edge["append"])
        elif any(fields):
            raise ValueError("The bulk control unexpectedly recorded an END append")
        offset += APPEND.size
        pixels = [PIXELS.unpack_from(raw, offset + i * PIXELS.size) for i in range(2)]
        banks = [tagged_ranges(bank) for bank in pixels]
        leading = banks[0][0]
        record["first_source_prefix"] = leading["end"] if leading["image"] == FIRST and leading["index_delta"] == 0 else 0
        record["banks"] = banks
        record["pixels"] = [list(bank) for bank in pixels]
        arms.append(record)
    return dict(packet_sha256=sha256(raw).hexdigest(), completed=done, failure=failed,
                addresses=addresses, arms=arms)


def check(data):
    """Verify relative outcomes for the bulk, early, late and unchanged-bank arms."""
    for arm in data["arms"]:
        case, delay = arm["case"], arm["target"]
        tag = f"{case} at target {delay}" if delay is not None else case
        if any(arm["checks"]):
            raise ValueError(f"{tag}: source, seed or framebuffer guard mismatch")
        redirect = case == "bulk" or (case == "same_tile" and delay in (0, 96))
        if redirect:
            split = arm["first_source_prefix"]
            if not 0 < split < TEXELS:
                raise ValueError(f"{tag}: expected a nonempty proper redirected suffix")
            expected = [[tagged(FIRST, end=split), tagged(SEED0, begin=split)],
                        [tagged(SEED1, end=split), tagged(FIRST, begin=split)]]
        else:
            expected = [[tagged(FIRST)], [tagged(SEED1)]]
        if arm["banks"] != expected:
            raise ValueError(f"{tag}: unexpected bank or source index in tagged readback")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="verify the early/late and matched data controls")
    parser.add_argument("--summary", action="store_true", help="omit raw pixel arrays and retain all tagged ranges")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check:
            check(data)
        if args.summary:
            for arm in data["arms"]:
                del arm["pixels"]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
