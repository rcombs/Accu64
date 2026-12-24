#!/usr/bin/env python3
"""Decode BBF1 short CPU prefixes around the first contested VI fetch."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import EDGE, LIVE, RESULT, count_delta, signed
from check_rsp_beam_release import MODES
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">19I")
ROW = Struct(">47I")
SHIFT_ROW = Struct(">48I")
ARMS = ("parked", "live")
PREFIXES = range(1, 25)
HORIZONTAL_OFFSETS = (-24, -12, -6, 0, 6, 12, 24)
REGISTER_STEPS = 8


def schedule(profile):
    cells = list(product((1, 2), (0, 3), (2, 1), PREFIXES, (0, 1)))
    for visit in ((0, 1) if profile == 15 else (1, 0)):
        for cell in (reversed(cells) if visit else cells):
            yield (visit, *cell)


def horizontal_schedule(profile):
    cuts = [*product(range(1, 4), (0, 1)), (REGISTER_STEPS, 1)]
    cells = [(2 if offset is None else 1, phase, 2, prefix, arm, offset)
             for phase in (0, 3) for offset in (*HORIZONTAL_OFFSETS, None) for prefix, arm in cuts]
    for visit in ((0, 1) if profile == 17 else (1, 0)):
        for cell in (reversed(cells) if visit else cells):
            yield (visit, *cell)


def aperture(start, end, early, late):
    return [count_delta(start, late), count_delta(end, early)]


def position(cursor, source, length):
    width, stride = (length & 0xfff) + 1, (length >> 20) + (length & 0xfff) + 1
    row, offset = divmod(cursor - source, stride)
    return row * width + offset


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 2840 or mailbox["status"]:
            raise ValueError("expected a completed #2840 first fetch mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated BBF1 header")
    (magic, version, stride, profile, count, expected, flags, elapsed, origin, line, load_pc,
     load, scanout, source, skip, length, control, vertical, horizontal) = HEADER.unpack_from(data)
    shifted = version == 2
    layout = SHIFT_ROW if shifted else ROW
    if (magic, version, stride, line) != (0x42424631, 2 if shifted else 1, layout.size, 142) or (
            profile not in ((17, 18) if shifted else (15, 16))):
        raise ValueError("unexpected BBF1 layout")
    visits = list(horizontal_schedule(profile) if shifted else schedule(profile))
    if (expected != len(visits) or count > expected or len(data) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("incorrect BBF1 schedule size")
    samples = []
    fields = (*LIVE, *RESULT, "prefix", "mode", "close0", "close1", "close2", "cycles", "pre_age")
    for index, words in enumerate(layout.iter_unpack(data[HEADER.size:])):
        row = dict(zip(fields, words[2 * len(EDGE):47], strict=True))
        if tuple(row[k] for k in ("visit", "mode", "phase", "spacing", "prefix", "arm")) != visits[index][:6]:
            raise ValueError(f"unexpected BBF1 arm at row {index}")
        if shifted:
            offset = visits[index][6]
            expected_h = 0 if offset is None else horizontal + offset * 0x10001
            if not row["flags"] and words[-1] != expected_h:
                raise ValueError(f"unexpected VI horizontal readback at row {index}")
            row.update(offset=offset, horizontal=words[-1], register_delay=row["prefix"] == REGISTER_STEPS)
        row.update(index=index, mode=MODES[row["mode"] - 1], arm=ARMS[row["arm"]],
                   before=dict(zip(EDGE, words[:len(EDGE)], strict=True)),
                   after=dict(zip(EDGE, words[len(EDGE):2 * len(EDGE)], strict=True)),
                   bytes_lo=signed(row["bytes_lo"]), bytes_hi=signed(row["bytes_hi"]))
        if row["loads"] and row["cycles"]:
            row["opening"] = aperture(row["open2"], row["open2"], row["beam_lo"], row["beam_hi"])
            row["offer_age"] = aperture(row["offer"], row["offer_hi"], row["beam_lo"], row["beam_hi"])
            for edge in ("before", "after"):
                sample = row[edge]
                sample["age"] = aperture(sample["lo"], sample["hi"], row["offer"], row["offer_hi"])
                if row["arm"] == "live" and not row["flags"]:
                    sample["published_bytes"] = [position(sample[k], source, length) for k in ("dram_lo", "dram_hi")]
        samples.append(row)
    return dict(magic="BBF1", version=version, profile=profile, count=count, expected=expected, flags=flags,
                elapsed=elapsed, origin=origin, line=line, load_pc=load_pc, load=load, scanout=scanout,
                source=source, skip=skip, length=length, control=control, vertical=vertical,
                horizontal=dict(zip(MODES, (horizontal, 0), strict=True)), mailbox=mailbox, samples=samples)


def overlap(intervals):
    return [max(x[0] for x in intervals), min(x[1] for x in intervals)]


def settings_match(rows):
    return all(len({r[edge]["ri"] & ~0x10000 for r in rows}) == 1 for edge in ("before", "after"))


def contrast(vp, vl, cp, cl):
    rows = (vp, vl, cp, cl)
    opening = overlap([r["opening"] for r in rows])
    offer = overlap([r["offer_age"] for r in (vl, cl)])
    start = overlap([r["before"]["published_bytes"] for r in (vl, cl)])
    parked_excess = vp["cycles"] - cp["cycles"]
    live_excess = vl["cycles"] - cl["cycles"]
    return dict(matched=settings_match(rows) and all(lo <= hi for lo, hi in (opening, offer, start)),
                opening=opening, offer_age=offer, start_bytes=start, rows=[r["index"] for r in rows],
                parked_excess=parked_excess, live_excess=live_excess, interaction=live_excess - parked_excess,
                visible_cut=vl["after"]["published_bytes"], closed_cut=cl["after"]["published_bytes"],
                visible_cut_age=vl["after"]["age"], closed_cut_age=cl["after"]["age"])


def contrasts(samples):
    groups = defaultdict(dict)
    for row in samples:
        if not row["flags"] and "opening" in row:
            key = tuple(row[k] for k in ("visit", "phase", "spacing", "prefix"))
            groups[key][row["mode"], row["arm"]] = row
    for (visit, phase, gap, prefix), cells in sorted(groups.items()):
        if len(cells) != 4:
            continue
        yield dict(visit=visit, phase=phase, gap=gap, prefix=prefix,
                   **contrast(*(cells[cell] for cell in product(MODES, ARMS))))


def horizontal_contrasts(samples):
    groups = defaultdict(dict)
    for row in samples:
        if not row["flags"] and "opening" in row and not row["register_delay"]:
            key = row["visit"], row["phase"], row["prefix"]
            groups[key][row["offset"], row["arm"]] = row
    for (visit, phase, prefix), cells in sorted(groups.items()):
        for offset in HORIZONTAL_OFFSETS:
            keys = [(window, arm) for window in (offset, None) for arm in ARMS]
            if all(key in cells for key in keys):
                yield dict(visit=visit, phase=phase, gap=2, prefix=prefix, offset=offset,
                           **contrast(*(cells[key] for key in keys)))


def cursor_lags(samples, pairs):
    """Prove a lag only when the visible snapshot is later than the closed one."""
    groups = defaultdict(list)
    for pair in pairs:
        if pair["matched"]:
            groups[pair["visit"], pair["phase"], pair["gap"]].append(pair)
    for (visit, phase, gap), cells in groups.items():
        for visible in cells:
            active = samples[visible["rows"][1]]
            earlier = []
            for closed in cells:
                quiet = samples[closed["rows"][3]]
                start = overlap([r["before"]["published_bytes"] for r in (active, quiet)])
                offer = overlap([r["offer_age"] for r in (active, quiet)])
                opening = overlap([r["opening"] for r in (active, quiet)])
                late = active["after"]["age"][0] >= quiet["after"]["age"][1]
                lag = quiet["after"]["published_bytes"][0] - active["after"]["published_bytes"][1]
                if late and lag > 0 and settings_match((active, quiet)) and all(
                        lo <= hi for lo, hi in (start, offer, opening)):
                    earlier.append((lag, closed["prefix"], quiet["index"]))
            if earlier:
                lag, prefix, index = max(earlier)
                yield dict(visit=visit, phase=phase, gap=gap, visible_prefix=visible["prefix"],
                           closed_prefix=prefix, minimum_lag_bytes=lag,
                           rows=[active["index"], index])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    shifted = p["version"] == 2
    if shifted:
        p["contrasts"] = list(horizontal_contrasts(p["samples"]))
    else:
        p["contrasts"] = list(contrasts(p["samples"]))
        p["cursor_lags"] = list(cursor_lags(p["samples"], p["contrasts"]))
    if args.json:
        print(json.dumps(p, indent=2))
    else:
        print(f"BBF1 #{p['profile']:x}: {p['count']}/{p['expected']} rows, flags {p['flags']:#x}, LW {p['load_pc']:#x}")
        keys = ("visit", "phase", "gap", "prefix", *(("offset",) if shifted else ()), "matched",
                "parked_excess", "live_excess", "interaction", "visible_cut", "closed_cut")
        print(" ".join(keys))
        for pair in p["contrasts"]:
            print(*(pair[k] for k in keys))
        if not shifted:
            print(f"{len(p['cursor_lags'])} visible cuts lag behind an earlier H-closed cursor bracket")
    if args.check and (p["flags"] or p["count"] != p["expected"] or
                       any(r["flags"] for r in p["samples"]) or not passing_result(p["mailbox"])):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
