#!/usr/bin/env python3
"""Decode PFL1 and compare the delay added at neighboring PI prefixes."""

import argparse
import json
from pathlib import Path

from check_pi_delivery_origin import WINDOWS, common
from check_pi_delivery_train import HEADER_FIELDS, interval, subtract
from check_pi_first_admission import HEADER, ROW, TEST, contrast, decode_rows, key as prefix_key
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


MAGIC = int.from_bytes(b"PFL1", "big")
ORIGINS = (0x1A0000, 0x4A0000)
PREFIXES = (1, 2, 3, 9, 10, 11, 21)
LEADS = (0, 24, 36, 48, 60, 72, 96)


def schedule(profile):
    cells = [(n, 0, window, held, lead, origin)
             for n in PREFIXES for lead in LEADS for origin in ORIGINS
             for window in range(2) for held in (1, 0)]
    cells.extend((n, pad, window, held, 36, ORIGINS[0])
                 for n in (2, 10, 21) for pad in range(2, 30)
                 for window in range(2) for held in (1, 0))
    return cells if profile == 9 else list(reversed(cells))


def key(row):
    return (*prefix_key(row), row["origin"])


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated PFL1 header")
    words = HEADER.unpack_from(data)
    packet = dict(zip(HEADER_FIELDS, words[:19], strict=True))
    profile = packet["full"]
    cells = schedule(profile)
    if ((packet["magic"], packet["version"], packet["stride"]) != (MAGIC, 1, ROW.size)
            or profile not in (9, 10) or packet["expected"] != len(cells)
            or packet["complete"] > packet["expected"]
            or len(data) != HEADER.size + packet["complete"] * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST, profile, 0))):
        raise ValueError("incorrect PFL1 header or selection")
    packet.update(mailbox=mailbox, domain=words[19:23], vi=words[23:37], grade=words[37:41],
                  origin=words[41], screen_hash=words[42], rows=[])
    for row in decode_rows(data[HEADER.size:]):
        expected = cells[row["index"]]
        row["origin"] = expected[-1]
        if key(row) != expected:
            raise ValueError(f"incorrect PFL1 schedule at row {row['index']}")
        if row["complete"]:
            block = row["first"]
            observed = ((block["raw_lo"], block["raw_hi"]) if row["held"]
                        else (block["entry"], block["entry"]))
            row["finish_from_vi"] = interval(*observed, row["edge_lo"], row["edge_hi"])
        packet["rows"].append(row)
    return packet


def paired_cuts(packet):
    rows = {key(r): r for r in packet["rows"] if r["complete"] and not r["flags"]}
    pairs = []
    for (n, pad, window, held, lead, origin), row in rows.items():
        for name, control in (
            ("vector_minus_held", (n, pad, window, 1, lead, origin) if not held else None),
            ("same_minus_disjoint", (n, pad, window, held, lead, ORIGINS[1]) if origin == ORIGINS[0] else None),
            ("prefix_increment", (n - 1, pad, window, held, lead, origin)),
        ):
            if control in rows:
                pairs.append(dict(kind=name, cell=key(row), **contrast(row, rows[control])))
        if (not pad and lead in (48, 60)
                and (n, 0, window, held, 36, origin) in rows):
            quiet = rows[n, 0, window, held, 36, origin]
            excess = subtract(row["duration"], quiet["duration"])
            pairs.append(dict(kind="delay_from_clear", cell=key(row), delta=excess,
                              rows=(row["index"], quiet["index"])))
            if ((n - 1, 0, window, held, lead, origin) in rows
                    and (n - 1, 0, window, held, 36, origin) in rows):
                short = rows[n - 1, 0, window, held, lead, origin]
                short_quiet = rows[n - 1, 0, window, held, 36, origin]
                short_excess = subtract(short["duration"], short_quiet["duration"])
                pairs.append(dict(kind="added_delay", cell=key(row), delta=subtract(excess, short_excess),
                                  vi_overlap=common((row["opening"], short["opening"])),
                                  clear_vi_overlap=common((quiet["opening"], short_quiet["opening"])),
                                  ri_overlap=common((row["bank_opening"], short["bank_opening"])),
                                  clear_ri_overlap=common((quiet["bank_opening"], short_quiet["bank_opening"])),
                                  rows=(row["index"], quiet["index"], short["index"], short_quiet["index"])))
    return pairs


def compare(packet, reference):
    fields = ("source", "dest", "offer", "origin", "domain")
    if (any(packet[field] != reference[field] for field in fields)
            or any(packet["vi"][i] != reference["vi"][i] for i in (0, 2, *range(5, 14)))):
        raise ValueError("PFL1 comparison requires identical physical fixture settings")
    controls = {key(row): row for row in reference["rows"]}
    return [dict(cell=key(row), comparison=contrast(row, controls[key(row)]))
            for row in packet["rows"] if key(row) in controls]


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"]
            or not passing_result(packet["grade"]) or not passing_result(packet["mailbox"])):
        bad = [r["index"] for r in packet["rows"] if r["flags"]]
        raise ValueError(f"PFL1 flags {packet['flags']:#x}, grade {packet['grade']}, invalid rows {bad}")
    if (packet["source"], packet["dest"], packet["offer"], packet["origin"], packet["domain"]) != (
        0x1006C980, 0x1E8800, 0x801D624C, ORIGINS[0], (0x40, 0x12, 7, 3)
    ):
        raise ValueError("unexpected PFL1 cartridge address, RAM placement, offer PC or domain")
    for row in packet["rows"]:
        if (row["complete"] != 1 or row["stop"] or row["payload_errors"] or row["guard_errors"]
                or row["victim_errors"] or row["origin_before"] != row["origin"]
                or row["origin_after"] != row["origin"]
                or row["vertical_before"] != WINDOWS[row["window"]]
                or row["vertical_after"] != row["vertical_before"]
                or row["first"]["bytes"] != row["buffers"] * 128):
            raise ValueError(f"incorrect PFL1 guard or transfer at row {row['index']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["paired_cuts"] = paired_cuts(packet)
        if args.reference:
            packet["comparison"] = compare(packet, decode(args.reference.read_bytes()))
        print(json.dumps(packet, indent=2))
        if args.check:
            check(packet)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
