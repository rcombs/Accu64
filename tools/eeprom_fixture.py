#!/usr/bin/env python3
"""Create a dedicated 4 Kbit EEPROM image for Accu64 test 585."""

import argparse
from pathlib import Path


def seed():
    image = bytearray((37 * i + 19) & 0xFF for i in range(512))
    image[0x2F * 8 : 0x30 * 8] = b"ACCU64-E"
    image[0x38 * 8 : 0x39 * 8] = b"EPROM-01"
    return bytes(image)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    with args.image.open("xb") as output:
        output.write(seed())


if __name__ == "__main__":
    main()
