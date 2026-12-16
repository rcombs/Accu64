#!/usr/bin/env python3
"""Decode RCI1 one-shot resident COP2 and branch redirect comparisons."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">27I")
SHOT = Struct(">23I")
GROUP = Struct(">11I2i16I")
OUTPUT = Struct(">12I16H")
HEADER_FIELDS = (
    "magic version count flags groups stride per_visit shots dma_checks "
    "imem body signal stop cpu release offer tap iterations slots limit "
    "source local bytes dma_age dma_tap source_hash observer_address"
).split()
SHOT_FIELDS = (
    "target flags edge_lo edge_hi stop release_lo release_hi a_lo a_hi b_lo b_hi "
    "tap_lo tap_hi value close mi status pc ack mem dram rd wr"
).split()
GROUP_FIELDS = "sequence visit profile op gap active dma count flags dma_hash output_hash last_negative first_positive".split()
OUTPUT_FIELDS = "iterations sum word guard transfer fillers vco vcc vce".split()
PROFILES = ("consumer", "load_before", "store_after", "redirect")
MOVES = ("mfc2", "cfc2", "mtc2", "ctc2")
BRANCHES = ("bne", "bgtz", "j", "jr")
SCHEDULE = tuple(
    (profile, op, gap, active, 0)
    for profile in range(3)
    for op, gap, active in product(range(4), range(4) if profile == 0 else range(1, 4), range(2))
) + tuple((3, op, 0, 1, dma) for op, dma in product(range(4), range(2)))
SHOTS, CHECKS = 13, 16
DATA = HEADER.size + CHECKS * SHOT.size
STRIDE = GROUP.size + OUTPUT.size + SHOTS * SHOT.size
SIG0 = 0x80
DMA_BUSY = 4


def elapsed(after, before):
    return (after - before + (1 << 31)) % (1 << 32) - (1 << 31)


def intersect(windows):
    lo, hi = max(w[0] for w in windows), min(w[1] for w in windows)
    return [lo, hi] if lo <= hi else None


def shot(raw, offset):
    row = dict(zip(SHOT_FIELDS, SHOT.unpack_from(raw, offset), strict=True))
    row["launch"] = [elapsed(row["release_lo"], row["edge_hi"]), elapsed(row["release_hi"], row["edge_lo"])]
    row["offer"] = [elapsed(row["a_lo"], row["release_hi"]), elapsed(row["a_hi"], row["release_lo"])]
    row["sample"] = [elapsed(row["tap_lo"], row["release_hi"]), elapsed(row["tap_hi"], row["release_lo"])]
    row["signal"] = bool(row["value"] & SIG0)
    row["busy"] = bool(row["value"] & DMA_BUSY)
    return row


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (1516, 52, 0, "RCI1"):
            raise ValueError("Expected the #1516 RCI1 mailbox")
    if len(raw) < DATA:
        raise ValueError("Truncated RCI1 header")
    packet = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if tuple(packet[k] for k in ("magic", "version", "groups", "stride", "per_visit", "shots")) != (
            0x52434931, 1, 2*len(SCHEDULE), STRIDE, len(SCHEDULE), SHOTS):
        raise ValueError("Invalid RCI1 layout")
    if (packet["count"] > packet["groups"] or len(raw) != DATA + packet["count"] * STRIDE
            or (packet["count"] != packet["groups"] and not packet["flags"]) or packet["dma_checks"] > CHECKS):
        raise ValueError("Invalid RCI1 length")
    if tuple(packet[k] for k in ("imem", "cpu", "iterations", "slots", "source", "local", "bytes", "dma_age", "dma_tap",
                                  "observer_address")) != (0x520, 0x801a8000, 512, 16, 0x1d0a00, 0x500, 320, 56, 96, 0xa4040010):
        raise ValueError("Invalid RCI1 installed layout")

    checks = [shot(raw, HEADER.size + i * SHOT.size) for i in range(packet["dma_checks"])]
    rows = []
    for index in range(packet["count"]):
        offset = DATA + index * STRIDE
        words = GROUP.unpack_from(raw, offset)
        row = dict(zip(GROUP_FIELDS, words[:13], strict=True))
        visit, slot = divmod(index, len(SCHEDULE))
        profile, op, gap, active, dma = SCHEDULE[-1-slot if visit else slot]
        keys = ("sequence", "visit", "profile", "op", "gap", "active", "dma")
        if tuple(row[k] for k in keys) != (index+1, visit, profile, op, gap, active, dma):
            raise ValueError(f"Invalid RCI1 schedule at group {index+1}")
        if row["count"] > SHOTS or row["flags"] & ~packet["flags"]:
            raise ValueError(f"Invalid RCI1 group flags at group {index+1}")
        row.update(name=PROFILES[profile], instruction=(BRANCHES if profile == 3 else MOVES)[op],
                   instructions=list(words[13:]))
        offset += GROUP.size
        values = OUTPUT.unpack_from(raw, offset)
        row["final"] = dict(zip(OUTPUT_FIELDS, values[:9], strict=True))
        row["final"]["vectors"] = [list(values[12:20]), list(values[20:28])]
        offset += OUTPUT.size
        row["observations"] = [shot(raw, offset + j * SHOT.size) for j in range(row["count"])]
        if profile == 3 and checks:
            row["dma_check"] = checks.pop(0)
        rows.append(row)
    if checks:
        raise ValueError("Unjoined RCI1 DMA checks")
    return packet | {"rows": rows, "sha256": sha256(raw).hexdigest()}


def check(packet):
    if packet["flags"] or packet["count"] != packet["groups"] or packet["dma_checks"] != CHECKS:
        errors = [(r["sequence"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"RCI1 {packet['count']}/{packet['groups']} flags {packet['flags']:#x}, rows {errors[:12]}")
    for row in packet["rows"]:
        if row["count"] != SHOTS or row["final"]["iterations"] != packet["iterations"]:
            raise ValueError(f"Missing RCI1 iterations at group {row['sequence']}")
        samples = row["observations"]
        low, high = 0, packet["limit"]
        for i, s in enumerate(samples):
            upper = (i == 1) != bool(row["visit"])
            target = (high if upper else low) if i < 2 else (low + high) // 2
            if s["target"] != target or (i < 2 and s["signal"] != upper):
                raise ValueError(f"Wrong RCI1 one-shot schedule at group {row['sequence']}")
            if s["signal"]:
                high = target
            else:
                low = target
        low_bound = max(r["sample"][0] for r in samples if not r["signal"])
        high_bound = min(r["sample"][1] for r in samples if r["signal"])
        if [low_bound, high_bound] != [row["last_negative"], row["first_positive"]]:
            raise ValueError(f"Wrong RCI1 edge bound at group {row['sequence']}")
        for s in samples + ([row["dma_check"]] if "dma_check" in row else []):
            extra = packet["bytes"] if row["dma"] else 0
            if (s["flags"] or s["ack"] & 0x21 or s["mi"] & 0x21 != 1 or s["status"] & 0x8f != 0x83
                    or s["pc"] != packet["stop"] + 4 or s["mem"] != packet["local"] + extra
                    or s["dram"] != packet["source"] + extra):
                raise ValueError(f"Wrong RCI1 terminal guard at group {row['sequence']}")


def summarize(packet):
    for row in packet["rows"]:
        observations = row["observations"]
        if not observations or row["flags"]:
            continue
        negative = max((r for r in observations if not r["signal"]), key=lambda r: r["sample"][0], default=None)
        positive = min((r for r in observations if r["signal"]), key=lambda r: r["sample"][1], default=None)
        if negative and positive:
            yield dict(visit=row["visit"], profile=row["name"], op=row["instruction"], gap=row["gap"],
                       active=row["active"], dma=row["dma"], group=row["sequence"],
                       interval=[row["last_negative"], row["first_positive"]],
                       launch=intersect([r["launch"] for r in (negative, positive)]),
                       offer=intersect([r["offer"] for r in (negative, positive)]),
                       dma_active_at_tap=row.get("dma_check", {}).get("busy"),
                       word_hash=row["output_hash"], dma_hash=row["dma_hash"])


def compare(groups):
    indexed = {(g["visit"], g["profile"], g["op"], g["gap"], g["active"], g["dma"]): g for g in groups}
    for g in groups:
        visit, profile, op, gap = (g[k] for k in ("visit", "profile", "op", "gap"))
        if profile == "redirect":
            refs = []
            if op != "bne":
                refs.append(("redirect_minus_bne", (visit, profile, "bne", gap, 1, g["dma"])))
            if g["dma"]:
                refs.append(("dma_minus_idle", (visit, profile, op, gap, 1, 0)))
        elif g["active"]:
            refs = [("active_minus_control", (visit, profile, op, gap, 0, 0))]
        else:
            refs = []
        for kind, key in refs:
            ref = indexed.get(key)
            if not (ref and g["launch"] and ref["launch"]):
                continue
            launch = intersect([g["launch"], ref["launch"]])
            if not launch:
                continue
            offer = intersect([g["offer"], ref["offer"]]) if g["offer"] and ref["offer"] else None
            if kind == "redirect_minus_bne" and g["dma"] and not offer:
                continue
            a, b = g["interval"], ref["interval"]
            yield dict(visit=visit, profile=profile, op=op, gap=gap, dma=g["dma"], kind=kind,
                       launch=launch, offer=offer, target=a, reference=b, delta=[a[0]-b[1], a[1]-b[0]],
                       target_group=g["group"], reference_group=ref["group"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if args.check:
            check(report)
        groups = list(summarize(report))
        print(json.dumps(report | {"timings": groups, "comparisons": list(compare(groups))}, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return int(bool(report["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
