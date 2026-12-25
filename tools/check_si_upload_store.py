#!/usr/bin/env python3
"""Decode #559 PUC1 upload, store and dependent read timing."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_si_read_recovery import clocks, delta, half
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">13I")
ROW = Struct(">55I")
ROW_BANK = Struct(">59I")
FORWARD, REVERSE = 0x44, 0x48
ARMS = ("write-only", "read-1536", "read-1792", "idle-1536", "idle-1792")
PHASES = 0, 24
GAPS = (*range(0, 961, 96), 4128)
SW_CLOCK = 8  # The SW is the branch delay slot after the opening triplet.
CELLS = [(gap, phase, arm) for gap in GAPS for phase in PHASES for arm in range(len(ARMS))]


def edges(raw):
    return dict(idle=raw[0:2], irq=raw[2:4], first_status=raw[4], first_mi=raw[5],
                status=raw[6], mi=raw[7])


def signed_delta(a, b):
    return (a - b + (1 << 31)) % (1 << 32) - (1 << 31)


def after_offer(offer, bracket):
    return [2 * signed_delta(bracket[0], offer[0]) - half(offer) - SW_CLOCK,
            2 * signed_delta(bracket[1], offer[0]) - half(offer) - SW_CLOCK + 1]


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 559, "PUC1"):
            raise ValueError("Expected a #559 PUC1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PUC1 header")
    magic, version, profile, stride, complete, expected, flags, elapsed, *state = HEADER.unpack_from(data)
    layout = {1: ROW, 2: ROW_BANK}.get(version)
    if (magic != 0x50554331 or not layout or stride != layout.size or profile not in (FORWARD, REVERSE) or
            expected != 2 * len(CELLS) or complete > expected or len(data) != HEADER.size + complete * stride or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Unexpected PUC1 layout or selector")
    rows = []
    for i, words in enumerate(layout.iter_unpack(data[HEADER.size:])):
        visit, cell = divmod(i, len(CELLS))
        reverse = bool(visit) != (profile == REVERSE)
        expected_row = CELLS[-1 - cell if reverse else cell]
        if words[:4] != (visit, *expected_row):
            raise ValueError(f"Unexpected PUC1 coordinate at row {i}")
        _, gap, phase, arm, error, word, neighbor, ack_si, ack_mi, end_si, end_mi = words[:11]
        t = words[11:]
        ref, upload, op, close, rd, rd_end = (t[j:j + 3] for j in (0, 6, 21, 24, 27, 30))
        preced = edges(t[9:17])
        write = edges(t[34:42])
        row = dict(visit=visit, gap=gap, phase=phase, mode=ARMS[arm], flags=error,
                   reference=ref, reference_word=t[3], initial=t[4:6], upload=upload,
                   upload_edges=preced, upload_ack=t[17:21], opening=op, close=close,
                   read_open=rd, read_close=rd_end, read_word=t[33], store_edges=write,
                   post=t[42:44], final_word=word, neighbor=neighbor,
                   store_ack=(ack_si, ack_mi), settled=(end_si, end_mi))
        if version == 2 and gap == GAPS[-1]:
            row["bank"] = t[44:47]
        rows.append(row)
        if op == (0, 0, 0):
            continue
        # Both upload witnesses must have occurred. The later of their
        # last-negative and first-positive stamps bounds that event.
        ready = tuple(max((preced["idle"][j], preced["irq"][j]), key=lambda x: delta(x, upload[0]))
                      for j in range(2))
        row["completion_to_offer"] = [-x for x in reversed(after_offer(op, ready))]
        row["ack_to_offer"] = [-x for x in reversed(after_offer(op, t[17:19]))]
        row["opening_phase"] = clocks(ref, 0, op, 0) % 96
        row["retire_clocks"] = clocks(op, 2, close, 0)
        if arm == 0:
            row["store_idle"] = after_offer(op, write["idle"])
            row["store_irq"] = after_offer(op, write["irq"])
            for key in ("idle", "irq"):
                row[f"upload_to_store_{key}"] = [
                    2 * signed_delta(write[key][0], ready[1]) - 1,
                    2 * signed_delta(write[key][1], ready[0]) + 1,
                ]
        if rd_end != (0, 0, 0):
            row["read_clocks"] = clocks(rd, 2, rd_end, 0)
            row["return_from_offer"] = clocks(op, 0, rd_end, 0) - SW_CLOCK
            row["upload_to_read_close"] = [2 * signed_delta(rd_end[0], ready[1]) + half(rd_end) - 1,
                                           2 * signed_delta(rd_end[0], ready[0]) + half(rd_end)]
    code, store, read, ri_before, ri_after = state
    return dict(profile=profile, mailbox=mailbox, expected=expected, complete=complete, flags=flags,
                elapsed=elapsed, code=code, store_pc=store, read_pc=read, ri=[ri_before, ri_after], rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.capture.read_bytes())
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"PUC1 /{p['profile']:x} {p['complete']}/{p['expected']} visits, "
              f"flags {p['flags']:#x}, guest {result}")
        groups = defaultdict(dict)
        for row in p["rows"]:
            groups[row["visit"], row["phase"], row["gap"]][row["mode"]] = row
        for cell, rows in sorted(groups.items()):
            print("visit/phase/gap", *cell)
            for arm, row in rows.items():
                print(f"  {arm}", "flags", row["flags"], "age", row.get("completion_to_offer"),
                      "ACK", row.get("ack_to_offer"), "retire", row.get("retire_clocks"),
                      "busy/IRQ", row.get("store_idle"), row.get("store_irq"),
                      "read close", row.get("return_from_offer"),
                      "upload-relative", row.get("upload_to_store_idle"), row.get("upload_to_store_irq"),
                      row.get("upload_to_read_close"))
        if args.json:
            args.json.write_text(json.dumps(p, indent=2) + "\n")
        if args.check and (p["flags"] or p["expected"] != p["complete"] or not result or result[0] != 8 or
                           signed_delta(result[1], result[2]) < 0 or signed_delta(result[3], result[1]) < 0):
            raise ValueError("PUC1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
