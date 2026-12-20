"""Decode ERA1 Count triplets and compare both arms under one STATUS anchor."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">22I")
ROW = struct.Struct(">27I")
TARGETS = ("STATUS", "END", "RAM", "sham")


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2482, 0, "ERA1"):
            raise ValueError("Expected an ERA1 #2482 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated ERA1 header")
    magic, stride, total, complete, flags, origin, anchor, end_anchor, *config = HEADER.unpack_from(raw)
    if magic != 0x45524131 or stride != ROW.size or complete > total or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Unexpected ERA1 packet size")
    fields = ("ri_before", "ri_after", "ram", "primer", "end", "status", "code", "open", "load",
              "close", "vi_control", "vi_h", "vi_v", "elapsed")
    rows = []
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        target, dep, phase, order, bad, clocks, opening, closing, residue, relative, status_lo, status_hi = words[:12]
        if target >= len(TARGETS) or dep > 1 or phase >= 6 or order > 1:
            raise ValueError("Unexpected ERA1 row selector")
        stamps, bank_edge, ri, measurements = words[12:18], words[18:20], words[20:22], words[22:]
        prime_stamp, prime_value, value, used, early = measurements
        close_residue = (2 * (stamps[3] % 3) + closing + 2 * (stamps[3] < origin)) % 3
        rows.append(dict(target=TARGETS[target], dependent=bool(dep), phase=phase, order=order, flags=bad,
                         clocks=clocks, opening_half=opening, closing_half=closing, residue=residue,
                         absolute_open_residue=phase % 3, absolute_close_residue=(2 * (stamps[3] % 3) + closing) % 3,
                         relative=relative, relative_close=(close_residue - anchor) % 3,
                         status=[status_lo, status_hi], stamps=stamps, bank_edge=bank_edge, ri=ri,
                         prime_stamp=prime_stamp, prime_value=prime_value, value=value, used=used, early=early))
    return dict(zip(fields, config)) | dict(total=total, complete=complete, flags=flags, origin=origin,
                                           anchor=anchor, end_anchor=end_anchor, rows=rows, mailbox=mailbox)


def show(path, packet):
    rows = packet["rows"]
    print(f"{path}: {packet['complete']}/{packet['total']} flags={packet['flags']:#x} "
          f"anchor={packet['anchor']} recheck={packet['end_anchor']} origin={packet['origin']:#x} "
          f"elapsed={packet['elapsed']/46875:.2f} ms")
    groups = defaultdict(Counter)
    for r in rows:
        if r["flags"]:
            print(f"  failed {r['target']} order {r['order']} phase {r['phase']}: {r['flags']:#x}")
        else:
            groups[r["target"], r["dependent"], r["relative"]][r["clocks"]] += 1
    for target in TARGETS:
        for dep in (False, True):
            if any((target, dep, phase) in groups for phase in range(3)):
                print(f"  {target:6} {'use ' if dep else 'free'} "
                      f"{[dict(sorted(groups[target, dep, phase].items())) for phase in range(3)]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true", help="include all raw stamps and samples")
    args = parser.parse_args()
    for path in args.packet:
        packet = decode(path.read_bytes())
        if args.json:
            print(json.dumps(dict(path=str(path), **packet)))
        else:
            show(path, packet)


if __name__ == "__main__":
    main()
