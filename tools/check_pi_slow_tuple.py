#!/usr/bin/env python3
"""Decode #2509 PST1 and join the same-phase PI word visits."""

import argparse
import json
from pathlib import Path
from struct import Struct, unpack_from

from check_pi_read_admission import passing_result
from check_pi_rom_word import STATE, elapsed
from scope_mailbox import decode as decode_mailbox

TUPLES = (
    (0x40, 0x12, 7, 3), (0x41, 0x12, 7, 3), (0x40, 0x13, 7, 3),
    (0xff, 0x12, 7, 3), (0x40, 0xff, 7, 3), (0xff, 0xff, 7, 3), (0xff, 0xff, 0xf, 3),
)
HEADER = Struct(">102I")
ROW = Struct(">24I")


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2509, 0, "PST1"):
            raise ValueError("Expected a #2509 PST1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated PST1 header")
    w = HEADER.unpack_from(raw)
    packet = dict(zip(("magic version profile stride expected complete flags origin "
                       "gate cached imem cart word qualified").split(), w))
    profile, complete = packet["profile"], packet["complete"]
    visits = [(tuple_, site, posted, phase, load)
              for posted, tuples in ((0, range(len(TUPLES))), (1, (0, 6))) for tuple_ in tuples
              for site in range(2) for phase in range(6) for load in range(2)]
    if (w[:2] != (0x50535431, 1) or profile not in (2, 3) or w[3:5] != (ROW.size, len(visits))
            or complete > len(visits) or len(raw) != HEADER.size + complete * ROW.size
            or w[9:13] != (packet["gate"] + 0x300, 0xa4001800, 0xb0000000, 0x80371240)
            or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Invalid PST1 layout or selector")
    if profile == 3:
        visits.reverse()
    packet.update(identity=w[14:19], saved=w[19:27], restored=w[27:35], restore_armed=w[35],
                  imem_saved=w[36:44], imem_restored=w[44:52],
                  before=dict(zip(STATE, w[52:63])), after=dict(zip(STATE, w[63:74])),
                  observed=[w[i:i + 4] for i in range(74, len(w), 4)], mailbox=mailbox, rows=[])
    for visit, r in zip(visits, ROW.iter_unpack(raw[HEADER.size:])):
        if r[:5] != visit:
            raise ValueError(f"Unexpected PST1 row {len(packet['rows'])}")
        tuple_, site, posted, phase, load = visit
        opening, close, bank_edge, bank, inner = r[9:12], r[12:15], r[15:17], r[17:20], r[20:22]
        halves = (elapsed(opening[1], opening[0]) - 1, elapsed(close[1], close[0]) - 1)
        row = dict(tuple=tuple_, site=("cached", "imem")[site], posted=bool(posted), phase=phase,
                   load=bool(load), flags=r[5], clocks=r[6], status=r[7:9],
                   opening=opening, close=close, bank_edge=bank_edge, bank=bank, inner=inner,
                   word=r[22], used=r[23], halves=halves,
                   opening_age=(elapsed(opening[2], bank_edge[1]), elapsed(opening[2], bank_edge[0])),
                   entry_count=elapsed(inner[0], opening[2]), body_count=elapsed(inner[1], inner[0]),
                   return_count=elapsed(close[0], inner[1]))
        packet["rows"].append(row)
    return packet


def contrast(packet):
    rows = packet["rows"]
    for a, b in zip(rows[::2], rows[1::2]):
        load, sham = (a, b) if a["load"] else (b, a)
        yield dict(tuple=load["tuple"], site=load["site"], posted=load["posted"], phase=load["phase"],
                   sham=sham["clocks"], load=load["clocks"],
                   delta={key: load[key] - sham[key]
                          for key in ("clocks", "entry_count", "body_count", "return_count")})


def interactions(pairs):
    by_arm = {(p["tuple"], p["site"], p["posted"], p["phase"]): p["delta"]["clocks"] for p in pairs}
    site, posting = [], []
    for (tuple_, source, posted, phase), value in by_arm.items():
        cached = (tuple_, "cached", posted, phase)
        drained = (tuple_, source, False, phase)
        if source == "imem" and cached in by_arm:
            site.append(dict(tuple=tuple_, posted=posted, phase=phase, clocks=value - by_arm[cached]))
        if posted and drained in by_arm:
            posting.append(dict(tuple=tuple_, site=source, phase=phase, clocks=value - by_arm[drained]))
    return dict(imem_minus_cached=site, posted_minus_drained=posting)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing guest packet")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.rom is not None:
            rom = args.rom.read_bytes()
            if len(rom) < 4:
                raise ValueError("Truncated cartridge image")
            word, = unpack_from(">I", rom, packet["cart"] - 0xb0000000)
            if word != packet["word"]:
                raise ValueError("PST1 source word disagrees with the supplied ROM")
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    packet["contrasts"] = list(contrast(packet))
    packet["interactions"] = interactions(packet["contrasts"])
    print(json.dumps(packet, indent=2))
    mailbox = packet["mailbox"]
    return bool(args.check and (packet["flags"] or packet["complete"] != packet["expected"]
                                or any(row["flags"] for row in packet["rows"])
                                or (mailbox and not passing_result(mailbox["result"]))))


if __name__ == "__main__":
    raise SystemExit(main())
