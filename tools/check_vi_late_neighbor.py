#!/usr/bin/env python3
"""Decode the stopped RGBA32 VI banks from #2717 parameter 2."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_vi_replicate import REGISTERS
from scope_mailbox import decode as decode_mailbox

PREFIX = Struct(">6I4I2Q8I")
ROW = Struct(">166I")
ROW_START = 1232
VISITS = 14
EDGES = (16, 84, 158, 160, 344, 500)
SPANS = (651, 639, 640, 641, 642, 643, 651)


def source_offset(word):
    index = ((word >> 9) & 0x7f00) | ((word >> 8) & 0xff)
    if index < 5120 and word == (0x400100ff | ((index & 0x7f00) << 9) | ((index & 0xff) << 8)):
        return 4 * (index - 1024)
    return None


def groups(slots):
    return [
        dict(group=i // 4, halves=[dict(word=w, source=source_offset(w)) for w in slots[i:i + 2]],
             auxiliary=slots[i + 2], commit_lane=slots[i + 3])
        for i in range(0, len(slots), 4)
    ]


def preceding(groups, blank):
    if blank:
        return "blank"
    center = [part["source"] for group in groups[:4] for part in group["halves"]]
    if center == list(range(1632, 1664, 4)):
        return "unqualified"
    if center[2:] != list(range(1704, 1728, 4)):
        return "inconsistent center"
    present, ordered = [], []
    for first in (4, 20):
        words = [part["source"] for group in groups[first:first + 4] for part in group["halves"]]
        present.append(sum(word in range(416, 448, 4) for word in words))
        ordered.append(words == list(range(416, 448, 4)))
    if present == [8, 0]:
        return "lower" if ordered[0] else "lower, reordered"
    if present == [0, 8]:
        return "upper" if ordered[1] else "upper, reordered"
    return "missing" if present == [0, 0] else "partial or split"


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (2717, 2, 0, "VLN1"):
            raise ValueError("Expected the #2717 parameter-2 VLN1 mailbox")
    if len(raw) != ROW_START + ROW.size * VISITS:
        raise ValueError("Unexpected VLN1 packet length")
    p = PREFIX.unpack_from(raw)
    if p[:2] != (0x564c4e31, 1) or p[2] > VISITS or p[3] != VISITS or p[18] != 2717:
        raise ValueError("Unexpected VLN1 header")
    regs = Struct(">30I").unpack_from(raw, PREFIX.size)
    slots = Struct(">256I").unpack_from(raw, PREFIX.size + 120)
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[ROW_START:])):
        if i >= p[2] and not w[2]:
            break
        order, arm = divmod(i, len(SPANS))
        if order:
            arm = len(SPANS) - 1 - arm
        if w[:4] != (arm, order, SPANS[arm], int(arm == 0)):
            raise ValueError(f"Unexpected sweep order at visit {i}")
        line = groups(w[38:])
        rows.append(dict(arm=arm, order=order, span=w[2], blank=bool(w[3]), completed=i < p[2],
                         edges=dict(zip(EDGES, zip(w[4:16:2], w[5:16:2]))),
                         ri=w[16:18], stop=w[19], quiet_end=w[20],
                         registers=dict(zip(REGISTERS[:-1], w[24:38])),
                         preceding=preceding(line, w[3]) if i < p[2] else None,
                         displaced_center_head=(not w[3] and all(
                             part["source"] in range(416, 448, 4) for part in line[0]["halves"])),
                         groups=line))
    return dict(mailbox=mailbox, count=p[2], expected=p[3], owned=p[4], complete=p[5],
                checks=p[6], failures=p[7], first_failure=p[8:12] if p[7] else None,
                saved=dict(zip(REGISTERS, regs[:15])), restored=dict(zip(REGISTERS, regs[15:])),
                original=groups(slots[:128]), restored_line=groups(slots[128:]), rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing ROM verdict")
    args = parser.parse_args()
    try:
        result = decode(args.capture.read_bytes())
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))
    mailbox = result["mailbox"]
    passed = (result["complete"] == 1 and not result["owned"] and not result["failures"] and
              result["checks"] and result["count"] == result["expected"] and
              (mailbox is None or mailbox["result"] == [1, 0, 0, 0]))
    return int(args.check and not passed)


if __name__ == "__main__":
    raise SystemExit(main())
