#!/usr/bin/env python3
"""Decode the tagged two-bank TMEM LoadBlock redirect fixture."""

import argparse
from hashlib import sha256
from itertools import groupby
import json
from pathlib import Path
import struct

MAGIC = 0x54505331
TEXELS = 256
ARMS = ("first_only", "settimg_only", "settile_only", "second_preconfigured",
        "double_nop", "double_pipesync", "double_loadsync", "double_tilesync")
FIRST, SECOND, SEED0, SEED1 = "first source", "second source", "seed bank 0", "seed bank 1"
IMAGES = {0x4000: FIRST, 0x8000: SECOND, 0x2000: SEED0, 0xc000: SEED1}
CONTROLS = {
    "first_only": (FIRST, SEED1),
    "settimg_only": (FIRST, SEED1),
    "second_preconfigured": (FIRST, FIRST),
    "double_pipesync": (FIRST, SECOND),
    "double_loadsync": (FIRST, SECOND),
    "double_tilesync": (FIRST, SECOND),
}
HEADER = struct.Struct(">10I")
WITNESSES = struct.Struct(">15I")
UPLOAD = struct.Struct(">6I")
PIXELS = struct.Struct(">256H")
ARM_SIZE = WITNESSES.size + UPLOAD.size + 2 * PIXELS.size
SIZE = HEADER.size + len(ARMS) * ARM_SIZE


def tagged_ranges(pixels):
    def identify(item):
        index, pixel = item
        image = IMAGES.get(pixel & 0xfe00)
        if image is None or not (pixel & 1):
            return "other", None
        return image, ((pixel & 0x1fe) >> 1) - index

    ranges = []
    for (image, delta), group in groupby(enumerate(pixels), identify):
        items = list(group)
        run = dict(begin=items[0][0], end=items[-1][0] + 1, image=image, index_delta=delta)
        if image == "other":
            run["values"] = [f"{pixel:04x}" for _, pixel in items]
        ranges.append(run)
    return ranges


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    magic, version, ready, failed, complete, *addresses, reserved = HEADER.unpack_from(raw)
    if (magic, version, ready, reserved) != (MAGIC, 1, 1, 0):
        raise ValueError("Missing a complete two-bank TMEM packet")
    if failed or complete != len(ARMS):
        raise ValueError(f"Guest stopped with {failed:#x} after {complete} arms")
    first, second, seed0, seed1 = addresses
    source_bytes = PIXELS.size
    if (any(address & 63 or not 0 < address <= 0x800000 - source_bytes for address in addresses)
            or second != first + source_bytes or seed1 != seed0 + source_bytes
            or not (second + source_bytes <= seed0 or seed1 + source_bytes <= first)):
        raise ValueError(f"Unexpected or overlapping RDRAM sources {addresses}")

    arms = {}
    for n, name in enumerate(ARMS):
        offset = HEADER.size + n * ARM_SIZE
        stage, *checks = WITNESSES.unpack_from(raw, offset)
        if stage != 7 or any(count > TEXELS for count in checks[:10]) or any(count > 224 for count in checks[10:]):
            raise ValueError(f"Malformed witnesses for {name}")
        offset += WITNESSES.size
        length, status, fetch_lo, fetch_hi, dp_lo, dp_hi = UPLOAD.unpack_from(raw, offset)
        if (length != 96 or status & 0x742 or not (fetch_lo <= fetch_hi and dp_lo <= dp_hi and fetch_hi and dp_hi)):
            raise ValueError(f"Invalid completion brackets for {name}")
        offset += UPLOAD.size
        pixels = [PIXELS.unpack_from(raw, offset + bank * PIXELS.size) for bank in range(2)]
        banks = [tagged_ranges(row) for row in pixels]
        first_run = banks[0][0]
        prefix = first_run["end"] if first_run["image"] == FIRST and first_run["index_delta"] == 0 else 0
        arms[name] = dict(stage=stage, source_before=checks[:4], source_after=checks[4:8],
                          seed_errors=checks[8:10], seed_guard_errors=checks[10:12], output_guard_errors=checks[12:],
                          upload=dict(length=length, status=f"{status:03x}", fetched=[fetch_lo, fetch_hi],
                                      raw_dp=[dp_lo, dp_hi]),
                          banks=banks, pixels=[list(row) for row in pixels], first_source_prefix=prefix)
    return dict(packet_sha256=sha256(raw).hexdigest(), completed=complete, failure=failed,
                addresses=addresses, arms=arms)


def tagged(image, begin=0, end=TEXELS):
    return dict(begin=begin, end=end, image=image, index_delta=0)


def check(data):
    for name, arm in data["arms"].items():
        if any(value for key in ("source_before", "source_after", "seed_errors",
                                 "seed_guard_errors", "output_guard_errors") for value in arm[key]):
            raise ValueError(f"{name}: source, seed or framebuffer guard mismatch")
        if name in CONTROLS:
            first, second = CONTROLS[name]
            expected = [[tagged(first)], [tagged(second)]]
        else:
            split = arm["first_source_prefix"]
            if not 0 < split < TEXELS:
                raise ValueError(f"{name}: expected a nonempty proper redirected suffix")
            bank0 = [tagged(FIRST, end=split), tagged(SEED0, begin=split)]
            bank1 = ([tagged(SEED1, end=split), tagged(FIRST, begin=split)] if name == "settile_only"
                     else [tagged(SECOND)])
            expected = [bank0, bank1]
        if arm["banks"] != expected:
            raise ValueError(f"{name}: unexpected bank or source index in tagged readback")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="verify both banks, source data and guards")
    parser.add_argument("--summary", action="store_true", help="omit raw pixel arrays and retain all tagged ranges")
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
