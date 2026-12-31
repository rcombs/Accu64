#!/usr/bin/env python3
"""Decode #1494 SFH1 posted writes with continuing or redirected fetch."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s85I")
ROW = Struct(">26I")
SELECTORS = (11, 12)
GAPS = (0, 1, 2, 4)
ISSUERS = ("dmem", "imem", "cached")
PATHS = ("sequential", "redirect")
ARMS = ("sham", "dmem", "imem", "mode")
EXPECTED = 3 * 2 * len(GAPS) * 6 * len(ARMS)
MASK = 0xffffffff


def delta(n, base):
    return (n - base) & MASK


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    if len(data) < HEADER.size:
        raise ValueError("Truncated SFH1 header")
    head = HEADER.unpack_from(data)
    magic, version, flags, expected, complete, ram, revision, size, command, profile = head[:10]
    if (magic != b"SFH1" or version != 1 or profile not in SELECTORS or expected != EXPECTED
            or complete > expected or len(data) != HEADER.size + complete * ROW.size):
        raise ValueError("Invalid SFH1 packet size or selection")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["raw_magic"]) != (1494, profile, "SFH1"):
        raise ValueError("SFH1 mailbox selection mismatch")
    origin = head[82]
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        issuer, path, phase, gap, arm, bad, entry, target = w[:8]
        cell = i if profile == 11 else EXPECTED - i - 1
        if (issuer, path, phase, gap, arm) != (cell // 192, cell // 96 % 2, cell // 4 % 6,
                                              GAPS[cell // 24 % len(GAPS)], cell % 4):
            raise ValueError(f"Invalid SFH1 visit {i}")
        bank, stamps, body = w[8:11], w[11:17], w[17:19]
        ordered, load, returned, value, dmem, imem, refresh = w[19:]
        start_half, end_half = delta(stamps[1], stamps[0]) - 1, delta(stamps[4], stamps[3]) - 1
        if not bad and (start_half not in (0, 1) or end_half not in (0, 1)
                        or (2 * (delta(stamps[0], origin) % 3) + start_half) % 6 != phase):
            raise ValueError(f"Invalid SFH1 phase {i}")
        body_from_open = tuple(delta(n, stamps[0]) for n in body)
        close_count = delta(stamps[3], stamps[0])
        rows.append(dict(issuer=ISSUERS[issuer], path=PATHS[path], phase=phase, gap=gap, arm=ARMS[arm], flags=bad,
                         entry=entry, target=target, bank=bank, stamps=stamps, halves=(start_half, end_half),
                         body=body, ordered=ordered, load=load, returned=returned, value=value, sinks=(dmem, imem),
                         refresh=refresh, age=(delta(stamps[0], bank[1]), delta(stamps[0], bank[0])),
                         clocks=2 * close_count + end_half - start_half, body_from_open=body_from_open,
                         inner=delta(body[1], body[0]), ordered_from_open=delta(ordered, stamps[0]),
                         load_from_ordered=delta(load, ordered), dependent_read=delta(returned, load)))
    return dict(version=version, profile=profile, flags=flags, count=complete, revision=revision, ram=ram,
                code_bytes=size, command=command, preflight=head[10:28], postflight=head[28:46],
                opening=head[46:64], closing=head[64:82], origin=origin, restored=head[83],
                mask=head[84:86], mailbox=mailbox, rows=rows)


def compare(packet):
    cells = defaultdict(dict)
    for r in packet["rows"]:
        if not r["flags"]:
            key = tuple(r[k] for k in ("issuer", "path", "phase", "gap"))
            cells[key][r["arm"]] = r
    for key, arms in cells.items():
        if len(arms) != len(ARMS):
            continue
        ages = [r["age"] for r in arms.values()]
        match = max(a[0] for a in ages) <= min(a[1] for a in ages)
        measurements = ("clocks", "inner", "ordered_from_open", "dependent_read")
        pairs = [(arm, "sham") for arm in ARMS[1:]] + [("mode", "dmem"), ("mode", "imem")]
        yield dict(zip(("issuer", "path", "phase", "gap"), key, strict=True), bank_match=match,
                   deltas={f"{arm}_minus_{control}": {
                       measurement: arms[arm][measurement] - arms[control][measurement]
                       for measurement in measurements} for arm, control in pairs})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    packet["contrasts"] = list(compare(packet))
    if args.check:
        mb = packet["mailbox"]
        if (packet["flags"] or packet["count"] != EXPECTED or any(r["flags"] for r in packet["rows"])
                or (mb and (mb["status"] or not passing_result(mb["result"])))
                or any(not c["bank_match"] for c in packet["contrasts"])):
            raise ValueError(f"SFH1 qualification failed with flags {packet['flags']:#x}")
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
