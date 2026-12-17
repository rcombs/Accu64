#!/usr/bin/env python3
"""Decode RWO1 resident load/store address, register and gap comparisons."""

from argparse import ArgumentParser
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_load_store_spacing import elapsed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">30I")
ROW = Struct(">37I")
HEADER_FIELDS = ("magic version stride count complete flags elapsed code body close scratch "
                 "vi_control vi_h vi_v before after").split()
BASES = ("shared", "duplicate", "target")
FORMS = ("lw-alu", "lw-sw", "lw-dependent", "lwc1-alu", "lwc1-sw")
ALU = ("lw-alu", "lwc1-alu")
PHASES = GAPS = PASSES = 2
COPIES = (1, 4)
PLACEMENTS = 7
CELLS = len(COPIES) * PLACEMENTS * len(BASES) * len(FORMS) * GAPS * PHASES


def coordinates(ordinal):
    visit, index = divmod(ordinal, CELLS)
    if visit:
        index = CELLS - 1 - index
    index, phase = divmod(index, PHASES)
    index, gap = divmod(index, GAPS)
    index, form = divmod(index, len(FORMS))
    index, base = divmod(index, len(BASES))
    window, place = divmod(index, PLACEMENTS)
    return visit, place, base, form, gap, COPIES[window], phase


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1592, 0, 0, "RWO1"):
            raise ValueError("Expected the #1592 RWO1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Short RWO1 header")
    words = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, words[:16], strict=True))
    if (packet["magic"], packet["version"], packet["stride"], packet["count"]) != (
            0x52574F31, 1, ROW.size, PASSES * CELLS):
        raise ValueError("Unsupported RWO1 layout")
    if packet["complete"] > packet["count"] or len(raw) != HEADER.size + packet["complete"] * ROW.size:
        raise ValueError("RWO1 size disagrees with completed visits")

    placements = []
    for lead, distance in zip(words[16::2], words[17::2], strict=True):
        load, store = lead & 0x1FFFFFFF, (lead + distance) & 0x1FFFFFFF
        placements.append(dict(load=load, store=store, distance=distance,
                               page2k_cross=bool((load ^ store) & ~0x7FF),
                               page4k_cross=bool((load ^ store) & ~0xFFF),
                               load_word_offset=(load & 15) // 4, store_word_offset=(store & 15) // 4))
    rows = []
    for ordinal, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        if r[:7] != coordinates(ordinal):
            raise ValueError(f"Unexpected RWO1 arm at row {ordinal + 1}")
        visit, place, base, form, gap, copies, phase, flags, clocks = r[:9]
        stamp = r[9:15]
        opening = elapsed(stamp[0], stamp[1]) - 1
        closing = elapsed(stamp[3], stamp[4]) - 1
        valid = (opening in (0, 1) and closing in (0, 1)
                 and elapsed(stamp[0], stamp[2]) == 4 and elapsed(stamp[3], stamp[5]) == 3)
        count = elapsed(stamp[2], stamp[3])
        rows.append(dict(visit=visit, place=place, base=BASES[base], form=FORMS[form], gap=gap,
                         copies=copies, phase=phase, flags=flags, clocks=clocks, count=count,
                         computed_clocks=2 * count + closing - opening if valid else None,
                         observed_phase=(2 * (stamp[2] % 3) + opening) % 6 if valid else None,
                         stamp=stamp, ordered=r[15], d_pre=r[16:18], d_post=r[18:20],
                         i_pre=r[20:25], i_post=r[25:30], int_value=r[30], cop_value=r[31],
                         target=r[32], backing_before_writeback=r[33], alu_value=r[34], backing=r[35:37]))
    return packet | dict(magic="RWO1", sha256=sha256(raw).hexdigest(),
                         mailbox=mailbox, placements=placements, rows=rows)


def comparisons(packet):
    index = {(r["visit"], r["place"], r["base"], r["form"], r["gap"], r["copies"], r["phase"]): r
             for r in packet["rows"]}

    def effects(treatment, key, index_data):
        control = index.get(index_data)
        if control is None:
            return None
        return dict(treatment=treatment, clocks=index[key]["clocks"] - control["clocks"],
                    count=index[key]["count"] - control["count"], flags=index[key]["flags"] | control["flags"])

    pairs = []
    for key, row in index.items():
        visit, place, base, form, gap, copies, phase = key
        effects_for_row = []
        if form not in ALU:
            alu = ALU[form.startswith("lwc1")]
            effects_for_row.append(effects("store-minus-alu", key, (visit, place, base, alu, gap, copies, phase)))
            if base != "shared":
                effects_for_row.append(effects("base-minus-shared", key, (visit, place, "shared", form, gap, copies, phase)))
            if form == "lw-dependent":
                effects_for_row.append(effects("dependent-minus-independent", key,
                                               (visit, place, base, "lw-sw", gap, copies, phase)))
        if gap:
            effects_for_row.append(effects("one-gap-minus-adjacent", key, (visit, place, base, form, 0, copies, phase)))
        if copies > 1:
            effects_for_row.append(effects("four-pairs-minus-one", key, (visit, place, base, form, gap, 1, phase)))
        if place >= 4:
            effects_for_row.append(effects("cross4k-minus-anchor", key, (visit, place - 3, base, form, gap, copies, phase)))
        coordinates = {key: row[key] for key in ("visit", "place", "base", "form", "gap", "copies", "phase")}
        pairs.extend(coordinates | effect for effect in effects_for_row if effect is not None)
    return pairs


def summary(rows):
    bands = defaultdict(Counter)
    for row in rows:
        key = f'{row["copies"]}/{row["form"]}/gap{row["gap"]}'
        bands[key][row["clocks"]] += 1
    return {key: dict(sorted(bands[key].items())) for key in sorted(bands)}


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true", help="Require complete valid tag, data and phase witnesses.")
    parser.add_argument("--rows", action="store_true", help="Retain the full row list in the output.")
    opts = parser.parse_args()
    packet = decode(opts.raw.read_bytes())
    invalid = packet["flags"] or packet["complete"] != packet["count"] or any(
        r["flags"] or r["computed_clocks"] != r["clocks"] or r["observed_phase"] != r["phase"]
        for r in packet["rows"])
    packet["clock_histograms"] = summary(packet["rows"])
    packet["comparisons"] = comparisons(packet)
    if not opts.rows:
        del packet["rows"]
    print(json.dumps(packet, indent=2))
    return int(opts.check and bool(invalid))


if __name__ == "__main__":
    raise SystemExit(main())
