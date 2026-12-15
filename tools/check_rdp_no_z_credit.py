#!/usr/bin/env python3
"""Decode NCC1 independent no-Z color and command observations."""

import argparse
from hashlib import sha256
from itertools import groupby
import json
from pathlib import Path
import struct

HEADER_FIELDS = (
    "magic version complete flags count stride list end scan color source code draw_qwords leading "
    "phase age step mode v_window h_open scan_hash source_hash primer_hash early middle_left middle_right late"
).split()
ROW_FIELDS = (
    "sequence visit visible padding observer age flags ri_before ri_after initial previous line edge_lo edge_hi "
    "offer_lo offer_hi beam previous_lo previous_value read_lo read_hi value polls settled_value "
    "settled_count settled_mi current status ack final_beam color_hash command_hash tmem_ticks"
).split()
HEADER_V1 = struct.Struct(f">{len(HEADER_FIELDS)}I")
HEADER_V2 = struct.Struct(f">{len(HEADER_FIELDS) + 3}I")
ROW_V1 = struct.Struct(f">{len(ROW_FIELDS)}I")
ROW_V2 = struct.Struct(f">{len(ROW_FIELDS) + 1}I")
NAMES = ("current", "early", "middle_left", "middle_right", "late", "terminal", "mi",
         "credit_1", "credit_2", "credit_3")
CLEAR = 0x296b296b


def elapsed(after, before):
    return (after - before + (1 << 31)) % (1 << 32) - (1 << 31)


def intersect(windows):
    lo, hi = max(w[0] for w in windows), min(w[1] for w in windows)
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if len(raw) < HEADER_V1.size:
        raise ValueError("Truncated NCC1 header")
    packet = dict(zip(HEADER_FIELDS, HEADER_V1.unpack_from(raw), strict=True))
    magic, version, count, complete = (packet[k] for k in ("magic", "version", "count", "complete"))
    if magic != 0x4e434331 or version not in (1, 2) or not count or count % 8:
        raise ValueError("Invalid NCC1 packet header")
    header, row_type = (HEADER_V2, ROW_V2) if version == 2 else (HEADER_V1, ROW_V1)
    if len(raw) < header.size or packet["stride"] != row_type.size:
        raise ValueError("Invalid NCC1 header or row size")
    if version == 2:
        packet.update(zip(("seed_age", "sp", "vi_control"), HEADER_V2.unpack_from(raw)[-3:], strict=True))
    if complete > count or len(raw) != header.size + complete * row_type.size or (complete != count and not packet["flags"]):
        raise ValueError("Invalid NCC1 packet length")
    if (packet["end"] - packet["list"], packet["mode"], packet["draw_qwords"], packet["phase"]) != (
            8192, 0x00552048, 20, 192):
        raise ValueError("Invalid NCC1 command geometry")
    rows = []
    cohort = count // 8
    schedule = {}
    for i, words in enumerate(row_type.iter_unpack(raw[header.size:])):
        fields = ROW_FIELDS + ["target"] if version == 2 else ROW_FIELDS
        row = dict(zip(fields, words, strict=True))
        visit, key = divmod(i, 4 * cohort)
        if version == 2:
            arm, slot = divmod(key, cohort)
            if visit:
                arm = 3 - arm
                slot = cohort - slot if slot else 0
        else:
            if visit:
                key = 4 * cohort - key - 1
            arm, slot = divmod(key, cohort)
        visible, padding = divmod(arm, 2)
        index = row["observer"]
        age = row["age"]
        if (row["sequence"], row["visit"], row["visible"], row["padding"]) != (i + 1, visit, visible, padding):
            raise ValueError(f"Unexpected NCC1 visit {i}")
        if index >= len(NAMES) or row["flags"] & ~packet["flags"]:
            raise ValueError(f"Invalid NCC1 observation {i}")
        if version == 2 and slot == 0 and (index, age) != (0, packet["seed_age"]):
            raise ValueError(f"NCC1 seed differs at row {i}")
        if schedule.setdefault(slot, (index, age)) != (index, age):
            raise ValueError(f"NCC1 observer schedule differs at row {i}")
        row["kind"] = NAMES[index]
        row["launch"] = [elapsed(row["offer_lo"], row["edge_hi"]), elapsed(row["offer_hi"], row["edge_lo"])]
        row["sample"] = [elapsed(row["read_lo"], row["offer_hi"]), elapsed(row["read_hi"], row["offer_lo"])]
        if index == 0 or index == 5 or index >= 7:
            row["cursor_bytes"] = row["value"] - packet["list"]
        rows.append(row)
    return packet | {"sha256": sha256(raw).hexdigest(), "rows": rows}


def event(rows, predicate):
    rows = [r for r in rows if not r["flags"]]
    before = [row for row in rows if not predicate(row)]
    after = [row for row in rows if predicate(row)]
    low = max(before, key=lambda row: row["sample"][0], default=None)
    high = min(after, key=lambda row: row["sample"][1], default=None)
    aperture = intersect([row["launch"] for row in (low, high) if row]) if rows else None
    interval = [low["sample"][0] if low else None, high["sample"][1] if high else None]
    if not aperture or (low and high and interval[0] > interval[1]):
        interval = None
    return dict(interval=interval, launch=aperture, last_before=low["sequence"] if low else None,
                first_after=high["sequence"] if high else None)


def bounds(row):
    return [elapsed(row["previous_lo"], row["offer_hi"]), row["sample"][1]]


def summarize(packet):
    key = lambda r: (r["visit"], r["visible"], r["padding"])
    for (visit, visible, padding), entries in groupby(packet["rows"], key=key):
        rows = list(entries)
        by_kind = {name: [r for r in rows if r["kind"] == name and not r["flags"]] for name in NAMES}
        color = {}
        for name in NAMES[1:5]:
            samples = by_kind[name]
            color[name] = dict(first_change=event(samples, lambda r: r["value"] != CLEAR),
                               whole_word=event(samples, lambda r: r["value"] == r["settled_value"]))
        cursor = sorted(by_kind["current"], key=lambda r: r["age"])
        seed = next((r for r in cursor if r["age"] == packet.get("seed_age")), None)
        credits = {name: [dict(sequence=r["sequence"], interval=bounds(r), launch=r["launch"],
                              target=r["target"] - packet["list"], value=r["cursor_bytes"],
                              previous_value=r["previous_value"] - packet["list"] if r["polls"] > 1 else None)
                          for r in by_kind[name] if r["target"]] for name in NAMES[7:]}
        contrast = {}
        for name, group in credits.items():
            for c in group:
                for tap, states in color.items():
                    change = states["first_change"]
                    if (change["interval"] is None or None in change["interval"] or
                            not intersect((c["launch"], change["launch"]))):
                        continue
                    a, b = c["interval"], change["interval"]
                    contrast[f"{name}_minus_{tap}"] = [a[0] - b[1], a[1] - b[0]]
        yield dict(visit=visit, visible=visible, padding=padding, color=color, credits=credits,
                   seed_bytes=seed["cursor_bytes"] if seed else None,
                   cursor_cuts=[dict(sequence=r["sequence"], count=r["sample"], cursor_bytes=r["cursor_bytes"])
                                for r in cursor],
                   terminal=[bounds(r) for r in by_kind["terminal"]], mi=[bounds(r) for r in by_kind["mi"]],
                   credit_minus_first_color=contrast)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet | {"comparisons": list(summarize(packet))}, indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return int(bool(packet["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
