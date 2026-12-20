#!/usr/bin/env python3
"""Decode RFH1 and locate demand intervals relative to observed BANK edges."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as mailbox_decode
except ImportError:
    from scope_mailbox import decode as mailbox_decode

ID = 2467
BANK = 1 << 16
SCOUT_AGES = (-96, -80, -64, -56, -48, -40, -32, -24, -16, -8, 0, 8, 16, 24, 32, 40, 48, 64, 144)
AGES = tuple(sorted((*SCOUT_AGES, -36, -34, -30, -28, -26, -22, -20, -18)))
HEADER = Struct(">196I")
ROW = Struct(">4Ii31I")
FIELDS = ("magic version flags count expected stride elapsed code launch target demand data alias data_alias "
          "stamp boot_vertical initial_ri final_ri busy_before busy_after").split()
KINDS = ("hot", "instruction", "data", "VI_CURRENT")


def difference(later, earlier):
    return ((later - earlier + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def phase(row, period):
    if row["stage"] != 5:
        return None, None
    anchor = row["pre"][2][1]
    edges = (*row["pre"], *row["post"])
    indices = [(difference(hi, anchor) + period // 2) // period for _, hi, _ in edges]
    if indices[2] != 0 or any(a >= b for a, b in zip(indices, indices[1:])):
        return None, indices
    limits = []
    for index, (lo, hi, _) in zip(indices, edges):
        # Transport each witness to the swept edge with the nominal line
        # period. Allow two Count per transported period, then intersect.
        steps = 1 - index
        offset, margin = steps * period, 2 * abs(steps)
        limits.append((difference(lo, anchor) + offset - margin, difference(hi, anchor) + offset + margin))
    youngest = max(lo for lo, _ in limits)
    oldest = min(hi for _, hi in limits)
    return ((youngest, oldest) if youngest <= oldest else None), indices


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = mailbox_decode(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"], mailbox["raw_magic"]) != (ID, 0, 0, "RFH1"):
            raise ValueError("Expected the #2467 RFH1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated RFH1 header")
    header = HEADER.unpack_from(raw)
    packet = dict(zip(FIELDS, header))
    ages = SCOUT_AGES if packet["expected"] == 64 * len(SCOUT_AGES) else AGES
    cells = len(ages) * 8
    if (packet["magic"], packet["version"], packet["expected"], packet["stride"]) != (0x52464831, 1, 8 * cells, ROW.size):
        raise ValueError("Unexpected RFH1 layout")
    if packet["count"] > packet["expected"] or len(raw) != HEADER.size + packet["count"] * ROW.size:
        raise ValueError("Unexpected RFH1 packet size")
    packet.update(saved=header[20:28], restored=header[28:36])
    profiles = [dict(horizontal=h[0], vertical=h[1], period=h[2], inherited=h[3], before=h[4:12], after=h[12:20])
                for h in (header[i:i + 20] for i in range(36, len(header), 20))]
    packet["profiles"] = profiles
    rows = []
    for i, r in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        profile_slot, cell = divmod(i, cells)
        visit, profile = divmod(profile_slot, 4)
        if visit:
            profile, cell = 3 - profile, cells - 1 - cell
        polarity, cell = divmod(cell, len(ages) * 4)
        age, kind = divmod(cell, 4)
        if r[:5] != (profile, visit, polarity, kind, ages[age]):
            raise ValueError(f"Invalid RFH1 visit {i}")
        row = dict(zip("profile visit polarity kind offset flags".split(), r[:6]))
        row.update(pre=(r[6:9], r[9:12], r[12:15]), first_post_read=r[15:18], post=(r[18:21], r[21:24]))
        row.update(zip("gate open first load close value pre_i pre_d post_i post_d stage initial".split(), r[24:]))
        row["edge"], row["indices"] = phase(row, profiles[visit * 4 + profile]["period"])
        if row["stage"] == 5:
            row["elapsed"] = dict(instruction=difference(row["first"], row["open"]),
                                  data=difference(row["close"], row["load"]),
                                  whole=difference(row["close"], row["open"]))
        if row["edge"] is not None:
            lo, hi = row["edge"]
            anchor = row["pre"][2][1]
            row["age"] = {k: (difference(row[k], anchor) - hi, difference(row[k], anchor) - lo)
                          for k in ("open", "first", "load", "close")}
            row["missed"] = sum(b - a - 1 for a, b in zip(row["indices"], row["indices"][1:]))
            row["polarity_witnessed"] = row["indices"][3] == 1
        rows.append(row)
    packet["rows"] = rows
    return packet


def summary(packet):
    groups = defaultdict(list)
    for row in packet["rows"]:
        groups[row["profile"], row["polarity"], row["kind"]].append(row)
    result = []
    for (profile, polarity, kind), rows in sorted(groups.items()):
        metric, mark = ("instruction", "open") if kind == 1 else ("data", "load")
        late = [row["elapsed"][metric] for row in rows if row["offset"] == 144 and row["stage"] == 5]
        timed = [row for row in rows if row.get("polarity_witnessed")]
        affected = [row for row in timed if late and row["elapsed"][metric] > max(late) + 2]
        peak = max((row["elapsed"][metric] for row in timed), default=None)
        close = "first" if kind == 1 else "close"
        samples = [dict(offset=row["offset"], visit=row["visit"], issue=row["age"][mark], close=row["age"][close],
                        elapsed=row["elapsed"][metric], excess=row["elapsed"][metric] - max(late))
                   for row in affected]
        first = [min(visit, key=lambda row: row["offset"]) for v in range(2)
                 if (visit := [row for row in samples if row["visit"] == v])]
        timing = dict(before=sum(row["issue"][1] < 0 for row in samples),
                      across=sum(row["issue"][0] <= 0 <= row["issue"][1] for row in samples),
                      after=sum(row["issue"][0] > 0 for row in samples))
        result.append(dict(profile=profile, polarity=polarity, kind=KINDS[kind], samples=len(rows),
                           matched=len(timed), missed=sum(row.get("missed", 0) for row in rows), late=late, peak=peak,
                           peak_excess=peak - max(late) if peak is not None and late else None,
                           timing=timing, first_affected=first, affected=samples))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    for path in args.packet:
        packet = decode(path.read_bytes())
        groups = summary(packet)
        if args.json:
            print(json.dumps(dict(path=str(path), packet=packet, summary=groups)))
            continue
        print(path, f"{packet['count']}/{packet['expected']} visits, flags {packet['flags']:#x}")
        for group in groups:
            print({**group, "affected": len(group["affected"])})


if __name__ == "__main__":
    main()
