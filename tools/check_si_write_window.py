#!/usr/bin/env python3
"""Decode SWW1 original and replacement tags from SI WR64B."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">14I")
ROW = Struct(">32I")
ID = 2523
WORDS = (1, 14)
AFTER_IRQ = 0x4000
INVALID_ARM = 0x1f  # Setup, timing, SI and payload guards.


def signed(word):
    return ((word + 0x80000000) & 0xffffffff) - 0x80000000


def bus(words, base=0):
    lo, hi, cursor, status, mi = words
    return dict(count=[signed(lo - base), signed(hi - base)], cursor=cursor, status=status, mi=mi)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated SWW1 header")
    (magic, version, profile, complete, expected, flags, stride, source, code, launch_pc,
     marker_pc, initial_status, video, ri) = HEADER.unpack_from(raw)
    if (magic, version, stride) != (0x53575731, 1, ROW.size) or profile not in (0, 1, 2):
        raise ValueError("Invalid SWW1 header")
    if complete > expected or len(raw) != HEADER.size + complete * stride:
        raise ValueError("Invalid SWW1 packet length")
    rows = []
    seen = set()
    for arm in ROW.iter_unpack(raw[HEADER.size:]):
        order, step, word, store, failed, old, observed = arm[:7]
        address, value, planned, launch_lo, launch_hi, mark_lo, mark_hi, sync, irq_lo, irq_hi = arm[7:17]
        key = order, step, word
        if key in seen or max(order, store) > 1 or word not in WORDS:
            raise ValueError("Duplicate or invalid SWW1 arm")
        seen.add(key)
        result = "old" if observed == old else "new" if observed == value else "unexpected"
        rows.append(dict(order=order, step=step, word=word, store=bool(store), flags=failed,
                         actual_tag=result, tags=[old, value, observed], marker_address=address,
                         planned=signed(planned), launch=[launch_lo, launch_hi],
                         marker=[mark_lo, mark_hi, sync], irq=[irq_lo, irq_hi],
                         issue_age=[signed(mark_lo - launch_hi), signed(mark_hi - launch_lo)],
                         sync_age=[signed(sync - launch_hi), signed(sync - launch_lo)],
                         irq_age=[signed(irq_lo - launch_hi), signed(irq_hi - launch_lo)],
                         armed=bus(arm[17:22], launch_lo), done=bus(arm[22:27]), ack=bus(arm[27:])))
    return dict(sha256=sha256(raw).hexdigest(), profile=profile, complete=complete, expected=expected,
                flags=flags, source=source, code=code, launch_pc=launch_pc, marker_pc=marker_pc,
                initial_status=initial_status, video=video, ri=ri, rows=rows)


def transitions(report):
    """Retain the two outcomes closest to the transition for each word and order."""
    for order in sorted({r["order"] for r in report["rows"]}):
        for word in WORDS:
            arms = sorted((r for r in report["rows"]
                           if r["word"] == word and r["order"] == order and r["store"]
                           and not r["flags"] & INVALID_ARM),
                          key=lambda r: r["issue_age"])
            accepted = [r for r in arms if r["actual_tag"] == "new"]
            missed = [r for r in arms if r["actual_tag"] == "old"]
            if not accepted or not missed:
                continue
            new, old = accepted[-1], missed[0]
            yield dict(word=word, order=order, last_new=new["issue_age"], last_new_after_sync=new["sync_age"],
                       first_old=old["issue_age"], planned=[new["planned"], old["planned"]],
                       reversed_observation=new["issue_age"][0] > old["issue_age"][1])


def check(report):
    rows = report["rows"]
    if (report["flags"] or report["complete"] != report["expected"]
            or any(r["flags"] or r["actual_tag"] == "unexpected" for r in rows)):
        raise ValueError("Incomplete or failing SWW1 arms")
    orders = (0, 1) if report["profile"] else (0,)
    for order in orders:
        for word in WORDS:
            controls = [r for r in rows if r["order"] == order and r["word"] == word]
            if (not any(not r["store"] and r["actual_tag"] == "old" for r in controls)
                    or not any(r["store"] and r["planned"] == -128 and r["actual_tag"] == "new"
                               for r in controls)
                    or not any(r["store"] and r["planned"] == AFTER_IRQ and r["actual_tag"] == "old"
                               for r in controls)):
                raise ValueError("Missing SWW1 before, after or no-store control")
    if "mailbox" in report:
        info = report["mailbox"]
        kind, value, lo, hi = info["result"]
        if (info["id"], info["parameter"]) != (ID, report["profile"]):
            raise ValueError("Wrong SWW1 mailbox selection")
        if not ((kind == 1 and value == lo == hi == 0)
                or (kind == 8 and signed(lo) <= signed(value) <= signed(hi))):
            raise ValueError("Failing SWW1 guest verdict")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        raw = args.packet.read_bytes()
        info = None
        if raw.startswith(MAILBOX_MAGIC):
            info, raw = decode_mailbox(raw)
        report = decode(raw)
        if info is not None:
            report["mailbox"] = info
        report["transitions"] = list(transitions(report))
        if args.check:
            check(report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
