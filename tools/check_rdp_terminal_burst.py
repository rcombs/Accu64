#!/usr/bin/env python3
"""Decode TEB1 and compare matched mapped-list END alignments."""

import argparse
import json
from pathlib import Path
import struct

from scope_mailbox import decode as decode_mailbox, publication_scope_matches

OFFSETS = (0x640, 0x648, 0x650, 0x6e0, 0x6e8, 0x6f0)
HEADER = struct.Struct(">20I")
ROW = struct.Struct(">27I")
SAMPLE = struct.Struct(">20I")
EVENT = struct.Struct(">13I")
EVENTS = 64
STRIDE = ROW.size + SAMPLE.size + EVENTS * EVENT.size
MODES = ("current", "irq")


def signed(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def relative(bounds, anchor):
    return [signed(bounds[0], anchor[1]), signed(bounds[1], anchor[0])]


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def intersect(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode(raw):
    if raw.startswith(b"ASMB"):
        mb, raw = decode_mailbox(raw)
        if not publication_scope_matches(mb, 25):
            raise ValueError("expected a #1510 Terminal END phase mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("short TEB1 header")
    h = dict(zip(
        "magic version completed flags count stride page list_bytes sampler live color depth "
        "texture scan phase age step limit mode draw_back".split(), HEADER.unpack_from(raw), strict=True))
    if (h["magic"], h["version"], h["count"], h["stride"], h["draw_back"]) != (
            0x54454231, 1, 48, STRIDE, 568):
        raise ValueError("invalid TEB1 header")
    if h["completed"] > h["count"] or len(raw) != HEADER.size + h["completed"] * STRIDE:
        raise ValueError("TEB1 packet size disagrees with visit count")
    rows = []
    for i in range(h["completed"]):
        offset = HEADER.size + i * STRIDE
        row = dict(zip(
            "visit phase extra observer flags bytes command_hash draw_hash color_hash depth_hash pixels "
            "guards ri_before ri_after sp_before sp_after start end current status pending ack vi_control "
            "vi_origin vi_width h_start v_start".split(), ROW.unpack_from(raw, offset), strict=True))
        visit, ordinal = divmod(i, 24)
        if visit:
            ordinal = 23 - ordinal
        if (row["visit"], row["phase"], row["extra"], row["observer"]) != (
                visit, ordinal // 4, ordinal // 2 % 2, ordinal % 2):
            raise ValueError(f"unexpected TEB1 visit at row {i}")
        row["offset"] = OFFSETS[row["phase"]]
        row["end_offset"] = row["offset"] + 8 * row["extra"]
        row["observer_name"] = MODES[row["observer"]]
        s = dict(zip(
            "start end port mask target previous beam edge_lo edge_hi offer_lo offer_hi polls used "
            "beam_end_lo beam_end beam_end_hi accepted_end status close reserved".split(),
            SAMPLE.unpack_from(raw, offset + ROW.size), strict=True))
        if s["used"] > EVENTS:
            raise ValueError(f"extra TEB1 events in row {i}")
        row["sample"] = s
        offer = (s["offer_lo"], s["offer_hi"])
        row["phase_bracket"] = relative(offer, (s["edge_lo"], s["edge_hi"]))
        events = []
        for j in range(s["used"]):
            record = dict(zip(
                ("before_lo before_hi before before_status lo hi value status status_hi gate before_status_hi "
                 "before_status_any before_status_all").split(),
                EVENT.unpack_from(raw, offset + ROW.size + SAMPLE.size + j * EVENT.size), strict=True))
            record["bracket"] = relative((record["lo"], record["hi"]), offer)
            record["status_bracket"] = relative((record["hi"], record["status_hi"]), offer)
            record["transition"] = relative((record["before_lo"] if j else offer[0], record["hi"]), offer)
            if not row["observer"]:
                record["remaining"] = s["end"] - record["value"]
            events.append(record)
        row["events"] = events
        if events and events[-1]["value"] & s["mask"] == s["target"]:
            row["endpoint"] = events[-1]["transition"]
        if not row["observer"]:
            row["plateaus"] = cursor_plateaus(events, offer)
            row["landmarks"] = draw_landmarks(events, s["end"], row["extra"], h["draw_back"])
        rows.append(row)
    return h, rows


def cursor_plateaus(events, offer):
    plateaus = []
    for event in events:
        if plateaus:
            previous = plateaus[-1]
            previous["last"] = relative((event["before_lo"], event["before_hi"]), offer)
            previous["dwell_min"] = max(0, previous["last"][0] - previous["first"][1])
            previous["last_status"] = dict(raw=event["before_status"], bracket=relative(
                (event["before_hi"], event["before_status_hi"]), offer))
            previous["status_any"] = event["before_status_any"]
            previous["status_all"] = event["before_status_all"]
        plateaus.append(dict(remaining=event["remaining"], arrival=event["transition"],
                             first=event["bracket"], dwell_min=0,
                             first_status=dict(raw=event["status"], bracket=event["status_bracket"])))
    return plateaus


def draw_landmarks(events, end, extra, draw_back):
    start = end - draw_back - extra * 8
    targets = [(f"draw-{i + 1}", start + 160 * i) for i in range(3)]
    targets += [("after-draws", start + 480), ("before-fullsync", end - 8)]
    return {
        name: next((dict(transition=e["transition"], sampled_remaining=e["remaining"])
                    for e in events if e["value"] >= target), None)
        for name, target in targets
    }


def comparisons(rows):
    by_arm = {(r["visit"], r["observer"], r["offset"], r["extra"]): r
              for r in rows if "endpoint" in r and not r["flags"]}
    result = []
    for (visit, observer, offset, extra), row in by_arm.items():
        references = []
        if offset != OFFSETS[0]:
            references.append(("placement", observer, OFFSETS[0], extra))
        if extra:
            references.append(("extra-nop-same-start", observer, offset, 0))
            if offset + 8 in OFFSETS:
                references.append(("extra-nop-same-end", observer, offset + 8, 0))
        if observer:
            references.append(("irq-minus-current", 0, offset, extra))
        for kind, other_observer, other_offset, other_extra in references:
            control = by_arm.get((visit, other_observer, other_offset, other_extra))
            if control is None:
                continue
            phase = intersect(row["phase_bracket"], control["phase_bracket"])
            if row["sample"]["beam"] != control["sample"]["beam"]:
                phase = None
            result.append(dict(kind=kind, visit=visit, observer=MODES[observer], offset=offset, extra=extra,
                               control_observer=MODES[other_observer], control_offset=other_offset,
                               control_extra=other_extra, launch_intersection=phase,
                               delta=difference(row["endpoint"], control["endpoint"])))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--require-complete", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reports = []
    failed = False
    for packet in args.packets:
        header, rows = decode(packet.read_bytes())
        pairs = comparisons(rows)
        clean = sum(not r["flags"] and "endpoint" in r for r in rows)
        matched = sum(p["launch_intersection"] is not None for p in pairs)
        failed |= bool(header["flags"]) or clean != header["count"]
        if args.json:
            reports.append(dict(path=str(packet), header=header, rows=rows, comparisons=pairs))
        else:
            print(f'{packet}  {clean}/{header["count"]} clean visits, '
                  f'{matched}/{len(pairs)} matched pairs, flags {header["flags"]:#x}')
    if args.json:
        print(json.dumps(reports, indent=2))
    return int(args.require_complete and failed)


if __name__ == "__main__":
    raise SystemExit(main())
