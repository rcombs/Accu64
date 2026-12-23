#!/usr/bin/env python3
"""Decode VKW1 line-buffer maps and independent VI bus-service apertures."""

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from check_vi_replicate import REGISTERS, snapshot
from scope_mailbox import decode as decode_mailbox

ID = 2841
HEADER = struct.Struct(">12I4I2Q4IQ2I286I")
ROW = struct.Struct(">445I")
SAMPLES = 12


def elapsed(last, first):
    return (last - first) & 0xffffffff


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short VKW1 header")
    data = HEADER.unpack_from(raw)
    magic, version, test_id, parameter, count, expected, owned, complete, origin, probe, code, _ = data[:12]
    checks, failures, arm, field, actual, wanted = data[12:18]
    saved = data[25:]
    if (magic, version, test_id, data[23]) != (0x564b5731, 1, ID, ID) or parameter not in (0, 1):
        raise ValueError("unexpected VKW1 identity")
    if expected != (32 if parameter else 4) or count > expected or len(raw) != HEADER.size + ROW.size * expected:
        raise ValueError("invalid VKW1 visit count")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, parameter, 0):
        raise ValueError("VKW1 packet differs from the selected mailbox")

    rows = []
    for index in range(count):
        words = ROW.unpack_from(raw, HEADER.size + ROW.size * index)
        arms, h, age, started, completed, ri_before, ri_after = words[:7]
        slot = index if index < 16 else 31 - index
        geometry = slot // 4 if parameter else 3
        shift = geometry % 2
        if (arms, h, age) != (slot % 4, 108 + 32 * shift, 3300 + 123 * shift if geometry >= 2 else 0):
            raise ValueError(f"invalid VKW1 schedule at visit {index}")
        edge_lo, edge_hi, current, end = words[21:25]
        reads = []
        for i in range(SAMPLES if age else 0):
            lo, hi, value = words[25 + i * 3:28 + i * 3]
            reads.append(dict(lo=lo, hi=hi, value=value, count=elapsed(hi, lo),
                              opening=[elapsed(lo, edge_hi), elapsed(lo, edge_lo)],
                              closing=[elapsed(hi, edge_hi), elapsed(hi, edge_lo)]))
        first = snapshot(words[189:317])
        seed = snapshot(words[61:189])
        rows.append(dict(visit=index, active=bool(arms & 1), kill=bool(arms & 2), h=h, age=age,
                         started=started, completed=completed, ri=[ri_before, ri_after],
                         registers=dict(zip(REGISTERS[:-1], words[7:21], strict=True)),
                         edge=[edge_lo, edge_hi], current=current, end=end, reads=reads, seed=seed,
                         line=first, repeat=snapshot(words[317:445]),
                         changed=[i for i in range(32)
                                  if first["slots"][4*i:4*i+4] != seed["slots"][4*i:4*i+4]]))
    return dict(id=test_id, parameter=parameter, count=count, expected=expected,
                complete=complete, owned=owned, checks=checks, failures=failures, elapsed_count=data[24],
                first_failure=dict(arm=arm, field=field, actual=actual, expected=wanted) if failures else None,
                origin=origin, probe=probe, code=code, mailbox=mailbox,
                saved=dict(zip(REGISTERS, saved[:15], strict=True)),
                restored=dict(zip(REGISTERS, saved[15:30], strict=True)),
                original=snapshot(saved[30:158]), restored_line=snapshot(saved[158:286]), rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="save full stopped and timing data")
    parser.add_argument("--check", action="store_true", help="require a complete passing guest verdict")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"VKW1 {report['count']}/{report['expected']} visits; {report['failures']} failed checks")
    if report["first_failure"]:
        print(report["first_failure"])
    for row in report["rows"]:
        count = [r["count"] for r in row["reads"]]
        banks = Counter(group // 16 for group in row["changed"])
        print(f"{row['visit']:>2} H={row['h']:>3} V={'active' if row['active'] else 'empty ':6} "
              f"KILL={int(row['kill'])} changed={banks[0]:>2}/{banks[1]:<2} "
              f"edge={elapsed(row['edge'][1], row['edge'][0])} Count" + (f" reads={count}" if count else ""))
    if args.check:
        mailbox = report["mailbox"]
        mismatch = mailbox is not None and mailbox["result"][0] != 1
        return int(mismatch or report["failures"] or report["owned"] or not report["complete"]
                   or report["count"] != report["expected"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
