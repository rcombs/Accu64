#!/usr/bin/env python3
"""Decode PDP1 and compare held third-transfer prefixes at matched openings."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_origin import FIELDS, common, separation
from check_pi_delivery_train import HEADER_FIELDS, decode_arm, interval, signed, subtract
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">49I")
ROW = Struct(">201I")
TEST_ID = 2451
PREFIXES = tuple((0, n) for n in range(1, 33)) + ((1, 16), (1, 24), (1, 32))
CELLS = [(place, window, length) for window, length in PREFIXES for place in range(2)]
RI_FIELDS = ("lo", "hi", "before", "after", "beam")


def band(later, earlier):
    return interval(*later, *earlier)


def anchors(row):
    train = row["train"]
    first, second, third, _ = train["blocks"]
    vi = (train["edge_lo"], train["edge_hi"])
    rise = (row["rise"]["lo"], row["rise"]["hi"])
    prev = (second["raw_lo"], second["raw_hi"])
    issue = (third["issue_lo"], third["issue_hi"])
    phases = {f"offer_{i + 1}_from_vi": band((block["issue_lo"], block["issue_hi"]), vi)
              for i, block in enumerate((first, second, third))}
    phases.update(vi_from_bank=band(vi, rise), prev_from_vi=band(prev, vi),
                  prev_from_bank=band(prev, rise), third_from_bank=band(issue, rise),
                  third_from_prev=band(issue, prev))
    beams = [(block["beam_before"] & 0x3fe, block["beam_after"] & 0x3fe)
             for block in (first, second, third)]
    return phases, beams


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST_ID, 2, 0):
            raise ValueError("Expected a #2451 parameter-2 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PDP1 header")
    h = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_FIELDS, h[:19], strict=True))
    schedule = [(visit, *cell) for visit in range(2) for cell in (CELLS if not visit else reversed(CELLS))]
    if ((p["magic"], p["version"], p["full"], p["stride"]) != (0x50445031, 1, 2, ROW.size)
            or p["expected"] != len(schedule) or p["complete"] > p["expected"]
            or len(raw) != HEADER.size + p["complete"] * ROW.size):
        raise ValueError("Invalid PDP1 packet size or version")
    p.update(mailbox=mailbox, domain=h[19:23], vi=h[23:37], origins=h[41:43], screen_hashes=h[43:45],
             grade=dict(zip(("kind", "value", "lower", "upper"), (signed(v) for v in h[37:41]), strict=True)),
             matched=h[45:49], rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, words[:16], strict=True))
        a = decode_arm(words[16:186])
        if ((a["visit"], r["placement"], r["window"], words[200]) != schedule[i] or a["mode"] != 0):
            raise ValueError(f"Unexpected PDP1 visit at row {i}")
        r.update(train=a, fall=dict(zip(RI_FIELDS, words[186:191], strict=True)),
                 rise=dict(zip(RI_FIELDS, words[191:196], strict=True)),
                 post=dict(zip(("lo", "hi", "word", "beam"), words[196:200], strict=True)), prefix=words[200])
        if a["complete"] == 4 and not a["flags"]:
            r["phases"], r["beams"] = anchors(r)
            first = a["blocks"][0]
            r["setup_dwell"] = interval(first["issue_lo"], first["issue_hi"], r["setup_lo"], r["setup_hi"])
            r["neutral_dwell"] = interval(r["setup_lo"], r["setup_hi"], r["neutral_lo"], r["neutral_hi"])
            b = a["blocks"][2]
            r["duration"] = interval(b["raw_lo"], b["raw_hi"], b["issue_lo"], b["issue_hi"])
        p["rows"].append(r)
    return p


def matches(packet):
    result = []
    for a, b in zip(packet["rows"][::2], packet["rows"][1::2]):
        if "phases" not in a or "phases" not in b:
            continue
        same, far = (b, a) if a["placement"] else (a, b)
        phases = {name: common((value, far["phases"][name])) for name, value in same["phases"].items()}
        same_beams = same["beams"] == far["beams"]
        same_bank = same["rise"]["after"] == far["rise"]["after"]
        dwell_gap = max(separation((same[key], far[key])) for key in ("setup_dwell", "neutral_dwell"))
        matched = same_beams and same_bank and dwell_gap <= 32 and all(v is not None for v in phases.values())
        result.append(dict(visit=a["train"]["visit"], prefix=a["prefix"], window=a["window"], matched=matched,
                           same_beams=same_beams, same_bank=same_bank, dwell_gap=dwell_gap, phases=phases,
                           beams=same["beams"] if same_beams else None, bank=same["rise"]["after"],
                           durations=(same["duration"], far["duration"]),
                           delta=subtract(same["duration"], far["duration"]) if matched else None))
    return result


def steps(pairs):
    groups = {}
    for p in pairs:
        if p["matched"]:
            groups[p["visit"], p["window"], p["prefix"]] = p
    for (visit, window, prefix), p in groups.items():
        previous = groups.get((visit, window, prefix - 1))
        if previous and previous["beams"] == p["beams"] and previous["bank"] == p["bank"]:
            phase = {name: common((value, previous["phases"][name])) for name, value in p["phases"].items()}
            if all(v is not None for v in phase.values()):
                yield dict(visit=visit, window=window, prefix=prefix, phases=phase,
                           change=subtract(p["delta"], previous["delta"]))


def interactions(pairs):
    groups = {(p["visit"], p["window"], p["prefix"]): p for p in pairs if p["matched"]}
    for (visit, window, prefix), passing in groups.items():
        empty = groups.get((visit, 1, prefix)) if window == 0 else None
        if empty and empty["beams"] == passing["beams"] and empty["bank"] == passing["bank"]:
            phase = {name: common((value, empty["phases"][name])) for name, value in passing["phases"].items()}
            if all(v is not None for v in phase.values()):
                yield dict(visit=visit, prefix=prefix, phases=phase, delta=subtract(passing["delta"], empty["delta"]))


def check(p, pairs):
    if p["flags"] or p["complete"] != p["expected"] or not all(not r["train"]["flags"] for r in p["rows"]):
        raise ValueError(f"PDP1 flags {p['flags']:#x}, completed {p['complete']}/{p['expected']}")
    if not p["grade"]["lower"] <= p["grade"]["value"] <= p["grade"]["upper"] or p["grade"]["kind"] != 8:
        raise ValueError(f"PDP1 timing grade {p['grade']}")
    masks = [0] * 4
    for a in pairs:
        if a["matched"]:
            masks[2 * a["visit"] + a["window"]] |= 1 << (a["prefix"] - 1)
    if tuple(masks) != p["matched"]:
        raise ValueError("PDP1 matched masks disagree with the recorded phases")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        p = decode(path.read_bytes())
        pairs = matches(p)
        if args.check:
            check(p, pairs)
        changes = list(steps(pairs))
        controls = list(interactions(pairs))
        if args.json:
            print(json.dumps(dict(path=str(path), **p, pairs=pairs, steps=changes, interactions=controls)))
        else:
            print(f"{path}: {p['complete']}/{p['expected']} trains, flags {p['flags']:#x}")
            for a in pairs:
                print(a['visit'], ('passing', 'empty')[a['window']], a['prefix'], a['durations'],
                      a['delta'] if a['matched'] else 'unmatched')
            for a in changes:
                print(f"step to {a['prefix']} (visit {a['visit']}, window {a['window']}): {a['change']}")
            for a in controls:
                print(f"origin-by-window at {a['prefix']} (visit {a['visit']}): {a['delta']}")


if __name__ == "__main__":
    main()
