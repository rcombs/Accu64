"""Generate overlay sections and a resident catalog from MIPS test objects."""

import argparse
from collections import defaultdict
from fnmatch import fnmatchcase
import json
from pathlib import Path
import re
from struct import iter_unpack, unpack_from
from typing import NamedTuple

if __package__:
    from .test_metadata import DESCRIPTOR_SIZE, metadata_manifest
else:
    from test_metadata import DESCRIPTOR_SIZE, metadata_manifest


SHT_SYMTAB = 2
SHT_RELA = 4
SHT_REL = 9
SHF_WRITE = 1
SHF_ALLOC = 2
R_MIPS_32 = 2
STB_GLOBAL = 1
ACCU_TEST_RESIDENT = 1 << 16  # enum accu_test_flags in src/accu64.h


class Section(NamedTuple):
    name: int
    kind: int
    flags: int
    address: int
    offset: int
    size: int
    link: int
    info: int
    alignment: int
    entry_size: int


class Symbol(NamedTuple):
    name: str
    value: int
    size: int
    info: int
    section: int


def c_string(data, offset):
    return data[offset:data.index(b"\0", offset)].decode("ascii")


class ObjectFile:
    def __init__(self, path):
        self.path = path
        self.data = Path(path).read_bytes()
        if self.data[:7] != b"\x7fELF\x01\x02\x01" or unpack_from(">HH", self.data, 16) != (1, 8):
            raise ValueError(f"{path}: expected a big-endian ELF32 MIPS relocatable object")
        header_offset, = unpack_from(">I", self.data, 32)
        entry_size, count, names = unpack_from(">HHH", self.data, 46)
        if entry_size != 40:
            raise ValueError(f"{path}: unexpected ELF section entry size")
        self.sections = [
            Section(*entry) for entry in iter_unpack(">10I", self.data[header_offset:header_offset + count * 40])
        ]
        strings = self.contents(names)
        self.names = [c_string(strings, section.name) for section in self.sections]
        self.symbols = []
        self.relocations = defaultdict(dict)
        for index, section in enumerate(self.sections):
            if section.kind == SHT_SYMTAB:
                strings = self.contents(section.link)
                self.symbols = [
                    Symbol(c_string(strings, name), value, size, info, shndx)
                    for name, value, size, info, _, shndx in iter_unpack(">IIIBBH", self.contents(index))
                ]
            elif section.kind in (SHT_RELA, SHT_REL) and self.sections[section.info].flags & SHF_ALLOC:
                if section.kind != SHT_REL:  # MIPS32 uses implicit addends.
                    raise ValueError(f"{path}: unexpected explicit-addend relocation")
                for offset, info in iter_unpack(">II", self.contents(index)):
                    if info & 0xff:
                        self.relocations[section.info][offset] = (info >> 8, info & 0xff)

    def contents(self, index):
        section = self.sections[index]
        return self.data[section.offset:section.offset + section.size]


def closure(roots, edges):
    reached = set(roots)
    pending = list(roots)
    while pending:
        for target in edges.get(pending.pop(), ()):
            if target not in reached:
                reached.add(target)
                pending.append(target)
    return reached


def read_groups(path):
    groups = {}
    for line in path.read_text().splitlines():
        fields = line.split("#", 1)[0].split()
        if not fields:
            continue
        group, *tables = fields
        if not tables or group in groups or not re.fullmatch(r"[a-z][a-z0-9_]*", group):
            raise ValueError(f"invalid overlay group: {line}")
        groups[group] = tables
    return groups


def catalog_symbols(rows, groups):
    """Resolve registry targets only after every row has an explicit home."""
    if len(groups) > 255:
        raise ValueError("overlay IDs must fit in the descriptor's nonzero uint8_t range")
    owners = {}
    for group, names in groups.items():
        for name in names:
            table = name.removeprefix("?")
            if table in owners:
                raise ValueError(f"{table}: duplicate overlay assignment ({owners[table]}, {group})")
            owners[table] = group

    symbols = {}
    for row in rows:
        table = row["table"]
        if row["flags"] & ACCU_TEST_RESIDENT:
            if table in owners:
                raise ValueError(f"{table} #{row['id']}: ACCU_TEST_RESIDENT conflicts with "
                                 f"overlay {owners[table]}")
            symbols[table] = table
        else:
            if table not in owners:
                raise ValueError(f"{table} #{row['id']}: no overlay assigned; "
                                 "add the table to linker/test_overlays.def")
            symbols[table] = "accu_catalog_" + table
    return symbols


def section_order(member, rules=()):
    obj, index = member
    name = obj.names[index]
    for rule in rules:
        if not rule["object"] and not rule["section"]: continue
        if rule["object"] and Path(obj.path).name != rule["object"]: continue
        if rule["section"] and not name.startswith(rule["section"]): continue
        return rule["rank"]
    final = re.match(r"^\.(?:text|rodata)\.accu64\.after_scopes\.final\.(\d+)\.", name)
    if final:
        return 4 + 2 * int(final[1])
    if name.startswith((".text.accu64.after_scopes.final.", ".rodata.accu64.after_scopes.final.")):
        return 4
    if name.startswith((".text.accu64.after_scopes.tail.", ".rodata.accu64.after_scopes.tail.")):
        return 3
    if name.startswith((".text.accu64.after_scopes.", ".rodata.accu64.after_scopes.")):
        return 2
    return int(name.startswith((".text.accu64.after_timing.", ".rodata.accu64.after_timing.",
                                ".text.accu64.aligned_tail.")))


def generate(objects, groups):
    manifest = metadata_manifest(objects)
    catalog_symbols(manifest["tests"], groups)
    contracts = []
    for row in manifest["tests"]:
        for contract in row["prefills"]:
            if contract not in contracts: contracts.append(contract)
    for contract in contracts:
        matches = [obj for obj in objects if Path(obj.path).name == contract["object"]]
        if len(matches) != 1:
            raise ValueError("prefill contract must identify one object")
        symbols = {symbol.name: symbol for symbol in matches[0].symbols}
        body, span = symbols.get(contract["body"]), symbols.get(contract["span"])
        alignment = contract["alignment"]
        forbidden = any(fnmatchcase(name, pattern) for name in symbols for pattern in contract["forbidden"])
        if (body is None or span is None or not body.size or forbidden or
                not alignment or alignment & (alignment - 1) or span.section != 0xfff1 or
                span.value % alignment or span.value > contract["capacity"] or
                body.size + alignment - 1 > span.value):
            raise ValueError(f"{contract['object']}: code exceeds its complete I-cache prefill contract")
    exports = {}
    imported_catalogs = set()
    for obj in objects:
        for symbol in obj.symbols:
            if not symbol.section and symbol.name.startswith("accu_catalog_"):
                imported_catalogs.add(symbol.name)
            if symbol.info >> 4 and 0 < symbol.section < len(obj.sections):
                if symbol.name not in exports or symbol.info >> 4 == STB_GLOBAL:
                    exports[symbol.name] = (obj, symbol)

    def target(obj, symbol_index):
        symbol = obj.symbols[symbol_index]
        if 0 < symbol.section < len(obj.sections):
            return obj, symbol
        if not symbol.section:
            return exports.get(symbol.name)
        return None

    sections = [(obj, index) for obj in objects for index, section in enumerate(obj.sections)
                if section.flags & SHF_ALLOC and section.size]
    edges = defaultdict(set)
    for obj, index in sections:
        for symbol_index, _ in obj.relocations.get(index, {}).values():
            resolved = target(obj, symbol_index)
            if resolved:
                other, symbol = resolved
                if other.sections[symbol.section].flags & SHF_ALLOC:
                    edges[obj, index].add((other, symbol.section))

    owners = defaultdict(set)
    tables = {}
    for group, names in groups.items():
        tables[group] = []
        for name in names:
            if name[0] == "?" and name[1:] not in exports:
                continue
            name = name.removeprefix("?")
            if name not in exports:
                raise ValueError(f"missing catalog {name}")
            obj, symbol = exports[name]
            tables[group].append((name, obj, symbol))
        if not tables[group]:
            raise ValueError(f"{group}: no enabled catalogs")
        for section in closure({(obj, symbol.section) for _, obj, symbol in tables[group]}, edges):
            owners[section].add(group)

    # Resident code may call shared helpers and read saved results at any time.
    # Writable sections and everything reachable from a resident section
    # remain resident, including any callbacks stored in initialized data.
    roots = {(obj, index) for obj, index in sections
             if len(owners[obj, index]) != 1 or obj.sections[index].flags & SHF_WRITE
             or not obj.names[index].startswith((".text", ".rodata", ".rdata"))}
    # Selectors and parameter forms are used before an overlay is loaded.
    # Reporters are resolved through the loaded test descriptor instead.
    emit_roots = set()
    for group_tables in tables.values():
        for _, obj, table in group_tables:
            for offset, (symbol_index, _) in obj.relocations[table.section].items():
                if offset % DESCRIPTOR_SIZE in (16, 20, 28):
                    metadata = target(obj, symbol_index)
                    if metadata is None:
                        raise ValueError(f"{obj.path}: unresolved test metadata")
                    metadata_obj, symbol = metadata
                    (emit_roots if offset % DESCRIPTOR_SIZE == 16 else roots).add(
                        (metadata_obj, symbol.section))
    resident = closure(roots, edges)
    moved_reports = closure(emit_roots, edges) - resident
    members = defaultdict(list)
    for obj, index in sections:
        if (obj, index) not in resident:
            members[next(iter(owners[obj, index]))].append((obj, index))

    linker = ['#include "test_overlay.h"', "SECTIONS {"]
    catalog = ['#include "accu64.h"']
    outputs = []
    option_declarations = set()
    meta_declarations = set()
    for group_id, (group, group_tables) in enumerate(tables.items(), 1):
        output = f".accu64_overlay_{group}"
        outputs.append(output)
        linker += [f"    {output} ACCU_OVERLAY_BASE (INFO) : {{",
                   f"        LONG({group_id})", f"        LONG({len(group_tables)})"]
        table_sections = set()
        for name, obj, symbol in group_tables:
            index = symbol.section
            if (obj, index) in resident or symbol.value or symbol.size != obj.sections[index].size:
                raise ValueError(f"{name} must occupy its own section in the {group} overlay")
            data = obj.contents(index)
            if len(data) < 2 * DESCRIPTOR_SIZE or len(data) % DESCRIPTOR_SIZE or any(data[-DESCRIPTOR_SIZE:]):
                raise ValueError(f"{name}: expected 32-byte test descriptors and a zero terminator")
            count = len(data) // DESCRIPTOR_SIZE - 1
            linker += [f"        LONG({name} - ACCU_OVERLAY_BASE)", f"        LONG({count})"]
            table_sections.add((obj, index))
            catalog += ["", f"const struct accu_test accu_catalog_{name}[] = {{"]
            for offset in range(0, count * DESCRIPTOR_SIZE, DESCRIPTOR_SIZE):
                test_id, _, name_addend, _ = unpack_from(">HHII", data, offset)
                observation, on_demand, expansion, overlay = data[offset + 12:offset + 16]
                relocation = obj.relocations[index]
                name_symbol, name_kind = relocation[offset + 4]
                run_symbol, run_kind = relocation[offset + 8]
                if not test_id or overlay or name_kind != R_MIPS_32 or run_kind != R_MIPS_32:
                    raise ValueError(f"{name}: invalid descriptor at byte {offset}")
                label_obj, label = target(obj, name_symbol)
                test_name = c_string(label_obj.contents(label.section), label.value + name_addend)
                run_obj, run = target(obj, run_symbol)
                if (run_obj, run.section) in resident:
                    raise ValueError(f"{name}: test {test_id} entry {run_obj.names[run.section]} is resident")
                if owners[run_obj, run.section] != {group}:
                    raise ValueError(f"{name}: test {test_id} entry belongs to another overlay")
                emit_flag = ""
                if offset + 16 in relocation:
                    emit_symbol, emit_kind = relocation[offset + 16]
                    if emit_kind != R_MIPS_32:
                        raise ValueError(f"{name}: test {test_id} emitter must be a function pointer")
                    emit_flag = " | ACCU_TEST_OVERLAY_EMIT"
                options_name = "NULL"
                if offset + 20 in relocation:
                    options_symbol, options_kind = relocation[offset + 20]
                    _, options = target(obj, options_symbol)
                    if (options_kind != R_MIPS_32 or not options.info >> 4 or options.info & 15 != 1
                            or unpack_from(">I", data, offset + 20)[0]):
                        raise ValueError(f"{name}: test {test_id} options must name a global schema object")
                    options_name = "&" + options.name
                    if options.name not in option_declarations:
                        catalog.insert(1, f"extern const struct accu_run_schema {options.name};")
                        option_declarations.add(options.name)
                meta_name = "NULL"
                if offset + 28 in relocation:
                    meta_symbol, meta_kind = relocation[offset + 28]
                    _, meta = target(obj, meta_symbol)
                    if (meta_kind != R_MIPS_32 or not meta.info >> 4 or meta.info & 15 != 1
                            or unpack_from(">I", data, offset + 28)[0]):
                        raise ValueError(f"{name}: test {test_id} metadata must name a global object")
                    meta_name = "&" + meta.name
                    if meta.name not in meta_declarations:
                        catalog.insert(1, f"extern const struct accu_test_meta {meta.name};")
                        meta_declarations.add(meta.name)
                flags, = unpack_from(">I", data, offset + 24)
                catalog.append(f"    {{{test_id}, {json.dumps(test_name)}, NULL, "
                               f"{observation}, {on_demand}, {expansion}, {group_id}, NULL, "
                               f"{options_name}, {flags}u{emit_flag}, {meta_name}}},")
            # The numeric registry addresses each row directly. Preserve the
            # terminator in mirrors that ROM code also imports for iteration.
            if f"accu_catalog_{name}" in imported_catalogs:
                catalog.append("    {0},")
            catalog.append("};")
        for obj, index in members[group]:
            if (obj, index) in table_sections:
                linker.append(f"        KEEP({obj.path}({obj.names[index]}))")
        # Layout policies come from the group's own test descriptors.
        names = {name for name, _, _ in group_tables}
        rules = []
        for row in manifest["tests"]:
            if row["table"] in names:
                for rule in row["placements"]:
                    if rule not in rules: rules.append(rule)
        # Append relocated reporters after the existing overlay sections so
        # adding a diagnostic cannot shift the timed bodies in this group.
        ordered = sorted(members[group],
                         key=lambda member: (member in moved_reports, section_order(member, rules)))
        placed = set()
        for obj, index in ordered:
            if (obj, index) in table_sections: continue
            rank = section_order((obj,index), rules)
            for number, rule in enumerate(rules):
                if ((obj, index) in moved_reports or rule["object"] or rule["section"]
                        or rule["rank"] != rank or number in placed):
                    continue
                for key in ("end_symbol", "start_symbol"):
                    if rule[key] and not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", rule[key]):
                        raise ValueError("invalid placement symbol")
                if rule["end_symbol"]: linker.append(f"        {rule['end_symbol']} = .;")
                alignment = rule["alignment"]
                if alignment:
                    if alignment & (alignment-1): raise ValueError("placement alignment must be a power of two")
                    linker.append(f"        . = ALIGN({alignment});")
                if rule["start_symbol"]: linker.append(f"        {rule['start_symbol']} = .;")
                placed.add(number)
            # VR4300 instructions are words, even when an assembly input
            # section omitted its own alignment directive.
            if obj.sections[index].flags & 4: linker.append("        . = ALIGN(4);")
            linker.append(f"        {obj.path}({obj.names[index]})")
        linker += ["        . = ALIGN(16);", "    } :NONE",
                   f'    ASSERT(SIZEOF({output}) <= ACCU_OVERLAY_BYTES, "{group} overlay exceeds its RAM window")']
    linker += ["}", "INSERT BEFORE .text;",
               f"NOCROSSREFS({' '.join(outputs)})"]
    for output in outputs:
        linker.append(f"NOCROSSREFS_TO({output} .text .rodata .data .sdata .lit4 .lit8 .ctors .intvectors)")
    return "\n".join(linker) + "\n", "\n".join(catalog) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("groups", type=Path)
    parser.add_argument("linker", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("objects", nargs="+")
    args = parser.parse_args()
    try:
        linker, catalog = generate([ObjectFile(path) for path in args.objects], read_groups(args.groups))
        args.linker.write_text(linker)
        args.catalog.write_text(catalog)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
