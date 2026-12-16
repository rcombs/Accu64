#!/usr/bin/env python3
"""Decode SWD1 write progress, SWL1 load widths, and SWQ1 admission."""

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
WIDTH_KINDS = ("ld_tail", "lw_tail", "ld_disjoint", "lw_disjoint", "register")
WIDTH_AGES = (40, 48, 54, 60, 68, 88)
SWD1, SWL1, SWQ1 = 0x53574431, 0x53574c31, 0x53575131
QUEUE_LOADS = ("queued_head", "queued_tail", "same_row")
QUEUE_REGS = ("queued_registers", "queued_cursor")
QUEUE_MARKERS = ("first_pre", "first_post", "second_pre", "second_post")
QUEUE_AGES = (66, 68, 70, 72, 74, 72, 76, 78, 72, 80)
ALL_KINDS = KINDS + WIDTH_KINDS + QUEUE_LOADS + QUEUE_REGS + QUEUE_MARKERS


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
WIDTH_SCHEDULE = tuple(
    (4, len(KINDS) + kind, phase, active, age)
    for phase, age in enumerate(WIDTH_AGES)
    for kind in range(len(WIDTH_KINDS))
    for active in (0, 1)
) + tuple((4, KINDS.index(name), 0, active, 0)
          for name in ("pre", "post", "phase") for active in (0, 1))


def queue_layout():
    for shape in (9, 11):
        for phase, age in enumerate(QUEUE_AGES):
            for name in QUEUE_LOADS:
                for active in (0, 1):
                    yield shape, ALL_KINDS.index(name), phase, active, age
        for phase in (1, 3, 6):
            for name in QUEUE_REGS:
                for active in (0, 1):
                    yield shape, ALL_KINDS.index(name), phase, active, QUEUE_AGES[phase]
        for name in QUEUE_MARKERS:
            for active in (0, 1):
                yield shape, ALL_KINDS.index(name), 0, active, 0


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
    successor = row["name"].startswith("successor_") or row["name"] in QUEUE_LOADS
    base = report["successor"] if successor else report["base"] + row["shift"]
    index = ((row["address"] & 0x1fffffff) - base) // 4
    old = [UNWRITTEN, UNWRITTEN]
    new = [write_word(successor, index), write_word(successor, index + 1)]
    data = row["backing_qword"] if "backing_qword" in row else row["raw_value"]
    if data == old:
        return "old"
    if data == new:
        return "new"
    if all(value in (before, after) for value, before, after in zip(data, old, new, strict=True)):
        return "mixed"
    return "invalid"


def decode_load(row, hi):
    sample = row["samples"][0]
    opening, closing = sample["lo"], sample["hi"]
    row["load_count"] = elapsed(closing, opening)
    row["open_from_release"] = relative([opening, opening], row["release"])
    row["close_from_release"] = relative([closing, closing], row["release"])
    row["open_from_edge"] = relative([opening, opening], row["edge"])
    row["raw_value"] = [hi, sample["value"]]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SP write header")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    layouts = {SWD1: ("SWD1", 40, SCHEDULE), SWL1: ("SWL1", 46, WIDTH_SCHEDULE),
               SWQ1: ("SWQ1", 48, tuple(queue_layout()))}
    signature = report["magic"]
    if signature not in layouts:
        raise ValueError("Invalid SP write signature")
    magic, parameter, schedule = layouts[signature]
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, parameter, 0, magic):
        raise ValueError(f"Invalid {magic} mailbox")
    fields = ("magic", "version", "count", "stride", "per_visit")
    if tuple(report[k] for k in fields) != (signature, 1, 2 * len(schedule), ROW.size, len(schedule)):
        raise ValueError(f"Invalid {magic} header")
    complete = report["complete"]
    if complete > report["count"] or len(raw) != HEADER.size + complete * ROW.size or (complete != report["count"] and not report["flags"]):
        raise ValueError("Invalid SWD1 packet length")
    if (report["line"], report["release_age"], report["base"] % 2048, report["successor"] - report["base"]) != (192, 1152, 0, 512):
        raise ValueError("Invalid SWD1 layout")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, words[:16], strict=True))
        visit, cell = divmod(i, len(schedule))
        shape, kind, phase, active, age = schedule[-1-cell if visit else cell]
        fields = ("sequence", "visit", "shape", "kind", "phase", "active")
        if tuple(row[k] for k in fields) != (i+1, visit, shape, kind, phase, active) or row["errors"] & ~report["flags"]:
            raise ValueError(f"Invalid {magic} schedule at row {i+1}")
        size, shift, gap = SHAPES[shape]
        name = ALL_KINDS[kind]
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
            raise ValueError(f"Wrong {magic} observer age at row {i+1}")
        if name in ("registers", "queued_registers"):
            row.update(busy=samples[0]["value"], full=samples[1]["value"], dram=samples[2]["value"])
        elif name in ("cursor", "queued_cursor"):
            row["dram"] = samples[0]["value"]
        elif name in BACKING:
            row["backing_qword"] = [words[56], samples[0]["value"]]
            row["publication"] = word_state(report, row)
            if not row["errors"] and ((row["address"] & 0x1fffffff) != expected_address(report, name, size, shift)
                                      or row["publication"] == "invalid"):
                raise ValueError(f"Wrong SWD1 backing witness at row {i+1}")
        elif name in QUEUE_LOADS:
            decode_load(row, words[56])
            address = report["successor"] + {"queued_head": 0, "queued_tail": 80, "same_row": 128}[name]
            if active and name != "same_row":
                row["publication"] = word_state(report, row)
            else:
                row["publication"] = "old" if row["raw_value"] == [UNWRITTEN, UNWRITTEN] else "invalid"
            if not row["errors"] and (row["address"] != (0xa0000000 | address) or row["publication"] == "invalid"):
                raise ValueError(f"Wrong SWQ1 qword witness at row {i+1}")
        elif name in WIDTH_KINDS:
            decode_load(row, words[56])
            tail = name.endswith("_tail")
            address = report["base"] + size - 8 if tail or name == "register" else report["successor"]
            if name == "register":
                valid = row["raw_value"] == [0, 0x6ce2]
            elif name.startswith("ld"):
                row["publication"] = word_state(report, row) if tail and active else (
                    "old" if row["raw_value"] == [UNWRITTEN, UNWRITTEN] else "invalid")
                valid = row["publication"] != "invalid"
            else:
                hi, value = row["raw_value"]
                new = write_word(False, (size - 8) // 4)
                row["publication"] = ("old" if value == UNWRITTEN else
                                      "new" if tail and active and value == new else "invalid")
                valid = row["publication"] != "invalid" and hi == (0xffffffff if value >> 31 else 0)
            if not row["errors"] and (row["address"] != (0xa0000000 | address) or not valid):
                raise ValueError(f"Wrong SWL1 load witness at row {i+1}")
        elif name != "sham":
            row["marker"] = relative([row["negative"][0], samples[0]["hi"]], row["release"])
            if name in QUEUE_MARKERS:
                delta = {"first_pre": -4, "first_post": 4, "second_pre": 4 * gap - 12, "second_post": 4 * gap + 4}
                row["marker_pc"] = report["rsp_offer"] + delta[name]
        rows.append(row)
    return dict(report, sha256=sha256(raw).hexdigest(), rows=rows)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        failures = [(r["sequence"], r["errors"]) for r in packet["rows"] if r["errors"]]
        raise ValueError(f"SP write guest {packet['complete']}/{packet['count']}, flags {packet['flags']:#x}, rows {failures[:12]}")
    for r in packet["rows"]:
        if (r["vi_h"] or r["vi_origin"] != packet["scan"] or not r["ri_before"] & r["ri_after"] & 0x20000
                or r["pending"] & 0x21 != 1 or r["ack"] & 0x21 or r["current"] != packet["dpc"]
                or r["after"]["status"] & 15 != 3):
            raise ValueError(f"SP write device guard at row {r['sequence']}")


def intersect(windows):
    lo, hi = max(a for a, _ in windows), min(b for _, b in windows)
    return [lo, hi] if lo <= hi else None


def summarize_width(packet):
    for visit in range(2):
        rows = [r for r in packet["rows"] if r["visit"] == visit and not r["errors"]]
        data = {(r["name"], r["age"], r["active"]): r for r in rows if r["name"] in WIDTH_KINDS}
        markers = {(r["name"], r["active"]): r for r in rows if r["name"] not in WIDTH_KINDS}
        for active in (0, 1):
            if all((n, active) in markers for n in ("pre", "post", "phase")):
                pre, post, done = (markers[n, active] for n in ("pre", "post", "phase"))
                yield dict(visit=visit, active=active, kind="rsp_markers", pre=pre["marker"],
                           post=post["marker"], completion=done["marker"],
                           offer=[pre["marker"][0], post["marker"][1]],
                           rows=[pre["sequence"], post["sequence"], done["sequence"]])
        for age in WIDTH_AGES:
            for akey, bkey, modes in (
                *((n, n, ((1, 0),)) for n in WIDTH_KINDS),
                ("ld_tail", "lw_tail", ((1, 1), (0, 0))),
                ("ld_disjoint", "lw_disjoint", ((1, 1), (0, 0))),
                ("ld_tail", "ld_disjoint", ((1, 1), (0, 0))),
                ("lw_tail", "lw_disjoint", ((1, 1), (0, 0))),
            ):
                for amode, bmode in modes:
                    a, b = data.get((akey, age, amode)), data.get((bkey, age, bmode))
                    if a and b:
                        launch = intersect([a["launch"], b["launch"]])
                        opening = intersect([a["open_from_release"], b["open_from_release"]])
                        yield dict(visit=visit, age=age, kind="cpu_delta", operands=[akey, bkey],
                                   active=[amode, bmode], launch=launch, opening=opening,
                                   signed_count=a["load_count"] - b["load_count"],
                                   same_ri=all(a[k] == b[k] for k in ("ri_before", "ri_after")),
                                   rows=[a["sequence"], b["sequence"]])


def summarize_queue(packet):
    key = lambda r: (r["visit"], r["gap"])
    for (visit, gap), entries in groupby(packet["rows"], key=key):
        rows = [r for r in entries if not r["errors"]]
        markers = {(r["name"], r["active"]): r for r in rows if r["name"] in QUEUE_MARKERS}
        for active in (0, 1):
            for name in ("first", "second"):
                pre, post = (markers.get((name + suffix, active)) for suffix in ("_pre", "_post"))
                if pre and post:
                    yield dict(visit=visit, gap=gap, kind="offer", descriptor=name, active=active,
                               release=intersect([pre["launch"], post["launch"]]),
                               marker_envelope=[pre["marker"][0], post["marker"][1]],
                               rows=[pre["sequence"], post["sequence"]])
        data = {(r["phase"], r["name"], r["active"]): r for r in rows if r["name"] in QUEUE_LOADS}
        for phase, age in enumerate(QUEUE_AGES):
            for name in QUEUE_LOADS:
                a, b = data.get((phase, name, 1)), data.get((phase, name, 0))
                if a and b:
                    yield dict(visit=visit, gap=gap, phase=phase, age=age, kind="ld_delta", target=name,
                               release=intersect([a["launch"], b["launch"]]),
                               opening=intersect([a["open_from_release"], b["open_from_release"]]),
                               same_ri=all(a[k] == b[k] for k in ("ri_before", "ri_after")),
                               active_value=a["publication"], active_span=a["load_count"], inert_span=b["load_count"],
                               signed_count=a["load_count"] - b["load_count"], rows=[a["sequence"], b["sequence"]])


def summarize(packet):
    if packet["magic"] == SWQ1:
        yield from summarize_queue(packet)
        return
    if packet["magic"] == SWL1:
        yield from summarize_width(packet)
        return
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
