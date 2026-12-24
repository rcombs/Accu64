#!/usr/bin/env python3
"""Decode BBS2 vertical-blank, visible and fetch-closed launch pairs."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import EDGE, LIVE, RESULT, count_delta, signed
from scope_mailbox import decode as decode_mailbox

MODES = ("vertical-blank", "visible", "fetch-closed")
PLACES = ("same-bank", "other-bank")
ARMS = ("parked", "live")
HEADER = Struct(">25I")
ROW = Struct(">42I")
FULL = list(product(range(3), (0, 3), range(3), range(2), range(2)))
COMPACT = [(mode, 0, gap, place, arm) for place, gap in ((0, 0), (0, 1), (1, 0))
           for arm in range(2) for mode in (1, 0)]


def plan(profile):
    if not profile:
        return [(0, *cell) for cell in COMPACT]
    return [(visit, *cell) for visit in ((1, 0) if profile == 6 else (0, 1))
            for cell in (reversed(FULL) if visit else FULL)]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["parameter"]) not in ((2840, 5), (2840, 6), (2868, 0)) or mailbox["status"]:
            raise ValueError("expected a BBS2 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated BBS2 header")
    (magic, version, profile, stride, count, expected, flags, elapsed, origin, budget, source, skip,
     rows, scanout, load_pc, control, vertical, same, other, *beam) = HEADER.unpack_from(data)
    if (magic, version, stride, budget, skip, rows) != (0x42425332, 1, ROW.size, 12000, 4088, 64):
        raise ValueError("unexpected BBS2 layout or descriptor")
    if profile not in (0, 5, 6) or other != same + 0x100000 or beam != [522, 0x6c02ec, 142, 0x6c02ec, 142, 0]:
        raise ValueError("unexpected scanout or ring arrangement")
    visits = plan(profile)
    if (expected != len(visits) or count > expected or len(data) != HEADER.size + count * stride
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("incorrect BBS2 schedule size")

    records = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        entry = dict(zip((*LIVE, *RESULT, "mode", "horizontal"), words[2 * len(EDGE):], strict=True))
        entry["before"] = dict(zip(EDGE, words[:len(EDGE)], strict=True))
        entry["after"] = dict(zip(EDGE, words[len(EDGE):2 * len(EDGE)], strict=True))
        place, arm = divmod(entry["arm"], 4)
        if (entry["visit"], entry["mode"], entry["phase"], entry["spacing"], place, arm) != visits[i]:
            raise ValueError(f"unexpected BBS2 arm at row {i}")
        mode = entry["mode"]
        entry.update(sequence=i, mode=MODES[mode], placement=PLACES[place], cpu=(same, other)[place],
                     arm=ARMS[arm], line=beam[mode * 2])
        entry["bytes_lo"] = signed(entry["bytes_lo"])
        entry["bytes_hi"] = signed(entry["bytes_hi"])
        if entry["loads"]:
            entry["opening_age"] = [count_delta(entry["open2"], entry[key]) for key in ("beam_hi", "beam_lo")]
            entry["offer_age"] = [count_delta(entry["offer"], entry["beam_hi"]),
                                  count_delta(entry["offer_hi"], entry["beam_lo"])]
            if entry["bytes_lo"] >= 0:
                entry["bytes_per_load"] = [entry[key] / entry["loads"] for key in ("bytes_lo", "bytes_hi")]
        records.append(entry)
    return dict(magic="BBS2", profile=profile, count=count, expected=expected, flags=flags,
                elapsed=elapsed, origin=origin, load_pc=load_pc, source=source, rows=rows, skip=skip,
                budget=budget, scanout=scanout, control=control, vertical=vertical,
                cpu_rings=dict(zip(PLACES, (same, other), strict=True)),
                lines={mode: beam[i * 2:i * 2 + 2] for i, mode in enumerate(MODES)},
                mailbox=mailbox, samples=records)


def contrast(reference, measured):
    def overlap(key):
        return max(reference[key][0], measured[key][0]) <= min(reference[key][1], measured[key][1])

    ri = [reference[edge]["ri"] ^ measured[edge]["ri"] for edge in ("before", "after")]
    result = dict(reference=reference["sequence"], measured=measured["sequence"],
                  matched=overlap("opening_age") and overlap("offer_age") and all(word & ~0x10000 == 0 for word in ri),
                  ri_xor=ri, loads=measured["loads"] - reference["loads"])
    if "bytes_per_load" in measured and "bytes_per_load" in reference:
        result["bytes"] = [measured["bytes_lo"] - reference["bytes_hi"],
                           measured["bytes_hi"] - reference["bytes_lo"]]
        result["bytes_per_load"] = [measured["bytes_per_load"][0] - reference["bytes_per_load"][1],
                                    measured["bytes_per_load"][1] - reference["bytes_per_load"][0]]
    return result


def compare(packet):
    groups = defaultdict(dict)
    for entry in packet["samples"]:
        if not entry["loads"]:
            continue
        key = tuple(entry[k] for k in ("visit", "phase", "mode", "placement", "spacing"))
        groups[key][entry["arm"]] = entry
    for (visit, phase, mode, place, gap), group in sorted(groups.items()):
        if len(group) != len(ARMS):
            continue
        parked, live = (group[arm] for arm in ARMS)
        context = dict(visit=visit, phase=phase, mode=mode, placement=place, spacing=gap)
        pair = contrast(parked, live)
        yield dict(context, comparison="live-minus-parked", **pair)
        if gap and (previous := groups.get((visit, phase, mode, place, gap - 1), {}).get("live")):
            yield dict(context, comparison="live-minus-previous-gap", **contrast(previous, live))
        if mode != MODES[0]:
            blank = groups.get((visit, phase, MODES[0], place, gap), {})
            if len(blank) == len(ARMS):
                differences = {arm: contrast(blank[arm], group[arm]) for arm in ARMS}
                for arm, delta in differences.items():
                    yield dict(context, comparison="mode-minus-blank", arm=arm, **delta)
                yield dict(context, comparison="live-minus-parked-then-minus-blank",
                           matched=all(d["matched"] for d in (*differences.values(), pair, contrast(blank["parked"], blank["live"]))),
                           loads=differences["live"]["loads"] - differences["parked"]["loads"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        p["pairs"] = list(compare(p))
        if args.summary:
            del p["samples"]
        print(json.dumps(p))
        if args.check and (p["flags"] or p["count"] != p["expected"] or not passing_result(p["mailbox"])):
            raise ValueError(f"BBS2 flags {p['flags']:#x}, completed {p['count']}/{p['expected']}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
