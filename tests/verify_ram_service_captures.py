#!/usr/bin/env python3
"""Replay unchanged Accu64 captures and timing-consistent raw packet mutations.

Pass the RRA1 and RMB1 qualification directories and an output directory.
The regular host tests do not require either hardware capture archive.
"""

import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys

DEFAULT_TOOLS = Path(__file__).resolve().parents[1] / "tools"
WORD = struct.Struct(">I")
BANK = 0x10000


def run(checker, packet, output, rmb):
    command = [sys.executable, "-B", str(checker), str(packet), "--check"]
    if rmb:
        command.extend(("--json", str(output)))
    completed = subprocess.run(command, capture_output=True, text=True, check=False)
    if not rmb:
        output.write_text(completed.stdout)
    return completed, json.loads(output.read_text())


def change_row(blob, header, stride, index, measure=None, shift=0, triplets=(), flip_bank=None):
    """Change elapsed time at both ends of the wire arithmetic consistently."""
    modified = bytearray(blob)
    start = header + stride * index

    def read(word):
        return WORD.unpack_from(modified, start + WORD.size * word)[0]

    def write(word, value):
        WORD.pack_into(modified, start + WORD.size * word, value & 0xffffffff)

    if measure is not None:
        write(measure, read(measure) + shift)
    for first in triplets:
        half = ((read(first + 1) - read(first)) & 0xffffffff) - 1
        opening = 2 * read(first) + half + shift
        for step, clocks in enumerate((0, 3, 6)):
            write(first + step, (opening + clocks) // 2)
    if flip_bank is not None:
        write(flip_bank, read(flip_bank) ^ BANK)
    return modified


def verify(controls, destination, tools):
    # Import the decoder layouts from the same checkout as the CLI.
    sys.path[:0] = [str(tools), str(DEFAULT_TOOLS)]
    import check_ri_missed_bank as rmb
    import check_ros1_ram_admission as rra

    types = {"rra": rra, "rmb": rmb}
    results = {}
    for name, (label, source) in controls.items():
        module = types[label]
        checker = tools / f"{module.__name__}.py"
        completion, packet = run(checker, source / "mailbox.bin", destination / f"{name}.json", label == "rmb")
        if completion.returncode:
            raise ValueError(f"Unchanged {name} failed: {completion.stderr.strip()}")
        service = packet["summary"]["ram_service"] if label == "rmb" else packet["ram_service"]
        print(name, "original", service["counts"], flush=True)
        results[name] = checker, source, packet["rows"], service

    cases = [
        ("rra-wrong-hold", "rra-forward", lambda row: row["arm"] == "uncached-lw" and row["bank"] == 1
         and (row.get("service", {}).get("skipped_slots") or 0) >= 2, -3, None),
        ("rra-hot-load", "rra-reverse", lambda row: row["arm"] == "hot-lw", 1, None),
        ("rmb-suppressed-wait", "rmb-2", lambda row: row["arm"] == "RI_SELECT" and row["confirmed_old"], 3, None),
        ("rmb-vi-retained", "rmb-2-repeat", lambda row: row["arm"] == "VI_CONTROL" and row["excess"] == 3,
         0, 22),
    ]
    for name, original, predicate, shift, flip in cases:
        checker, source, rows, reference = results[original]
        is_rmb = original.startswith("rmb")
        model = "ram_service" if is_rmb else "service"
        row = next(row for row in rows if row.get(model, {}).get("verdict") == "contained" and predicate(row))
        module = rmb if is_rmb else rra
        measure, triplets = (58, (54,)) if is_rmb else (50, (30, 54))
        payload = change_row((source / "raw.bin").read_bytes(), module.HEADER.size, module.ROW.size, row["index"],
                             measure if shift else None, shift, triplets if shift else (), flip)
        capture = destination / f"{name}.bin"
        capture.write_bytes(payload)
        completion, packet = run(checker, capture, destination / f"{name}.json", is_rmb)
        service = packet["summary"]["ram_service"] if is_rmb else packet["ram_service"]
        if (completion.returncode != 1 or service["clock"] != reference["clock"]
                or [m["index"] for m in service["mismatches"]] != [row["index"]]
                or f"service contradiction at row {row['index']}" not in completion.stderr):
            raise ValueError(f"{name} did not isolate one service contradiction: {completion.stderr.strip()}")
        print(name, completion.stderr.strip(), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rra1", type=Path)
    parser.add_argument("rmb1", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--tools-dir", default=DEFAULT_TOOLS, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    # The supplied roots contain their original raw packets and exact
    # mailboxes. Delay shifts below modify only the timed witness.
    controls = {"rra-forward": ("rra", args.rra1 / "forward"),
                "rra-reverse": ("rra", args.rra1 / "reverse")}
    controls.update({f"rmb-{scope}": ("rmb", args.rmb1 / f"final-{scope}")
                     for scope in (0, 1, 2, "2-repeat", 3, 4, 5, 6, 7)})

    verify(controls, args.output, args.tools_dir)


if __name__ == "__main__":
    main()
