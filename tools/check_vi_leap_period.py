#!/usr/bin/env python3
"""Decode VLP1 progressive NTSC H_SYNC and LEAP field and edge brackets."""

import argparse
from fractions import Fraction
from hashlib import sha256
from itertools import combinations
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

ID, PARAMETER, MAGIC = 1400, 1, 0x564C5031
SHORT_ID = 1572
SHORT_MODES = (0, 3, 4)
SCOUT_MODES = ((3093, 3093), (3093, 3077), (3093, 3109), (3094, 3093), (3093, 3221), (3093, 3093))
SCOUT_NAMES = ("base", "leap_minus16", "leap_plus16", "hsync_plus1", "leap_plus128", "base_repeat")
MODES = (*SCOUT_MODES[:-1], (1023, 3093), SCOUT_MODES[-1])
NAMES = (*SCOUT_NAMES[:-1], "hsync_1023", SCOUT_NAMES[-1])
CALIBRATIONS = ("base", "hsync_1023", "base_repeat")
LINES = (190, 192, 194, 520, 522, 524, 0, 2, 4)
INTERVALS = 64
SCOUT_HEADER = Struct(">37I")
HEADER = Struct(">43I")
MODE = Struct(">52I")
EDGE = Struct(">6I")
STRIDE = MODE.size + EDGE.size * (1 + (INTERVALS + 1) * len(LINES))
PREFIX = ("magic", "version", "expected", "count", "flags", "stride", "intervals", "edges", "tv")


def elapsed(after, before):
    return (after - before + (1 << 31)) % (1 << 32) - (1 << 31)


def edge(data, at):
    a, x, b, c, y, d = EDGE.unpack_from(data, at)
    return dict(before=[a, x, b], after=[c, y, d], bracket=[a, d])


def decode(data):
    identity = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        identity = (mailbox["id"], mailbox["parameter"])
        if identity not in ((ID, PARAMETER), (SHORT_ID, 0)) or mailbox["raw_magic"] != "VLP1":
            raise ValueError("Expected the VLP1 mailbox")
    if len(data) < SCOUT_HEADER.size:
        raise ValueError("Truncated VLP1 header")
    version = Struct(">I").unpack_from(data, 4)[0]
    if identity not in (None, (SHORT_ID, 0) if version == 3 else (ID, PARAMETER)):
        raise ValueError("VLP1 mailbox disagrees with packet version")
    if version in (2, 3):
        fmt, modes, names = HEADER, MODES, NAMES
    elif version == 1:
        fmt, modes, names = SCOUT_HEADER, SCOUT_MODES, SCOUT_NAMES
    else:
        raise ValueError("Invalid VLP1 version")
    header = fmt.unpack_from(data)
    p = dict(zip(PREFIX, header[:9], strict=True))
    p.update(saved=list(header[-28:-14]), restored=list(header[-14:]), raw_sha256=sha256(data).hexdigest())
    expected_count, intervals = (len(SHORT_MODES), 1) if version == 3 else (len(modes) * 2, INTERVALS)
    if (p["magic"], p["expected"], p["stride"], p["intervals"], p["edges"]) != (
            MAGIC, expected_count, STRIDE, intervals, len(LINES)):
        raise ValueError("Invalid VLP1 layout")
    extra_start = fmt.size + p["expected"] * STRIDE
    packet_size = (extra_start + 2 * len(CALIBRATIONS) * INTERVALS * EDGE.size
                   if version == 2 else fmt.size + p["count"] * STRIDE)
    if p["count"] > p["expected"] or len(data) != packet_size:
        raise ValueError("Invalid VLP1 packet length")
    encoded = []
    for index in range(p["count"]):
        at = fmt.size + index * STRIDE
        row = MODE.unpack_from(data, at)
        visit, order = divmod(index, len(modes))
        mode = SHORT_MODES[index] if version == 3 else len(modes) - 1 - order if visit else order
        h, leap = modes[mode]
        if row[:4] != (visit, mode, h, (leap << 16) | leap):
            raise ValueError(f"Invalid VLP1 schedule at visit {index + 1}")
        completed, flags = row[4:6]
        size = (intervals + 1) * len(LINES)
        if completed > size:
            raise ValueError(f"Invalid VLP1 progress at visit {index + 1}")
        first = at + MODE.size + EDGE.size
        name = names[mode]
        extra = []
        extra_incomplete = None
        if version == 2 and name in CALIBRATIONS:
            slot = visit * len(CALIBRATIONS) + CALIBRATIONS.index(name)
            count = header[9 + slot]
            if count > INTERVALS:
                raise ValueError(f"Invalid VLP1 calibration progress for {name}")
            start = extra_start + slot * INTERVALS * EDGE.size
            extra = [edge(data, start + i * EDGE.size) for i in range(count)]
            if count < INTERVALS:
                extra_incomplete = edge(data, start + count * EDGE.size)
        encoded.append(dict(visit=visit, mode=mode, name=name, h_sync=h, leap=leap,
                            extra_192=extra, incomplete_192=extra_incomplete,
                            completed=completed, flags=flags, vi_before=list(row[6:20]), vi_after=list(row[20:34]),
                            devices_before=list(row[34:43]), devices_after=list(row[43:52]),
                            warmup=edge(data, at + MODE.size),
                            edges=[edge(data, first + i * EDGE.size) for i in range(completed)],
                            incomplete_edge=edge(data, first + completed * EDGE.size) if completed < size else None))
    p["rows"] = encoded
    return p


def check(p):
    if p["flags"] or p["count"] != p["expected"]:
        failed = [(r["name"], r["completed"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"VLP1 {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, rows {failed}")
    if any(a != b for i, (a, b) in enumerate(zip(p["saved"], p["restored"], strict=True)) if i != 4):
        raise ValueError("VLP1 caller VI did not restore")
    for row in p["rows"]:
        if row["flags"] or row["completed"] != (p["intervals"] + 1) * len(LINES):
            raise ValueError(f"VLP1 incomplete transition trace for {row['name']}")
        for echo in (row["vi_before"], row["vi_after"]):
            if (echo[0], echo[2], echo[6], echo[7], echo[8], echo[9]) != (
                    0x13016, 320, 525, row["h_sync"], row["leap"] * 0x10001, 0):
                raise ValueError(f"VLP1 incorrect VI echo for {row['name']}")
        last = row["warmup"]["after"][2]
        for index, observed in enumerate(row["edges"]):
            target = LINES[index % len(LINES)]
            predecessor = target - 2 if target else 524
            a, b = observed["bracket"]
            if ((observed["before"][1] & 0x3fe, observed["after"][1] & 0x3fe) != (predecessor, target)
                    or not 0 < elapsed(b, a) < 256 or not 0 < elapsed(b, last) < 2200000):
                raise ValueError(f"VLP1 invalid transition to {target} for {row['name']}")
            last = b
        if p["version"] == 2 and row["name"] in CALIBRATIONS:
            if len(row["extra_192"]) != INTERVALS:
                raise ValueError(f"VLP1 incomplete extended calibration for {row['name']}")
            last = row["edges"][-len(LINES) + 1]["after"][2]
            for observed in row["extra_192"]:
                if ((observed["before"][1] & 0x3fe, observed["after"][1] & 0x3fe) != (190, 192)
                        or not 0 < elapsed(observed["after"][2], last) < 2200000):
                    raise ValueError(f"VLP1 invalid calibration edge for {row['name']}")
                last = observed["after"][2]


def fit_period(windows):
    intervals = ([Fraction(windows[j][0] - windows[i][1], j - i),
                  Fraction(windows[j][1] - windows[i][0], j - i)]
                 for i, j in combinations(range(len(windows)), 2))
    lo, hi = None, None
    for a, b in intervals:
        lo = a if lo is None else max(lo, a)
        hi = b if hi is None else min(hi, b)
    return [lo, hi]


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def band(a):
    return list(map(float, a)) if a else None


def analyze(row, intervals=INTERVALS):
    if row["flags"] or row["completed"] != (intervals + 1) * len(LINES):
        return None
    anchor = row["edges"][0]["bracket"][0]
    windows = [[[elapsed(t, anchor) for t in edge["bracket"]]
                for edge in row["edges"][i::len(LINES)]] for i in range(len(LINES))]
    anchor_windows = windows[1] + [[elapsed(t, anchor) for t in edge["bracket"]] for edge in row["extra_192"]]
    individual = [fit_period(anchor_windows if i == 1 else w) for i, w in enumerate(windows)]
    common = [max(w[0] for w in individual), min(w[1] for w in individual)]
    fit = common if common[0] <= common[1] else None
    # Fold each transition around the middle field. A constant period is
    # bounded separately by every transition's own series.
    def folded(w):
        weights = [intervals // 2 - i for i in range(len(w))]
        return [max(span[0] + min(d * p for p in fit) for d, span in zip(weights, w, strict=True)),
                min(span[1] + max(d * p for p in fit) for d, span in zip(weights, w, strict=True))]

    local = []
    for i, j in ((0, 1), (1, 2), (2, 3), (3, 4), (4, 5), (5, 6), (6, 7), (7, 8)):
        spans = [subtract(b, a) for a, b in zip(windows[i], windows[j], strict=True)]
        local.append(dict(lines=[LINES[i], LINES[j]], brackets=spans,
                          fitted=band(subtract(folded(windows[j]), folded(windows[i]))) if fit else None))
    anchor_intervals = [subtract(b, a) for a, b in zip(anchor_windows, anchor_windows[1:])]
    return dict(visit=row["visit"], name=row["name"], fixed_period=band(fit),
                period_by_edge={line: band(span) for line, span in zip(LINES, individual, strict=True)},
                field_intervals_at_192=anchor_intervals, field_total=subtract(windows[1][-1], windows[1][0]),
                extended_field_total=subtract(anchor_windows[-1], anchor_windows[0]),
                anchor_intervals=len(anchor_windows) - 1, wrap_and_ordinary_intervals=local)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="Check protocol and restoration guards")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if args.check:
            check(p)
        print(json.dumps(p | {"measurements": [analyze(row, p["intervals"]) for row in p["rows"]]}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
