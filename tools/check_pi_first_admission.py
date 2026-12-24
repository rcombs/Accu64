#!/usr/bin/env python3
"""Decode PFA1 first-transfer observations and compare measured openings."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_delivery_origin import WINDOWS, common
from check_pi_delivery_train import BLOCK_FIELDS, HEADER_FIELDS, interval, signed, subtract
from check_pi_read_admission import passing_result
from check_pi_third_origin_prefix import RI_FIELDS
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">43I")
ROW = Struct(">74I")
TEST = 2451
MAGIC = int.from_bytes(b"PFA1", "big")
PREFIXES = (1, 21, 22, 23, 24, 32)
SCOUT_LEADS = (-48, -36, -24, -12, -6, 0, 12, 24, 36, 48, 60, 72, 84, 96)
LEADS = (-96, -84, -72, -60) + SCOUT_LEADS
FINE = (
    (22, 12, (-8, -8)), (23, 25, (-61, -26)), (23, 29, (0, 8)),
    (24, 25, (-61, -34)), (21, 20, (36, 36)),
)
ROW_FIELDS = """
buffers pad window held lead flags payload_errors guard_errors victim_errors data_hash
neutral_lo neutral_hi neutral_edge_lo neutral_edge_hi neutral_beam
setup_lo setup_hi setup_edge_lo setup_edge_hi setup_beam
origin_before vertical_before origin_after vertical_after edge_lo edge_hi stop complete
""".split()


def schedule(profile, version):
    leads = SCOUT_LEADS if version == 1 else LEADS
    fine = FINE
    if version == 1:
        fine = ((22, 48, (-15, -15)), (23, 48, (-15, -15)))
    elif version == 2:
        fine = ((22, 12, (-8, -8)), (23, 25, (-26, -26)), (23, 29, (0, 0)),
                (24, 25, (-34, -34)), (21, 20, (34, 34)))
    plans = [(n, 0, (lead, lead)) for n in PREFIXES for lead in leads]
    plans.extend((n, pad, gates) for n, pads, gates in fine for pad in range(2, 2 + pads))
    cells = [(n, pad, window, held, gates[window]) for n, pad, gates in plans
             for window in range(2) for held in (1, 0)]
    return cells if profile == 7 else list(reversed(cells))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated PFA1 header")
    words = HEADER.unpack_from(data)
    packet = dict(zip(HEADER_FIELDS, words[:19], strict=True))
    profile = packet["full"]
    cells = schedule(profile, packet["version"])
    if ((packet["magic"], packet["stride"]) != (MAGIC, ROW.size)
            or packet["version"] not in (1, 2, 3)
            or profile not in (7, 8) or packet["expected"] != len(cells)
            or packet["complete"] > packet["expected"]
            or len(data) != HEADER.size + packet["complete"] * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST, profile, 0))):
        raise ValueError("incorrect PFA1 header or selection")
    packet.update(mailbox=mailbox, domain=words[19:23], vi=words[23:37], grade=words[37:41],
                  origin=words[41], screen_hash=words[42], rows=[])
    for row in decode_rows(data[HEADER.size:]):
        if key(row) != cells[row["index"]]:
            raise ValueError(f"incorrect PFA1 schedule at row {row['index']}")
        packet["rows"].append(row)
    return packet


def decode_rows(data):
    for index, words in enumerate(ROW.iter_unpack(data)):
        row = dict(zip(ROW_FIELDS, words[:28], strict=True))
        row["lead"] = signed(row["lead"])
        block = dict(zip(BLOCK_FIELDS, words[42:], strict=True))
        rise = dict(zip(RI_FIELDS, words[33:38], strict=True))
        row.update(index=index, first=block, rise=rise,
                   fall=dict(zip(RI_FIELDS, words[28:33], strict=True)),
                   post=dict(zip(("lo", "hi", "word", "beam"), words[38:42], strict=True)))
        if row["complete"]:
            offer = (block["issue_lo"], block["issue_hi"])
            observed = ((block["raw_lo"], block["raw_hi"]) if row["held"]
                        else (block["entry"], block["entry"]))
            row.update(opening=interval(*offer, row["edge_lo"], row["edge_hi"]),
                       bank_opening=interval(*offer, rise["lo"], rise["hi"]),
                       duration=interval(*observed, *offer))
        yield row


def key(row):
    return tuple(row[field] for field in ("buffers", "pad", "window", "held", "lead"))


def contrast(later, earlier):
    if (later["flags"] or earlier["flags"]
            or "duration" not in later or "duration" not in earlier):
        return None
    return {
        "vi_overlap": common((later["opening"], earlier["opening"])),
        "ri_overlap": common((later["bank_opening"], earlier["bank_opening"])),
        "delta": subtract(later["duration"], earlier["duration"]),
        "rows": (later["index"], earlier["index"]),
    }


def compare(packet, reference):
    fields = ("source", "dest", "offer", "origin", "domain")
    # VI_INTR and CURRENT describe inherited live state before window
    # preparation. Match the programmed scanout geometry and checked rows.
    if (any(packet[field] != reference[field] for field in fields)
            or any(packet["vi"][i] != reference["vi"][i] for i in (0, 2, *range(5, 14)))):
        raise ValueError("PFA1 comparison requires identical physical fixture settings")
    controls = {key(row): row for row in reference["rows"]}
    return [dict(cell=key(row), comparison=contrast(row, controls[key(row)]))
            for row in packet["rows"] if key(row) in controls]


def paired_cuts(packet):
    rows = {key(row): row for row in packet["rows"]}
    pairs = []
    for (n, pad, window, held, lead), row in rows.items():
        for kind, control in (
            ("vector_minus_held", (n, pad, window, 1, lead) if not held else None),
            ("active_minus_empty", (n, pad, 1, held, lead) if not window else None),
            ("prefix_increment", (n - 1, pad, window, held, lead)),
        ):
            if control in rows and (comparison := contrast(row, rows[control])):
                pairs.append(dict(kind=kind, cell=key(row), **comparison))
    return pairs


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"]
            or not passing_result(packet["grade"]) or not passing_result(packet["mailbox"])):
        bad = [r["index"] for r in packet["rows"] if r["flags"]]
        raise ValueError(f"PFA1 flags {packet['flags']:#x}, grade {packet['grade']}, invalid rows {bad}")
    if (packet["source"], packet["dest"], packet["offer"], packet["origin"], packet["domain"]) != (
        0x1006C980, 0x1E8800, 0x801D624C, 0x1A0000, (0x40, 0x12, 7, 3)
    ):
        raise ValueError("unexpected PFA1 cartridge address, RAM placement, offer PC or domain")
    for row in packet["rows"]:
        if (row["complete"] != 1 or row["stop"] or row["payload_errors"] or row["guard_errors"]
                or row["victim_errors"] or row["origin_before"] != packet["origin"]
                or row["origin_after"] != packet["origin"]
                or row["vertical_before"] != WINDOWS[row["window"]]
                or row["vertical_after"] != row["vertical_before"]
                or row["first"]["bytes"] != row["buffers"] * 128):
            raise ValueError(f"incorrect PFA1 guard or transfer at row {row['index']}")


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
