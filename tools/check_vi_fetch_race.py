#!/usr/bin/env python3
"""Decode independent VFR1 bank selection, donor visibility and SP queue visits."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

from check_rdram_post_grant_row import difference, intersection
from check_vi_fetch_priority import BAD_BANK, DONOR, RAM, decode
from scope_mailbox import decode as mailbox


def match(left, right):
    return dict(same_bank=left["row"]["ri_at"] == right["row"]["ri_at"],
                beam_overlap=intersection(left["step"]["beam_open"], right["step"]["beam_open"]),
                ri_overlap=intersection(left["step"]["ri_open"], right["step"]["ri_open"]),
                opening_delta=difference(left["step"]["beam_open"], right["step"]["beam_open"]))


def visit(row):
    choice = row["head"] if row["block"] == 0 else row["continuation"]
    donor = next((s for s in row["steps"] if s["name"] in ("write", "donor")), None)
    queue = next((s for s in row["steps"] if s["name"] == "follow"), None)
    if row["path_name"].endswith("-backing"):
        backing = next(s for s in row["steps"] if s["name"] == "cpu")
        word = row["block"] * 32
        data = backing["value"] ^ 0x4A5D
        backing["data"] = {RAM | (word << 8): "old", DONOR | (word << 8): "new"}.get(data, "other")
        backing["data_raw"] = data
        backing["from_donor"] = difference(backing["from_beam_hi"], donor["from_beam_hi"])
    salient = donor or queue or row["steps"][0]
    return dict(row=row, choice=choice, step=salient)


def contrast(rows):
    geometry = defaultdict(dict)
    publication = defaultdict(list)
    for index, row in enumerate(rows):
        if row["flags"] & ~BAD_BANK or not row["done"]:
            continue
        row["index"] = index
        v = visit(row)
        gkey = tuple(row[k] for k in ("path_name", "placement", "order",
                                      "block", "donor", "competitor", "observer"))
        geometry[gkey][row["video"]] = v
        if row["path_name"] in ("sp-donor", "sp-backing", "cpu-donor", "cpu-backing"):
            writer = "sp" if row["path_name"].startswith("sp-") else "cpu"
            pkey = (writer,) + tuple(row[k] for k in ("video", "placement", "order", "block", "donor"))
            publication[pkey].append(v)
    paired = []
    for key, cell in geometry.items():
        if "ordinary" not in cell or "shifted" not in cell:
            continue
        a, b = cell["shifted"], cell["ordinary"]
        paired.append(dict(key=key, pair=[a["row"]["index"], b["row"]["index"]],
                           choices=[a["choice"], b["choice"]], **match(a, b)))
    probes = []
    for key, cell in publication.items():
        quiet = next((v for v in cell if v["row"]["observer"] == 0), None)
        if quiet is None:
            continue
        for v in cell:
            if v is quiet:
                continue
            probe = next(s for s in v["row"]["steps"] if s["name"] == "cpu")
            probes.append(dict(key=key, pair=[v["row"]["index"], quiet["row"]["index"]],
                               choices=[v["choice"], quiet["choice"]], sample=probe, **match(v, quiet)))
    return paired, probes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        meta, raw = mailbox(raw)
        if meta["id"] != 4043:
            raise ValueError("Expected a #4043 mailbox")
    header, rows = decode(raw, race=True)
    header["write_pc"] = header["owns_bank"]
    geometry, publication = contrast(rows)
    print(json.dumps(dict(header=header, rows=rows, geometry=geometry, publication=publication), indent=2))
    if args.check and (header["flags"] or header["count"] != header["expected"] or not rows or
                       any(r["flags"] or not r["done"] for r in rows)):
        parser.exit(1, "VFR1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
