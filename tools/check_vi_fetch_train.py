#!/usr/bin/env python3
"""Decode VFT1 beam, CPU-load, and stopped-map evidence from #2717."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_vi_replicate import REGISTERS, snapshot
from scope_mailbox import decode as decode_mailbox
from vi_line_buffer import opportunities

HEADER = Struct(">12I4I2Q4IQ2I286I")
ROW = Struct(">496I")
ID = 2717
GEOMETRIES = ((3, 4, 512, 0), (3, 4, 1024, 0), (3, 4, 2064, 0), (3, 4, 2560, 0),
              (2, 4, 512, 512), (0, 4, 256, 512), (3, 2, 512, 0), (3, 2, 513, 0), (1, 4, 256, 512))
H_STARTS = (96, 128, 160)
BEAMS = (16, 84, 154, 160, 344, 500)
MASK = 0xffffffff


def elapsed(end, start):
    return (end - start) & MASK


def visits(parameter):
    forward = [(geometry, h, arm) for h in H_STARTS for geometry in range(len(GEOMETRIES)) for arm in range(4)]
    return forward[::-1] if parameter in (4, 6) else forward


def events(row):
    """Compare the measured endpoints to the geometry in dot order."""
    mode, bpp, dx, _ = GEOMETRIES[row["geometry"]]
    pixels = (32, 32, 64, 128)[mode] // bpp
    dots = [dot for k, dot, present in opportunities(row["h"], 560, pixels, bpp, 0, dx)
            if k and present and row["active"]]
    lo, hi = row["rate"]
    predicted = [dict(dot=dot, nominal=[lo * (3094 + 4 * dot) / (8 * 3094),
                                         hi * (3094 + 4 * dot) / (8 * 3094)])
                 for dot in dots]
    observed = [dict(i=i, end=sample["end"], interval=sample["interval"])
                for i, sample in enumerate(row["samples"])
                if i and sample["interval"] >= 25 and 3150 < sample["end"] < 5900]
    return predicted, observed


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VFT1 header")
    head = HEADER.unpack_from(raw)
    magic, version, test_id, parameter, count, expected, owned, complete, origin, probe, code, _ = head[:12]
    # The scoped ROMs used selectors 3/4 before the bandwidth profiles landed.
    if (magic, version, test_id, head[23]) != (0x56465431, 1, ID, ID) or parameter not in (3, 4, 5, 6):
        raise ValueError("Invalid VFT1 identity")
    plan = visits(parameter)
    if expected != len(plan) or count > expected or len(raw) != HEADER.size + ROW.size * expected:
        raise ValueError("Invalid VFT1 length")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, ID, parameter):
        raise ValueError("VFT1 mailbox selection differs from the packet")

    rows = []
    for index in range(count):
        words = ROW.unpack_from(raw, HEADER.size + ROW.size * index)
        geometry, h, arm, started, completed, ri_before, ri_after = words[:7]
        if (geometry, h, arm) != plan[index]:
            raise ValueError(f"Invalid VFT1 schedule at visit {index}")
        clock = words[24:368]
        edges = dict(zip(BEAMS, (clock[i:i+3] for i in range(0, 18, 3)), strict=True))
        anchor = edges[160][1]
        stamps = clock[24:] if arm & 2 else ()
        previous = (clock[19], *stamps[:-1]) if stamps else ()
        samples = [dict(count=stamp, end=elapsed(stamp, anchor), interval=elapsed(stamp, start))
                   for start, stamp in zip(previous, stamps, strict=True)]
        row = dict(visit=index, geometry=geometry, h=h, active=bool(arm & 1), loaded=bool(arm & 2),
                   started=started, completed=completed, ri=[ri_before, ri_after],
                   registers=dict(zip(REGISTERS[:-1], words[7:21], strict=True)),
                   rate=words[21:23], slow=words[23], edges=edges, anchor=anchor, launch=clock[18:20],
                   fold=clock[20], ending_beam=clock[21], last_value=clock[22],
                   samples=samples, line=snapshot(words[368:]))
        if completed and row["loaded"]:
            row["predicted"], row["observed"] = events(row)
        rows.append(row)
    return dict(version=version, parameter=parameter, count=count, expected=expected, owned=owned,
                complete=complete, origin=origin, probe=probe, code=code, checks=head[12], failures=head[13],
                first_failure=dict(visit=head[14], field=head[15], actual=head[16], expected=head[17])
                if head[13] else None,
                elapsed_count=head[24], saved=dict(zip(REGISTERS, head[25:40], strict=True)),
                restored=dict(zip(REGISTERS, head[40:55], strict=True)),
                original=snapshot(head[55:183]), restored_line=snapshot(head[183:311]),
                rows=rows, mailbox=mailbox)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="write the complete decoded packet")
    parser.add_argument("--check", action="store_true", help="require the guest's complete passing verdict")
    args = parser.parse_args()
    try:
        report = decode(args.capture.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))

    print(f"VFT1 {report['count']}/{report['expected']} visits, {report['failures']} failed checks")
    if report["first_failure"]:
        print(report["first_failure"])
    for row in report["rows"]:
        if "observed" in row:
            endpoints = [p["end"] for p in row["observed"]]
            print(f"{row['visit']:3} H={row['h']:3} geometry={row['geometry']} active={int(row['active'])} "
                  f"observed={len(endpoints)}/{len(row['predicted'])} endpoints={endpoints}")
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    if args.check:
        mailbox = report["mailbox"]
        return int(report["failures"] or report["owned"] or not report["complete"] or
                   report["count"] != report["expected"] or (mailbox is not None and mailbox["result"][0] != 1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
