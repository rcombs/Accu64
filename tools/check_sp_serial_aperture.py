#!/usr/bin/env python3
"""Decode SPS1 shifted neutral PIF write cuts, register taps and replies."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

try:
    from .check_ri_anchor_service import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_ri_anchor_service import passing_result
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">35I")
ROW = struct.Struct(">8B26I")
PROBE = struct.Struct(">4I")
PERIOD = 96
TIMING_MATCH = 8
MASK = 0xffffffff
REPLY, STATUS, INTERRUPT, READ_CUT, OFFER, TRANSLATED_REPLY, TRANSLATED_CUT = range(7)
KINDS = ("reply", "SI_STATUS", "MI.SI", "read cut", "SW PC cut", "shifted reply", "shifted SW PC cut")
PLACES = ("cached", "imem")


def half(stamp):
    return (stamp[1] - stamp[0] - 1) & MASK


def span(first, last, start=0):
    return 2 * ((last[0] - first[start]) & MASK) + half(last) - half(first)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated SPS1 aperture header")
    header = HEADER.unpack_from(data)
    magic, version, profile, expected, count, flags, stride, origin = header[:8]
    appendix = HEADER.size + count * ROW.size
    if (magic != 0x53505331 or version != 5 or profile not in (8, 9) or stride != ROW.size
            or not 0 <= count <= expected or len(data) != appendix + PROBE.size * count
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4066, profile, 0)):
        raise ValueError("invalid SPS1 aperture header")
    rows = []
    for row, probe in zip(ROW.iter_unpack(data[HEADER.size:appendix]),
                          PROBE.iter_unpack(data[appendix:]), strict=True):
        place, store, slot, reads, gap, phase, error, kind = row[:8]
        if place >= len(PLACES) or phase >= 6 or slot >= PERIOD or kind >= len(KINDS) or store > 1:
            raise ValueError(f"invalid SPS1 aperture visit {len(rows)}")
        bank, opening, closing = row[8:12], row[12:15], row[15:18]
        reference, followup = row[27:30], row[30:33]
        delay, *tap = probe
        valid = row[23] and not error
        duration = open_clock = close_clock = offer = tap_issue = None
        if valid:
            duration = span(opening, closing, start=2)
            open_clock = span(reference, opening, start=0) + 2 * ((opening[2] - opening[0]) & MASK)
            close_clock = open_clock + duration
            if kind in (OFFER, TRANSLATED_CUT):
                offer = open_clock + 2 * ((row[19] - opening[2]) & MASK) - half(opening)
            if kind in (STATUS, INTERRUPT):
                tap_issue = open_clock + span(opening, tap, start=2) + 7
        rows.append(dict(place=PLACES[place], store=store, window=slot, reads=reads, gap=gap, phase=phase,
                         flags=error, kind=KINDS[kind], done=row[23], bank=bank, opening=opening, closing=closing,
                         reference=reference, followup=followup, duration=duration, open_clock=open_clock,
                         actual_phase=(2 * (((opening[2] - origin) & MASK) % 3) + half(opening)) % 6 if valid else None,
                         close_clock=close_clock, open_slot=open_clock % PERIOD if valid else None,
                         serial_close=open_clock % PERIOD + duration if valid else None,
                         offer_bracket=(offer, offer + 1) if offer is not None else None,
                         delay=delay, tap=tap, tap_issue=tap_issue, value=row[19], settled=row[24:27],
                         si=row[33], primed=row[18], marker=row[21], tags=row[22], follow_phase=span(
                             reference, followup) % PERIOD if valid else None))
    return dict(mailbox=mailbox, profile=profile, expected=expected, count=count, flags=flags, origin=origin,
                body=header[9:12], pif=header[19:], rows=rows)


def require_pass(report):
    mailbox = report["mailbox"]
    if (report["flags"] or not report["count"] or report["count"] != report["expected"]
            or not mailbox or mailbox["result"][0] != TIMING_MATCH or not passing_result(mailbox)
            or any(not r["done"] or r["flags"] or r["phase"] != r["actual_phase"]
                   or (r["open_slot"] - r["window"]) % PERIOD >= 6
                   for r in report["rows"])):
        raise ValueError("SPS1 serial aperture scope did not pass")


def reciprocal(forward, reverse):
    if (forward["profile"], reverse["profile"]) != (8, 9) or forward["pif"] != reverse["pif"]:
        raise ValueError("expected reciprocal SPS1 aperture scopes with the same PIF seed")
    keys = ("window", "kind", "place", "gap", "store", "phase")
    witnesses = ("done", "primed", "marker", "tags", "settled", "si")
    for a, b in zip(forward["rows"], reversed(reverse["rows"]), strict=True):
        if any(a[key] != b[key] for key in (*keys, *witnesses)):
            raise ValueError(f"reciprocal SPS1 aperture mismatch at {tuple(a[k] for k in keys)}")


def summarize(report):
    print(f'SPS1 /{report["profile"]:x}: {report["count"]}/{report["expected"]}, flags {report["flags"]:#x}, '
          f'guest {report["mailbox"]["result"] if report["mailbox"] else "raw only"}')
    for k, count in sorted(Counter((r["kind"], r["flags"]) for r in report["rows"]).items()):
        print(*k, count)
    for place in PLACES:
        print(place)
        for window in sorted({r["window"] for r in report["rows"]}):
            rows = [r for r in report["rows"] if r["place"] == place and r["window"] == window
                    and r["open_slot"] is not None]
            control = sorted((r["open_slot"], r["kind"], r["offer_bracket"][0] - r["open_clock"])
                             for r in rows if r["offer_bracket"] is not None)
            taps = sorted((r["open_slot"], r["delay"], r["value"]) for r in rows
                          if r["tap_issue"] is not None and r["store"])
            replies = sorted((r["open_slot"], r["kind"], r["store"], r["serial_close"]) for r in rows
                             if r["kind"] in ("reply", "shifted reply"))
            print(window, "SW PC lower", control, "posted taps", taps, "replies", replies)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", type=Path)
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        summarize(report)
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        if args.check:
            require_pass(report)
        if args.reciprocal:
            reverse = decode(args.reciprocal.read_bytes())
            if args.check:
                require_pass(reverse)
            reciprocal(report, reverse)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
