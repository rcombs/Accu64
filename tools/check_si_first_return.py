#!/usr/bin/env python3
"""Decode #4017 SIQ1 and compare fixed-slot SI and auxiliary reads."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as mailbox_decode
except ImportError:
    from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">17I")
ROW = Struct(">46I")
PLACES = ("cached", "imem", "uncached")
TRAINS = ("sham", "first", "two", "four", "last")
FORMS = ("sham-late", "sham-early", "load-late", "load-early", "tap-late", "tap-early")
MASK = 0xffffffff


def delta(end, start):
    return (end - start) & MASK


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (0, 4017, 0, "SIQ1"):
            raise ValueError("Expected the #4017 SIQ1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SIQ1 header")
    h = HEADER.unpack_from(raw)
    version = h[1]
    if (h[0] != 0x53495131 or version not in (1, 2) or h[2] or
            h[6] != ROW.size or len(raw) != HEADER.size + h[4] * ROW.size):
        raise ValueError("Invalid SIQ1 header")
    tails = tuple("divide-" + name for name in FORMS)
    if version == 1:
        names = [TRAINS + tuple("pi-" + name for name in FORMS) + tails] * 3
    else:
        common = TRAINS + ("pi-sham", "pi-read")
        names = [common + tails, common, common]
    schedule = [(phase, place, arm, name) for phase in range(6) for place, arms in enumerate(names)
                for arm, name in enumerate(arms)]
    total = len(schedule)
    if h[3] != total * 2 or h[4] > h[3]:
        raise ValueError("Unexpected SIQ1 visit count")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, phase, place, arm, flags, clocks = w[:6]
        order, cell = divmod(index, total)
        if order:
            cell = total - 1 - cell
        expected_phase, expected_place, expected_arm, name = schedule[cell]
        if (visit, phase, place, arm) != (order, expected_phase, expected_place, expected_arm):
            raise ValueError(f"Unexpected SIQ1 visit {index}")
        s = w[6:]
        stamps = s[18:24]
        rows.append(dict(visit=visit, phase=phase, place=PLACES[place], arm=name, flags=flags, clocks=clocks,
                         pc=s[0], origin=s[1], edge=s[3:5], ri=s[5:7], offer=s[11:14], primer_close=s[14],
                         pre=s[15:18], stamps=stamps, post=s[24:27], mi=s[27:30], values=s[30:34],
                         tap=s[34:37], returned=s[37], done=s[38], edge_seen=s[39]))
    return dict(version=version, profile=h[2], expected=h[3], complete=h[4], flags=h[5], origin=h[7], status=h[8],
                mi=h[9], pi=h[10], vi=h[11:13], pc=h[13:16], worker=h[16], rows=rows, mailbox=mailbox)


def check(packet):
    if packet["flags"] or packet["complete"] != packet["expected"]:
        raise ValueError(f"SIQ1 guest failure {packet['flags']:#x}")
    for r in packet["rows"]:
        a, b, c, d, e, f = r["stamps"]
        pre, post = delta(b, a), delta(e, d)
        if (r["flags"] or pre not in (1, 2) or post not in (1, 2) or delta(c, a) != 4 or delta(f, d) != 3
                or 2 * delta(d, c) + post - pre != r["clocks"]
                or 2 * (delta(c, r["origin"]) % 3) + pre - 1 != r["phase"]):
            raise ValueError(f"SIQ1 clock witness mismatch for {r['place']} {r['arm']} phase {r['phase']}")


def comparisons(data):
    cells = {(r["visit"], r["place"], r["phase"], r["arm"]): r for r in data["rows"]}
    for visit in range(2):
        for place in PLACES:
            for phase in range(6):
                arms = [cells[visit, place, phase, arm] for arm in TRAINS]
                zero, one, two, four, last = (r["clocks"] for r in arms)
                yield dict(visit=visit, place=place, phase=phase, clocks=[zero, one, two, four, last],
                           successive=[one - zero, two - one, four - two], last_minus_first=last - one)


def phase_moves(data):
    cells = {(r["visit"], r["place"], r["phase"], r["arm"]): r for r in data["rows"]}
    places = PLACES if data["version"] == 1 else ("cached",)
    ports = ("pi", "divide") if data["version"] == 1 else ("divide",)
    for visit in range(2):
        for place in places:
            for port in ports:
                for residue in range(3):
                    def ages(order, index):
                        rows = [cells[visit, place, phase, f"{port}-tap-{order}"]
                                for phase in (residue, residue + 3)]
                        return sum(delta(r["tap"][index], r["stamps"][2]) for r in rows)

                    # Complementary Count halves recover the issue-slot
                    # clock displacement from two individually rounded taps.
                    issue = ages("early", 1) - ages("late", 1)
                    prefix = ages("early", 0) - ages("late", 0)
                    yield dict(visit=visit, place=place, port=port, residue=residue,
                               prefix_shift=prefix, issue_shift=issue, residue_shift=issue % 3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.check:
        check(packet)
    if packet["complete"] == packet["expected"] and not any(row["flags"] for row in packet["rows"]):
        packet["comparisons"] = list(comparisons(packet))
        packet["phase_moves"] = list(phase_moves(packet))
    if args.json:
        print(json.dumps(packet))
    else:
        print(f"SIQ1 {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        for pair in packet.get("comparisons", []):
            print(pair)
        for witness in packet.get("phase_moves", []):
            print(witness)


if __name__ == "__main__":
    main()
