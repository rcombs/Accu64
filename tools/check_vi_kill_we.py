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


def schedule(parameter, version=1):
    translated = 3436 if version == 3 else 3423
    if parameter == 0:
        return [(arm, 140, translated) for arm in range(4)]
    if parameter == 1:
        cells = [(arm, h, age) for ages in ((0, 0), (3300, translated))
                 for h, age in zip((108, 140), ages, strict=True) for arm in range(4)]
    elif parameter in (2, 3):
        cells = [(arm, h, age) for ages in ((0, 0), (2780, 2780), (translated, 3300))
                 for h, age in zip((140, 108), ages, strict=True) for arm in range(8)]
        cells += [(8 | arm, 127, age) for age in (0, 2850, 2957, 3330, 3570, 3810) for arm in (0, 1, 4, 5)]
    elif parameter == 6:
        cells = [(8 | arm, 127, 2780 + aperture * 177)
                 for aperture in range(18) for arm in (0, 1, 4, 5)]
    elif parameter == 7:
        cells = [(8 | arm, h, age)
                 for age in (0, 2949, 2957, 3366, 3375, 3384, 4352, 4361, 4370)
                 for h in (127, 128) for arm in (0, 1, 4, 5)]
    else:
        h = 140 if parameter == 4 else 108
        cells = [(arm, h, age) for age in (2780, 3121, 3446, 3776, 4115, 4454, 4793, 5132, 5471)
                 for arm in range(8)]
    return cells[::-1] + cells if parameter == 3 else cells + cells[::-1]


def compare_active_empty(rows):
    for first, second in zip(rows[::2], rows[1::2]):
        empty, active = (second, first) if first["active"] else (first, second)
        if not active["reads"] or not (active["completed"] and empty["completed"]):
            continue
        samples = []
        for on, off in zip(active["reads"], empty["reads"], strict=True):
            lo = max(on["opening"][0], off["opening"][0])
            hi = min(on["opening"][1], off["opening"][1])
            samples.append(dict(opening=[lo, hi] if lo <= hi else None,
                                active=on["count"], empty=off["count"], delta=on["count"] - off["count"]))
        yield dict(active=active["visit"], empty=empty["visit"], samples=samples)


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
    if (magic, test_id, data[23]) != (0x564b5731, ID, ID) or not (
            version == 1 and parameter in (0, 1) or version == 2 and 2 <= parameter <= 7
            or version == 3 and 0 <= parameter <= 3):
        raise ValueError("unexpected VKW1 identity")
    cells = schedule(parameter, version)
    if expected != len(cells) or count > expected or len(raw) != HEADER.size + ROW.size * expected:
        raise ValueError("invalid VKW1 visit count")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, parameter, 0):
        raise ValueError("VKW1 packet differs from the selected mailbox")

    rows = []
    for index in range(count):
        words = ROW.unpack_from(raw, HEADER.size + ROW.size * index)
        arms, h, age, started, completed, ri_before, ri_after = words[:7]
        if (arms, h, age) != cells[index]:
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
        rows.append(dict(visit=index, active=bool(arms & 1), kill=bool(arms & 2), test_mode=bool(arms & 4),
                         bits=16 if arms & 8 else 32, h=h, age=age,
                         started=started, completed=completed, ri=[ri_before, ri_after],
                         registers=dict(zip(REGISTERS[:-1], words[7:21], strict=True)),
                         edge=[edge_lo, edge_hi], current=current, end=end, reads=reads, seed=seed,
                         line=first, repeat=snapshot(words[317:445]),
                         changed=[i for i in range(32)
                                  if first["slots"][4*i:4*i+4] != seed["slots"][4*i:4*i+4]]))
    return dict(id=test_id, version=version, parameter=parameter, count=count, expected=expected,
                complete=complete, owned=owned, checks=checks, failures=failures, elapsed_count=data[24],
                first_failure=dict(arm=arm, field=field, actual=actual, expected=wanted) if failures else None,
                origin=origin, probe=probe, code=code, mailbox=mailbox,
                saved=dict(zip(REGISTERS, saved[:15], strict=True)),
                restored=dict(zip(REGISTERS, saved[15:30], strict=True)),
                original=snapshot(saved[30:158]), restored_line=snapshot(saved[158:286]), rows=rows,
                pairs=list(compare_active_empty(rows)) if parameter >= 2 else [])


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
              f"RGBA{row['bits']} TEST={int(row['test_mode'])} KILL={int(row['kill'])} "
              f"age={row['age']:>4} changed={banks[0]:>2}/{banks[1]:<2} "
              f"edge={elapsed(row['edge'][1], row['edge'][0])} Count" + (f" reads={count}" if count else ""))
    if args.check:
        mailbox = report["mailbox"]
        mismatch = mailbox is not None and mailbox["result"][0] != 1
        return int(mismatch or report["failures"] or report["owned"] or not report["complete"]
                   or report["count"] != report["expected"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
