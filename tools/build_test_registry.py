"""Generate the numeric test registry from the compiled subsystem tables."""

import argparse
from pathlib import Path
import re
import struct

if __package__:
    from .link_overlays import read_groups
else:
    from link_overlays import read_groups

TABLE_PREFIX = b".rodata.accu64.tests."
DESCRIPTOR_SIZE = 16
ELF_SECTION = struct.Struct(">10I")


def test_tables(path):
    data = path.read_bytes()
    if data[:7] != b"\x7fELF\x01\x02\x01" or struct.unpack_from(">HH", data, 16) != (1, 8):
        raise ValueError(f"{path}: expected a big-endian MIPS ELF32 object")
    section_offset, = struct.unpack_from(">I", data, 32)
    section_size, count, name_index = struct.unpack_from(">HHH", data, 46)
    if section_size != ELF_SECTION.size or not 0 < name_index < count:
        raise ValueError(f"{path}: invalid section directory")
    sections = [ELF_SECTION.unpack_from(data, section_offset + idx * section_size)
                for idx in range(count)]
    names_offset, names_size = sections[name_index][4:6]
    names = data[names_offset:names_offset + names_size]
    for name_offset, kind, _, _, offset, size, *_ in sections:
        name = names[name_offset:].split(b"\0", 1)[0]
        if not name.startswith(TABLE_PREFIX):
            continue
        symbol = name[len(TABLE_PREFIX):].decode("ascii")
        if kind != 1 or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", symbol):
            raise ValueError(f"{path}: invalid test table {symbol}")
        contents = data[offset:offset + size]
        if len(contents) != size:
            raise ValueError(f"{path}: truncated test table {symbol}")
        yield symbol, contents


def registry_entries(tables):
    entries = {}
    for name, data in tables:
        if (len(data) < DESCRIPTOR_SIZE or len(data) % DESCRIPTOR_SIZE
                or any(data[-DESCRIPTOR_SIZE:])):
            raise ValueError(f"{name}: test table must end in a zero descriptor")
        for offset in range(0, len(data) - DESCRIPTOR_SIZE, DESCRIPTOR_SIZE):
            test_id, = struct.unpack_from(">H", data, offset)
            if not test_id:
                raise ValueError(f"{name}: zero test ID before end of table")
            if test_id in entries:
                raise ValueError(f"duplicate test ID {test_id} in {entries[test_id][0]} and {name}")
            entries[test_id] = name, offset
    if not entries:
        raise ValueError("no tests found in the compiled tables")
    return sorted(entries.items())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--overlay-groups", type=Path,
                        help="use generated resident catalogs for the listed overlays")
    parser.add_argument("output", type=Path)
    parser.add_argument("objects", type=Path, nargs="+")
    args = parser.parse_args()
    try:
        entries = registry_entries(table for path in args.objects for table in test_tables(path))
        overlays = {name.removeprefix("?") for tables in read_groups(args.overlay_groups).values()
                    for name in tables} if args.overlay_groups else set()
        lines = [
            '    .section .rodata.accu_test_registry,"a",@progbits',
            "    .balign 4",
            "    .globl accu_test_registry",
            "    .type accu_test_registry,@object",
            "accu_test_registry:",
            "    .globl accu_test_registry_count",
            f"    .set accu_test_registry_count, {len(entries)}",
        ]
        lines.extend(f"    .word {'accu_catalog_' if symbol in overlays else ''}{symbol} + {offset} # {test_id}"
                     for test_id, (symbol, offset) in entries)
        lines.extend(("    .word 0", "    .size accu_test_registry, . - accu_test_registry", ""))
        source = "\n".join(lines)
        if not args.output.exists() or args.output.read_text() != source:
            args.output.write_text(source)
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
