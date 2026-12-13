#!/usr/bin/env python3
"""Decode FPS1 and compare PipeSync slots with and without RGBA16 fills."""

import argparse
from functools import cache
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_fill_end_pacing import decode_row, delta, signed
from check_rdp_fill_service_geometry import BASELINE, GUARD, PIXEL, hash_words

HEADER = struct.Struct(">4s16I")
ROW = struct.Struct(">68I")
FILLS = (0, 1, 8)
SYNCS = ("neither", "setup", "later", "both")
OBSERVERS = ("current", "raw_dp")
REPEATS = 4
IMAGE = 0xFF10013F
PIPE_SYNC = 0xE7000000


def matrix():
    cells = [(f, s, o) for f in FILLS for s in SYNCS for o in OBSERVERS]
    return [(r, *cell) for r in range(REPEATS) for cell in (reversed(cells) if r & 1 else cells)]


@cache
def surface_hash(fills):
    color = PIXEL if fills else BASELINE
    return hash_words(color for _ in range(320 * 240 // 2))


@cache
def command_hash(fills, syncs, color):
    setup_sync = PIPE_SYNC if syncs in ("setup", "both") else 0
    draw_sync = PIPE_SYNC if syncs in ("later", "both") else 0
    words = [IMAGE, color, 0xED000000, 0x005003C0, 0xEF300000, 0, setup_sync, 0]
    for i in range(8):
        draw = 0xF6000000 | (319 << 14) | (239 << 2) if i >= 8 - fills else 0
        words += [0, 0, draw, 0, draw_sync, 0]
    return hash_words(words + [0xE9000000, 0])


def interval(rows, name):
    starts = [r[name] for r in rows]
    if not all(starts):
        return None
    lo, hi = max(x[0] for x in starts), min(x[1] for x in starts)
    return [lo, hi] if lo <= hi else None


def describe(rows):
    return dict(
        arms=[dict(fills=r["fills"], syncs=r["syncs"], phase=r["first_offer_phase"]) for r in rows],
        common_phase=interval(rows, "first_offer_phase"),
        same_ri_before=len({r["devices"]["ri_before"] for r in rows}) == 1,
        left_censored=any(r["edge_left_censored"] for r in rows),
        cause_left_censored=any(r["cause_left_censored"] for r in rows),
    )


def difference(a, b, clock):
    return delta(a[clock], b[clock]) if a[clock] and b[clock] else None


def compare(rows):
    lookup = {(r["repeat"], r["fills"], r["syncs"], r["observer"]): r for r in rows}
    pairs, interactions = [], []
    for repeat in range(REPEATS):
        for observer in OBSERVERS:
            group = {(f, s): lookup[(repeat, f, s, observer)] for f in FILLS for s in SYNCS
                     if (repeat, f, s, observer) in lookup}
            clocks = ("from_first_end", "cause_from_first_end")
            for term, left, right in (
                ("setup", "setup", "neither"), ("setup", "both", "later"),
                ("later", "later", "neither"), ("later", "both", "setup"),
            ):
                for f in FILLS:
                    if not {(f, left), (f, right)} <= group.keys():
                        continue
                    a, b = group[f, left], group[f, right]
                    pairs.append(dict(
                        repeat=repeat, observer=observer, term=term, **describe([a, b]),
                        **{c: difference(a, b, c) for c in clocks},
                    ))
                if term != "later":
                    continue
                for draws, baseline in ((1, 0), (8, 0), (8, 1)):
                    keys = ((draws, left), (draws, right), (baseline, left), (baseline, right))
                    if not set(keys) <= group.keys():
                        continue
                    a, b, c, d = (group[k] for k in keys)
                    contrasts = {}
                    for clock in clocks:
                        draw, control = difference(a, b, clock), difference(c, d, clock)
                        contrasts[clock] = delta(draw, control) if draw and control else None
                    interactions.append(dict(repeat=repeat, observer=observer, term=term,
                                             **describe([a, b, c, d]), **contrasts))
    return pairs, interactions


def decode(raw):
    (magic, version, count, complete, failed, stride, start, end, color, scanout, code, write, read,
     primer, primer_end, field_lo, field_hi) = HEADER.unpack_from(raw)
    if (magic, version, count, stride) != (b"FPS1", 1, len(matrix()), ROW.size):
        raise ValueError("Unexpected FPS1 header")
    if len(raw) != HEADER.size + count * stride or complete > count:
        raise ValueError("Unexpected FPS1 packet size")
    rows = []
    field = [field_lo, field_hi]
    for i in range(complete):
        words = list(ROW.unpack_from(raw, HEADER.size + i * stride))
        row = decode_row(words, field, start, end)
        (fills, syncs, digest, bad, first, value, pre_mi, pre_ack,
         primer_entry_status, primer_end_status) = words[58:]
        row.update(fills=fills, syncs=SYNCS[syncs], color_hash=digest, bad_words=bad,
                   first_bad_word=first if bad else None, first_bad_value=value if bad else None,
                   primer_mi=pre_mi, primer_ack=pre_ack,
                   primer_entry_status=primer_entry_status, primer_end_status=primer_end_status)
        if row["edge_left_censored"]:
            row["from_first_end"][0] = 0
            row["from_final_end"][0] = 0
        row["cause_left_censored"] = bool(row["cause_irq"] and not row["cause_irq"][0])
        if row["cause_left_censored"]:
            row["cause_from_first_end"][0] = 0
            row["cause_from_final_end"][0] = 0
        rows.append(row)
    pairs, interactions = compare(rows)
    return dict(magic="FPS1", sha256=sha256(raw).hexdigest(), count=count, complete=complete, failed=failed,
                commands=[start, end], color=color, scanout=scanout, primer=[primer, primer_end], field=field,
                layout=dict(code=code, write=write, read=read), rows=rows, comparisons=pairs,
                interactions=interactions)


def check(report):
    if report["complete"] != report["count"] or report["failed"]:
        failures = [(i, r["failed"], r["bad_words"], r["first_bad_word"])
                    for i, r in enumerate(report["rows"]) if r["failed"]]
        raise ValueError(f"FPS1 incomplete or flagged ({report['complete']}, {report['failed']:#x}) {failures[:24]}")
    layout, field = report["layout"], report["field"]
    if (report["commands"] != [0x219D80, 0x219E68] or report["color"] != 0x1F4580
            or report["scanout"] != 0x1CED80 or report["primer"] != [0x21C9D0, 0x21CA08]
            or layout["code"] != 0x801AB600
            or not layout["code"] < layout["write"] < layout["read"] < layout["code"] + 0x400
            or not 770000 <= field[0] <= field[1] <= 800000):
        raise ValueError("Unexpected FPS1 placement or field length")
    for i, (row, key) in enumerate(zip(report["rows"], matrix(), strict=True), start=1):
        vi, dev, tail = row["vi"], row["devices"], row["terminal"]
        if tuple(row[k] for k in ("repeat", "fills", "syncs", "observer")) != key or row["failed"]:
            raise ValueError(f"Unexpected order or guest flag in visit {i}")
        if (row["mode"] != "stopped" or row["submission"] != "single"
                or [vi[k] for k in ("control", "h_start", "v_start", "origin", "width", "x_scale", "y_scale")]
                != [0x13016, 0, 0x002501FF, report["scanout"], 320, 0x200, 0x400]
                or row["anchor_vi"] & 0x3FE != 192 or row["launch_control"] != 0x13014 or row["launch_vi"]
                or not 0 <= signed(row["beam"][1], row["beam"][0]) <= 128 or not row["stop"][1]
                or not field[1] <= signed(row["epoch"], row["stop"][1]) <= field[1] + 128):
            raise ValueError(f"Unexpected stopped VI aperture in visit {i}")
        if (dev["sp"] & 15 != 1 or dev["ai_len"] or dev["ai_status"] & 0xC0000000 or (dev["pi"] | dev["si"]) & 3
                or row["primer_entry_status"] & 0x740 or row["primer_end_status"] & 0x760
                or not row["primer_mi"] & 0x20 or row["primer_ack"] & 0x20
                or not row["cause"] & 0x400 or not row["edge"] or not row["cause_irq"]
                or tail["end"] != report["commands"][1] or tail["current"] != tail["end"] or tail["status"] & 0x760
                or not tail["raw_mi"] & 0x20 or tail["after_ack"] & 0x20
                or row["guards"] != [GUARD, IMAGE] or row["bad_words"]
                or row["colors"] != [PIXEL if row["fills"] else BASELINE] * 5
                or row["color_hash"] != surface_hash(row["fills"])
                or row["command_hash"] != command_hash(row["fills"], row["syncs"], report["color"])):
            raise ValueError(f"Device, command or framebuffer guard mismatch in visit {i}")
        if any(not 2048 * k <= lo < hi <= 2048 * k + 128 for k, (lo, hi) in enumerate(row["slots"])):
            raise ValueError(f"END aperture mismatch in visit {i}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.raw.read_bytes())
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, ValueError, OSError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
