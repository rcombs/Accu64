#!/usr/bin/env python3
"""Report #559 WRC1 timings by opening and matched quiet SI phase."""

import argparse
from collections import defaultdict
from pathlib import Path

from check_si_wr64_refresh import HEADER, ROWS
from check_si_wr64_return import shot, ticks
from scope_mailbox import MAILBOX_MAGIC, decode


def read(path):
    raw = path.read_bytes()
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode(raw)
        if (mailbox["id"] != 559 or mailbox["parameter"] not in (0, 0x78, 0x7c, 0x80)
                or mailbox["status"]):
            raise ValueError("expected the #559 WRC1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("truncated WRC1 packet")
    head = HEADER.unpack_from(raw)
    layout = ROWS[2]
    if (head[0] != 0x57524331 or head[1] != 3 or head[6] != layout.size
            or len(raw) != HEADER.size + layout.size * head[3]):
        raise ValueError("invalid WRC1 framing")
    groups = defaultdict(lambda: defaultdict(dict))
    for row in layout.iter_unpack(raw[HEADER.size:]):
        groups[row[2] // 2, row[3]][row[1] + 1][row[4]] = row
    return head, groups


def contrast(group, kind, sham):
    a, b = group.get(kind), group.get(sham)
    if a is None or b is None or not a[35] or not b[35]:
        return None
    return shot(a) - shot(b)


def quiet_phases(groups):
    phases = {}
    for key, samples in groups.items():
        observed = defaultdict(set)
        for gap, pair in samples.items():
            if 7 in pair and not pair[7][5]:
                observed[gap % 3].add(shot(pair[7]) - gap)
        phases[key] = next((phase for phase in range(3) if
                            all(observed[i] == {25 if i == phase else 24} for i in range(3))), None)
    return phases


def first_quiet(table):
    if not table or any(value is None for _, value in table):
        return None
    last_busy = max((age for age, value in table if value), default=0)
    return next((age for age, value in table if age > last_busy and not value), None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a passing guest packet")
    args = parser.parse_args()
    try:
        head, groups = read(args.packet)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    phases = quiet_phases(groups)
    print(f"WRC1 /{head[2]:02x} {head[3]}/{head[4]} flags={head[5]:#x} "
          f"offer PC={head[9]:#010x} elapsed={head[7]} Count")
    for (shift, bank), group in sorted(groups.items()):
        rows = [r for row in group.values() for r in row.values()]
        ages = {ticks(r, 29, 32) + 7 for r in rows if r[35]}
        print(f"offer shift {shift}, BANK {bank}, slow sham {phases[shift, bank]}, "
              f"PIF-to-offer clocks {sorted(ages)}")
        print("open  WR64B/SI  WR64B/VI  DRAM/SI  DRAM/VI  SI raw    VI raw    flagged kinds")
        si, vi = [], []
        for gap, row in sorted(group.items()):
            times = [contrast(row, kind, sham) for kind, sham in ((6, 7), (32, 33), (35, 7), (36, 33))]
            si.append((gap, times[0]))
            vi.append((gap, times[1]))
            values = [f"{row[k][38]:08x}" if k in row else "-" for k in (6, 32)]
            failed = ",".join(f"{k}:{r[5]:x}" for k, r in sorted(row.items()) if r[5])
            print(f"{gap:4}  " + "  ".join(f"{str(t) if t is not None else '-':>8}" for t in times)
                  + f"  {values[0]:>8}  {values[1]:>8}  {failed}")
        print(f"first sustained idle opening in this schedule: SI {first_quiet(si)}, VI {first_quiet(vi)}")
    return int(args.check and (head[5] or head[3] != head[4]))


if __name__ == "__main__":
    raise SystemExit(main())
