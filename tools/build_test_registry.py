"""Generate the numeric test registry from the compiled subsystem tables."""

import argparse
import json

if __package__:
    from .test_metadata import metadata_manifest
else:
    from test_metadata import metadata_manifest
from pathlib import Path
import re
import struct

if __package__:
    from .link_overlays import DESCRIPTOR_SIZE, ObjectFile, catalog_symbols, read_groups
else:
    from link_overlays import DESCRIPTOR_SIZE, ObjectFile, catalog_symbols, read_groups

TABLE_PREFIX = b".rodata.accu64.tests."
ELF_SECTION = struct.Struct(">10I")
ACCU_DETAIL_SIGNED_MILLI = 3  # enum accu_detail_format in src/test_policy.h
ACCU_TEST_SUITE_TERMINAL = 1 << 17  # enum accu_test_flags in src/accu64.h
TERMINAL_ID_START = 0xff00
RETIRED_LATE_CLOCK_ID = 3999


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
            if test_id == RETIRED_LATE_CLOCK_ID:
                raise ValueError(f"{name}: test ID {test_id} is retired (former late CPU/VI observation)")
            flags, = struct.unpack_from(">I", data, offset + 24)
            terminal = flags & ACCU_TEST_SUITE_TERMINAL
            if test_id >= TERMINAL_ID_START and not terminal:
                raise ValueError(f"{name}: test ID {test_id} requires ACCU_TEST_SUITE_TERMINAL")
            if terminal and test_id < TERMINAL_ID_START:
                raise ValueError(f"{name}: test ID {test_id} is below the suite-terminal range")
            if test_id in entries:
                raise ValueError(f"duplicate test ID {test_id} in {entries[test_id][0]} and {name}")
            entries[test_id] = name, offset
    if not entries:
        raise ValueError("no tests found in the compiled tables")
    return sorted(entries.items())


def batch_config(value, entries):
    known = {test_id for test_id, _ in entries}
    selected = {}
    for token in value.split():
        if not re.fullmatch(r"[0-9]+", token):
            raise ValueError(f"Invalid ACCU64_SKIP_TESTS ID {token!r}")
        test_id = int(token)
        if test_id not in known:
            raise ValueError(f"Unknown ACCU64_SKIP_TESTS ID {test_id}")
        selected[test_id] = None
    return list(selected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--overlay-groups", type=Path, required=True,
                        help="use generated resident catalogs for the listed overlays")
    parser.add_argument("--header", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--batch-config", type=Path, help="base path for the ROM data and count header")
    parser.add_argument("--skip-tests", default="")
    parser.add_argument("--host-policy", type=Path,
                        help="export descriptor properties for portable host report checks")
    parser.add_argument("output", type=Path)
    parser.add_argument("objects", type=Path, nargs="+")
    args = parser.parse_args()
    try:
        entries = registry_entries(table for path in args.objects for table in test_tables(path))
        metadata = metadata_manifest([ObjectFile(path) for path in args.objects])
        symbols = catalog_symbols(metadata["tests"], read_groups(args.overlay_groups))
        if args.batch_config:
            ids = batch_config(args.skip_tests, entries)
            header = args.batch_config.with_suffix(".inc")
            definition = f"#define ACCU_BUILD_SKIP_COUNT {len(ids)}\n"
            if not header.exists() or header.read_text() != definition:
                header.write_text(definition)
            blob = args.batch_config.with_suffix(".bin")
            # The guest reads complete 32-bit cartridge words.
            packed = struct.pack(f">{len(ids)}H", *ids) + bytes(2 * (len(ids) % 2))
            if not blob.exists() or blob.read_bytes() != packed:
                blob.write_bytes(packed)
        lines = [
            '    .section .rodata.accu_test_registry,"a",@progbits',
            "    .balign 4",
            "    .globl accu_test_registry",
            "    .type accu_test_registry,@object",
            "accu_test_registry:",
            "    .globl accu_test_registry_count",
            f"    .set accu_test_registry_count, {len(entries)}",
        ]
        lines.extend(f"    .word {symbols[symbol]} + {offset} # {test_id}"
                     for test_id, (symbol, offset) in entries)
        lines.extend(("    .word 0", "    .size accu_test_registry, . - accu_test_registry", "",
                      "    .globl accu_test_services", "accu_test_services:"))
        lines.extend(f"    .word {name}" for name in metadata["services"])
        lines.extend(("    .word 0", ""))
        source = "\n".join(lines)
        if not args.output.exists() or args.output.read_text() != source:
            args.output.write_text(source)
        if args.header:
            header = (f"#define ACCU_TEST_REGISTRY_COUNT {len(entries)}\n"
                      f"#define ACCU_TEST_STACK_BYTES {metadata['stack_bytes']}\n")
            if not args.header.exists() or args.header.read_text() != header: args.header.write_text(header)
        if args.manifest:
            args.manifest.write_text(json.dumps(metadata, indent=2) + "\n")
        if args.host_policy:
            policy = {"generated_from": "ACCU_TEST_TABLE descriptors; do not edit",
                      "tests": []}
            for row in metadata["tests"]:
                host_row = {key: row[key] for key in
                            ("id", "name", "flags", "on_demand", "expansion", "observation")}
                if row.get("detail", {}).get("format") == ACCU_DETAIL_SIGNED_MILLI:
                    host_row["signed_observation"] = True
                policy["tests"].append(host_row)
            output = ('{\n  "generated_from": ' + json.dumps(policy["generated_from"]) + ',\n  "tests": [\n'
                      + ",\n".join("    " + json.dumps(row) for row in policy["tests"]) + "\n  ]\n}\n")
            args.host_policy.parent.mkdir(parents=True, exist_ok=True)
            if not args.host_policy.exists() or args.host_policy.read_text() != output:
                args.host_policy.write_text(output)
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
