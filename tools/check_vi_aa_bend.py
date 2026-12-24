#!/usr/bin/env python3
"""Decode VRD1 two-read captures and match actual probe openings."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER, ROW = Struct(">31I"), Struct(">63I")
HEADER_FIELDS = """magic version profile stride expected count flags elapsed code first_pc probe_pc origin frame
                   control h v width scale_x scale_y tap_top tap_center tap_bottom shared conflict other
                   probe_other probe_conflict first_word probe_word frame_expected frame_actual""".split()
ROW_FIELDS = "visit mode placement probe_age arm first_age phase flags first_clocks probe_clocks".split()
FIRST_AGES = (370, 384, 391, 392, 393, 394, 398)
PROBE_AGES = (410, 416)
REFERENCE, FIRST_ONLY = 7, 4
ARM_NAMES = ("spacer", "shared", "conflict", "other", "shared-only", "conflict-only", "other-only", "reference")


def schedule(profile):
    cells = []
    for mode, placement, probe_age in product(range(2), range(2), PROBE_AGES):
        for first_age, arm in product(FIRST_AGES, range(REFERENCE)):
            cells.append((mode, placement, probe_age, arm, first_age, None))
        for lead, phase in product((64, 4), range(6)):
            cells.append((mode, placement, probe_age, REFERENCE, probe_age - lead, phase))
    for visit in (0, 1) if profile == 0x35 else (1, 0):
        for mode, placement, probe_age, arm, first_age, phase in reversed(cells) if visit else cells:
            yield visit, mode, placement, probe_age, arm, first_age, visit * 3 if phase is None else phase


def delta(end, start):
    return (end - start) & 0xffffffff


def observation(stamps, edge, origin, clocks, borrowed_close=False):
    half = delta(stamps[1], stamps[0]) - 1
    end_half = delta(stamps[4], stamps[3]) - 1
    young, old = [2 * delta(stamps[2], t) + half for t in reversed(edge)]
    if (half not in (0, 1) or end_half not in (0, 1)
            or delta(stamps[2], stamps[0]) != (3 if borrowed_close else 4) or delta(stamps[5], stamps[3]) != 3
            or clocks != 2 * delta(stamps[3], stamps[2]) + end_half - half):
        raise ValueError("invalid Count stamps")
    phase = (2 * (delta(stamps[2], origin) % 3) + half) % 6
    return dict(open=[young - 1, old], close=[young + clocks - 1, old + clocks], phase=phase, stamps=stamps,
                clocks=clocks, count_age=delta(stamps[2], edge[0]))


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated VRD1 release header")
    p = dict(zip(HEADER_FIELDS, HEADER.unpack_from(blob), strict=True))
    visits = list(schedule(p["profile"]))
    if (p["magic"], p["version"], p["stride"]) != (0x56524431, 4, ROW.size) or p["profile"] not in (0x35, 0x36):
        raise ValueError("invalid VRD1 release identity")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2475, p["profile"], 0):
        raise ValueError("mailbox selection disagrees with VRD1 release packet")
    if p["expected"] != len(visits) or p["count"] > len(visits) or len(blob) != HEADER.size + ROW.size * p["count"]:
        raise ValueError("invalid VRD1 release size")
    rows = []
    for index, values in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        if values[:7] != visits[index]:
            raise ValueError(f"unexpected VRD1 release visit at row {index}")
        r = dict(zip(ROW_FIELDS, values[:10], strict=True))
        t = values[10:]
        edge = t[:2]
        r.update(index=index, edge=edge, prime_edge=t[35:37], prime_stamps=t[37:40], prime_ri=t[40:43],
                 ri_before=t[28:31], ri_after=t[31:34], first_value=t[10], first_port=t[43], probe_value=t[52],
                 prime=t[17:20], return_vi=t[14:17], name=ARM_NAMES[r["arm"]])
        if not r["flags"]:
            r["first"] = observation(t[20:26], edge, p["origin"], r["first_clocks"])
            if r["arm"] < FIRST_ONLY or r["arm"] == REFERENCE:
                shared_stamp = t[46:49] == t[23:26]
                r["probe"] = observation(t[46:52], edge, p["origin"], r["probe_clocks"], shared_stamp)
                r["probe"]["borrowed_close"] = shared_stamp
                r["probe"]["late"] = r["probe"]["count_age"] > r["probe_age"] + 3
        rows.append(r)
    return dict(**p, mailbox=mailbox, rows=rows)


def matches(a, b, kind):
    x, y = a[kind], b[kind]
    return (x["phase"] == y["phase"] and max(x["open"][0], y["open"][0]) <= min(x["open"][1], y["open"][1])
            and all((a[k][1] ^ b[k][1]) & ~0x10000 == 0 for k in ("ri_before", "ri_after", "prime_ri")))


def differences(rows):
    groups = defaultdict(list)
    for row in rows:
        if not row["flags"]:
            groups[row["visit"], row["mode"], row["placement"], row["probe_age"]].append(row)
    for cohort in groups.values():
        for pair in cohort:
            if not 1 <= pair["arm"] < FIRST_ONLY:
                continue
            probe = pair["probe"]
            controls = [row for row in cohort if row["arm"] == REFERENCE
                        or (row["arm"] == 0 and row["first_age"] == pair["first_age"])]
            baselines = [dict(index=r["index"], kind=r["name"],
                              borrowed_close=r["probe"]["borrowed_close"],
                              exact_bank=all(r[k][1] == pair[k][1] for k in ("ri_before", "ri_after", "prime_ri")),
                              probe_delta=probe["clocks"] - r["probe"]["clocks"])
                         for r in controls if matches(pair, r, "probe")]
            only = [r for r in cohort if r["arm"] == pair["arm"] + FIRST_ONLY - 1
                    and r["first_age"] == pair["first_age"] and matches(pair, r, "first")]
            yield dict(index=pair["index"], visit=pair["visit"], mode=pair["mode"], placement=pair["placement"],
                       arm=pair["name"], first_age=pair["first_age"], probe_age=pair["probe_age"],
                       late=probe["late"], probe_open=probe["open"], probe_close=probe["close"],
                       first_close=pair["first"]["close"], baselines=baselines,
                       first_only=[dict(index=r["index"], duration_delta=pair["first_clocks"] - r["first_clocks"])
                                   for r in only])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        print(json.dumps(dict(**p, comparisons=list(differences(p["rows"]))), indent=2))
        if args.check:
            verdict = p["mailbox"]["result"] if p["mailbox"] else None
            if (p["flags"] or p["count"] != p["expected"] or any(r["flags"] for r in p["rows"])
                    or (verdict and (verdict[0] != 8 or not verdict[2] <= verdict[1] <= verdict[3]))):
                raise ValueError("VRD1 release scope failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
