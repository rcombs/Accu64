#!/usr/bin/env python3
"""Compare VRE1 CURRENT publication with the CONTROL offer and old beam."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_vi_publication import difference, read, point
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s71I")
ROW = Struct(">25I")
ARMS = ("neutral", "control-first", "stopped", "running")
ALT_LAGS = (0, 4, 8, 12, 16, 20, 28, 40, 120)


def valid_stamps(stamp):
    return (difference(stamp[1], stamp[0]) in (1, 2)
            and difference(stamp[2], stamp[0]) == 4
            and difference(stamp[4], stamp[3]) in (1, 2)
            and difference(stamp[5], stamp[3]) == 3
            and difference(stamp[3], stamp[2]) > 0)


def schedule(reverse):
    refs = [[(ARMS[2 + (i // 3) % 2], 2 * (i % 3) + side, 960 if i // 6 else 64, side, 0)
             for i in range(12)] for side in (0, 1)]
    cells = [(arm, phase, age, lag, lead)
             for age, lead, lags in [(64, 432, range(181)), (960, 432, range(0, 181, 12)),
                                    (64, 656, ALT_LAGS)]
             for lag in lags for phase in range(6) for arm in ARMS[:2]]
    plan = refs[0] + cells + refs[1]
    return plan[::-1] if reverse else plan


def decode(blob):
    mailbox = None
    if blob[:4] == b"ASMB":
        mailbox, blob = decode_mailbox(blob)
    header = HEADER.unpack_from(blob)
    magic, version, profile, stride, count, flags, origin, elapsed = header[:8]
    if (magic != b"VRE1" or version != 1 or profile not in (5, 6, 7, 8) or stride != ROW.size
            or len(blob) != HEADER.size + stride * count or header[12] != (2047 if profile < 7 else 3093)
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1234, profile, 0)):
        raise ValueError("invalid VRE1 capture")
    plan = schedule(not profile % 2)
    if count > len(plan):
        raise ValueError("too many VRE1 visits")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        arm, wanted, off_age, lag, lead = plan[i]
        edge = w[:2]
        current = read(w[10:17], origin)
        offer = read((*w[4:10], 2), origin) if lead else None
        ctrl = dict(open=w[17], close=w[18], value=w[19], open_half=w[20] & 1, close_half=w[20] >> 1)
        ctrl["clocks"] = 2 * difference(ctrl["close"], ctrl["open"]) + ctrl["close_half"] - ctrl["open_half"]
        row = dict(index=i, arm=arm, phase=wanted, off_age=off_age, sled=lag, lead=lead,
                   edge=edge, off_close=w[2], stopped=w[3], offer=offer, current=current,
                   control=ctrl, late=point(w[21:24]), flags=w[24])
        if lead and valid_stamps(w[4:10]) and valid_stamps(w[10:16]) and w[20] < 4:
            ref = offer["stamp"][2]
            half = offer["half"]
            op, close = current["stamp"][2:4]
            row["age_cpu"] = [2 * difference(op, ref) + current["half"] - half,
                              2 * difference(close, ref) + current["close_half"] - half]
            row["from_return_cpu"] = [a - offer["clocks"] for a in row["age_cpu"]]
            row["control_age_cpu"] = [2 * difference(ctrl["open"], ref) + ctrl["open_half"] - half,
                                      2 * difference(ctrl["close"], ref) + ctrl["close_half"] - half]
            row["offer_age"] = [difference(ref, edge[1]), difference(offer["stamp"][3], edge[0])]
        if valid_stamps(w[10:16]):
            row["beam_age"] = [difference(current["stamp"][2], edge[1]),
                               difference(current["stamp"][3], edge[0])]
        rows.append(row)
    return dict(profile=profile, count=count, expected=len(plan), flags=flags, origin=origin,
                elapsed=elapsed, horizontal=header[12], mailbox=mailbox,
                pcs=dict(disable=header[9], stopped=header[10], enable=header[11],
                         code=header[69], current=header[70], control=header[71]),
                saved=header[13:27], armed=header[27:41], restored=header[55:69], rows=rows)


def interval(rows, label, upper=1):
    old = [r[label][0] for r in rows if r["current"]["value"] & 0x3fe == 56]
    zero = [r[label][upper] for r in rows if r["current"]["value"] & 0x3fe == 0]
    return [max(old, default=None), min(zero, default=None)]


def summarize(packet):
    groups = defaultdict(list)
    matches = defaultdict(lambda: defaultdict(list))
    samples = [r for r in packet["rows"] if "age_cpu" in r and "beam_age" in r]
    for r in samples:
        geometry = r["off_age"], r["lead"]
        phase = r["offer"]["phase"]
        groups[(*geometry, r["arm"], phase)].append(r)
        key = (*geometry, phase, r["age_cpu"][0])
        matches[key][r["arm"]].append(r)
    comparisons = []
    for key, pair in sorted(matches.items()):
        for n, c in product(pair["neutral"], pair["control-first"]):
            comparisons.append(dict(age=key[:2], phase=key[2], launch_cpu=key[3],
                                    neutral=n["index"], control_first=c["index"],
                                    values=[r["current"]["value"] for r in (n, c)],
                                    control_minus_neutral_cpu=c["current"]["clocks"] - n["current"]["clocks"]))
    fits, inversions = [], []
    for (off, lead, arm, phase), rows in sorted(groups.items()):
        offer_cut = interval(rows, "age_cpu")
        issue_cut = interval(rows, "age_cpu", upper=0)
        if None not in issue_cut and issue_cut[0] >= issue_cut[1]:
            inversions.append(dict(off_age=off, lead=lead, arm=arm, enable_phase=phase,
                                   first_zero=[r["index"] for r in rows
                                               if r["age_cpu"][0] == issue_cut[1] and not r["current"]["value"] & 0x3fe],
                                   last_old=[r["index"] for r in rows
                                             if r["age_cpu"][0] == issue_cut[0] and r["current"]["value"] & 0x3fe == 56],
                                   issue_transition_cpu=issue_cut))
        fits.append(dict(off_age=off, lead=lead, arm=arm, enable_phase=phase,
                         visits=len(rows),
                         offer_to_latch_cpu=offer_cut,
                         offer_to_latch_master=[None if v is None else 2 * v for v in offer_cut],
                         return_to_latch_cpu=interval(rows, "from_return_cpu"),
                         issue_transition_cpu=issue_cut,
                         issue_ages_cpu=sorted({r["age_cpu"][0] for r in rows}),
                         beam_cutoff_count=interval(rows, "beam_age"),
                         values=dict(Counter(r["current"]["value"] for r in rows)),
                         read_cycles=dict(Counter(r["current"]["clocks"] for r in rows)),
                         control_cycles=dict(Counter(r["control"]["clocks"] for r in rows))))
    refs = [r for r in packet["rows"] if r["arm"] == "stopped" and not r["flags"]]
    running = [r for r in packet["rows"] if r["arm"] == "running" and not r["flags"]]
    running_bounds = [max((r["beam_age"][0] for r in running if r["current"]["value"] & 0x3fe == 56), default=None),
                      min((r["beam_age"][1] for r in running if r["current"]["value"] & 0x3fe == 58), default=None)]
    beam_bounds = [dict(off_age=off, lead=lead, arm=arm,
                        cutoff_count=interval([r for r in samples
                                               if (r["off_age"], r["lead"], r["arm"]) == (off, lead, arm)], "beam_age"))
                   for off, lead, arm in sorted({(r["off_age"], r["lead"], r["arm"]) for r in samples})]
    return dict(stopped_cutoff_count=interval(refs, "beam_age"), running_edge_count=running_bounds,
                beam_cutoff_count=beam_bounds, fits=fits, issue_inversions=inversions,
                matched=comparisons, changed=[r for r in comparisons if r["values"][0] != r["values"][1]])


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    packet = decode(args.input.read_bytes())
    packet["summary"] = summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    print(f'VRE1 /{packet["profile"]} {packet["count"]}/{packet["expected"]} flags={packet["flags"]:#x}')
    for name in ("stopped_cutoff_count", "running_edge_count"):
        print(name, packet["summary"][name])
    print("matched openings", len(packet["summary"]["matched"]), "changed", len(packet["summary"]["changed"]))
    if args.check and (packet["flags"] or packet["count"] != packet["expected"] or
                       any(r["flags"] for r in packet["rows"]) or not passing_result(packet["mailbox"])):
        raise SystemExit("VRE1 scope failed")


if __name__ == "__main__":
    main()
