#!/usr/bin/env python3
"""Verify RGBA16 TMEM upload controls and report retained tagged suffixes."""

import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x54504D31
TEXELS = 256
UPLOAD_COLOR = 0x7C1F
ARMS = ("cold_double", "sentinel_only", "overwrite_tile", "overwrite_block",
        "seeded_double", "padded_double", "synced_double")
STAGES = (6, 5, 7, 7, 7, 7, 7)
LENGTHS = (
    (0, 88, 568), (56, 0, 568), (56, 56, 568), (56, 56, 568),
    (56, 88, 568), (56, 96, 568), (56, 96, 568),
)
HEADER = struct.Struct(">8I")
WITNESSES = struct.Struct(">8I")
SUBMISSIONS = struct.Struct(">6I")
PIXELS = struct.Struct(">256H")
ARM_SIZE = WITNESSES.size + 3 * SUBMISSIONS.size + PIXELS.size
SIZE = HEADER.size + len(ARMS) * ARM_SIZE
TAGS = tuple(0x2001 | i << 1 for i in range(TEXELS))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    magic, version, ready, failed, completed, *addresses = HEADER.unpack_from(raw)
    if (magic, version, ready) != (MAGIC, 1, 1):
        raise ValueError("Missing a complete TMEM upload-order packet")
    if failed or completed != len(ARMS):
        raise ValueError(f"Guest stopped with {failed:#x} after {completed} arms")
    source, adjacent, tags = addresses
    if (any(a & 63 or not 0 < a <= 0x800000 - 2 * TEXELS for a in addresses)
            or adjacent != source + 2 * TEXELS
            or not (tags + 2 * TEXELS <= source or adjacent + 2 * TEXELS <= tags)):
        raise ValueError(f"Unexpected or overlapping source addresses {addresses}")

    arms = {}
    for index, name in enumerate(ARMS):
        offset = HEADER.size + index * ARM_SIZE
        stages, guard_errors, *mismatches = WITNESSES.unpack_from(raw, offset)
        if stages != STAGES[index] or guard_errors > 224 or any(n > TEXELS for n in mismatches):
            raise ValueError(f"Malformed stage or data counters for {name}")
        offset += WITNESSES.size
        submissions = {}
        for label, expected in zip(("sentinel", "upload", "draw"), LENGTHS[index], strict=True):
            length, status, fetch_lo, fetch_hi, dp_lo, dp_hi = SUBMISSIONS.unpack_from(raw, offset)
            offset += SUBMISSIONS.size
            if length != expected or (not length and any((status, fetch_lo, fetch_hi, dp_lo, dp_hi))):
                raise ValueError(f"Unexpected {name} {label} list length")
            if length:
                if status & 0x742 or not (fetch_lo <= fetch_hi and dp_lo <= dp_hi and fetch_hi and dp_hi):
                    raise ValueError(f"Invalid {name} {label} completion")
                submissions[label] = dict(length=length, status=status, fetched=[fetch_lo, fetch_hi],
                                          raw_dp=[dp_lo, dp_hi])
        pixels = PIXELS.unpack_from(raw, offset)
        wanted = TAGS if name == "sentinel_only" else (UPLOAD_COLOR,) * TEXELS
        differences = [i for i, (actual, expected) in enumerate(zip(pixels, wanted, strict=True))
                       if actual != expected]
        retained_tags = [i for i in differences if name != "cold_double" and pixels[i] == TAGS[i]]
        prefix = differences[0] if differences else TEXELS
        suffix = dict(first=prefix, last=TEXELS - 1, length=TEXELS - prefix) if (
            prefix < TEXELS and retained_tags == list(range(prefix, TEXELS))) else None
        arms[name] = dict(stages=stages, source_before=mismatches[:3], source_after=mismatches[3:],
                          guard_errors=guard_errors, submissions=submissions, pixels=list(pixels),
                          wrong_texel_indexes=differences, retained_tags=retained_tags,
                          retained_suffix=suffix)

    prefixes = {name: arm["wrong_texel_indexes"][0] if arm["wrong_texel_indexes"] else TEXELS
                for name, arm in arms.items() if name != "sentinel_only"}
    return dict(addresses=addresses, completed=completed, arms=arms,
                signed_prefix_changes=dict(nop_minus_unpadded=prefixes["padded_double"] - prefixes["seeded_double"],
                                           pipesync_minus_nop=prefixes["synced_double"] - prefixes["padded_double"]))


def check(data):
    for name, arm in data["arms"].items():
        if any(arm["source_before"] + arm["source_after"]) or arm["guard_errors"]:
            raise ValueError(f"{name}: uncached source or framebuffer guard mismatch")
        if name in ("sentinel_only", "overwrite_tile", "overwrite_block", "synced_double"):
            if arm["wrong_texel_indexes"]:
                raise ValueError(f"{name}: incorrect TMEM texels")
        if name in ("seeded_double", "padded_double"):
            suffix = arm["retained_suffix"]
            if suffix is None or not suffix["first"]:
                raise ValueError(f"{name}: expected an uploaded prefix and a retained tagged suffix")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require exact controls and an intact retained suffix")
    parser.add_argument("--summary", action="store_true", help="omit the per-arm raw pixel arrays")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check:
            check(data)
        if args.summary:
            for arm in data["arms"].values():
                del arm["pixels"]
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
