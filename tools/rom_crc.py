"""Fill legacy CIC-6102 CRC1/CRC2 for Accu64's big-endian libdragon ROM.

Libdragon IPL3 does not use these fields; older launchers still check them.
This implements the 6101/6102 algorithm only, not CIC autodetection or CRC32.
Algorithm reference: https://github.com/rasky/chksum64
"""

import argparse
from pathlib import Path
import struct


CHECKSUM_START = 0x1000
CHECKSUM_END = CHECKSUM_START + 0x100000
MASK = 0xFFFFFFFF


def calculate(rom):
    if rom[:4] != b"\x80\x37\x12\x40":
        raise ValueError("expected a big-endian .z64 ROM")
    if len(rom) < CHECKSUM_END:
        raise ValueError("ROM must contain the complete 1 MiB checksum region")

    total = carries = parity = rotations = mixed = accumulated = 0xF8CA4DDC
    for (word,) in struct.iter_unpack(">I", rom[CHECKSUM_START:CHECKSUM_END]):
        full_sum = total + word
        carries = (carries + (full_sum > MASK)) & MASK
        total = full_sum & MASK
        parity ^= word
        shift = word & 31
        rotated = ((word << shift) | (word >> ((32 - shift) & 31))) & MASK
        rotations = (rotations + rotated) & MASK
        mixed ^= rotated if mixed > word else total ^ word
        accumulated = (accumulated + (word ^ rotations)) & MASK
    return total ^ carries ^ parity, rotations ^ mixed ^ accumulated


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("--check", action="store_true", help="verify without modifying the ROM")
    args = parser.parse_args()
    try:
        # Validate before writing, and change only the two header words.
        with args.rom.open("rb" if args.check else "r+b") as stream:
            rom = stream.read()
            crc = calculate(rom)
            if args.check:
                if struct.unpack_from(">II", rom, 0x10) != crc:
                    parser.exit(1, "legacy ROM CRC mismatch\n")
            else:
                stream.seek(0x10)
                stream.write(struct.pack(">II", *crc))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"CIC-6102 CRC1={crc[0]:08X} CRC2={crc[1]:08X}")


if __name__ == "__main__":
    main()
