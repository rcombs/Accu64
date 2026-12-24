#!/usr/bin/env python3
"""Decode PDV1's paired PI delivery, VI origin and vertical-window measurements."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_train import HEADER_FIELDS, MODES, decode_arm, interval, signed, subtract, ticks, times
from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2451, 0x50445631
HEADER = Struct(">45I")
ROW = Struct(">186I")
ORIGINS = (0x1A4400, 0x4A4400)
ORIGIN_NAMES = ("same_region", "disjoint_region")
WINDOWS = (0x002501FF, 0x03FF0000)
WINDOW_NAMES = ("passing", "empty")
FIELDS = """placement window neutral_lo neutral_hi neutral_edge_lo neutral_edge_hi neutral_beam
          setup_lo setup_hi setup_edge_lo setup_edge_hi setup_beam
          origin_before vertical_before origin_after vertical_after""".split()
EVENTS = ("publication_or_vector", "recognition", "recognition_to_ack", "ack_to_clear",
          "ack_to_resume", "clear_to_resume", "resume_to_next", "offer_from_anchor")


def schedule(full):
    cells = list(product(range(2), range(2), range(2 if full else 1)))
    for visit in range(2 if full else 1):
        for placement, window, mode in cells[::1 if not visit else -1]:
            yield visit, placement, window, mode


def common(intervals):
    lo, hi = max(v[0] for v in intervals), min(v[1] for v in intervals)
    return [lo, hi] if lo <= hi else None


def separation(intervals):
    return max(0, max(v[0] for v in intervals) - min(v[1] for v in intervals))


def decode(raw):
    box = None
    if raw.startswith(b"ASMB"):
        box, raw = decode_mailbox(raw)
        if (box["id"], box["raw_magic"]) != (ID, "PDV1"):
            raise ValueError("expected the #2451 PDV1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated PDV1 header")
    w = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, w[:19], strict=True))
    visits = list(schedule(packet["full"]))
    if ((packet["magic"], packet["expected"], packet["stride"])
            != (MAGIC, len(visits), ROW.size) or packet["version"] not in (2, 3, 4, 5) or packet["full"] not in (0, 1)
            or packet["complete"] > packet["expected"] or len(raw) != HEADER.size + packet["complete"] * ROW.size
            or (box and box["parameter"] != packet["full"])):
        raise ValueError("incorrect PDV1 header or schedule length")
    grade = dict(zip(("kind", "value", "lower", "upper"), w[37:41], strict=True))
    if grade["kind"] in (3, 8):
        for field in ("value", "lower", "upper"):
            grade[field] = signed(grade[field])
    packet.update(mailbox=box, domain=w[19:23], vi=w[23:37], grade=grade,
                  origins=w[41:43], screen_hashes=w[43:45], rows=[])
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(FIELDS, words[:16], strict=True))
        a = decode_arm(words[16:])
        if (a["visit"], r["placement"], r["window"], a["mode"]) != visits[i]:
            raise ValueError(f"incorrect PDV1 order at train {i}")
        r.update(sequence=i, train=a, neutral_to_setup=interval(r["setup_lo"], r["setup_hi"],
                                                              r["neutral_lo"], r["neutral_hi"]))
        if a["complete"]:
            first = a["blocks"][0]
            r["setup_to_offer"] = interval(first["issue_lo"], first["issue_hi"], r["setup_lo"], r["setup_hi"])
        packet["rows"].append(r)
    return packet


def check(p, timing=False):
    if p["flags"] or p["complete"] != p["expected"] or (p["mailbox"] and p["mailbox"]["status"]):
        summary = [(r["sequence"], r["train"]["flags"]) for r in p["rows"]]
        raise ValueError(f"PDV1 flags {p['flags']:#x}, completed {p['complete']}/{p['expected']}, arms {summary}")
    if (p["origins"] != ORIGINS or p["domain"] != (0x40, 0x12, 7, 3) or p["dest"] != 0x1E8800
            or p["screen_hashes"][0] != p["screen_hashes"][1]):
        raise ValueError("unexpected PDV1 origin, destination or domain")
    neutral_line = 512 if p["version"] >= 3 and not p["full"] else 520
    for r in p["rows"]:
        a = r["train"]
        if (a["flags"] or a["complete"] != 4 or a["beam"] != 208 or r["setup_beam"] & 0x3fe != 522
                or r["neutral_beam"] & 0x3fe != neutral_line or r["origin_before"] != ORIGINS[r["placement"]]
                or r["vertical_before"] != WINDOWS[r["window"]] or r["origin_before"] != r["origin_after"]
                or r["vertical_before"] != r["vertical_after"] or a["source"] != p["source"]):
            raise ValueError(f"incorrect PDV1 train {r['sequence']}")
        if (p["version"] >= 5 or (p["version"] == 4 and not p["full"])) and ticks(a["edge_hi"], a["edge_lo"]) > 16:
            raise ValueError(f"wide VI compare aperture for PDV1 train {r['sequence']}")
    if timing:
        g = p["grade"]
        if g["kind"] != 8 or not g["lower"] <= g["value"] <= g["upper"]:
            raise ValueError(f"PDV1 timing result {g}")


def events(r):
    a = r["train"]
    return [times(a, b, i) for i, b in enumerate(a["blocks"][:a["complete"]])]


def differences(group, interaction=False):
    phases = [events(r) for r in group]
    first = common([a[0]["offer_from_anchor"] for a in phases])
    dwell = [r["setup_to_offer"] for r in group]
    settle = [r["neutral_to_setup"] for r in group]
    dwell_gap, settle_gap = separation(dwell), separation(settle)
    ri = [(r["train"]["ri_before"], r["train"]["ri_after"]) for r in group]
    result = dict(sequences=[r["sequence"] for r in group], first_opening=first,
                  setup_dwell=common(dwell), neutral_dwell=common(settle),
                  setup_gap=dwell_gap, neutral_gap=settle_gap,
                  matched_launch=first is not None and max(dwell_gap, settle_gap) <= 32, ri=ri, chunks=[])
    for i, samples in enumerate(zip(*phases, strict=True)):
        openings = [b["offer_from_anchor"] for b in samples]
        beams = [tuple(v & 0x3fe for v in b["beam"]) for b in samples]
        chunk = dict(chunk=i + 1, bytes=samples[0]["bytes"], openings=openings, beams=beams,
                     matched_opening=common(openings) if len(set(beams)) == 1 else None)
        for name in EVENTS:
            if not all(name in b for b in samples):
                continue
            series = [b[name] for b in samples]
            delta = subtract(series[0], series[1])
            if interaction:
                delta = subtract(delta, subtract(series[2], series[3]))
            chunk[name] = dict(bracket=delta, midpoint=sum(delta) / 2)
        result["chunks"].append(chunk)
    return result


def contrasts(p):
    rows = {(r["train"]["visit"], r["train"]["mode"], r["placement"], r["window"]): r
            for r in p["rows"] if not r["train"]["flags"] and r["train"]["complete"] == 4}
    for visit, mode in sorted({key[:2] for key in rows}):
        cells = [rows.get((visit, mode, place, window)) for place, window in product(range(2), repeat=2)]
        if any(r is None for r in cells):
            continue
        same_pass, same_empty, far_pass, far_empty = cells
        key = dict(visit=visit, mode=MODES[mode])
        for label, first, second in (
            ("passing_same_minus_disjoint", same_pass, far_pass),
            ("empty_same_minus_disjoint", same_empty, far_empty),
            ("same_passing_minus_empty", same_pass, same_empty),
            ("disjoint_passing_minus_empty", far_pass, far_empty),
        ):
            yield dict(key, comparison=label, **differences((first, second)))
        yield dict(key, comparison="origin_by_window", **differences((same_pass, far_pass, same_empty, far_empty), True))
        if mode:
            for cell in cells:
                held = rows.get((visit, 0, cell["placement"], cell["window"]))
                if held:
                    label = f"{ORIGIN_NAMES[cell['placement']]}/{WINDOW_NAMES[cell['window']]}"
                    yield dict(key, comparison="vector_minus_held", cell=label, **differences((cell, held)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check or args.check_timing:
            check(p, args.check_timing)
        p["contrasts"] = list(contrasts(p))
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
