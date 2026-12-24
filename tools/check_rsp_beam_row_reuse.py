#!/usr/bin/env python3
"""Decode BBR1 shared-row CPU prefixes and signed video-fetch contrasts."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rsp_beam_bank import EDGE, LIVE, RESULT, count_delta
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">39I")
ROW = Struct(">48Ii")
CUTS = (1, 2, 3, 19, 20, 21, 22, 23)
LAYOUTS = ("nominal", "matched-offset", "one-row")
MODES = ("visible", "fetch-closed")
PLACES = ("shared-row", "different-row", "other-bank")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("truncated BBR1 row-reuse header")
    h = HEADER.unpack_from(data)
    (magic, version, stride, profile, count, expected, flags, elapsed, origin, line,
     load_pc, control, vertical, horizontal, gap, pitch, scale_x, scale_y) = h[:18]
    if (magic, version, stride, line, load_pc, gap, pitch) != (0x42425231, 3, ROW.size, 142, 0x801ea27c, 1, 640):
        raise ValueError("unexpected BBR1 row-reuse layout")
    if profile not in (9, 10) or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2840, profile, 0):
        raise ValueError("wrong BBR1 row-reuse selection")
    layouts = {key: dict(scanout=w[0], taps=w[1:4], loads=dict(zip(PLACES, w[4:7], strict=True)))
               for key, w in zip(LAYOUTS, (h[i:i+7] for i in range(18, len(h), 7)), strict=True)}
    cells = list(product(range(len(LAYOUTS)), (1, 2), (0, 3), CUTS, (0, 4, 8)))
    visits = [(visit, *cell) for visit in ((1, 0) if profile == 10 else (0, 1))
              for cell in (reversed(cells) if visit else cells)]
    if expected != len(visits) or count > expected or len(data) != HEADER.size + count * stride:
        raise ValueError("incorrect BBR1 row-reuse packet size")
    samples = []
    fields = (*LIVE, *RESULT, "prefix", "mode", "close0", "close1", "close2", "cycles",
              "pre_age", "layout", "visible_excess")
    for index, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        before = dict(zip(EDGE, words[:8], strict=True))
        after = dict(zip(EDGE, words[8:16], strict=True))
        row = dict(zip(fields, words[16:], strict=True))
        if tuple(row[k] for k in ("visit", "layout", "mode", "phase", "prefix", "arm")) != visits[index]:
            raise ValueError(f"unexpected BBR1 row-reuse visit at row {index}")
        row.update(index=index, before=before, after=after, mode=MODES[row["mode"] - 1],
                   layout=LAYOUTS[row["layout"]], placement=PLACES[row["arm"] // 4])
        row["load"] = layouts[row["layout"]]["loads"][row["placement"]]
        row["open_age"] = [count_delta(row["open2"], row[k]) for k in ("beam_hi", "beam_lo")]
        samples.append(row)
    return dict(id=2840, version=version, profile=profile, count=count, expected=expected, flags=flags,
                elapsed=elapsed, origin=origin, line=line, load_pc=load_pc, control=control, vertical=vertical,
                horizontal=horizontal, gap=gap, pitch=pitch, scale_x=scale_x, scale_y=scale_y,
                layouts=layouts, mailbox=mailbox, samples=samples)


def contrasts(samples):
    groups = defaultdict(dict)
    for row in samples:
        groups[row["layout"], row["visit"], row["phase"], row["prefix"]][row["mode"], row["placement"]] = row
    for (layout, visit, phase, prefix), cells in sorted(groups.items()):
        if len(cells) != len(MODES) * len(PLACES):
            continue
        rows = [cells[key] for key in product(MODES, PLACES)]
        ri_config = all(len({r[edge]["ri"] & ~0x10000 for r in rows}) == 1 for edge in ("before", "after"))
        age = [max(r["open_age"][0] for r in rows), min(r["open_age"][1] for r in rows)]
        excess = {place: cells[MODES[0], place]["cycles"] - cells[MODES[1], place]["cycles"] for place in PLACES}
        yield dict(layout=layout, visit=visit, phase=phase, prefix=prefix, opening=age,
                   matched=age[0] <= age[1] and ri_config, indices=[r["index"] for r in rows],
                   ri_config=[rows[0][edge]["ri"] & ~0x10000 for edge in ("before", "after")],
                   excess=excess, row_turn=excess["different-row"] - excess["shared-row"],
                   bank_penalty=excess["different-row"] - excess["other-bank"],
                   reuse_minus_other=excess["shared-row"] - excess["other-bank"])


def origin_contrasts(pairs):
    cells = {(row["layout"], row["visit"], row["phase"], row["prefix"]): row for row in pairs}
    for visit, phase, prefix in product(range(2), (0, 3), CUTS):
        a = cells.get(("matched-offset", visit, phase, prefix))
        b = cells.get(("one-row", visit, phase, prefix))
        if a is None or b is None:
            continue
        age = [max(a["opening"][0], b["opening"][0]), min(a["opening"][1], b["opening"][1])]
        yield dict(visit=visit, phase=phase, prefix=prefix, opening=age,
                   matched=a["matched"] and b["matched"] and age[0] <= age[1] and a["ri_config"] == b["ri_config"],
                   row_cost_drop=a["row_turn"] - b["row_turn"])


def interval(values):
    lo, hi = min(values), max(values)
    return str(lo) if lo == hi else f"{lo}..{hi}"


def summary(packet, pairs, shift):
    print(f'#{packet["id"]}/{packet["profile"]}: {packet["count"]}/{packet["expected"]} visits, '
          f'flags {packet["flags"]:#x}, {sum(p["matched"] for p in pairs)}/{len(pairs)} matched sextets')
    for layout, plan in packet["layouts"].items():
        group = [p for p in pairs if p["layout"] == layout and p["matched"]]
        taps = " ".join(hex(a) for a in plan["taps"])
        loads = " ".join(hex(a) for a in plan["loads"].values())
        print(f"\n{layout} at {plan['scanout']:#x}, source lines {taps}, CPU loads {loads}")
        print("prefix   shared−closed  different−closed   other−closed   row cost   bank cost   shared−other")
        for cut in CUTS:
            chosen = [c for c in group if c["prefix"] == cut]
            if not chosen:
                continue
            values = [interval([c["excess"][place] for c in chosen]) for place in PLACES]
            values.extend(interval([c[k] for c in chosen]) for k in ("row_turn", "bank_penalty", "reuse_minus_other"))
            print(f"{cut:6}" + "".join(f"{value:>15}" for value in values))
    print("\nOrigin shift at fixed CPU addresses, reduction in different-row minus shared-row cost")
    for cut in CUTS:
        values = [r["row_cost_drop"] for r in shift if r["prefix"] == cut and r["matched"]]
        if values:
            print(f"{cut:6} {interval(values):>15}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", action="store_true", help="include raw visits and signed pairs")
    parser.add_argument("--check", action="store_true", help="require a complete passing fixture")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        pairs = list(contrasts(report["samples"]))
        shift = list(origin_contrasts(pairs))
        if args.json:
            print(json.dumps(dict(**report, contrasts=pairs, origin_contrasts=shift), indent=2))
        else:
            summary(report, pairs, shift)
        if args.check:
            if (report["flags"] or report["count"] != report["expected"] or
                    any(r["flags"] for r in report["samples"]) or any(not d["matched"] for d in pairs) or
                    any(not d["matched"] for d in shift if d["prefix"] == 21) or
                    (report["mailbox"] and not passing_result(report["mailbox"]["result"]))):
                raise ValueError("BBR1 row-reuse scope did not pass")
            for pair in pairs:
                for place, index in zip(PLACES, pair["indices"][:len(PLACES)], strict=True):
                    if report["samples"][index]["visible_excess"] != pair["excess"][place]:
                        raise ValueError(f"missing BBR1 row-reuse contrast at row {index}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
