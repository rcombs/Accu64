#!/usr/bin/env python3
"""Decode the RFD1 RI refresh programming and bank admission scope."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox


HEAD = """magic version parameter count expected stride flags tested
    code program_pc demand_pc release_pc restore_pc offer_pc source
    memory mi_version vi_control h_sync h_start v_start""".split()
CHIP = "type id select maker".split()
RI = "mode config select refresh error".split()
ROW = """visit profile kind dirty address age failed sampler error_before error_after
    beam_before beam_after pending dram busy_polls payload_hash""".split()
PLAN = "target age dirty release original requested reserved".split()
EDGE = "lo hi ri".split()
PREP = "predicted prep_lo prep_hi primed status_before status_after".split()
TIMES = "release_lo release_hi load_lo load_hi value entry_cause irq_negative irq_lo irq_hi".split()
BANK = 1 << 16
PROFILES = ("stock", "sham", "dirty+8", "clean+8")
KINDS = ("demand", "edge-only", "live-sp")


def words(raw, offset, names):
    reader = Struct(f">{len(names)}I")
    if offset + reader.size > len(raw):
        raise ValueError("truncated RFD1 packet")
    return dict(zip(names, reader.unpack_from(raw, offset), strict=True)), offset + reader.size


def signed(a, b=0):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def read_row(raw, offset):
    r, offset = words(raw, offset, ROW)
    plan, offset = words(raw, offset, PLAN)
    r["plan"] = plan
    r["age"] = signed(r["age"])
    plan["age"] = signed(plan["age"])
    r["edges"] = []
    for _ in range(4):
        edge, offset = words(raw, offset, EDGE)
        r["edges"].append(edge)
    r["program"], offset = words(raw, offset, EDGE)
    prep, offset = words(raw, offset, PREP)
    r.update(prep)
    r["pre"], offset = words(raw, offset, EDGE)
    time, offset = words(raw, offset, TIMES)
    r.update(time)
    r["post"], offset = words(raw, offset, EDGE)
    restore, offset = words(raw, offset, ("restored", "restore_hi"))
    r.update(restore)
    if r["profile"] >= len(PROFILES) or r["kind"] >= len(KINDS):
        raise ValueError("unknown RFD1 arm")
    r["setting"] = PROFILES[r["profile"]]
    r["observer"] = KINDS[r["kind"]]
    if not r["sampler"] and r["load_hi"]:
        pred = r["predicted"]
        r["load_span"] = signed(r["load_hi"], r["load_lo"])
        r["load_vs_prediction"] = [signed(r[k], pred) for k in ("load_lo", "load_hi")]
        r["launch_vs_prediction"] = [signed(r[k], pred) for k in ("release_lo", "release_hi")]
        r["write_vs_next_edge"] = [
            signed(r["edges"][1]["lo"], r["program"]["hi"]),
            signed(r["edges"][1]["hi"], r["program"]["lo"]),
        ]
        r["edge_vs_prediction"] = None
        if (r["pre"]["ri"] ^ r["post"]["ri"]) & BANK:
            lower = r["post"]["lo"] if r["kind"] == 1 else r["pre"]["lo"]
            r["edge_vs_prediction"] = [signed(lower, pred), signed(r["post"]["hi"], pred)]
        r["irq_vs_release"] = (
            [signed(r["irq_negative"], r["release_hi"]) if r["irq_negative"] else None,
             signed(r["irq_hi"], r["release_lo"])] if r["kind"] == 2 else None
        )
    return r, offset


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
    p, offset = words(raw, 0, HEAD)
    if (p["magic"] != int.from_bytes(b"RFD1", "big") or p["version"] != 1 or p["stride"] != 244 or
            p["parameter"] not in (0, 1) or p["expected"] != (60 if p["parameter"] else 180) or
            p["count"] > p["expected"] or p["tested"] > 3):
        raise ValueError("unexpected RFD1 packet header")
    p["magic"] = "RFD1"
    p["chips"], p["pilot"], p["rows"] = [], [], []
    for _ in range(2):
        chip, offset = words(raw, offset, CHIP)
        p["chips"].append(chip)
    for name in ("before", "after"):
        p[name], offset = words(raw, offset, RI)
    for i in range(3):
        r, offset = read_row(raw, offset)
        if i < p["tested"]:
            p["pilot"].append(r)
    for _ in range(p["count"]):
        r, offset = read_row(raw, offset)
        p["rows"].append(r)
    if offset != len(raw):
        raise ValueError("unexpected RFD1 packet size")
    if info:
        if info["status"] or info["id"] != 2409 or info["parameter"] != p["parameter"] or info["raw_magic"] != "RFD1":
            raise ValueError("unexpected RFD1 mailbox")
        p["result"] = info["result"]
    return p


def key(r):
    return tuple(r[k] for k in ("profile", "kind", "dirty", "address", "age"))


def compare_phase(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def comparisons(p):
    index = {(r["visit"], key(r)): r for r in p["rows"] if not r["failed"]}
    witnesses = {(r["visit"], r["profile"], r["dirty"]): r["edge_vs_prediction"]
                 for r in index.values() if r["kind"] == 1 and r.get("edge_vs_prediction")}

    def opening(r):
        stamp = r["load_vs_prediction"][0]
        edge = witnesses.get((r["visit"], r["profile"], r["dirty"]))
        return [stamp - edge[1], stamp - edge[0]] if edge else None

    for r in index.values():
        visit, (profile, kind, dirty, address, age) = r["visit"], key(r)
        if kind == 1 or "load_span" not in r:
            continue
        options = (
            ("program_minus_sham", (1, kind, dirty, address, age)) if profile in (2, 3) else ("", None),
            ("dirty_minus_clean", (profile, kind, 0, address, age)) if dirty else ("", None),
            ("live_minus_parked", (profile, 0, dirty, address, age)) if kind == 2 else ("", None),
        )
        for label, peer in options:
            q = index.get((visit, peer))
            if q and "load_span" in q:
                left, right = opening(r), opening(q)
                yield {"kind": label, "key": [visit, *key(r)], "delta_count": r["load_span"] - q["load_span"],
                       "opening_vs_prediction": [r["load_vs_prediction"][0], q["load_vs_prediction"][0]],
                       "opening_from_edge_witness": [left, right],
                       "observed_edge": [r["edge_vs_prediction"], q["edge_vs_prediction"]],
                       "write_to_sampled_edge": [r["write_vs_next_edge"], q["write_vs_next_edge"]],
                       "write_to_edge_overlap": compare_phase(r["write_vs_next_edge"], q["write_vs_next_edge"]),
                       "phase_overlap": compare_phase(left, right) if left and right else None}


def check(p):
    kind, value, lo, hi = map(signed, p.get("result", (1, 0, 0, 0)))
    if (p["flags"] or p["count"] != p["expected"] or p["tested"] != (1 if p["parameter"] else 3) or
            kind not in (1, 8) or (kind == 8 and not lo <= value <= hi)):
        faults = [(i, r["failed"], r["sampler"]) for i, r in enumerate(p["rows"]) if r["failed"]]
        raise ValueError(f"RFD1 flags {p['flags']:#x}, {p['count']}/{p['expected']} visits, result {p.get('result')}, errors {faults[:12]}")
    midpoint = p["count"] // 2
    if any(key(a) != key(b) or a["visit"] != 0 or b["visit"] != 1
           for a, b in zip(p["rows"][:midpoint], reversed(p["rows"][midpoint:]), strict=True)):
        raise ValueError("RFD1 arms are not reciprocal")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    output = {}
    for path in args.packets:
        p = decode(path.read_bytes())
        if args.check:
            check(p)
        p["comparisons"] = list(comparisons(p))
        output[str(path)] = p
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
