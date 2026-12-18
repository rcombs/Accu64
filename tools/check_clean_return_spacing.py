#!/usr/bin/env python3
"""Decode CRS1 clean-return timing, tags and same-opening contrasts."""

from argparse import ArgumentParser
from collections import Counter
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox

HEADER = Struct(">4s45I")
ROW = Struct(">41I")
FORMS = (
    ("near", 80, "idle"), ("near", 104, "idle"), ("near", 120, "idle"),
    ("near", 136, "idle"), ("near", 232, "idle"), ("near", 80, "dense-first"),
    ("near", 120, "uncached"), ("near", 232, "uncached"),
    ("disjoint", 80, "idle"), ("disjoint", 120, "idle"), ("disjoint", 232, "idle"),
    ("remote", 80, "idle"), ("remote", 120, "idle"), ("remote", 232, "idle"),
)
PAGES = {"near": 0x804be200, "disjoint": 0x804be210, "remote": 0x805bc200}
MODES = ("closed", "visible")
CELLS = 4 * len(FORMS)
MASK = 0xffffffff


def count(after, before):
    return (after - before) & MASK


def overlap(*rows):
    low = max(row["opening"][0] for row in rows)
    high = min(row["opening"][1] for row in rows)
    return (low, high) if low <= high else None


def decode(data):
    if data.startswith(b"ASMB"):
        info, data = mailbox(data)
        if (info["id"], info["parameter"], info["status"]) != (2424, 0, 0):
            raise ValueError("Expected the #2424 cold mailbox")
    magic, version, stride, expected, complete, flags, elapsed, *setup = HEADER.unpack_from(data)
    if (magic, version, stride, expected) != (b"CRS1", 1, ROW.size, 4 * CELLS):
        raise ValueError("Unsupported CRS1 layout")
    if complete > expected or len(data) != HEADER.size + complete * ROW.size:
        raise ValueError("Invalid CRS1 packet size")
    words = ("worker", "first_pc", "second_pc", "gap_pc", "final_pc", "first_address", "warm_address",
             "gap_address", "origin", "busy_before", "busy_after")
    result = dict(zip(words, setup[:11], strict=True), complete=complete, expected=expected,
                  flags=flags, elapsed_count=elapsed,
                  video={name: setup[11 + 14*i:25 + 14*i] for i, name in enumerate(MODES)})
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        sweep, step = divmod(i, CELLS)
        mode, visit = divmod(sweep, 2)
        form, state = divmod(CELLS - step - 1 if visit else step, 4)
        warm, phase = divmod(state, 2)
        placement, nominal, stimulus = FORMS[form]
        middle = PAGES[placement]
        target = result["warm_address"] if warm else result["first_address"]
        if w[:8] != (mode, visit, form, warm, phase, 60 + 4*step, middle, target):
            raise ValueError(f"Unexpected CRS1 visit {i}")
        edge, beam, prefix, gap, stamp = w[12:14], w[14:17], w[17:21], w[21:23], w[23:29]
        start_half = count(stamp[1], stamp[0]) - 1
        end_half = count(stamp[4], stamp[3]) - 1
        clocks = 2 * count(stamp[3], stamp[2]) + end_half - start_half
        phase_ok = (start_half in (0, 1) and end_half in (0, 1)
                    and count(stamp[2], stamp[0]) == 4 and count(stamp[5], stamp[3]) == 3
                    and (2 * (stamp[2] % 3) + start_half) % 6 == phase and clocks == w[9])
        rows.append(dict(mode=MODES[mode], visit=visit, form=form, warm=bool(warm), phase=phase,
                         line=w[5], middle=middle, target=target, placement=placement, stimulus=stimulus,
                         nominal_spacing=nominal, flags=w[8], clocks=w[9], ri=w[10:12], edge=edge,
                         beam=beam, prefix=prefix, gap=gap, stamp=stamp, values=w[29:33],
                         d_pre=w[33:36], d_post=w[36:39], i_errors=w[39:41], phase_ok=phase_ok,
                         opening=[count(stamp[2], t) for t in reversed(edge)],
                         actual_spacing=count(stamp[2], prefix[2]),
                         first_to_middle=count(prefix[2], prefix[0]),
                         first_interval=count(prefix[1], prefix[0]),
                         middle_interval=count(prefix[3], prefix[2]),
                         gap_interval=count(gap[1], gap[0])))
    result["rows"] = rows
    return result


def pairs(rows):
    index = {(r["mode"], r["visit"], r["form"], r["phase"], r["warm"]): r for r in rows}
    for (mode, visit, form, phase, warm), target in index.items():
        if warm:
            continue
        resident = index.get((mode, visit, form, phase, True))
        if not resident or target["flags"] or resident["flags"]:
            continue
        age = overlap(target, resident)
        yield dict(mode=mode, visit=visit, form=form, phase=phase, opening=age,
                   target=target["clocks"], warm=resident["clocks"], extra=target["clocks"] - resident["clocks"],
                   spacing=target["actual_spacing"], warm_spacing=resident["actual_spacing"])


def contrasts(rows):
    index = {(r["mode"], r["visit"], r["form"], r["phase"], r["warm"]): r for r in rows}
    comparisons = (("near-short-minus-long", 0, 4), ("near-104-minus-120", 1, 2),
                   ("near-136-minus-120", 3, 2), ("dense-first-minus-quiet", 5, 0),
                   ("uncached-minus-quiet-120", 6, 2), ("uncached-minus-quiet-long", 7, 4),
                   ("remote-minus-near-short", 11, 0), ("remote-minus-near-120", 12, 2),
                   ("remote-minus-near-long", 13, 4))
    for mode in MODES:
        changes = [(name, mode, form, mode, control) for name, form, control in comparisons]
        if mode == "visible":
            changes += [("visible-minus-closed", mode, form, "closed", form) for form in range(len(FORMS))]
        for name, active, form, comparison, control in changes:
            for visit in range(2):
                for phase in range(2):
                    group = [index.get((m, visit, f, phase, warm))
                             for m, f in ((active, form), (comparison, control)) for warm in (False, True)]
                    if any(r is None or r["flags"] for r in group):
                        continue
                    age = overlap(*group)
                    yield dict(name=name, mode=mode, form=form, control=control, visit=visit, phase=phase,
                               opening=age, signed=group[0]["clocks"] - group[1]["clocks"] -
                               group[2]["clocks"] + group[3]["clocks"])


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--rows", action="store_true")
    parser.add_argument("--check", action="store_true", help="Require a complete, valid packet")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    rows = packet.pop("rows")
    paired = list(pairs(rows))
    counts = {}
    for r in paired:
        form = r["form"]
        key = f"{r['mode']}/{form}/{FORMS[form]}"
        item = counts.setdefault(key, dict(target=Counter(), warm=Counter(), signed=Counter(),
                                           spacing=Counter(), unmatched=0))
        item["target"][r["target"]] += 1
        item["warm"][r["warm"]] += 1
        item["spacing"][r["spacing"]] += 1
        if r["opening"] is None:
            item["unmatched"] += 1
        else:
            item["signed"][r["extra"]] += 1
    packet.update(row_flags=Counter(r["flags"] for r in rows), timing=counts,
                  guest_ms=packet["elapsed_count"] / 46875)
    if args.rows:
        packet.update(rows=rows, pairs=paired, contrasts=list(contrasts(rows)))
    print(json.dumps(packet, indent=2))
    if args.check and (packet["complete"] != packet["expected"] or packet["flags"]
                       or any(r["flags"] or not r["phase_ok"] for r in rows)):
        parser.exit(1, "CRS1 has missing or invalid observations\n")


if __name__ == "__main__":
    main()
