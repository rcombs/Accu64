#!/usr/bin/env python3
"""Select a cold Accu64 RUN in a ROM or extract its raw RDRAM mailbox."""

import argparse
import json
from pathlib import Path
import struct
import zlib

CONFIG = struct.Struct(">4sIII")
CONFIG_MAGIC = b"ASCF"
CONFIG_VERSION = 1
CONFIG_OFFSET = 0x400ff0
OVERLAY_OFFSET = 0x101000
HEADER = struct.Struct(">4s15I")
MAILBOX_MAGIC = b"ASMB"
MAILBOX_VERSION = 1
PAYLOAD_ADDRESS = 0x260000
PAYLOAD_MAX = 0x40000
MAILBOX_ADDRESS = PAYLOAD_ADDRESS - HEADER.size
MAILBOX_MAX = HEADER.size + PAYLOAD_MAX
ERRORS = {1: "unknown RUN ID", 2: "invalid numeric RUN parameter", 3: "no raw capture",
          4: "raw capture exceeds mailbox capacity", 5: "unsupported selection record version"}


def reserve(rom):
    if rom[:4] != b"\x80\x37\x12\x40" or len(rom) != CONFIG_OFFSET + CONFIG.size:
        raise ValueError("unexpected Accu64 ROM size or byte order")
    magic, used = struct.unpack_from(">4sI", rom, OVERLAY_OFFSET)
    if magic != b"A64O" or OVERLAY_OFFSET + used > CONFIG_OFFSET or any(rom[CONFIG_OFFSET:]):
        raise ValueError("the overlay or other ROM data occupies the cold-scope selection record")
    return rom[:CONFIG_OFFSET] + CONFIG.pack(CONFIG_MAGIC, CONFIG_VERSION, 0, 0)


def selection(rom):
    if rom[:4] != b"\x80\x37\x12\x40" or len(rom) < CONFIG_OFFSET + CONFIG.size:
        raise ValueError("expected a big-endian Accu64 ROM with a cold-scope selection record")
    magic, version, test_id, parameter = CONFIG.unpack_from(rom, CONFIG_OFFSET)
    if (magic, version) != (CONFIG_MAGIC, CONFIG_VERSION):
        raise ValueError("ROM has no supported cold-scope selection record")
    return test_id, parameter


def configure(rom, test_id, parameter):
    selection(rom)
    if not 0 <= test_id <= 0xffff or not 0 <= parameter <= 0xffffffff or (not test_id and parameter):
        raise ValueError("RUN ID or parameter is out of range")
    return (rom[:CONFIG_OFFSET] + CONFIG.pack(CONFIG_MAGIC, CONFIG_VERSION, test_id, parameter)
            + rom[CONFIG_OFFSET + CONFIG.size:])


def decode(packet):
    if not HEADER.size <= len(packet) <= MAILBOX_MAX:
        raise ValueError("invalid mailbox size")
    (magic, version, status, test_id, parameter, size, crc32, raw_magic,
     kind, value, lower, upper, address, *reserved) = HEADER.unpack_from(packet)
    if (magic, version, address) != (MAILBOX_MAGIC, MAILBOX_VERSION, PAYLOAD_ADDRESS) or any(reserved):
        raise ValueError("invalid or unpublished mailbox header")
    if not 0 <= size <= PAYLOAD_MAX or size > len(packet) - HEADER.size or bool(size) != (status == 0):
        raise ValueError("invalid raw payload size")
    raw = packet[HEADER.size:HEADER.size + size]
    if (zlib.crc32(raw) != crc32 or int.from_bytes(raw[:4], "big") != raw_magic or
            (status == 0 and (size < 4 or not test_id or test_id > 0xffff))):
        raise ValueError("raw payload CRC, magic or ID mismatch")
    return dict(status=status, id=test_id, parameter=parameter, size=size, crc32=f"{crc32:08x}",
                raw_magic=raw[:4].decode("ascii", errors="replace"), result=[kind, value, lower, upper]), raw


def publication_scope_matches(mailbox, selector, magic=None):
    """Accept a #1510 selector or the same experiment's dedicated row."""
    location = mailbox["id"], mailbox["parameter"]
    return (mailbox["status"] == 0 and location in ((1510, selector), (2500 + selector, 0))
            and (magic is None or mailbox["raw_magic"] == magic))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    stamp = modes.add_parser("reserve", help="reserve the record during the normal ROM build")
    stamp.add_argument("rom", type=Path)
    install = modes.add_parser("select", help="write a configured copy of an Accu64 ROM")
    install.add_argument("rom", type=Path)
    install.add_argument("output", type=Path)
    install.add_argument("id", type=int, help="decimal RUN ID, or zero to disable autostart")
    install.add_argument("parameter", nargs="?", default=0, type=lambda s: int(s, 16),
                         help="optional hexadecimal RUN parameter")
    extract = modes.add_parser("extract", help="validate a mailbox dump and write the raw packet")
    extract.add_argument("mailbox", type=Path)
    extract.add_argument("output", type=Path)
    extract.add_argument("--rom", type=Path, help="check the ID and parameter against the selected ROM")
    args = parser.parse_args()
    try:
        if args.mode == "reserve":
            args.rom.write_bytes(reserve(args.rom.read_bytes()))
        elif args.mode == "select":
            data = configure(args.rom.read_bytes(), args.id, args.parameter)
            if args.rom.resolve() == args.output.resolve():
                raise ValueError("select requires a separate output ROM")
            args.output.write_bytes(data)
        else:
            info, raw = decode(args.mailbox.read_bytes())
            if args.rom and selection(args.rom.read_bytes()) != (info["id"], info["parameter"]):
                raise ValueError("mailbox selection differs from the configured ROM")
            if info["status"]:
                raise ValueError(ERRORS.get(info["status"], f"mailbox error {info['status']}"))
            args.output.write_bytes(raw)
            print(json.dumps(info, sort_keys=True))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
