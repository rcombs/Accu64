#!/usr/bin/env python3
"""Decode one-shot SI/SP data and completion apertures from SPG1."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed

HEADER_FIELDS = """
magic version profile expected count flags stride elapsed origin code seed_pc si_pc
sp_pc word_pc qword_pc terminal_pc si_saved saved_dram saved_mask
saved_control saved_h saved_v initial_ri final_ri restored_dram restored_mask
restored_mi restored_control restored_h restored_v
""".split()
ROW_FIELDS = """
direction place beat tap busy order sp_age tap_age reverse flags si_before mi_before
ri_after beam_after si_after si_dram mi_after si_ack mi_ack sp_after sp_dram sp_mem
sp_hi sp_lo
""".split()
CLOCK_FIELDS = """
origin seed packet step_count tail_age tail_busy ri_lo ri_hi ri_value beam seed_open
seed_close seed_irq_lo seed_irq_hi seed_last_lo seed_last_hi anchor tail_last_lo
tail_last_hi tail_open tail_close tail_value done
""".split()
STEP_FIELDS = "age op address open close hi lo reserved".split()
HEADER = Struct(f">{len(HEADER_FIELDS) + 32}I")
ROW = Struct(f">{len(ROW_FIELDS) + 16 + 3 * len(STEP_FIELDS) + len(CLOCK_FIELDS)}I")
OPS = ("si", "sp", "lw", "ld", "count", "si-sham", "sp-write", "sp-write")
DIRECTIONS = ("pif-to-ram", "ram-to-pif")
PLACEMENTS = ("parked", "same-qword", "next-page", "same-value")
TAPS = ("none", "si-status", "si-dram", "ram-qword", "sp-word", "count", "sp-status")
SP_SEED = 0x385CE601


def tag(word, fresh):
    prefix = 0x711F0000 if fresh else 0x43A60000
    return (0xFE000000 | (prefix >> 8)) if word == 0 else prefix | (word << 8)


def absolute_bracket(lo, hi, begin):
    return [signed(lo - begin), signed(hi - begin)]


def edge_bracket(row, lo, hi):
    return [signed(lo - row["ri_hi"]), signed(hi - row["ri_lo"])]


def word_choice(beat, pair):
    old = [tag(2 * beat + i, False) for i in range(len(pair))]
    new = [tag(2 * beat + i, True) for i in range(len(pair))]
    if pair == old:
        return "old"
    if pair == new:
        return "new"
    if all(value in (old[i], new[i]) for i, value in enumerate(pair)):
        return "mixed"
    return "other"


def decode(raw, *, source_sample=False):
    header_words = HEADER.unpack_from(raw)
    header = dict(zip(HEADER_FIELDS, header_words[:len(HEADER_FIELDS)], strict=True))
    header["saved_packet"] = list(header_words[-32:-16])
    header["restored_packet"] = list(header_words[-16:])
    magic = 0x53505831 if source_sample else 0x53504731
    if (header["magic"], header["version"], header["stride"]) != (magic, 1, ROW.size):
        raise ValueError("Invalid SI packet grant header")
    if len(raw) != HEADER.size + header["count"] * ROW.size:
        raise ValueError("Unexpected SPG1 packet length")
    rows = []
    base = len(ROW_FIELDS)
    for words in ROW.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(ROW_FIELDS, words[:base], strict=True))
        row["sp_age"] = signed(row["sp_age"])
        row["tap_age"] = signed(row["tap_age"])
        row["readback"] = list(words[base:base + 16])
        row.update(zip(CLOCK_FIELDS, words[-len(CLOCK_FIELDS):], strict=True))
        row["direction_name"] = DIRECTIONS[row["direction"]]
        row["placement"] = PLACEMENTS[row["place"]]
        row["tap_name"] = TAPS[row["tap"]]
        row["terminal"] = ("mi-si", "busy-clear")[row["busy"]]
        row["steps"] = {}
        for i in range(row["step_count"]):
            first = base + 16 + i * len(STEP_FIELDS)
            step = dict(zip(STEP_FIELDS, words[first:first + len(STEP_FIELDS)], strict=True))
            step["age"] = signed(step["age"])
            step["duration"] = signed(step["close"] - step["open"])
            row["steps"][OPS[step["op"]]] = step
        if row["done"]:
            offer = row["steps"].get("si") or row["steps"]["si-sham"]
            row["seed_ri_aperture"] = edge_bracket(row, row["seed_open"], row["seed_close"])
            row["seed_to_si"] = difference(
                absolute_bracket(offer["open"], offer["close"], row["seed_open"]),
                [0, signed(row["seed_close"] - row["seed_open"])])
            row["si_count_residue"] = signed(offer["open"] - row["origin"]) % 3
            row["si_ri_aperture"] = edge_bracket(row, offer["open"], offer["close"])
            row["offer_to_terminal_read"] = [
                signed(row["tail_open"] - offer["close"]), signed(row["tail_close"] - offer["open"])]
            row["offer_to_terminal"] = (
                [signed(row["tail_last_lo"] - offer["close"]), signed(row["tail_close"] - offer["open"])]
                if row["tail_last_hi"] else None)
            for step in row["steps"].values():
                step["si_aperture"] = [signed(step["open"] - offer["close"]),
                                       signed(step["close"] - offer["open"])]
                step["ri_aperture"] = edge_bracket(row, step["open"], step["close"])
        if row["tap_name"] == "ram-qword":
            step = row["steps"]["ld"]
            row["tap_data"] = word_choice(row["beat"], [step["hi"], step["lo"]])
        elif row["tap_name"] == "sp-word":
            word = row["steps"]["lw"]["lo"]
            if word == SP_SEED:
                row["tap_data"] = "seed"
            elif row["placement"] == "next-page":
                row["tap_data"] = "adjacent"
            else:
                row["tap_data"] = word_choice(row["beat"], [word])
        if row["placement"] == "same-qword":
            row["sp_data"] = word_choice(row["beat"], [row["sp_hi"], row["sp_lo"]])
        rows.append(row)
    return header, rows


def matched(rows):
    cells = defaultdict(dict)
    for row in rows:
        if row["flags"] or not row["done"] or row["order"] or row["place"] == 0:
            continue
        key = tuple(row[field] for field in ("direction", "reverse", "beat", "tap", "busy", "sp_age", "tap_age"))
        cells[key][row["place"]] = row
    pairs = []
    for key, pair in cells.items():
        if pair.keys() != {1, 2}:
            continue
        own, adj = pair[1], pair[2]
        same_residue = own["si_count_residue"] == adj["si_count_residue"]
        sp_common = intersection(own["steps"]["sp"]["si_aperture"], adj["steps"]["sp"]["si_aperture"])
        ri_common = intersection(own["si_ri_aperture"], adj["si_ri_aperture"])
        same_bank = own["ri_value"] == adj["ri_value"]
        pairs.append(dict(key=key, same_residue=same_residue, same_bank=same_bank, common_sp=sp_common,
                          common_ri=ri_common, terminal_delta=difference(own["offer_to_terminal"],
                                                                         adj["offer_to_terminal"])))
    return pairs


def local_contrasts(rows):
    groups = defaultdict(dict)
    for row in rows:
        if row["flags"] or not row["done"] or row["tap_name"] != "sp-word" or row["order"] not in (0, 3):
            continue
        key = tuple(row[field] for field in ("direction", "reverse", "place", "beat", "sp_age", "tap_age"))
        groups[key][row["order"]] = row
    pairs = []
    for key, group in groups.items():
        if group.keys() != {0, 3}:
            continue
        live, sham = group[0], group[3]
        a, b = live["steps"]["lw"], sham["steps"]["lw"]
        pairs.append(dict(key=key, same_residue=live["si_count_residue"] == sham["si_count_residue"],
                          common_ri=intersection(live["si_ri_aperture"], sham["si_ri_aperture"]),
                          common_sp=intersection(live["steps"]["sp"]["si_aperture"],
                                                 sham["steps"]["sp"]["si_aperture"]),
                          return_delta=a["duration"] - b["duration"],
                          live_word=live["tap_data"], sham_word=sham["tap_data"]))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        from scope_mailbox import decode as mailbox
        _, raw = mailbox(raw)
    header, rows = decode(raw)
    print(json.dumps(dict(header=header, rows=rows, matched=matched(rows),
                          local_contrasts=local_contrasts(rows)), indent=2))
    if args.check and (header["flags"] or header["count"] != header["expected"] or not rows or
                       any(r["flags"] or not r["done"] for r in rows)):
        parser.exit(1, "SPG1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
