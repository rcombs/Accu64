#!/usr/bin/env python3
"""Decode SPX1 PIF selections, external backing reads, and quiet cursor taps."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_rdram_post_grant_row import difference, intersection, signed
from check_si_packet_grants import decode, word_choice
from scope_mailbox import decode as mailbox


def classify(rows):
    quiet = defaultdict(list)
    observed = []
    precedes = []
    for i, row in enumerate(rows):
        row["index"] = i
        beat = row["beat"]
        words = (row["readback"][2 * beat:2 * beat + 2] if row["direction"] else
                 [row["sp_hi"], row["sp_lo"]])
        row["selection_words"] = words
        row["selection"] = word_choice(beat, words)
        steps = row["steps"]
        if "sp-write" in steps:
            row["writer_pc"] = steps["sp-write"]["reserved"]
        row["cursor_bytes"] = steps["lw"]["lo"] - row["packet"] if row["tap_name"] == "si-dram" else None
        row["sp_busy"] = bool(steps["lw"]["lo"] & 4) if row["tap_name"] == "sp-status" else None
        if not row["done"]:
            continue
        access = steps.get("sp-write") or steps.get("sp")
        if access is None:
            continue
        if row["tap_name"] == "ram-qword":
            backing = steps["ld"]
            row["backing_from_offer"] = [signed(backing["open"] - access["close"]),
                                         signed(backing["close"] - access["open"])]
        key = tuple(row[k] for k in ("direction", "place", "reverse", "beat", "sp_age", "order"))
        if row["tap_name"] == "none":
            quiet[key].append(row)
        else:
            observed.append((key, row, access))
        cursor = row["cursor_bytes"]
        if row["direction"] and cursor and cursor >= 8 * beat:
            reader = steps["lw"]
            lead = [signed(access["open"] - reader["close"]), signed(access["close"] - reader["open"])]
            if lead[0] > 0 and row["selection"] == "new":
                relation = "at-target" if cursor == 8 * beat else "past-target"
                precedes.append(dict(index=i, beat=beat, cursor=cursor, relation=relation, cursor_lead=lead))

    pairs = []
    for key, row, access in observed:
        for base in quiet.get(key, []):
            control = base["steps"].get("sp-write") or base["steps"]["sp"]
            pairs.append(dict(key=key, observer=row["tap_name"], tap_age=row["tap_age"],
                              index=row["index"], control=base["index"],
                              same_count_residue=row["si_count_residue"] == base["si_count_residue"],
                              si_ri_overlap=intersection(row["si_ri_aperture"], base["si_ri_aperture"]),
                              offer_overlap=intersection(access["si_aperture"], control["si_aperture"]),
                              offer_delta=difference(access["si_aperture"], control["si_aperture"]),
                              selected=row["selection"], quiet=base["selection"]))
    return pairs, precedes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        meta, raw = mailbox(raw)
        if meta["id"] != 4047:
            raise ValueError("Expected a #4047 mailbox")
    header, rows = decode(raw, source_sample=True)
    comparisons, cursor_precedes = classify(rows)
    print(json.dumps(dict(header=header, rows=rows, observer_comparisons=comparisons,
                          cursor_precedes=cursor_precedes), indent=2))
    if args.check and (header["flags"] or not rows or header["expected"] != len(rows) or
                       any(r["flags"] or not r["done"] for r in rows)):
        parser.exit(1, "SPX1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
