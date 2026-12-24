#!/usr/bin/env python3
"""Decode PSA1 and compare second PI prefixes at their actual openings."""

import argparse
import json
from itertools import product
from pathlib import Path
from struct import Struct

from check_pi_delivery_origin import FIELDS, WINDOWS, common, separation
from check_pi_delivery_train import HEADER_FIELDS, decode_arm, interval, signed, subtract, ticks, times
from check_pi_third_origin_prefix import RI_FIELDS
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


TEST, MAGIC, ORIGIN = 2451, 0x50534131, 0x1A0000
HEADER, ROW = Struct(">43I"), Struct(">203I")
PREFIXES = (1, 13, 14, 32)
MODES = (2, 1)  # PDT1 I-conflict and warm.


def schedule(profile):
    plans = []
    for prefix in PREFIXES:
        plans.append((prefix, 0, 0))
        plans.extend((prefix, -6, delay) for delay in range(0, 25, 2 if prefix == 1 else 4))
    cells = [(*plan, window, mode) for plan, window, mode in product(plans, range(2), MODES)]
    cells.extend((prefix, -6, delay, 1, 2) for prefix, delay in product(PREFIXES, (64, 88)))
    for visit in ((1, 0) if profile == 6 else (0, 1)):
        for cell in (reversed(cells) if visit else cells):
            yield (visit, *cell)


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated PSA1 header")
    header = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, header[:19], strict=True))
    profile = packet["full"]
    visits = list(schedule(profile))
    if ((packet["magic"], packet["version"], packet["stride"]) != (MAGIC, 1, ROW.size)
            or profile not in (5, 6) or packet["expected"] != len(visits)
            or packet["complete"] > packet["expected"]
            or len(raw) != HEADER.size + packet["complete"] * ROW.size
            or (mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (TEST, profile, 0))):
        raise ValueError("incorrect PSA1 header or selection")
    packet.update(profile=profile, mailbox=mailbox, domain=header[19:23], vi=header[23:37],
                  grade=header[37:41], origin=header[41], screen_hash=header[42], rows=[])
    for index, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(FIELDS, words[:16], strict=True))
        train = decode_arm(words[16:186])
        prefix, delay, lead = words[200], words[201], signed(words[202])
        if (train["visit"], prefix, lead, delay, row["window"], train["mode"]) != visits[index]:
            raise ValueError(f"incorrect PSA1 train at row {index}")
        row.update(index=index, train=train, prefix=prefix, delay=delay, lead=lead,
                   fall=dict(zip(RI_FIELDS, words[186:191], strict=True)),
                   rise=dict(zip(RI_FIELDS, words[191:196], strict=True)),
                   post=dict(zip(("lo", "hi", "word", "beam"), words[196:200], strict=True)))
        if train["complete"] == 2 and not train["flags"]:
            blocks = train["blocks"][:2]
            rise = row["rise"]
            row["events"] = [times(train, b, i) for i, b in enumerate(blocks)]
            row["bank_opening"] = [interval(b["issue_lo"], b["issue_hi"], rise["lo"], rise["hi"]) for b in blocks]
            row["setup_dwell"] = interval(blocks[0]["issue_lo"], blocks[0]["issue_hi"],
                                          row["setup_lo"], row["setup_hi"])
            row["neutral_dwell"] = interval(row["setup_lo"], row["setup_hi"],
                                            row["neutral_lo"], row["neutral_hi"])
        packet["rows"].append(row)
    return packet


def compare(first, second):
    phases = []
    for i in range(2):
        a, b = [row["events"][i] for row in (first, second)]
        beam_match = tuple(v & 0x3fe for v in a["beam"]) == tuple(v & 0x3fe for v in b["beam"])
        vi = common((a["offer_from_anchor"], b["offer_from_anchor"])) if beam_match else None
        bank = common((first["bank_opening"][i], second["bank_opening"][i]))
        phases.append(dict(vi=vi, bank=bank))
    bank_match = first["rise"]["after"] == second["rise"]["after"]
    dwell_gap = max(separation((first[k], second[k])) for k in ("setup_dwell", "neutral_dwell"))
    vi_matched = dwell_gap <= 32 and all(p["vi"] is not None for p in phases)
    a, b = [row["events"][1]["publication_or_vector"] for row in (first, second)]
    return dict(rows=[first["index"], second["index"]], phases=phases, vi_matched=vi_matched,
                ri_matched=vi_matched and bank_match and all(p["bank"] is not None for p in phases),
                setup_gap=dwell_gap, second_vector_delta=subtract(a, b),
                second_offer_delta=subtract(first["events"][1]["offer_from_anchor"],
                                            second["events"][1]["offer_from_anchor"]))


def contrasts(packet):
    rows = {}
    for r in packet["rows"]:
        if "events" in r:
            rows[r["train"]["visit"], r["lead"], r["delay"], r["train"]["mode"], r["window"], r["prefix"]] = r
    for (visit, lead, delay, mode, window, prefix), r in rows.items():
        if not window and (control := rows.get((visit, lead, delay, mode, 1, prefix))):
            yield dict(kind="active-minus-empty", prefix=prefix, **compare(r, control))
        if mode == 2 and (control := rows.get((visit, lead, delay, 1, window, prefix))):
            yield dict(kind="displaced-minus-warm", prefix=prefix, **compare(r, control))
        if prefix != 1:
            prev = PREFIXES[PREFIXES.index(prefix) - 1]
            if control := rows.get((visit, lead, delay, mode, window, prev)):
                yield dict(kind="prefix-increment", prefix=prefix, previous=prev, **compare(r, control))
        if lead and delay == 24 and (control := rows.get((visit, lead, 0, mode, window, prefix))):
            yield dict(kind="late-minus-early", prefix=prefix, **compare(r, control))
        if not window and mode == 2 and lead and delay in (0, 24):
            if control := rows.get((visit, lead, delay + 64, mode, 1, prefix)):
                yield dict(kind="active-minus-compensated-empty", prefix=prefix, **compare(r, control))


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or not passing_result(packet["grade"])
            or (packet["mailbox"] and not passing_result(packet["mailbox"]["result"]))):
        bad = [(row["index"], row["train"]["flags"]) for row in packet["rows"] if row["train"]["flags"]]
        raise ValueError(f"PSA1 flags {packet['flags']:#x}, grade {packet['grade']}, trains {bad}")
    if (packet["domain"], packet["dest"], packet["origin"], packet["source"] % 512) != (
            (0x40, 0x12, 7, 3), 0x1E8800, ORIGIN, 384):
        raise ValueError("unexpected PSA1 domain or address geometry")
    for row in packet["rows"]:
        train = row["train"]
        window = WINDOWS[row["window"]]
        rise = row["rise"]
        if (train["flags"] or train["complete"] != 2 or train["beam"] != 208 or
                row["origin_before"] != ORIGIN or row["origin_after"] != ORIGIN or
                row["vertical_before"] != window or row["vertical_after"] != window or
                (train["blocks"][0]["bytes"], train["blocks"][1]["bytes"]) != (4096, 128 * row["prefix"]) or
                ticks(train["edge_hi"], train["edge_lo"]) > 16 or (rise["before"] ^ rise["after"]) != 0x10000 or
                not rise["after"] & 0x10000):
            raise ValueError(f"incorrect PSA1 guards at row {row['index']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet))
        print(json.dumps(packet))
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
