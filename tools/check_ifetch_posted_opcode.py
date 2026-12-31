#!/usr/bin/env python3
"""Decode SOA1 equal-prefix, store-destination and uncached opcode timing."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct
import sys

from check_ifetch_count_epoch_edge import clocks, independent_projection, launch_phase
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">62I")
ROW = Struct(">43I2i12I")
PROFILES = range(0x16E, 0x176)
VISITS = (432, 432, 432, 432, 960, 960, 600, 600)


def decode(data):
    box, data = decode_mailbox(data) if data.startswith(b"ASMB") else (None, data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SOA1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, count, expected, stride, flags, prid = h[:8]
    if (magic, version) != (0x534F4131, 1) or profile not in PROFILES:
        raise ValueError("Incorrect SOA1 header")
    if box and (box["id"], box["parameter"], box["raw_magic"]) != (1457, profile, "SOA1"):
        raise ValueError("Incorrect SOA1 mailbox identity")
    if (stride != ROW.size or expected != VISITS[profile - PROFILES.start] or count > expected or
            len(data) != HEADER.size + count * stride):
        raise ValueError("Incorrect SOA1 cell count or stride")
    rows = []
    for index, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        pad, target, _, _, phase, bad, origin = w[:7]
        slot, control_slot, control, form, sink, hot, cut = w[45:52]
        before = dict(open=w[25:28], close=w[28:31], value=w[31])
        after = dict(open=w[32:35], close=w[35:38], value=w[38])
        rows.append(dict(index=index, pad=pad, target=target, phase=phase, flags=bad, origin=origin,
                         open=w[7:10], close=w[10:13], bank=w[13:15], ri=w[15:17],
                         address=w[17], prime=w[18], ledger=w[19], late=w[20], gpr=w[21],
                         marker=w[22], vi=w[23], done=w[24], ref=(before, after), compare=w[41],
                         cause=w[42], elapsed=w[43], slot=slot, control_slot=control_slot,
                         control=control, form=form, sink=sink, hot=hot, cut=cut, data=w[52:]))
    return dict(profile=profile, count=count, expected=expected, flags=flags, prid=prid, mailbox=box,
                original=h[8:11], restored=h[11:14], sp=h[14:16], dpc=h[16:18], saved=h[18],
                before=h[19:39], after=h[39:59], ledger=h[59:62], rows=rows)


def summarize(packet, check):
    if check and (packet["flags"] or packet["count"] != packet["expected"] or not packet["saved"] or
                  packet["original"][1] != packet["restored"][1] or
                  (packet["original"][2] ^ packet["restored"][2]) & 0x8000 or
                  packet["sp"][0] != packet["sp"][1] or packet["dpc"][0] != packet["dpc"][1] or
                  packet["before"] != packet["after"]):
        raise ValueError(f"Incomplete SOA1 fixture, flags {packet['flags']:#x}")
    if check and packet["mailbox"] and not passing_result(packet["mailbox"]):
        raise ValueError(f"SOA1 guest verdict {packet['mailbox']['result']}")

    groups = defaultdict(dict)
    suffixes = Counter()
    for row in packet["rows"]:
        if not row["done"] or row["flags"]:
            if check:
                raise ValueError(f"Incomplete SOA1 visit {row['index']}")
            continue
        if launch_phase(row["open"], row["origin"]) != row["phase"]:
            raise ValueError(f"Incorrect subject opening in visit {row['index']}")
        duration, ticks, prefix, suffix = independent_projection(row)
        count_close = clocks(row["open"], 2, row["close"], 0)
        if check and (suffix != 107 + row["pad"] or duration != row["elapsed"] or count_close != duration):
            raise ValueError(f"Count and DPC reconciliation differs in visit {row['index']}")
        row.update(witness_ticks=ticks, prefix=prefix, suffix=suffix, count_close=count_close,
                   computed_elapsed=duration)
        key = tuple(row[name] for name in ("hot", "cut", "sink", "control", "form", "slot"))
        if check and row["phase"] in groups[key]:
            raise ValueError(f"Repeated opening phase in visit {row['index']}")
        groups[key][row["phase"]] = duration
        suffixes[suffix - row["pad"]] += 1

    contrasts = []
    for (hot, cut, sink, control, form, slot), phases in sorted(groups.items()):
        sham = groups[hot, cut, sink, control, 0, slot]
        if check and (set(phases) != set(range(6)) or set(sham) != set(range(6))):
            raise ValueError(f"Incomplete phase coverage at store slot {slot}")
        delta = {phase: value - sham[phase] for phase, value in phases.items() if phase in sham}
        contrasts.append(dict(hot=hot, cut=cut, sink=sink, control=control, form=form,
                              slot=slot, elapsed=phases, over_sham=delta))
    return dict(cells=contrasts, return_clocks=suffixes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    output = {}
    try:
        for filename in args.packets:
            packet = decode(filename.read_bytes())
            packet["observations"] = summarize(packet, args.check)
            if not args.rows:
                del packet["rows"]
            output[str(filename)] = packet
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(json.dumps(output, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
