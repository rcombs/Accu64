#!/usr/bin/env python3
"""Decode VSB1 and compare cache victims at matched refresh openings."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as mailbox_decode
except ImportError:
    from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">58I")
ROW = Struct(">38I")
PLANS = (
    "one-line one-word", "one-line four-word", "five-line one-word", "five-line four-word",
    "five-line one-word drain", "five-line four-word drain",
    "five-line one-word I refill", "five-line four-word I refill", "split eight-word groups",
)
PLACEMENTS = ("near", "same-device bank", "other-device")
METRICS = ("first_store", "last_store", "issue_span", "ordered_read", "through_ordered")


def elapsed(later, earlier):
    return (later - earlier) & 0xFFFFFFFF


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2467, "VSB1"):
            raise ValueError("Expected a #2467 VSB1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VSB1 header")
    words = HEADER.unpack_from(raw)
    names = (
        "magic version parameter flags count expected stride elapsed code first_pc last_pc ifill_pc split_pc "
        "target near bank device lead boot_stamp boot_vertical boot_horizontal boot_leap "
        "initial_ri final_ri busy_before busy_after"
    )
    p = dict(zip(names.split(), words))
    parameter = p["parameter"]
    cells = [(plan, placement, dirty) for plan in range(len(PLANS))
             for placement in range(len(PLACEMENTS)) for dirty in (0, 1)]
    if ((p["magic"], p["version"], p["stride"], p["expected"]) != (0x56534231, 1, ROW.size, 2 * len(cells))
            or parameter not in (3, 4) or (mailbox and mailbox["parameter"] != parameter)
            or p["count"] > p["expected"] or len(raw) != HEADER.size + p["count"] * ROW.size):
        raise ValueError("Unexpected VSB1 layout or selection")
    p.update(zip(("saved", "before", "after", "restored"),
                 (words[i:i + 8] for i in range(26, len(words), 8)), strict=True))
    p.update(mailbox=mailbox, rows=[])
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, len(cells))
        if visit ^ (parameter == 4):
            slot = len(cells) - 1 - slot
        if w[:4] != (visit, *cells[slot]):
            raise ValueError(f"Unexpected VSB1 visit at row {i}")
        r = dict(zip("visit plan placement dirty flags data_errors alias_errors guard_errors".split(), w))
        fields = "previous_ri gate open first last_open last issue ordered witness after_ri after_count anchored"
        r.update(zip(fields.split(), w[14:26], strict=True))
        r.update(fall=w[8:11], rise=w[11:14], pre_tags=w[26:31], post_tags=w[31:36], victim_witness=w[36:38],
                 shape=PLANS[r["plan"]], address=PLACEMENTS[r["placement"]])
        r.update(first_store=elapsed(r["first"], r["open"]), last_store=elapsed(r["last"], r["last_open"]),
                 issue_span=elapsed(r["issue"], r["open"]), ordered_read=elapsed(r["ordered"], r["issue"]),
                 through_ordered=elapsed(r["ordered"], r["open"]))
        if r["anchored"]:
            lo, hi, _ = r["rise"]
            r["opening_age"] = (elapsed(r["open"], hi), elapsed(r["open"], lo))
        p["rows"].append(r)
    return p


def compare(*rows):
    return (all(r["anchored"] and r["rise"][2] == rows[0]["rise"][2] for r in rows) and
            max(r["opening_age"][0] for r in rows) <= min(r["opening_age"][1] for r in rows))


def contrasts(packet):
    cells = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"]:
            cells[r["visit"], r["plan"]][r["placement"], r["dirty"]] = r
    result = []
    for (visit, plan), arms in cells.items():
        for placement, name in enumerate(PLACEMENTS):
            if not all((placement, dirty) in arms for dirty in (0, 1)):
                continue
            clean, dirty = (arms[placement, state] for state in (0, 1))
            label = dict(visit=visit, shape=PLANS[plan], address=name)
            result.append(dict(label, kind="dirty-minus-clean", matched=compare(dirty, clean),
                               **{m: dirty[m] - clean[m] for m in METRICS}))
            if placement and all((0, state) in arms for state in (0, 1)):
                nc, nd = arms[0, 0], arms[0, 1]
                result.append(dict(label, kind="dirty-minus-near", matched=compare(dirty, nd),
                                   **{m: dirty[m] - nd[m] for m in METRICS}))
                result.append(dict(label, kind="dirty-interaction", matched=compare(dirty, clean, nd, nc),
                                   **{m: (dirty[m] - clean[m]) - (nd[m] - nc[m]) for m in METRICS}))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    failed = False
    for path in args.packet:
        p = decode(path.read_bytes())
        signed = contrasts(p)
        failed |= bool(p["flags"]) or p["count"] != p["expected"]
        if args.json:
            print(json.dumps(dict(path=str(path), **p, signed=signed)))
            continue
        print(f"{path}: {p['count']}/{p['expected']} visits, flags {p['flags']:#x}, "
              f"{sum(r['matched'] for r in signed)}/{len(signed)} matched contrasts")
        groups = defaultdict(list)
        for row in signed:
            groups[row["shape"], row["address"], row["kind"]].append(row)
        for key, rows in groups.items():
            if key[-1] == "dirty-minus-near":
                print(" ", key[:2], {m: (min(r[m] for r in rows), max(r[m] for r in rows)) for m in METRICS})
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
