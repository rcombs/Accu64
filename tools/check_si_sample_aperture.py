"""Decode #2871 SSA1 single-shot SI_STATUS and MI_INTR apertures."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct, unpack_from

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s16I")
ROW = Struct(">51I")
PLACES = ("cached", "IMEM")
READERS = ("SI_STATUS", "MI_INTR")
HISTORIES = ("settled", "recent")
FINE_OFFSETS = (-64, -32, -16, *range(-8, 11), 48, 96, 112, 160)
EARLY_OFFSETS = (-240, -144)


def delta(new, old):
    return (new - old + 0x80000000) % 0x100000000 - 0x80000000


def is_terminal(row):
    mask = 3 if row["reader"] == "SI_STATUS" else 2
    return bool(row["value"] & mask) == (row["reader"] == "MI_INTR")


def schedule(version, expected):
    if version == 1 and expected in (576, 832):
        start, step = (832, 16) if expected == 576 else (720, 8)
        offsets = tuple(2 * (start + step * i) for i in range(expected // 32))
    elif version in (2, 3):
        offsets = EARLY_OFFSETS + FINE_OFFSETS if version == 3 else FINE_OFFSETS
        if expected != 32 * len(offsets):
            raise ValueError("Incorrect SSA1 sweep length")
    else:
        raise ValueError("Unknown SSA1 gate schedule")
    cells = [
        (gate + 384 * history + (2 * (834 if place else 875) if version >= 2 else 0),
         place, posted, 2 * reader + history)
        for place, history, reader, gate, posted in
        product(range(2), range(2), range(2), offsets, range(2))
    ]
    return [(gate, visit, *key)
            for visit, order in enumerate((cells, reversed(cells)))
            for gate, *key in order]


def stamp_cycles(stamp):
    before = delta(stamp[1], stamp[0])
    after = delta(stamp[4], stamp[3])
    if (before not in (1, 2) or after not in (1, 2) or
            delta(stamp[2], stamp[0]) != 4 or delta(stamp[5], stamp[3]) != 3):
        return None
    return 2 * delta(stamp[3], stamp[2]) + after - before


def strip_prefix(raw):
    for magic, header, count_offset, stride in (
        (b"SFO1", 64, 16, 172), (b"SFE1", 40, 12, 136), (b"SPT1", 56, 12, 200),
    ):
        if len(raw) < header or not raw.startswith(magic):
            raise ValueError(f"Missing {magic.decode()} prefix")
        count, = unpack_from(">I", raw, count_offset)
        raw = raw[header + count * stride:]
    return raw


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 2871, 3):
            raise ValueError("Expected a #2871 SSA1 mailbox")
    if raw.startswith(b"SFO1"):
        raw = strip_prefix(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SSA1 header")
    h = HEADER.unpack_from(raw)
    magic, version, profile, expected, count, stride, flags, origin = h[:8]
    if (magic != b"SSA1" or version not in (1, 2, 3) or profile != 3 or
            stride != ROW.size or count > expected or len(raw) != HEADER.size + count * stride or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect SSA1 layout or selection")
    rows = []
    visits = schedule(version, expected)
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        gate, visit, phase, place, posted, arm, failed, clocks = words[:8]
        pc, sample_origin, payload = words[8:11]
        if (gate, visit, place, posted, arm) != visits[i] or sample_origin != origin:
            raise ValueError(f"Incorrect SSA1 visitor at row {i}")
        s = words[8:48]
        offer, close = s[11:14], s[14]
        call = s[18:24]
        raw_value, used = s[30:32]
        opening, returned = s[34:36]
        half = delta(call[1], call[0]) - 1
        if not failed & 2 and (stamp_cycles(call) != clocks or
                               (2 * (delta(call[0], origin) % 3) + half) % 6 != phase or
                               2 * delta(call[0], offer[0]) + half - delta(offer[1], offer[0]) + 1 != gate):
            raise ValueError(f"Incorrect SSA1 CPU-clock reconstruction at row {i}")
        rows.append(dict(
            gate=gate, visit=visit, phase=phase, place=PLACES[place], posted=bool(posted),
            reader=READERS[arm // 2], history=HISTORIES[arm % 2], flags=failed, clocks=clocks,
            pc=pc, payload=payload, bank=s[3:5], ri=s[5:7], edge_seen=s[39],
            guard=s[7:10], guard_word=s[10], offer=offer, store_close=close, call=call,
            value=raw_value, used=used, sample=(opening, returned),
            age=(delta(opening, offer[0]), delta(returned, offer[0])),
            store_age=(delta(opening, close), delta(returned, offer[2])), done=s[38],
            word=words[48], restored=words[49], restored_mi=words[50],
        ))
    return dict(
        mailbox=mailbox, version=version, profile=profile, expected=expected, count=count, flags=flags,
        origin=origin, worker=h[8], store=h[9], cached=h[10], imem=h[11],
        original=h[12], guard=h[13], status=h[14], vi=h[15:17], rows=rows,
    )


def outcomes(packet):
    grouped = defaultdict(list)
    for r in packet["rows"]:
        if not r["done"]:
            continue
        grouped[r["history"], r["place"], r["reader"]].append(r)
    for key, rows in sorted(grouped.items()):
        yield key, rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        mailbox = packet["mailbox"]
        result = mailbox and mailbox["result"]
        print(f"SSA1 /{packet['profile']} {packet['count']}/{packet['expected']} visitors, "
              f"flags {packet['flags']:#x}, guest {result}, SW {packet['store']:#010x}")
        for key, rows in outcomes(packet):
            active = [r for r in rows if r["posted"]]
            idle = [r for r in rows if not r["posted"]]
            print(*key, "active call clocks", dict(sorted(Counter(r["clocks"] for r in active).items())),
                  "idle call clocks", dict(sorted(Counter(r["clocks"] for r in idle).items())))
            for order in (0, 1):
                cohort = [r for r in active if r["visit"] == order]
                negative = [r["age"] for r in cohort if not is_terminal(r)]
                positive = [r["age"] for r in cohort if is_terminal(r)]
                first = min((r["store_age"][0] for r in cohort if is_terminal(r)), default=None)
                print(" ", order, "last negative", max(negative, default=None),
                      "first positive", min(positive, default=None),
                      "pre-load Count after store tap", first,
                      "counts", len(negative), len(positive))
            if packet["version"] >= 3 and key[2] == "SI_STATUS":
                for gate in sorted({r["gate"] for r in active})[:len(EARLY_OFFSETS)]:
                    early = [r for r in active if r["gate"] == gate]
                    print("  early tap", gate,
                          [(r["visit"], r["store_age"][0], hex(r["value"])) for r in early])
            matched = {(r["visit"], r["gate"]): r for r in idle}
            signed = Counter(r["clocks"] - matched[r["visit"], r["gate"]]["clocks"] for r in active
                             if (r["visit"], r["gate"]) in matched and
                             matched[r["visit"], r["gate"]]["phase"] == r["phase"])
            print("  phase-matched posted minus idle CPU clocks", dict(sorted(signed.items())))
        if args.json:
            args.json.write_text(json.dumps(packet, indent=2) + "\n")
        if args.check and (packet["count"] != packet["expected"] or packet["flags"] or
                           any(r["flags"] or not r["done"] for r in packet["rows"]) or
                           (result and (result[0] not in (1, 3, 8) or not result[2] <= result[1] <= result[3]))):
            raise ValueError("SSA1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
