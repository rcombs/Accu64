#!/usr/bin/env python3
"""Decode SBC1 disjoint draw trains and the independent overlap color control."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_rdp_no_z_credit import ROW_FIELDS, bounds, elapsed, intersect
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">52I")
ROW = Struct(">43I")
HEADER_FIELDS = (
    "magic version count complete flags stride per_visit start end color scan source code "
    "multi bit opaque_low blend_low mode_offset shared_cut watch_address overlap_address overlap_other "
    "pitch height rows columns phase age step primer_hash scan_hash source_hash"
).split()
FIELDS = ROW_FIELDS + ["target", "profile", "coherent", "draws", "mode_high", "mode_low",
                       "witness", "other_witness", "painted", "normalized"]
PROFILES = ("12", "48", "overlap", "top_only")
OBSERVERS = {0: "seed", 1: "color", 5: "terminal", 6: "mi", 7: "shared"}
TRAIN = ((0, 96), (7, 96), (1, 128), (5, 128), (6, 128))
BLEND = ((5, 128), (6, 128))
SCHEDULE = tuple(
    (visible, coherent, profile, observer, age)
    for visible, coherent, profile in product(range(2), range(2), range(len(PROFILES)))
    for observer, age in (TRAIN if profile < 2 else BLEND)
)


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1510, 42, 0, "SBC1"):
            raise ValueError("Invalid SBC1 scope mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SBC1 header")
    words = HEADER.unpack_from(raw)
    packet = dict(zip(HEADER_FIELDS, words[:32], strict=True))
    packet["normalized"] = list(words[32:36])
    packet["settled_hashes"] = [list(words[i:i+4]) for i in range(36, 52, 4)]
    if tuple(packet[k] for k in ("magic", "version", "count", "stride", "per_visit")) != (
            0x53424331, 1, len(SCHEDULE)*2, ROW.size, len(SCHEDULE)):
        raise ValueError("Invalid SBC1 layout")
    complete = packet["complete"]
    if (complete > packet["count"] or len(raw) != HEADER.size + complete * ROW.size
            or (complete != packet["count"] and not packet["flags"])):
        raise ValueError("Invalid SBC1 size")
    if (packet["end"] - packet["start"], packet["pitch"], packet["rows"], packet["columns"],
            packet["phase"], packet["code"], packet["mode_offset"], packet["shared_cut"] - packet["start"],
            packet["multi"], packet["bit"], packet["opaque_low"], packet["blend_low"]) != (
            8192, 320, 12, 12, 192, 0x801a8000, 56, 1352, 0xef082c3f, 0x800000, 0x00552048, 0x005045c8):
        raise ValueError("Invalid SBC1 command geometry")
    rows = []
    for index, record in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(FIELDS, record, strict=True))
        visit, slot = divmod(index, len(SCHEDULE))
        visible, coherent, profile, observer, age = SCHEDULE[-1-slot if visit else slot]
        if tuple(row[k] for k in ("sequence", "visit", "visible", "coherent", "profile", "observer", "age")) != (
                index+1, visit, visible, coherent, profile, observer, age) or row["flags"] & ~packet["flags"]:
            raise ValueError(f"Invalid SBC1 schedule at row {index+1}")
        high = packet["multi"] | coherent * packet["bit"]
        low = packet["opaque_low"] if profile < 2 else packet["blend_low"]
        if (row["mode_high"], row["mode_low"], row["draws"]) != (high, low, (12, 48, 2, 1)[profile]):
            raise ValueError(f"Invalid SBC1 mode at row {index+1}")
        row["kind"] = OBSERVERS[observer]
        row["workload"] = PROFILES[profile]
        row["launch"] = [elapsed(row["offer_lo"], row["edge_hi"]), elapsed(row["offer_hi"], row["edge_lo"])]
        row["sample"] = [elapsed(row["read_lo"], row["offer_hi"]), elapsed(row["read_hi"], row["offer_lo"])]
        row["event"] = bounds(row) if row["target"] and row["polls"] else None
        if observer in (0, 5, 7):
            row["cursor_bytes"] = row["value"] - packet["start"]
        rows.append(row)
    return packet | {"sha256": sha256(raw).hexdigest(), "rows": rows}


def check(packet):
    if packet["flags"] or packet["complete"] != packet["count"]:
        failures = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"SBC1 {packet['complete']}/{packet['count']} flags {packet['flags']:#x}, rows {failures[:12]}")
    for r in packet["rows"]:
        expected_target = {"shared": packet["shared_cut"], "terminal": packet["end"],
                           "color": 0x296b296c, "mi": 0x20}.get(r["kind"], 0)
        if (r["target"] != expected_target or r["current"] != packet["end"] or r["status"] & 0x772
                or not r["settled_mi"] & 0x20 or r["ack"] & 0x20 or r["tmem_ticks"]
                or r["normalized"] != packet["normalized"][r["profile"]]
                or r["color_hash"] != packet["settled_hashes"][r["visible"]*2+r["coherent"]][r["profile"]]
                or r["painted"] != (r["draws"] if r["profile"] < 2 else 1) * 156
                or not r["ri_before"] & r["ri_after"] & 0x20000
                or (r["target"] and r["polls"] == 0)):
            raise ValueError(f"Missing SBC1 witness at row {r['sequence']}")


def signed(left, right):
    return [left[0] - right[1], left[1] - right[0]]


def compare(packet):
    rows = {(r["visit"], r["visible"], r["workload"], r["kind"], r["coherent"]): r
            for r in packet["rows"] if not r["flags"]}
    for v, visible, profile, kind in product(range(2), range(2), PROFILES, OBSERVERS.values()):
        fast = rows.get((v, visible, profile, kind, 0))
        coherent = rows.get((v, visible, profile, kind, 1))
        if not (fast and coherent):
            continue
        launch = intersect((fast["launch"], coherent["launch"]))
        start = (v, visible, profile, "seed")
        seeds = [rows[key]["cursor_bytes"] if key in rows else None for key in (start+(0,), start+(1,))]
        yield dict(visit=v, visible=visible, workload=profile, kind=kind, launch=launch, seeds=seeds,
                   multi=fast["event"], coherent=coherent["event"],
                   difference=signed(coherent["event"], fast["event"]) if launch and fast["event"] and coherent["event"] else None,
                   sample=[fast["sample"], coherent["sample"]],
                   values=[fast["value"], coherent["value"]],
                   color=[fast["witness"], coherent["witness"]],
                   color_hash=[fast["color_hash"], coherent["color_hash"]],
                   command_hash=[fast["command_hash"], coherent["command_hash"]])


def marginal(pairs):
    keyed = {(p["visit"], p["visible"], p["workload"], p["kind"]): p for p in pairs}
    for visit, visible, kind in product(range(2), range(2), ("shared", "color", "terminal", "mi")):
        short, long = (keyed.get((visit, visible, length, kind)) for length in ("12", "48"))
        if not (short and long and short["difference"] is not None and long["difference"] is not None):
            continue
        launch = intersect((short["launch"], long["launch"]))
        if not launch:
            continue
        extra = signed(long["difference"], short["difference"])
        seed_values = [*short["seeds"], *long["seeds"]]
        yield dict(visit=visit, visible=visible, kind=kind, launch=launch, extra=extra,
                   seed_values=seed_values, same_seed=None not in seed_values and len(set(seed_values)) == 1,
                   count_per_added_primitive=[value / 36 for value in extra] if kind in ("terminal", "mi") else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        pairs = list(compare(report))
        print(json.dumps(report | {"comparisons": pairs, "marginal": list(marginal(pairs))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
