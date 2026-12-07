"""Pack fixed-address test overlays into the cartridge's overlay directory."""

import argparse
from pathlib import Path
import struct


def pack(overlays):
    directory_bytes = (16 + 8 * len(overlays) + 15) & ~15
    directory = bytearray(directory_bytes)
    offset = directory_bytes
    for group, image in enumerate(overlays, 1):
        if len(image) < 16 or len(image) % 16:
            raise ValueError(f"overlay {group} must have a nonempty, 16-byte-aligned image")
        image_group, count = struct.unpack_from(">II", image)
        if image_group != group or not 0 < count <= (len(image) - 8) // 8:
            raise ValueError(f"overlay {group} has the wrong ID or an invalid descriptor count")
        struct.pack_into(">II", directory, 16 + (group - 1) * 8, offset, len(image))
        offset += len(image)
    struct.pack_into(">4sIII", directory, 0, b"A64O", offset, len(overlays), 0)
    return bytes(directory) + b"".join(overlays)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("images", type=Path, nargs="+")
    args = parser.parse_args()
    try:
        args.output.write_bytes(pack([image.read_bytes() for image in args.images]))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
