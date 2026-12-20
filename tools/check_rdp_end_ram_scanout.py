#!/usr/bin/env python3
"""Compare ERA1 returns under four VI states using one STATUS anchor."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_rdp_end_ram import decode_row
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_rdp_end_ram import decode_row
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">81I")
ROW = Struct(">37I")
CONFIG = ("ri_before", "ri_after", "ram", "primer", "end", "status", "code", "open", "load",
          "close", "elapsed", "gate", "last")
VI_STATE = ("control", "origin", "width", "h", "v", "first")
BEAM = ("lo", "value", "hi")
MODES = ("VI off", "H closed", "V blank", "visible")
RAM_REFERENCE = (38, 37, 38)
END_REFERENCE = (28, 27, 27)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if ((mailbox["id"], mailbox["parameter"]) not in ((2482, 1), (2486, 0)) or
                (mailbox["status"], mailbox["raw_magic"]) != (0, "ERV1")):
            raise ValueError("Expected the ERV1 full or compact scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated ERV1 header")
    magic, stride, total, complete, flags, origin, anchor, end_anchor, *config = HEADER.unpack_from(raw)
    if magic != 0x45525631 or stride != ROW.size or complete > total or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Unexpected ERV1 packet size")
    states = [dict(zip(VI_STATE, config[i:i + len(VI_STATE)], strict=True))
              for i in range(len(CONFIG), len(config), len(VI_STATE))]
    rows = []
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        row = decode_row(words[10:], origin, anchor)
        mode = words[0]
        if mode >= len(MODES):
            raise ValueError("Unexpected ERV1 VI mode")
        row["mode"] = MODES[mode]
        row["relative_opening"] = None if anchor == 3 else (
            row["phase"] + 2 * (row["stamps"][2] < origin) - anchor) % 6
        for i, boundary in enumerate(("previous", "opening", "closing")):
            start = 1 + i * len(BEAM)
            row[boundary] = dict(zip(BEAM, words[start:start + len(BEAM)], strict=True))
        rows.append(row)
    return dict(zip(CONFIG, config[:len(CONFIG)], strict=True)) | dict(
        total=total, complete=complete, flags=flags, origin=origin,
        anchor=anchor, end_anchor=end_anchor, vi_states=[state for state in states if state["width"]],
        rows=rows, mailbox=mailbox)


def summarize(packet, stall_excess):
    groups = defaultdict(lambda: (Counter(), Counter()))
    for row in packet["rows"]:
        if row["flags"] or row["target"] == "STATUS" or row["relative_opening"] is None:
            continue
        phase = row["relative"]
        reference = 6
        if row["target"] in ("END", "RAM"):
            reference = (RAM_REFERENCE if row["target"] == "RAM" else END_REFERENCE)[phase] + row["dependent"]
        low, stalls = groups[row["mode"], row["target"], row["dependent"], phase]
        (stalls if row["clocks"] > reference + stall_excess else low)[row["clocks"]] += 1
    for (mode, target, dependent, phase), (low, stalls) in groups.items():
        yield mode, target, dependent, phase, dict(sorted(low.items())), dict(sorted(stalls.items()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true", help="include all beam, RI and returned-word samples")
    parser.add_argument("--stall-excess", type=int, default=4, metavar="CPU_CLOCKS",
                        help="put observations above this excess over the idle phase law in a separate bin")
    args = parser.parse_args()
    for path in args.packets:
        packet = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(packet=str(path), **packet)))
            continue
        print(f"{path}: {packet['complete']}/{packet['total']} flags={packet['flags']:#x} "
              f"anchor={packet['anchor']}/{packet['end_anchor']} elapsed={packet['elapsed']/46875:.2f} ms")
        for r in packet["rows"]:
            if r["flags"]:
                print(f"  failed {r['mode']} {r['target']} order={r['order']} "
                      f"phase={r['phase']} flags={r['flags']:#x} beam={r['closing']['value']}")
        for mode, target, dependent, phase, low, stalls in summarize(packet, args.stall_excess):
            arm = "dependent" if dependent else "independent"
            print(f"  {mode:8} {target:4} {arm:11} phase {phase}: low {low}  stalls {stalls}")


if __name__ == "__main__":
    main()
