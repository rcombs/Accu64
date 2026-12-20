#!/usr/bin/env python3
"""Decode FDH1 and report signed dirty-pair contrasts at common openings."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from check_interleaved_dirty_walk import exact_clocks, shared, udelta
from scope_mailbox import decode as decode_mailbox

ID, MAGIC = 2446, 0x46444831
HEADER = struct.Struct(">54I")
ROW = struct.Struct(">93I")
HEADER_FIELDS = (
    "magic version stride count done flags elapsed code body close store load "
    "a b resident_b walk0 walk1 spill hit origin"
).split()
ROW_FIELDS = "pass_index cut profile phase dirty flags clocks ri_pre ri_post beam_after".split()
CUTS = ("store", "pair", "one", "two")
PROFILES = (
    "original", "a_same_row", "a_other_row", "b_same_row", "b_other_row",
    "fresh_original", "aged_empty", "fresh_empty",
)


def decode_row(w):
    r = dict(zip(ROW_FIELDS, w[:10], strict=True))
    t = w[16:]
    r.update(final=w[10:16], b=t[0], cold=t[1], iterations=t[2], origin=t[4],
             edge=t[5:7], beam=t[7:9], seed=t[9:11], pre_tags=t[11:15], post_tags=t[15:19],
             walker_pre=(t[19:27], t[27:35]), walker_post=(t[35:43], t[43:51]), stamps=t[51:57],
             values=t[57:64], errors=t[64], ordered=t[65], backing=t[66:68], saved_tag=t[68:70],
             primer=t[70], primer_address=t[71], fresh=t[72], prep=t[73:75], primer_read=t[75:77])
    r["opening"] = [udelta(r["stamps"][2], edge) for edge in reversed(r["edge"])]
    r["prep_age"] = udelta(r["stamps"][2], r["prep"][1])
    r["primer_count"] = udelta(r["primer_read"][1], r["primer_read"][0])
    return r


def decode(raw):
    box = None
    if raw.startswith(b"ASMB"):
        box, raw = decode_mailbox(raw)
        if (box["id"], box["parameter"], box["raw_magic"]) != (ID, 0, "FDH1"):
            raise ValueError("expected the #2446 FDH1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated FDH1 header")
    words = HEADER.unpack_from(raw)
    p = dict(zip(HEADER_FIELDS, words[:20], strict=True))
    if (p["magic"], p["version"], p["stride"], p["count"]) != (MAGIC, 1, ROW.size, 256):
        raise ValueError("incorrect FDH1 identity")
    if p["done"] > p["count"] or len(raw) != HEADER.size + p["done"] * ROW.size:
        raise ValueError("incorrect FDH1 packet length")
    p.update(mailbox=box, primers=words[20:25], h_after=words[25],
             video=(words[26:40], words[40:54]), rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = decode_row(w)
        visit, cell = divmod(i, 128)
        cell = 127 - cell if visit else cell
        expected = visit, cell // 4 % 4, cell // 16, cell // 2 % 2, cell % 2
        if tuple(r[key] for key in ROW_FIELDS[:5]) != expected:
            raise ValueError(f"incorrect FDH1 schedule at row {i}")
        r["sequence"] = i
        p["rows"].append(r)
    return p


def check(p):
    if p["flags"] or p["done"] != p["count"] or (p["mailbox"] and p["mailbox"]["status"]):
        failures = [(r["sequence"], r["flags"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"FDH1 flags {p['flags']:#x}, {p['done']} visits, failed {failures[:20]}")
    if p["mailbox"]:
        kind, value, lower, upper = p["mailbox"]["result"]
        if kind not in (1, 8) or not lower <= value <= upper:
            raise ValueError(f"FDH1 console verdict {kind}, expected {lower}…{upper}, got {value}")
    for r in p["rows"]:
        count = r["stamps"]
        phase = 2 * (udelta(count[2], r["origin"]) % 3) + udelta(count[1], count[0]) - 1
        if r["flags"] or exact_clocks(count) != r["clocks"] or phase != r["phase"]:
            raise ValueError(f"incorrect FDH1 clocks at row {r['sequence']}")


def contrasts(p):
    rows = defaultdict(dict)
    for r in p["rows"]:
        if not r["flags"]:
            rows[r["pass_index"], r["phase"], r["profile"]][r["cut"], r["dirty"]] = r
    for (visit, phase, profile), group in rows.items():
        if len(group) != 8:
            continue
        for cut, name in enumerate(CUTS):
            arms = [group[cut, i] for i in (0, 1)]
            result = dict(pass_index=visit, phase=phase, profile=PROFILES[profile], cut=name,
                          opening=shared(arms), sequences=[r["sequence"] for r in arms],
                          beam=[r["beam"][1] for r in arms], ri=[[r["ri_pre"], r["ri_post"]] for r in arms],
                          resident=arms[0]["clocks"], dirty=arms[1]["clocks"],
                          dirty_cost=arms[1]["clocks"] - arms[0]["clocks"])
            if profile:
                control = {5: 0, 6: 0, 7: 6}.get(profile, 0)
                original = rows.get((visit, phase, control), {})
                if (cut, 0) in original and (cut, 1) in original:
                    refs = [original[cut, i] for i in (0, 1)]
                    result["control"] = PROFILES[control]
                    result["control_sequences"] = [r["sequence"] for r in refs]
                    result["control_opening"] = shared(arms + refs)
                    result["relative_dirty_cost"] = result["dirty_cost"] - (refs[1]["clocks"] - refs[0]["clocks"])
            yield result

        arms = [group[cut, dirty] for cut in (2, 3) for dirty in (0, 1)]
        first = arms[1]["clocks"] - arms[0]["clocks"]
        recurring = arms[3]["clocks"] - arms[2]["clocks"] - first
        yield dict(pass_index=visit, phase=phase, profile=PROFILES[profile],
                   opening=shared(arms), sequences=[r["sequence"] for r in arms],
                   first=first, recurring=recurring, first_minus_recurring=first - recurring)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    result = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["contrasts"] = list(contrasts(p))
        if not args.rows:
            del p["rows"]
        result[str(path)] = p
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
