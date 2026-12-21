#!/usr/bin/env python3
"""Decode the RVB1 video and refresh brackets retained by Accu64 #2493."""

import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">4s14I")
VISITS = {1: struct.Struct(">201I"), 2: struct.Struct(">204I")}
EVENTS = {
    1: "bank-initial", 2: "beam-initial", 3: "bank", 4: "beam",
    5: "blank", 6: "enable",
}
PERIOD = 2979


def ticks(end, start):
    return (end - start + (1 << 31)) % (1 << 32) - (1 << 31)


def phase_train(edges, blank):
    """Project from the pre-store BANK brackets and report signed residuals."""
    before = [row for row in edges if row["hi"] <= blank["lo"]]
    if len(before) < 2:
        return None
    origin = before[-1]["hi"]
    windows = []
    for row in before:
        slot = round((row["hi"] - origin) / PERIOD)
        windows.append((row["lo"] - slot * PERIOD + 2 * slot,
                        row["hi"] - slot * PERIOD - 2 * slot))
    opening = max(lo for lo, _ in windows)
    closing = min(hi for _, hi in windows)
    if opening > closing:
        return {"origin": None, "edges": []}
    changes = []
    for slot, row in enumerate(edges, 1 - len(before)):
        delta = slot * PERIOD
        uncertainty = 2 * abs(slot)
        changes.append(dict(
            slot=slot, phase=[row["lo"] - closing - delta - uncertainty,
                              row["hi"] - opening - delta + uncertainty],
            edge=[row["lo"], row["hi"]], bank=(row["value"] >> 16) & 1,
        ))
    return {"origin": [opening, closing], "edges": changes}


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("truncated RVB1 header")
    (magic, version, profile, count, errors, elapsed, initial_ri, final_ri, control,
     h_start, v_start, h_sync, v_sync, leap, code) = HEADER.unpack_from(raw)
    row_size = VISITS.get(version)
    if (magic != b"RVB1" or row_size is None or profile > 1 or count > (14 if profile else 4)
            or len(raw) != HEADER.size + count * row_size.size):
        raise ValueError("invalid RVB1 header or length")
    visits = []
    for words in row_size.iter_unpack(raw[HEADER.size:]):
        start, target, delay, resume, blank, used, stage = words[:7]
        if used > 48:
            raise ValueError("invalid RVB1 event count")
        data = [words[i:i+4] for i in range(7, 7 + 4 * used, 4)]
        if any(kind not in EVENTS for kind, *_ in data):
            raise ValueError("unknown RVB1 event kind")
        anchor = next((hi for kind, value, _, hi in data if kind == 4 and value & 0x3fe == target), None)
        origin = anchor if anchor is not None else data[0][2] if data else 0
        events = [dict(kind=EVENTS[kind], value=value, lo=ticks(lo, origin), hi=ticks(hi, origin))
                  for kind, value, lo, hi in data]
        edges = [row for row in events if row["kind"] == "bank"]
        blank_event = next((row for row in events if row["kind"] == "blank"), None)
        readback, visit_errors = words[199:201]
        visit_leap = words[203] if version == 2 else leap
        visits.append(dict(start=start, target=target, delay=delay, resume=resume, blank_control=blank,
                           stage=stage, anchor=anchor, events=events, readback=readback, errors=visit_errors,
                           leap=visit_leap, control_echo=words[201:203],
                           bank_phase=phase_train(edges, blank_event) if blank_event else None))
    return dict(profile=profile, elapsed=elapsed, errors=errors, initial_ri=initial_ri, final_ri=final_ri,
                control=control, h_start=h_start, v_start=v_start, h_sync=h_sync, v_sync=v_sync, leap=leap,
                code=code, visits=visits)


def summarize(packet):
    print(f"guest mask {packet['errors']:#x}, elapsed {packet['elapsed']} Count")
    print("visit target change delay  blank bracket   enable bracket  RI BANK slot:phase")
    for i, visit in enumerate(packet["visits"]):
        stores = {row["kind"]: [row["lo"], row["hi"]] for row in visit["events"]
                  if row["kind"] in ("blank", "enable")}
        change = "blank" if not visit["blank_control"] else "hold"
        blank = str(stores.get("blank", "-"))
        enable = str(stores.get("enable", "-"))
        phases = (visit["bank_phase"] or {}).get("edges", [])
        phase_text = " ".join(f"{e['slot']}:{e['phase'][0]}…{e['phase'][1]}" for e in phases)
        print(f"{i:>5} {visit['target']:>6} {change:>6} {visit['delay']:>5} "
              f"{blank:>13} {enable:>16}  {phase_text}  errors={visit['errors']:#x}")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (ValueError, OSError) as exc:
        cli.exit(1, f"{exc}\n")
    summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    return int(bool(packet["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
