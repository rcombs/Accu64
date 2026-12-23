#!/usr/bin/env python3
"""Decode the one-read VPF1 VI/RDRAM page-history scope."""

import argparse
import json
from pathlib import Path
import struct

from check_vi_kill_we import HEADER, ID, elapsed
from check_vi_replicate import REGISTERS, snapshot
from scope_mailbox import decode as decode_mailbox

ROW = struct.Struct(">169I")
AGES = (3056, 3176, 3488)
CONTROLS = ("late_cpu_left", "late_cpu_right", "early_cpu_left", "early_cpu_right",
            "vi_left", "vi_right")
OFFSETS = (-144, -136, -128, -120, -112)
MODES = (0x3302, 0x3382, 0x3b02, 0x3b82)
BANK = 1 << 16
CALIBRATION, FORWARD, REVERSE, SHORT, SHORT_REVERSE = range(0x30, 0x35)


def ages(stamp, edge):
    return [elapsed(stamp, end) for end in reversed(edge)]


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("short VPF1 header")
    data = HEADER.unpack_from(raw)
    magic, version, test_id, parameter, count, expected, owned, complete, allocation, boundary, code = data[:11]
    checks, failures, arm, field, actual, wanted = data[12:18]
    if (magic, version, test_id, data[23]) != (0x56504631, 1, ID, ID) or parameter not in (
            CALIBRATION, FORWARD, REVERSE, SHORT, SHORT_REVERSE):
        raise ValueError("unexpected VPF1 identity")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (ID, parameter, 0):
        raise ValueError("VPF1 packet differs from the selected mailbox")
    arms = list(CONTROLS)
    if parameter in (FORWARD, REVERSE):
        arms.extend(f"{control:04x}/{offset}" for control in MODES for offset in OFFSETS)
        arms.extend(f"{control:04x}/empty" for control in MODES)
    elif parameter in (SHORT, SHORT_REVERSE):
        for control, center in ((0x3202, 64), (0x3102, 32)):
            arms.extend(f"{control:04x}/{cell}" for cell in ("left", "right", "empty"))
            arms.extend(f"{control:04x}/{offset}" for offset in range(-center - 16, -center + 17, 8))
    cells = [(a, age, page) for a in range(len(arms)) for age in AGES for page in range(2)]
    if expected != 2 * len(cells) or count > expected or len(raw) != HEADER.size + ROW.size * expected:
        raise ValueError("invalid VPF1 matrix length")

    rows = []
    for visit in range(count):
        words = ROW.unpack_from(raw, HEADER.size + visit * ROW.size)
        reverse, index, started, completed, cycles, ri_after, diagnostic = words[:7]
        clock = words[21:41]
        primer, target, primer_age, age = clock[:4]
        direction = (visit >= len(cells)) ^ (parameter in (REVERSE, SHORT_REVERSE))
        slot = visit % len(cells)
        expected_cell = cells[~slot if direction else slot]
        page = int((target & 0x1fffffff) >= boundary)
        if (index, age, page) != expected_cell or reverse != direction:
            raise ValueError(f"invalid VPF1 schedule at visit {visit}")
        edge, prime, stamps = clock[4:6], clock[6:8], clock[9:15]
        rows.append(dict(visit=visit, arm=arms[index], reverse=reverse, page=page, age=age,
                         started=started, completed=completed, cycles=cycles,
                         count=elapsed(stamps[3], stamps[2]), open_half=2 - elapsed(stamps[1], stamps[0]),
                         edge=edge, opening=ages(stamps[2], edge), closing=ages(stamps[3], edge),
                         primer=primer, target=target, prime_age=primer_age, prime=prime,
                         prime_word=clock[8], stamps=stamps, word=clock[15], current=clock[17],
                         ri=[clock[16], ri_after], ri_aperture=clock[18:20], diagnostic=diagnostic,
                         registers=dict(zip(REGISTERS[:-1], words[7:21], strict=True)),
                         line=snapshot(words[41:])))
    saved = data[25:]
    return dict(id=ID, parameter=parameter, count=count, expected=expected, owned=owned,
                complete=complete, checks=checks, failures=failures, mailbox=mailbox,
                first_failure=dict(visit=arm, field=field, actual=actual, expected=wanted) if failures else None,
                allocation=allocation, boundary=boundary, code=code, rows=rows,
                saved=dict(zip(REGISTERS, saved[:15], strict=True)),
                restored=dict(zip(REGISTERS, saved[15:30], strict=True)),
                original=snapshot(saved[30:158]), restored_line=snapshot(saved[158:286]))


def pairs(rows):
    """Keep overlapping beam brackets and matching CPU half/RI snapshots explicit."""
    for first, second in zip(rows[::2], rows[1::2]):
        left, right = (second, first) if first["page"] else (first, second)
        if not left["completed"] or not right["completed"]:
            continue
        lo = max(left["opening"][0], right["opening"][0])
        hi = min(left["opening"][1], right["opening"][1])
        yield dict(arm=left["arm"], age=left["age"], reverse=left["reverse"],
                   left=left["visit"], right=right["visit"],
                   common=[lo, hi] if lo <= hi else None,
                   same_half=left["open_half"] == right["open_half"],
                   same_ri=left["ri"] == right["ri"],
                   delta_count=right["count"] - left["count"],
                   delta_cycles=right["cycles"] - left["cycles"],
                   refresh_parity=[[(word & BANK) != 0 for word in r["ri"]] for r in (left, right)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="save full timing records and both banks")
    parser.add_argument("--check", action="store_true", help="require a complete passing guest verdict")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    report["pairs"] = list(pairs(report["rows"]))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"VPF1 {report['count']}/{report['expected']} visits, "
          f"{report['checks']} checks, {report['failures']} failures")
    if report["first_failure"]:
        print(report["first_failure"])
    for pair in report["pairs"]:
        print(f"{pair['arm']} {pair['age']} reverse={pair['reverse']} "
              f"delta={pair['delta_count']:+} Count ({pair['delta_cycles']:+} CPU cycles) "
              f"beam={pair['common']} half={pair['same_half']} RI={pair['refresh_parity']}")
    mailbox = report["mailbox"]
    if args.check and (report["failures"] or not report["complete"] or report["owned"] or
                       report["count"] != report["expected"] or (mailbox and mailbox["result"][0] != 1)):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
