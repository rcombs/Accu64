#!/usr/bin/env python3
"""Decode #2467 VSC1 CPU store runs with video stopped."""

import argparse
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as mailbox_decode

HEADER = Struct(">52I")
ROW = Struct(">28I")
VSC_ID = 2467
PRIORITY = (32, 512, 1024, 2048)
FULL = (*range(23, 44), *range(49, 60), *range(78, 88), *range(101, 116), *PRIORITY[1:])
SCOUT = (*range(25, 36), *range(49, 60), *range(101, 116), *PRIORITY[1:])
LEADS = (128, 1024)


def elapsed(later, earlier):
    return (later - earlier) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, VSC_ID, "VSC1"):
            raise ValueError("Expected the #2467 VSC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VSC1 header")
    header = HEADER.unpack_from(raw)
    fields = ("magic version parameter flags count expected stride elapsed code issue data alias "
              "boot_stamp boot_vertical boot_horizontal boot_leap initial_ri final_ri busy_before busy_after")
    packet = dict(zip(fields.split(), header))
    parameter = packet["parameter"]
    if parameter not in (1, 2) or (mailbox and parameter != mailbox["parameter"]):
        raise ValueError("Invalid VSC1 selection")
    version = packet["version"]
    if version not in (1, 2):
        raise ValueError("Unexpected VSC1 version")
    lengths = (SCOUT if version == 1 else FULL) if parameter == 1 else PRIORITY
    schedule = [(lines, lead, dirty) for lines in lengths for lead in LEADS for dirty in (0, 1)]
    expected = 2 * len(schedule)
    count = packet["count"]
    if ((packet["magic"], packet["stride"], packet["expected"])
            != (0x56534331, ROW.size, expected)
            or count > expected or len(raw) != HEADER.size + count * ROW.size):
        raise ValueError("Unexpected VSC1 layout or length")
    packet.update(zip(("saved", "before", "after", "restored"),
                      (header[i:i + 8] for i in range(20, len(header), 8))))
    rows = []
    for i, w in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, slot = divmod(i, len(schedule))
        if visit:
            slot = len(schedule) - 1 - slot
        if w[:4] != (visit, *schedule[slot]):
            raise ValueError(f"Unexpected VSC1 visit {i}")
        row = dict(zip("visit lines lead dirty flags data_errors alias_errors guard_errors".split(), w))
        row.update(fall=w[8:11], rise=w[11:14])
        fields = ("previous_ri gate open issued sync post_ri post_hi witness first_victim next_victim "
                  "first_tag last_tag pre_errors anchored")
        row.update(zip(fields.split(), w[14:], strict=True))
        row["issue"] = elapsed(row["issued"], row["open"])
        row["sync_tail"] = elapsed(row["sync"], row["issued"])
        row["ri_tail"] = elapsed(row["post_hi"], row["sync"])
        if row["anchored"]:
            lo, hi, _ = row["rise"]
            row["opening_age"] = (elapsed(row["open"], hi), elapsed(row["open"], lo))
            row["bank_period"] = (elapsed(lo, row["fall"][1]), elapsed(hi, row["fall"][0]))
        rows.append(row)
    packet["rows"] = rows
    return packet


def contrast(packet):
    indexed = {(r["visit"], r["lead"], r["dirty"], r["lines"]): r for r in packet["rows"]}
    cells = []
    for visit in (0, 1):
        for lead in LEADS:
            for dirty in (0, 1):
                def issue(n):
                    return indexed[visit, lead, dirty, n]["issue"]

                if any((visit, lead, dirty, n) not in indexed for n in PRIORITY):
                    continue
                prefixes = []
                for n in FULL:
                    if (visit, lead, dirty, n) in indexed and (visit, lead, dirty, n - 1) in indexed:
                        prefixes.append((n, issue(n) - issue(n - 1)))
                cell = dict(visit=visit, lead=lead, dirty=dirty,
                            issue=[issue(n) for n in PRIORITY],
                            growth=[issue(b) - issue(a) for a, b in zip(PRIORITY, PRIORITY[1:])],
                            prefix_steps=prefixes)
                if dirty and all((visit, lead, 0, n) in indexed for n in PRIORITY):
                    delta = [issue(n) - indexed[visit, lead, 0, n]["issue"] for n in PRIORITY]
                    cell.update(dirty_minus_invalid=delta, offset_growth=delta[-1] - delta[1])
                cells.append(cell)
    return cells


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete, passing ROM capture")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    packet["contrast"] = contrast(packet)
    print(json.dumps(packet, indent=2))
    return bool(args.check and (packet["flags"] or packet["count"] != packet["expected"]
                                or any(row["flags"] for row in packet["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
