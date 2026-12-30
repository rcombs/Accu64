#!/usr/bin/env python3
"""Decode SSR1 and compare the posted-store and SYNC return cuts."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .check_pi_read_admission import passing_result
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_pi_read_admission import passing_result
    from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">44I")
ROW = Struct(">29I")
GAPS = (0, 1, 3, 5, 6, 7, 8, 9, 10, 11, 48)
SCOUT_GAPS = (0, 1, 2, 3, 4, 5, 6, 8, 10, 16, 48)
COMPACT = (0, 48)
STORE, SYNC, JR, SP, READ = (1, 2, 4, 8, 16)


def delta(new, old):
    return (new - old) & 0xffffffff


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (4064, 0, "SSR1"):
            raise ValueError("expected an SSR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated SSR1 header")
    header = HEADER.unpack_from(data)
    magic, version, profile, count, expected, flags, origin, status, trap, exit_pc, sync_pc, cached, imem, sink = header[:14]
    gaps = (SCOUT_GAPS if version == 1 else GAPS) if profile else COMPACT
    if (magic != 0x53535231 or version not in (1, 2) or profile not in (0, 1, 2)
            or not 0 <= count <= expected == len(gaps) * 32 * 6
            or len(data) != HEADER.size + count * ROW.size
            or mailbox and mailbox["parameter"] != profile
            or (cached, imem, sink, exit_pc - sync_pc) != (0x801a6480, 0xa4001800, 0xa01b0a00, 4)):
        raise ValueError("invalid SSR1 packet layout or selection")
    rows = []
    for i, values in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        gap, mode, phase, errors, trap_epc = values[:5]
        cell = expected - 1 - i if profile == 2 else i
        if (gap, mode, phase) != (gaps[cell // (32 * 6)], cell // 6 % 32, cell % 6):
            raise ValueError(f"unexpected SSR1 visit {i}")
        stamp, bank = values[12:18], values[8:12]
        entry, cause, before_sr, after_sr, after_epc, first, cut, value, route, primer, tags = values[18:]
        start_half = delta(stamp[1], stamp[0]) - 1
        close_half = delta(stamp[4], stamp[3]) - 1
        realized = (2 * (delta(stamp[0], origin) % 3) + start_half) % 6
        to_first = 2 * delta(first, stamp[0]) - start_half
        to_cut = 2 * delta(cut, stamp[0]) - start_half
        to_bridge = 2 * delta(stamp[3], stamp[0]) + close_half - start_half
        rows.append(dict(index=i, gap=gap, mode=mode, phase=phase, flags=errors, trap_epc=trap_epc,
                         settled=values[5:8], bank=bank, stamp=stamp, entry=entry, cause=cause,
                         before_sr=before_sr, after_sr=after_sr, after_epc=after_epc,
                         first=first, cut=cut, value=value, route=route, primer=primer, bad_tags=tags,
                         actual_phase=realized, first_window=[to_first, to_first + 1],
                         cut_window=[to_cut, to_cut + 1], bridge_clocks=to_bridge,
                         bank_window=[2 * delta(stamp[0], bank[1]) + start_half - 1,
                                      2 * delta(stamp[0], bank[0]) + start_half]))
    return dict(mailbox=mailbox, expected=expected, count=count, profile=profile, flags=flags,
                origin=origin, status=status, trap=trap, exit_pc=exit_pc, sync_pc=sync_pc, cached=cached,
                imem=imem, sink=sink, elapsed=header[14], restore=header[15:], rows=rows)


def window_diff(first, second):
    return [first[0] - second[1], first[1] - second[0]]


def matched(rows):
    return (all(r is not None and not r["flags"] and r["phase"] == r["actual_phase"] for r in rows)
            and len({(r["bank"][2], r["actual_phase"]) for r in rows}) == 1
            and max(r["bank_window"][0] for r in rows) <= min(r["bank_window"][1] for r in rows))


def passed(report):
    result = None
    if report["mailbox"] is not None:
        kind, *words = report["mailbox"]["result"]
        # Expected-exception result kinds carry the same exact or timing words.
        result = ({9: 1, 10: 8}.get(kind, kind), *words)
    return (report["count"] == report["expected"] and not report["flags"]
            and not any(r["flags"] for r in report["rows"]) and passing_result(result))


def contrasts(report):
    by_key = {(r["gap"], r["mode"], r["phase"]): r for r in report["rows"]}
    for (gap, mode, phase), sham in sorted(by_key.items()):
        if mode & (STORE | SYNC | READ):
            continue
        names = (0, STORE, SYNC, STORE | SYNC)
        alone = [by_key.get((gap, mode | n, phase)) for n in names]
        follower = [by_key.get((gap, mode | n | READ, phase)) for n in names]
        if not matched(alone + follower):
            continue
        yield dict(gap=gap, phase=phase, jr=bool(mode & JR), sp=bool(mode & SP),
                   first=[r["first_window"] for r in alone],
                   cut=[r["cut_window"] for r in alone],
                   read_cut=[r["cut_window"] for r in follower],
                   bridge=[r["bridge_clocks"] for r in alone],
                   read_bridge=[r["bridge_clocks"] for r in follower],
                   first_displacement=[window_diff(r["first_window"], sham["first_window"]) for r in alone],
                   read_extension=[window_diff(r["cut_window"], a["cut_window"]) for r, a in zip(follower, alone)],
                   bridge_read_extension=[r["bridge_clocks"] - a["bridge_clocks"] for r, a in zip(follower, alone)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    comparisons = list(contrasts(report))
    print(f"SSR1 /{report['profile']} {report['count']}/{report['expected']} visits, flags {report['flags']:#x}")
    print(f"{len(comparisons)} matched groups (sham, SW, SYNC, SW+SYNC)")
    for c in comparisons:
        exit_type = "JR" if c["jr"] else "ERET"
        landing = "SP" if c["sp"] else "cached"
        print(f"{exit_type} {landing} gap {c['gap']} phase {c['phase']}: first {c['first']}, "
              f"ALU {c['bridge']}, read {c['read_bridge']}")
    if args.json:
        args.json.write_text(json.dumps(dict(report, contrasts=comparisons), indent=2) + "\n")
    if args.check and not passed(report):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
