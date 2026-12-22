#!/usr/bin/env python3
"""Import numeric hardware results from pinned Thar0 memory-state fixtures.

Instruction chunks remain opaque and are never decoded or matched. Only the
documented header and initial/final numeric memory are read. Generated data
is CC BY-SA 4.0; original importer/glue uses Accu64's MIT license.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / "tools/data/hardware_integer_sources.json"
TARGET = ROOT / "src/cpu/hardware_integer_vectors.inc"
PROVENANCE = ROOT / "tools/data/hardware_integer_provenance.json"
MASK = (1 << 64) - 1
ALU, LUI, VARIABLE, MD, FIXED, MERGE_W, MERGE_D = range(7)
# (name, numeric data layout, independently encoded operation, group)
FAMILIES = [
    ("addu", ALU, 0x21, 0), ("lui", LUI, 0x0f, 0),
    ("sllv", VARIABLE, 4, 0), ("srlv", VARIABLE, 6, 0),
    ("srav", VARIABLE, 7, 0), ("dsllv", VARIABLE, 0x14, 0),
    ("dsrlv", VARIABLE, 0x16, 0), ("dsrav", VARIABLE, 0x17, 0),
    ("mult", MD, 0x18, 1), ("multu", MD, 0x19, 1),
    ("div", MD, 0x1a, 1), ("divu", MD, 0x1b, 1),
    ("dmult", MD, 0x1c, 1), ("dmultu", MD, 0x1d, 1),
    ("ddiv", MD, 0x1e, 1), ("ddivu", MD, 0x1f, 1),
    ("sll", FIXED, 0, 2), ("srl", FIXED, 2, 2), ("sra", FIXED, 3, 2),
    ("dsll", FIXED, 0x38, 3), ("dsrl", FIXED, 0x3a, 3), ("dsra", FIXED, 0x3b, 3),
    ("dsll32", FIXED, 0x3c, 4), ("dsrl32", FIXED, 0x3e, 4), ("dsra32", FIXED, 0x3f, 4),
    ("lwl", MERGE_W, 0x22, 5), ("lwr", MERGE_W, 0x26, 5),
    ("ldl", MERGE_D, 0x1a, 5), ("ldr", MERGE_D, 0x1b, 5),
]


def states(data):
    if len(data) < 32:
        raise ValueError("Truncated memory-fixture header")
    h = struct.unpack_from(">8I", data)
    initial, final, size = h[2:5]
    if not size or size % 8 or min(initial, final) < 32 or max(initial, final) + size > len(data):
        raise ValueError("Memory sections exceed fixture bounds")
    return data[initial:initial+size], data[final:final+size]


def stride(mode):
    return (3 if mode in (ALU, LUI, VARIABLE) else 4 if mode == MD else
            33 if mode == FIXED else 14 if mode == MERGE_W else 26) * 8


def indices(total, count):
    if total < count:
        raise ValueError("Too few source records")
    chosen = set(range(4)) | set(range(total-4, total))
    for i in range(count // 2):
        chosen.add(i * (total-1) // (count // 2 - 1))
    state = 0x6a09e667f3bcc909
    while len(chosen) < count:
        state ^= (state << 13) & MASK
        state ^= state >> 7
        state ^= (state << 17) & MASK
        chosen.add(state % total)
    return sorted(chosen)


def record(initial, final, mode, index):
    size = stride(mode)
    before = struct.unpack_from(">" + str(size//8) + "Q", initial, index*size)
    after = struct.unpack_from(">" + str(size//8) + "Q", final, index*size)
    inputs = 1 if mode == FIXED else 2
    if before[:inputs] != after[:inputs] or any(before[inputs:]):
        raise ValueError("Unexpected numeric input/result layout")
    # The source MD memory stores LO before HI. Normalize the output names
    # explicitly, without computing either value from the input operands.
    if mode == MD:
        return before[0], before[1], [(0, after[3], after[2])]
    if mode == FIXED:
        return before[0], 0, [(i, after[1+i], 0) for i in range(32)]
    if mode in (MERGE_W, MERGE_D):
        width = 4 if mode == MERGE_W else 8
        if any(after[2+width:]):
            raise ValueError("Reserved memory fields unexpectedly changed")
        return before[0], before[1], [(i, after[2+i], 0) for i in range(width)]
    return before[0], before[1], [(0, after[2], 0)]


def render(directory):
    source = json.loads(SOURCES.read_text())
    manifest = {f["name"]: f for f in source["files"]}
    groups = [[] for _ in range(6)]
    families = []
    for family, (name, mode, operation, group) in enumerate(FAMILIES):
        filename = name + "_data.bin"
        data = (directory / filename).read_bytes()
        info = manifest[filename]
        blob = hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()
        if len(data) != info["bytes"] or blob != info["git_blob"] or hashlib.sha256(data).hexdigest() != info["sha256"]:
            raise ValueError("Pinned source differs: " + filename)
        initial, final = states(data)
        if len(initial) % stride(mode):
            raise ValueError("Partial numeric source record: " + filename)
        count = len(initial) // stride(mode)
        selected = indices(count, 64 if mode == MD else 16 if mode in (MERGE_W, MERGE_D) else 32)
        families.append(dict(name=name, mode=mode, operation=operation, group=group,
                             file=filename, source_records=count, selected_records=selected,
                             git_blob=blob, sha256=info["sha256"]))
        for position, index in enumerate(selected):
            a, b, results = record(initial, final, mode, index)
            if mode == FIXED:
                fields = (0, 1, 31, 2 + position % 29)
                results = [results[i] for i in fields]
            for operand, out, extra in results:
                if mode == FIXED and name.endswith("32"):
                    operand += 32
                groups[group].append((a,b,out,extra,family,operand,index,0))
    lines = ["/* SPDX-License-Identifier: CC-BY-SA-4.0",
             " * Hardware reference data: Thar0, N64-CPU-Tests, fca9f406.",
             " * https://github.com/Thar0/N64-CPU-Tests/tree/fca9f40600f3bad680235b55d5a6ada486094418",
             " * License: LICENSES/Thar0-N64-CPU-Tests.txt (CC BY-SA 4.0).",
             " * Sampled and normalized initial/final numeric memory; results unchanged.",
             " * Source/attribution: docs/hardware-integer-corpus.md.",
             " * Generated by tools/import_hardware_integer_corpus.py. */",
             "static const struct hardware_family hardware_families[] = {"]
    for name, mode, operation, _ in FAMILIES:
        lines.append(f'    {{"{name}", {mode}, 0x{operation:x}}},')
    lines.append("};")
    for i, group in enumerate(groups):
        lines.append(f"static const struct hardware_vector hardware_group_{i}[] = {{")
        for a,b,out,extra,family,operand,index,reserved in group:
            values = ", ".join(f"UINT64_C(0x{x:016x})" for x in (a,b,out,extra))
            lines.append(f"    {{{values}, {family}, {operand}, {index}, {reserved}}},")
        lines.append("};")
    lines.append("static const struct hardware_group hardware_groups[] = {")
    for i in range(6):
        lines.append(f"    {{hardware_group_{i}, sizeof hardware_group_{i}/sizeof *hardware_group_{i}}},")
    lines += ["};", ""]
    provenance = dict(repository=source["repository"], commit=source["commit"],
                      license="CC-BY-SA-4.0", modifications="Sampled numeric memory records; MD LO/HI order normalized; no expected value recalculated.",
                      families=families, vectors_per_group=[len(g) for g in groups])
    return "\n".join(lines), json.dumps(provenance, indent=2) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    vectors, provenance = render(args.source_dir)
    if args.check:
        if TARGET.read_text() != vectors or PROVENANCE.read_text() != provenance:
            parser.exit(1, "Hardware integer fixtures differ from pinned numeric data\n")
    else:
        TARGET.write_text(vectors)
        PROVENANCE.write_text(provenance)


if __name__ == "__main__":
    main()
