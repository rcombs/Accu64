#!/usr/bin/env python3
"""Decode SWD1 RSP write cursor, backing qword and BUSY poll visits."""

import argparse
from hashlib import sha256
from itertools import groupby
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">25I")
ROW = Struct(">57I")
HEADER_FIELDS = (
    "magic", "version", "count", "complete", "flags", "stride", "per_visit",
    "base", "successor", "local", "local_successor", "scan", "dpc", "line", "release_age",
    "rsp_start", "rsp_offer", "rsp_post", "rsp_break", "cpu", "cpu_release",
    "cpu_regs", "cpu_backing", "cpu_irq", "scan_hash",
)
STATE_FIELDS = ("status", "pc", "mem", "dram", "rd", "wr")
ROW_FIELDS = (
    "sequence", "visit", "shape", "kind", "phase", "active", "errors",
    "ri_before", "ri_after", "vi_control", "vi_origin", "vi_h", "vi_v", "vi_width", "vi_x", "vi_y",
)
SHAPES = (
    (88, 0, 0), (120, 0, 0), (128, 0, 0), (136, 0, 0), (176, 0, 0), (120, 8, 0), (128, 8, 0),
    (88, 0, 8), (128, 0, 8), (136, 0, 8), (176, 0, 8), (136, 0, 16), (136, 0, 28),
)
SHAPE_LABELS = tuple(f"{size}" + ("+8" if shift else "") + (f"/88@{gap}" if gap else "")
                     for size, shift, gap in SHAPES)
KINDS = ("pre", "post", "successor", "registers", "head", "qword16", "tail", "successor_head",
         "successor_tail", "sham", "cursor", "phase")
AGES = {
    "pre": (0,), "post": (0,), "successor": (0,),
    "registers": (40, 48, 54, 60, 68, 76, 88, 104, 128),
    "head": (40, 48, 54, 60, 68),
    "qword16": (40, 48, 54, 60, 68, 76, 88),
    "tail": (48, 54, 60, 68, 76, 88, 104, 144),
    "successor_head": (48, 60, 72, 88, 104, 128),
    "successor_tail": (60, 72, 88, 104, 128, 152),
    "sham": (68,), "cursor": (32, 38, 44, 49, 54, 60),
}
BACKING = ("head", "qword16", "tail", "successor_head", "successor_tail")
UNWRITTEN = 0x624bd738


def layout():
    for shape, (size, _, gap) in enumerate(SHAPES):
        for kind, name in enumerate(KINDS[:-1]):
            if (name.startswith("successor") and not gap) or (name == "qword16" and size <= 128):
                continue
            for phase, age in enumerate(AGES[name]):
                yield shape, kind, phase, 1, age
    for shape in (2, 3):
        for phase in range(6):
            for active in (0, 1):
                yield shape, len(KINDS) - 1, phase, active, 0


SCHEDULE = tuple(layout())


def elapsed(after, before):
    return ((after - before + (1 << 31)) & 0xffffffff) - (1 << 31)


def relative(span, origin):
    return [elapsed(span[0], origin[1]), elapsed(span[1], origin[0])]


def expected_address(report, name, size, shift):
    base = report["base"] + shift
    if name == "head":
        return base
    if name == "qword16":
        return base + 120
    if name == "tail":
        return base + size - 8
    return report["successor"] + (80 if name == "successor_tail" else 0)


def write_word(successor, index):
    return (0xe9c74d93 ^ (index * 0x10204081) ^ (0x5937842d if successor else 0)) & 0xffffffff


def word_state(report, row):
    successor = row["name"].startswith("successor_")
    base = report["successor"] if successor else report["base"] + row["shift"]
    index = ((row["address"] & 0x1fffffff) - base) // 4
    old = [UNWRITTEN, UNWRITTEN]
    new = [write_word(successor, index), write_word(successor, index + 1)]
    data = row["backing_qword"]
    if data == old:
        return "old"
    if data == new:
        return "new"
    if all(value in (before, after) for value, before, after in zip(data, old, new, strict=True)):
        return "mixed"
    return "invalid"


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, 40, 0, "SWD1"):
        raise ValueError("Invalid SWD1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWD1 header")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    fields = ("magic", "version", "count", "stride", "per_visit")
    if tuple(report[k] for k in fields) != (0x53574431, 1, 2 * len(SCHEDULE), ROW.size, len(SCHEDULE)):
        raise ValueError("Invalid SWD1 header")
    complete = report["complete"]
    if complete > report["count"] or len(raw) != HEADER.size + complete * ROW.size or (complete != report["count"] and not report["flags"]):
        raise ValueError("Invalid SWD1 packet length")
    if (report["line"], report["release_age"], report["base"] % 2048, report["successor"] - report["base"]) != (192, 1152, 0, 512):
        raise ValueError("Invalid SWD1 layout")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, words[:16], strict=True))
        visit, cell = divmod(i, len(SCHEDULE))
        shape, kind, phase, active, age = SCHEDULE[-1-cell if visit else cell]
        fields = ("sequence", "visit", "shape", "kind", "phase", "active")
        if tuple(row[k] for k in fields) != (i+1, visit, shape, kind, phase, active) or row["errors"] & ~report["flags"]:
            raise ValueError(f"Invalid SWD1 schedule at row {i+1}")
        size, shift, gap = SHAPES[shape]
        name = KINDS[kind]
        previous, beam, edge_lo, edge_hi, release_lo, release_hi = words[39:45]
        samples = [dict(lo=lo, hi=hi, value=value) for lo, hi, value in zip(
            words[45:54:3], words[46:54:3], words[47:54:3], strict=True)]
        for sample in samples:
            sample["from_release"] = relative([sample["lo"], sample["hi"]], [release_lo, release_hi])
        row.update(name=name, bytes=size, shift=shift, gap=gap, profile=SHAPE_LABELS[shape],
                   before=dict(zip(STATE_FIELDS, words[16:22], strict=True)),
                   after=dict(zip(STATE_FIELDS, words[22:28], strict=True)),
                   pending=words[28], ack=words[29], current=words[30], dpc_status=words[31],
                   ram_hash=words[32:34], local_hash=words[34:36],
                   age=words[36], address=words[37], mode=words[38], previous=previous, beam=beam,
                   edge=[edge_lo, edge_hi], release=[release_lo, release_hi],
                   launch=relative([release_lo, release_hi], [edge_lo, edge_hi]),
                   samples=samples, negative=list(words[54:56]))
        if not row["errors"] and age != row["age"]:
            raise ValueError(f"Wrong SWD1 observer age at row {i+1}")
        if name == "registers":
            row.update(busy=samples[0]["value"], full=samples[1]["value"], dram=samples[2]["value"])
        elif name == "cursor":
            row["dram"] = samples[0]["value"]
        elif name in BACKING:
            row["backing_qword"] = [words[56], samples[0]["value"]]
            row["publication"] = word_state(report, row)
            if not row["errors"] and ((row["address"] & 0x1fffffff) != expected_address(report, name, size, shift)
                                      or row["publication"] == "invalid"):
                raise ValueError(f"Wrong SWD1 backing witness at row {i+1}")
        elif name != "sham":
            row["marker"] = relative([row["negative"][0], samples[0]["hi"]], row["release"])
        rows.append(row)
    return dict(report, sha256=sha256(raw).hexdigest(), rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        failures = [(r["sequence"], r["errors"]) for r in packet["rows"] if r["errors"]]
        raise ValueError(f"SWD1 guest {packet['complete']}/{packet['count']}, flags {packet['flags']:#x}, rows {failures[:12]}")
    for r in packet["rows"]:
        if (r["vi_h"] or r["vi_origin"] != packet["scan"] or not r["ri_before"] & r["ri_after"] & 0x20000
                or r["pending"] & 0x21 != 1 or r["ack"] & 0x21 or r["current"] != packet["dpc"]
                or r["after"]["status"] & 15 != 3):
            raise ValueError(f"SWD1 device guard at row {r['sequence']}")


def intersect(windows):
    lo, hi = max(a for a, _ in windows), min(b for _, b in windows)
    return [lo, hi] if lo <= hi else None


def summarize(packet):
    key = lambda r: (r["visit"], r["shape"], r["name"] == "phase")
    for (visit, shape, phase), entries in groupby(packet["rows"], key=key):
        rows = [r for r in entries if not r["errors"]]
        if not rows:
            continue
        if phase:
            by_phase = {p: {r["active"]: r for r in rows if r["phase"] == p} for p in range(6)}
            for p, pair in by_phase.items():
                if 0 in pair and 1 in pair:
                    live, dry = pair[1], pair[0]
                    launch = intersect([live["launch"], dry["launch"]])
                    a, b = live["marker"], dry["marker"]
                    yield dict(visit=visit, shape=shape, kind="poll_phase", phase=p, live=a, inert=b, launch=launch,
                               active_minus_inert=[a[0]-b[1], a[1]-b[0]] if launch else None)
            continue
        anchors = {r["name"]: r for r in rows if r["name"] in ("pre", "post", "successor")}
        if "pre" in anchors and "post" in anchors:
            first, last = anchors["pre"], anchors["post"]
            launch = intersect([first["launch"], last["launch"]])
            yield dict(visit=visit, shape=shape, kind="offer", launch=launch,
                       interval=[first["marker"][0], last["marker"][1]] if launch else None,
                       successor_post=anchors.get("successor", {}).get("marker"))
        for name in BACKING:
            taps = [r for r in rows if r["name"] == name]
            old = next((r for r in reversed(taps) if r["publication"] == "old"), None)
            new = next((r for r in taps if r["publication"] == "new"), None)
            # The reversed visit visits ages in descending order.
            if visit:
                old = next((r for r in taps if r["publication"] == "old"), None)
                new = next((r for r in reversed(taps) if r["publication"] == "new"), None)
            if old or new:
                launch = intersect([r["launch"] for r in (old, new) if r])
                yield dict(visit=visit, shape=shape, kind=name, launch=launch,
                           last_old=old["samples"][0]["from_release"] if old else None,
                           first_new=new["samples"][0]["from_release"] if new else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        print(json.dumps(report | {"comparisons": list(summarize(report))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
