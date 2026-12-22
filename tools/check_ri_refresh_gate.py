#!/usr/bin/env python3
"""Decode RFG1, retaining RI words and signed Count brackets."""
import argparse
import json
from pathlib import Path
import struct

import scope_mailbox


MAGIC = b"RFG1"
HEADER = struct.Struct(">15I")
VISIT = struct.Struct(">188I14i")
SAMPLES = 56
PERIOD = 986
BANK = 1 << 16
MODES = ("idle", "sham", "gate")
HEADER_NAMES = (
    "magic", "version", "profile", "used", "errors", "elapsed", "initial", "final",
    "h_sync", "leap", "control", "busy_start", "busy_end", "saved_h_sync", "saved_leap",
)


def span(values):
    return [min(values), max(values)] if values else None


def intersection(brackets):
    return [max(lo for lo, _ in brackets), min(hi for _, hi in brackets)] if brackets else None


def decode_visit(data, index):
    mode, bank, origin, first, open_at, close_at = data[:6]
    names = ("lo", "hi", "before", "after")
    opening = dict(zip(names, data[6:10]))
    closing = dict(zip(names, data[10:14]))
    used_bytes, stage = data[14:16]
    if used_bytes % 12 or used_bytes // 12 > SAMPLES or mode >= len(MODES):
        raise ValueError(f"invalid visit {index}")
    samples = [dict(zip(("lo", "hi", "word"), data[i:i + 3]))
               for i in range(16, 16 + used_bytes // 4, 3)]
    anchor_lo, nominal, seen, errors = data[184:188]
    edges = [[left["lo"], right["hi"], right["word"]]
             for left, right in zip(samples, samples[1:])
             if (left["word"] ^ right["word"]) & BANK]
    phases = {line: list(data[188 + 2 * (line + 2):190 + 2 * (line + 2)])
              for line in range(-2, 5) if seen & (1 << (line + 2))}
    pre = intersection([phase for line, phase in phases.items() if line <= 0])
    post = intersection([phase for line, phase in phases.items() if line > 0])
    shift = [post[0] - pre[1], post[1] - pre[0]] if pre and post else None
    return dict(index=index, mode=MODES[mode], bank=bool(bank), origin=origin,
                guard_width=(origin - anchor_lo) & 0xffffffff,
                nominal=nominal, first=first, open_at=open_at, close_at=close_at,
                open=opening, close=closing, stage=stage, errors=errors, samples=samples,
                edges=edges, phases=phases, phase_shift=shift,
                gate_parity=[int(bool(gate[field] & BANK))
                             for gate in (opening, closing) for field in ("before", "after")])


def decode(raw):
    if raw.startswith(scope_mailbox.MAILBOX_MAGIC):
        _, raw = scope_mailbox.decode(raw)
    if len(raw) < HEADER.size or raw[:4] != MAGIC:
        raise ValueError("expected an RFG1 payload")
    header = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw)))
    if header["version"] != 1 or header["profile"] not in (0, 1):
        raise ValueError("unsupported RFG1 version or profile")
    if len(raw) != HEADER.size + header["used"] * VISIT.size:
        raise ValueError("RFG1 row count does not match packet length")
    visits = [decode_visit(words, i)
              for i, words in enumerate(VISIT.iter_unpack(raw[HEADER.size:]))]
    return dict(header, visits=visits)


def summarize(packet):
    visits = packet["visits"]
    yield (f"profile {packet['profile']} visits {len(visits)} "
           f"errors {packet['errors']:#04x} elapsed {packet['elapsed']} Count")
    for mode in MODES:
        for open_at, close_at in ((246, 492), (246, 738), (738, 1232)):
            group = [v for v in visits if v["mode"] == mode and
                     (v["open_at"] - v["nominal"], v["close_at"] - v["nominal"]) == (open_at, close_at)]
            completed = [v for v in group if v["stage"] == 2]
            spans = [v["phase_shift"] for v in completed if v["phase_shift"]]
            observed = sorted({tuple(v["phases"]) for v in completed})
            missed = sorted({v["errors"] for v in group})
            first = [next(([lo - v["nominal"], hi - v["nominal"]]
                           for lo, hi, _ in v["edges"] if lo > v["close"]["hi"]), [])
                     for v in completed]
            yield (f"{mode:4} {open_at:4}–{close_at:4} Count "
                   f"visits {len(completed)}/{len(group)} errors {missed} lines {observed} "
                   f"shift {span([x for interval in spans for x in interval])} "
                   f"first after close {span([x for interval in first for x in interval])}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require the ROM's recorded checks to pass")
    args = parser.parse_args()
    try:
        packet = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(packet, indent=2))
    else:
        print("\n".join(summarize(packet)))
    expected = (1 + packet["profile"]) * 18
    return int(args.check and (packet["errors"] or len(packet["visits"]) != expected or
                               any(v["errors"] or v["stage"] != 2 for v in packet["visits"])))


if __name__ == "__main__":
    raise SystemExit(main())
