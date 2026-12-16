#!/usr/bin/env python3
"""Decode NZF1 reciprocal FREEZE, sham and no-Z backing publication visits."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">32I")
ROW = Struct(">95I")
HEADER_FIELDS = (
    "magic", "version", "count", "complete", "flags", "stride", "per_visit",
    "start", "end", "color", "scan", "source", "code", "leading", "mode",
    "line", "age", "height", "pitch", "early", "late", "first_age", "second_age",
    "pre_age", "thaw_age", "poll_step", "poll_limit", "command_hash", "primer_hash",
    "scan_hash", "source_hash", "color_hash",
)
ROW_FIELDS = (
    "sequence", "visit", "visible", "cut", "freeze", "observer", "flags",
    "strip", "marker", "initial", "ri_before", "ri_after", "vi_control",
    "vi_origin", "vi_h", "vi_v", "vi_width", "vi_x", "vi_y", "settled_count",
    "settled_current", "settled_status", "settled_mi", "ack", "final_beam",
    "tmem_ticks", "command_hash", "color_hash", "settled_marker",
)
CUTS = (
    ((1088, 1344), 20, 12),
    ((8064, 9024), 68, 48),
    ((10816, 12096), 22, 76),
    ((11008, 12288), 22, 76),
)
OBSERVERS = ("cursor", "strip", "color", "following_color")
SCHEDULE = tuple(product(range(2), range(len(CUTS)), range(2), range(len(OBSERVERS))))
BACKGROUND = 0x296b


def signed(value):
    return ((value + (1 << 31)) & 0xffffffff) - (1 << 31)


def relative(window, origin):
    return [signed(window[0] - origin[1]), signed(window[1] - origin[0])]


def overlap(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def paint_mask(words):
    return sum(1 << (2 * i + (shift == 0)) for i, word in enumerate(words)
               for shift in (16, 0) if (word >> shift & 0xffff) != BACKGROUND)


def marker(words):
    lo, hi, value = words
    return {"span": [lo, hi], "value": value} if hi else None


def snapshot(words, observer):
    lo, hi, *data = words
    if not hi:
        return None
    if observer == "cursor":
        return {"span": [lo, hi], "current": data[0], "status": data[1]}
    return {"span": [lo, hi], "words": data, "painted": paint_mask(data)}


def pixel(header, x, y):
    return header["color"] + 2 * (header["pitch"] * y + x)


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, 41, 0, "NZF1"):
            raise ValueError("Invalid NZF1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated NZF1 header")
    packet = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if tuple(packet[k] for k in ("magic", "version", "count", "stride", "per_visit")) != (
            0x4e5a4631, 1, len(SCHEDULE) * 2, ROW.size, len(SCHEDULE)):
        raise ValueError("Invalid NZF1 header")
    complete = packet["complete"]
    if (complete > packet["count"] or len(raw) != HEADER.size + complete * ROW.size
            or (complete != packet["count"] and not packet["flags"])):
        raise ValueError("Invalid NZF1 packet size")
    if (packet["end"] - packet["start"], packet["code"], packet["leading"],
            packet["line"], packet["age"], packet["pitch"], packet["thaw_age"]) != (
            8192, 0x801a8000, 7, 192, 224, 320, 4096):
        raise ValueError("Invalid NZF1 fixed layout")

    rows = []
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, words[:29], strict=True))
        visit, slot = divmod(index, len(SCHEDULE))
        visible, cut, freeze, observer = SCHEDULE[-1-slot if visit else slot]
        if tuple(row[k] for k in ("sequence", "visit", "visible", "cut", "freeze", "observer")) != (
                index+1, visit, visible, cut, freeze, observer) or row["flags"] & ~packet["flags"]:
            raise ValueError(f"Invalid NZF1 schedule at row {index+1}")
        name = OBSERVERS[observer]
        ages, x, y = CUTS[cut]
        strip = pixel(packet, x, y)
        middle = pixel(packet, x + 4, y + (name == "following_color") * 3)
        start, end, previous, line, edge_lo, edge_hi, offer_lo, offer_hi, beam = words[37:46]
        clock = words[37:]
        address, age, mode, set_word, clear_word, early, late = clock[17:24]
        if offer_hi and (start, end, row["strip"], row["marker"], address, age, mode, set_word, clear_word, early, late) != (
                packet["start"], packet["end"], strip, middle,
                0xa4100008 if name == "cursor" else 0xa0000000 | (strip if name == "strip" else middle),
                ages[visible], observer, freeze * 8, freeze * 4, 0xa0000000 | packet["early"], 0xa0000000 | packet["late"]):
            raise ValueError(f"Invalid NZF1 addresses at row {index+1}")
        row.update(name=name, planned_age=ages[visible], previous=previous, line=line, beam=beam,
                   edge=[edge_lo, edge_hi], offer=[offer_lo, offer_hi],
                   launch=relative([offer_lo, offer_hi], [edge_lo, edge_hi]) if offer_hi else None,
                   set=list(clock[24:26]), thaw=list(clock[26:28]), polls=clock[57],
                   first=snapshot(clock[28:38], name), second=snapshot(clock[38:48], name),
                   before=marker(clock[48:51]), last=marker(clock[51:54]), next=marker(clock[54:57]),
                   settled_words=list(words[29:37]))
        if row["first"] and name == "strip":
            row["strip_addresses"] = [strip + 4*i for i in range(6)] + [packet["early"], packet["late"]]
            row["hold_gain_mask"] = row["second"]["painted"] & ~row["first"]["painted"]
            row["hold_loss_mask"] = row["first"]["painted"] & ~row["second"]["painted"]
        before, last, next_read = (row[k] for k in ("before", "last", "next"))
        if next_read and last:
            row["change_after_thaw"] = relative([last["span"][0], next_read["span"][1]], row["thaw"])
        elif before and name in ("color", "following_color") and before["value"] != BACKGROUND * 0x10001:
            row["already_painted"] = relative(before["span"], row["thaw"])
        elif last:
            row["unchanged_through"] = relative(last["span"], row["thaw"])
        rows.append(row)
    return packet | {"rows": rows, "sha256": sha256(raw).hexdigest()}


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        flags = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"NZF1 {packet['complete']}/{packet['count']} flags {packet['flags']:#x}, rows {flags[:12]}")
    for r in packet["rows"]:
        if (r["settled_current"] != packet["end"] or r["settled_status"] & 0x772
                or not r["settled_mi"] & 0x20 or r["ack"] & 0x20 or r["tmem_ticks"]
                or r["color_hash"] != packet["color_hash"] or r["command_hash"] != packet["command_hash"]
                or r["vi_origin"] != packet["scan"] or bool(r["vi_h"]) != bool(r["visible"])
                or not r["ri_before"] & r["ri_after"] & 0x20000
                or not r["before"] or not r["thaw"][1]
                or (r["name"] in ("cursor", "strip") and not (r["first"] and r["second"]))):
            raise ValueError(f"Invalid NZF1 functional witnesses on row {r['sequence']}")


def compare(packet):
    paired = {}
    for r in packet["rows"]:
        if r["flags"] or not r["launch"]:
            continue
        key = (r["visit"], r["visible"], r["cut"], r["name"])
        paired.setdefault(key, {})[r["freeze"]] = r
    for (visit, visible, cut, name), pair in paired.items():
        if pair.keys() != {0, 1}:
            continue
        sham, freeze = pair[0], pair[1]
        launch = overlap(sham["launch"], freeze["launch"])
        set_window = overlap(relative(sham["set"], sham["offer"]), relative(freeze["set"], freeze["offer"]))
        thaw = overlap(relative(sham["thaw"], sham["offer"]), relative(freeze["thaw"], freeze["offer"]))
        report = dict(visit=visit, visible=visible, cut=cut, name=name, launch=launch,
                      set_window=set_window, thaw_window=thaw)
        if name == "strip":
            for phase in ("first", "second"):
                report[f"{phase}_painted"] = [r[phase]["painted"] for r in (sham, freeze)]
            report["hold_gain"] = [r["hold_gain_mask"] for r in (sham, freeze)]
        else:
            left, right = sham.get("change_after_thaw"), freeze.get("change_after_thaw")
            report.update(sham=left, freeze=right, signed_delta=relative(right, left)
                          if launch and set_window and thaw and left and right else None)
        yield report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.check:
            check(packet)
        print(json.dumps(packet | {"comparisons": list(compare(packet))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return bool(packet["flags"])


if __name__ == "__main__":
    raise SystemExit(main())
