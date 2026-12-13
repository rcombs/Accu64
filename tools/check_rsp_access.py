#!/usr/bin/env python3
"""Decode #1516 RVA1 register access apertures and signed matched contrasts."""
import argparse
from itertools import product
import json
from pathlib import Path
import struct

SLOTS = ("mi", "status", "store", "sync", "readback")
MASKS = (31, 30, 29, 27, 23, 15, 0)
VIDEO = ("stopped-320", "closed-320", "visible-320", "stopped-0", "closed-0")
HEADER = ("magic version count flags stride code body release mi_pc status_pc store_pc "
          "sync_pc readback_pc imem dmem base_status old_mask scanout worker_hash").split()
CLOCK = ("beam_lo beam_hi release_lo release_hi beam status opening mi_close status_close "
         "store_close sync_close readback_close mi sp readback mi_dep status_dep readback_dep").split()
ROWS = ("visit video exl pending running mask flags").split() + CLOCK + (
    "control h_start v_start width origin compare ri_before ri_after beam_after "
    "mi_after sp_after marker pc ack").split()
EDGES = ("opening", "mi_close", "status_close", "store_close", "sync_close", "readback_close")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def ticks(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def measurements(row):
    edges = [row[name] for name in EDGES]
    spans = {name: ticks(hi, lo) for name, lo, hi in zip(SLOTS, edges, edges[1:])}
    spans["total"] = ticks(edges[-1], edges[0])
    return spans


def aperture(row, slot):
    return ticks(row[slot], row["beam_hi"]), ticks(row[slot], row["beam_lo"])


def compare(a, b, slot):
    issue = "opening" if slot == "total" else EDGES[SLOTS.index(slot)]
    bounds = {}
    for edge in ("release_lo", issue):
        aa, bb = aperture(a, edge), aperture(b, edge)
        bounds[edge] = [max(aa[0], bb[0]), min(aa[1], bb[1])]
    base = measurements(b)
    return {
        "phase_overlap": (a["beam"] == b["beam"] and
                          all(lo <= hi for lo, hi in bounds.values())),
        "aperture_intersections": bounds,
        "ri_equal": (a["ri_before"], a["ri_after"]) == (b["ri_before"], b["ri_after"]),
        "signed": {name: value - base[name] for name, value in measurements(a).items()},
    }


def decode(raw):
    header = struct.Struct(f">{len(HEADER)}I")
    row_struct = struct.Struct(f">{len(ROWS)}I")
    result = dict(zip(HEADER, header.unpack_from(raw)))
    require((result["magic"], result["version"], result["stride"]) == (0x52564131, 1, row_struct.size),
            "Unexpected RVA1 header")
    require(len(raw) == header.size + result["count"] * row_struct.size, "RVA1 payload length")
    rows = [dict(zip(ROWS, values)) for values in row_struct.iter_unpack(raw[header.size:])]
    result["rows"] = rows
    table = {}
    for row in rows:
        key = tuple(row[k] for k in ("visit", "video", "exl", "pending", "running", "mask"))
        require(key not in table, f"Duplicate RVA1 visit {key}")
        table[key] = row
    comparisons = []
    for key, full in table.items():
        if key[-1] != MASKS[0] or full["flags"]:
            continue
        for slot, mask in zip((*SLOTS, "total"), MASKS[1:]):
            sham = table.get((*key[:-1], mask))
            if sham is not None and not sham["flags"]:
                comparisons.append({"kind": "access-minus-sham", "key": key[:-1], "slot": slot,
                                    **compare(full, sham, slot)})
        visit, video, exl, pending, running, mask = key
        peers = []
        if exl:
            peers.append(("exl-minus-ie-masked", (visit, video, 0, pending, running, mask)))
        if pending:
            peers.append(("pending-minus-clear", (visit, video, exl, 0, running, mask)))
        if running:
            peers.append(("running-minus-parked", (visit, video, exl, pending, 0, mask)))
        video_peer = {
            1: ("closed-minus-stopped-320", 0),
            2: ("visible-minus-closed-320", 1),
            3: ("width-zero-minus-320-stopped", 0),
            4: ("closed-minus-stopped-0", 3),
        }.get(video)
        if video_peer:
            name, before = video_peer
            peers.append((name, (visit, before, exl, pending, running, mask)))
        if video == 4:
            peers.append(("width-zero-minus-320-closed", (visit, 1, exl, pending, running, mask)))
        for kind, peer_key in peers:
            peer = table.get(peer_key)
            if peer is not None and not peer["flags"]:
                for slot in (*SLOTS, "total"):
                    comparisons.append({"kind": kind, "key": key[:-1], "slot": slot,
                                        **compare(full, peer, slot)})
    result["comparisons"] = comparisons
    return result


def check(result):
    require(not result["flags"], f"Guest flags {result['flags']:#x}")
    keys = list(product(range(len(VIDEO)), range(2), range(2), range(2), MASKS))
    expected = [(0, *key) for key in keys] + [(1, *key) for key in reversed(keys)]
    rows = result["rows"]
    actual = [tuple(row[k] for k in ("visit", "video", "exl", "pending", "running", "mask")) for row in rows]
    require(actual == expected, "Missing or out-of-order visits")
    require(result["code"] == 0x801A8000 and not result["body"] & 31, "CPU scratch alignment")
    require([result[f"{slot}_pc"] - result["body"] for slot in SLOTS] == [4, 16, 28, 36, 44],
            "Measured access PCs")
    for number, row in enumerate(rows):
        require(not row["flags"] and all(value >= 0 for value in measurements(row).values()),
                f"Invalid RVA1 observation in row {number}")
        require(row["status"] == result["base_status"] | (2 * row["exl"]),
                f"Wrong CP0 context in row {number}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.raw.read_bytes())
    print(json.dumps(report, indent=2))
    if args.check:
        check(report)


if __name__ == "__main__":
    main()
