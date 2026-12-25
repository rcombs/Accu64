"""Decode SFE1's matched CPU fetches during a pending PIF data-word store."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_index_restart import cycles, launch_phase, relative
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_index_restart import cycles, launch_phase, relative
    from scope_mailbox import decode as decode_mailbox

HEADER = struct.Struct(">4s9I")
ROW = struct.Struct(">34I")
PLACES = ("cached", "DMEM", "IMEM")
PHASES = {0: 2, 3: 6}


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if data.startswith(b"SFO1") and len(data) >= 64:
        _, version, profile, _, count, _, _, stride = struct.unpack_from(">4s7I", data)
        if (version, profile, stride) != (2, 3, 172):
            raise ValueError("Expected a compact SFO1 prefix")
        data = data[64 + count * stride:]
    if data.startswith(b"SSF1") and len(data) >= 68:
        _, version, _, _, count, _, _, stride = struct.unpack_from(">4s7I", data)
        if (version, stride) != (2, 160):
            raise ValueError("Expected a version 2 SSF1 prefix")
        data = data[68 + count * stride:]
    if len(data) < HEADER.size:
        raise ValueError("Truncated SFE1 header")
    magic, version, profile, count, flags, status, original, origin, vi, v_start = HEADER.unpack_from(data)
    if magic != b"SFE1" or version not in (1, 2, 3) or profile not in PHASES:
        raise ValueError("Unknown SFE1 layout")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2871, profile, 0):
        raise ValueError("SFE1 mailbox selection mismatch")
    bodies = (8, 40, 0) if version >= 3 or (profile == 3 and version == 2) else (8, 40)
    cells = tuple(product(range(len(PLACES)), range(2), bodies))
    schedule = [(phase, *cell) for phase in range(PHASES[profile])
                for cell in (reversed(cells) if phase % 2 else cells)]
    if count > len(schedule) or len(data) != HEADER.size + count * ROW.size:
        raise ValueError("Invalid SFE1 packet length")

    rows = []
    for i, row in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        phase, place, busy, length, bad, clocks, pc, payload, stamp_origin = row[:9]
        if row[:4] != schedule[i] or stamp_origin != origin:
            raise ValueError(f"Unexpected visit at row {i}")
        stamps = row[18:24]
        if not bad & 2 and (launch_phase(stamps[:3], origin) != phase or cycles(stamps) != clocks):
            raise ValueError(f"Incorrect CPU-clock reconstruction at row {i}")
        rows.append(dict(phase=phase, place=PLACES[place], busy=busy, length=length,
                         clocks=clocks, flags=bad, pc=pc, payload=payload, edge=row[9:11],
                         ri=row[11:13], offer=row[13:15], pre=row[15:18], stamps=stamps,
                         post=row[24:27], returned=row[27], completion=row[28:32],
                         word=row[32], settled=row[33]))
    return dict(version=version, profile=profile, count=count, expected=len(schedule), flags=flags,
                status=status, original=original, origin=origin, vi=[vi, v_start],
                rows=rows, mailbox=mailbox)


def timing_table(packet):
    print(f'#2871 SFE1 profile {packet["profile"]}, {packet["count"]}/{packet["expected"]} visits, '
          f'flags {packet["flags"]:#x}, initial SI_STATUS {packet["status"]:#x}')
    groups = {}
    completion = {}
    for row in packet["rows"]:
        key = row["phase"], row["place"]
        groups.setdefault(key, {})[row["busy"], row["length"]] = row["clocks"]
        if row["busy"]:
            lo, hi = row["completion"][:2]
            offer = row["offer"][0]
            completion.setdefault(key, {})[row["length"]] = [
                relative(lo, offer), relative(hi, offer)]
    print("Phase  PC      Idle 8/40     Posted 8/40    Posted-idle    Extra idle/posted    Completion 8/40 (Count)")
    for (phase, place), group in groups.items():
        if all((arm, length) in group for arm, length in product(range(2), (8, 40))):
            a, b, c, d = (group[arm, length] for arm, length in product(range(2), (8, 40)))
            brackets = [completion.get((phase, place), {}).get(length) for length in (8, 40)]
            print(f"{phase:>5}  {place:<6}  {a:>4}/{b:<4}     {c:>4}/{d:<4}      "
                  f"{c-a:+4}/{d-b:<+5}     {b-a:>4}/{d-c:<4}             {brackets}")

    if any((0, 0) in group for group in groups.values()):
        print("Phase  PC      Four polls idle/posted    Poll train minus eight ADDIUs idle/posted    Interaction")
        for (phase, place), group in groups.items():
            if (0, 0) not in group or (1, 0) not in group:
                continue
            idle, posted = group[0, 0], group[1, 0]
            idle_extra, posted_extra = idle - group[0, 8], posted - group[1, 8]
            print(f"{phase:>5}  {place:<6}  {idle:>6}/{posted:<6}                 "
                  f"{idle_extra:>6}/{posted_extra:<6}                              {posted_extra-idle_extra:+}")


def check(packet):
    if packet["count"] != packet["expected"] or packet["flags"] or any(row["flags"] for row in packet["rows"]):
        raise ValueError("SFE1 fixture failed")
    if packet["mailbox"]:
        kind, value, lo, hi = packet["mailbox"]["result"]
        if kind not in (1, 3, 8, 9, 10) or not lo <= value <= hi:
            raise ValueError("SFE1 guest verdict failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a complete fixture and passing mailbox")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        if args.json:
            print(json.dumps(packet, indent=2))
        else:
            timing_table(packet)
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
