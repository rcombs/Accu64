#!/usr/bin/env python3
"""Decode RSE3's adjacent successor END, CURRENT and first-fetch observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_owner_end import HEADER, ROW, current_owner, decode_row, interval, pending, span

ROWS = 12
EXTRA = Struct(">23I")
PAYLOAD_BYTES = 0x1E00
ARMS = ("short", "loaded", "queued")
PIPE_BUSY = 0x20
FULLSYNC = bytes.fromhex("e900000000000000")


def guest_hash(data):
    h = 2166136261
    for word, in Struct(">I").iter_unpack(data):
        h = ((h ^ word) * 16777619) & 0xffffffff
    return h


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode_probe(values):
    (old_lo, old_hi, before_lo, before_hi, before_current, before_status, mi_before,
     offer_hi, first_hi, first_current, first_status, mi_after, after_hi,
     advance_lo, advance_hi, advance_current) = values
    return dict(old_fetch=[old_lo, old_hi], before=[before_lo, before_hi],
                before_current=before_current, before_status=before_status, mi_before=mi_before,
                offer=[before_hi, offer_hi], first_read=[offer_hi, first_hi],
                first_current=first_current, first_status=first_status, mi_after=mi_after,
                post=[first_hi, after_hi], advance=[advance_lo, advance_hi], advance_current=advance_current)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing RSE3 header")
    magic, version, rows, complete, flags, stride, sample_pc, end_pc = HEADER.unpack_from(raw)
    length = HEADER.size + 96 + 4 * (4 + PAYLOAD_BYTES) + ROWS * stride
    if ((magic, version, rows, stride) != (0x52534533, 1, ROWS, ROW.size + EXTRA.size)
            or len(raw) != length or complete > rows):
        raise ValueError("Invalid RSE3 layout")
    at = HEADER.size
    successor = raw[at:at + 96]
    at += len(successor)
    old = []
    for _ in range(4):
        size = int.from_bytes(raw[at:at + 4], "big")
        if size > PAYLOAD_BYTES or size & 7:
            raise ValueError("Invalid predecessor payload size")
        old.append(raw[at + 4:at + 4 + size])
        at += 4 + PAYLOAD_BYTES
    runs = []
    for i in range(ROWS):
        run = decode_row(ROW.unpack_from(raw, at + i * stride))
        if not run["sequence"]:
            continue
        ex = EXTRA.unpack_from(raw, at + i * stride + ROW.size)
        p = decode_probe(ex[:16])
        idx, end, lo, hi, status, mi, covered = ex[16:]
        if idx >= len(old):
            raise ValueError("Invalid predecessor payload index")
        run.update(index=i, probe=p, payload=idx, prelude_end=end, prelude_fetch=[lo, hi],
                   prelude_status=status, prelude_mi=mi, covered=covered)
        p["owner_after"] = current_owner(run, {"current": p["first_current"], "count": p["first_read"]})
        p["offer_to_advance"] = interval(p["advance"], p["offer"]) if p["advance"][1] else None
        p["old_end_to_offer"] = interval(p["offer"], run["old_offers"][-1]) if p["offer"][1] else None
        p["terminal_to_offer"] = interval(p["offer"], run["old_fetched"]) if p["offer"][1] and run["old_fetched"][1] else None
        runs.append(run)
    return dict(sha256=sha256(raw).hexdigest(), rows=rows, complete=complete, flags=flags,
                sample_pc=sample_pc, end_pc=end_pc, successor=successor.hex(), old=[x.hex() for x in old], runs=runs)


def functional(report):
    issues = []
    if report["flags"] or report["complete"] != ROWS or len(report["runs"]) != ROWS:
        issues.append(("guest", report["flags"], report["complete"], len(report["runs"])))
    old = [bytes.fromhex(p) for p in report["old"]]
    successor = bytes.fromhex(report["successor"])
    prefix = len(old[0]) - 8
    if (prefix < 176 or old[0][-8:] != FULLSYNC or not old[1].startswith(old[0][:prefix])
            or old[1][prefix:] != old[0][prefix - 176:prefix] + FULLSYNC
            or [len(p) for p in old[2:]] != [7536, 7536]
            or successor[-8:] != FULLSYNC):
        issues.append(("payload shapes",))
    for r in report["runs"]:
        p = r["probe"]
        visit, arm = divmod(r["index"], 3)
        expect_seq = 3 * visit + (3 - arm if visit & 1 else arm + 1)
        if (r["visit"], r["arm"], r["sequence"]) != (visit, arm, expect_seq):
            issues.append(("reciprocal sequence", r["index"]))
        if r["failed"]:
            issues.append(("row", r["sequence"], r["failed"]))
            continue
        if ((r["old_commands"], r["next_commands"]) != (guest_hash(old[r["payload"]]), guest_hash(successor))
                or r["old_end"] - r["old_start"] != len(old[r["payload"]])
                or r["old_start"] - r["next_start"] != 0x800 or r["next_end"] - r["next_start"] != 96):
            issues.append(("address and commands", r["sequence"]))
        if (r["horizontal"], r["beam"] & 0x3fe, r["vi_control"]) != (0x006c02ec if visit >= 2 else 0, 192, 0x13016):
            issues.append(("video", r["sequence"]))
        if arm < 2:
            if (r["prelude_end"] - r["old_start"] != prefix or r["covered"] != 5408
                    or not r["prelude_status"] & PIPE_BUSY or r["prelude_mi"] & 0x20
                    or p["before_current"] != r["old_end"] or not p["before_status"] & PIPE_BUSY
                    or p["owner_after"] != "successor"):
                issues.append(("terminal-paint aperture", r["sequence"]))
        elif (p["owner_after"] != "predecessor" or r["prelude_end"]
              or not r["old_start"] <= p["before_current"] < r["old_end"]):
            issues.append(("queued aperture", r["sequence"]))
        if (not all(span(p[k]) and p[k][1] for k in ("before", "offer", "first_read", "post", "advance"))
                or not r["next_start"] < p["advance_current"] <= r["next_start"] + 88
                or (p["mi_before"] | p["mi_after"]) & 0x20 or r["pre_old"] != 4):
            issues.append(("timed observer", r["sequence"]))
        for name, size in (("old", 88), ("new", 96)):
            ack, state = r[f"{name}_ack"], r[f"after_{name}_ack"]
            if (not ack["mi_before"] & 0x20 or ack["mi_after"] & 0x20 or pending(state) or
                    state["current"] != state["end"] or state["end"] != r["next_start"] + size):
                issues.append(("IRQ acknowledgement", r["sequence"], name))
        if (r["bad_pixels"] or r["guards"] != [0x11231123, 0x11231123, 0x716d9bc3, 0x716d9bc3]
                or r["markers"] != [0x913f913f] * 2 + [0x07ff07ff] * 2 + [0xffc1ffc1] * 2):
            issues.append(("final render guards", r["sequence"]))
    return issues


def pairs(report):
    keyed = {(r["visit"], r["arm"]): r for r in report["runs"]}
    for visit in sorted({v for v, _ in keyed}):
        a, b = keyed.get((visit, 0)), keyed.get((visit, 1))
        if a is None or b is None:
            continue
        p, q = a["probe"], b["probe"]
        yield dict(visit=visit, horizontal=a["horizontal"], beam=[a["beam"], b["beam"]],
                   terminal_offer_overlap=intersection(p["terminal_to_offer"], q["terminal_to_offer"])
                   if p["terminal_to_offer"] and q["terminal_to_offer"] else None,
                   first_current=[p["first_current"] - a["next_start"], q["first_current"] - b["next_start"]],
                   after_status=[p["first_status"], q["first_status"]],
                   advance=[p["offer_to_advance"], q["offer_to_advance"]],
                   loaded_minus_short=interval(q["offer_to_advance"], p["offer_to_advance"])
                   if p["offer_to_advance"] and q["offer_to_advance"] else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["issues"] = functional(report)
    report["pairs"] = list(pairs(report))
    print(json.dumps(report, indent=2))
    return bool(args.check and report["issues"])


if __name__ == "__main__":
    raise SystemExit(main())
