#!/usr/bin/env python3
"""Decode QRV3 SP framebuffer reads and compare intersecting timing apertures."""

from argparse import ArgumentParser
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s27I")
ROW = Struct(">82I")
ARMS = ("parked-cpu", "sham-cpu", "peer-cpu", "sp-before", "sp-after", "sp-drain")
BG = 0x296b
HEAD_FIELDS = """
magic version count completed flags stride profile per_visit start end color depth texture scan cpu rsp
len_pc lhu_pc end_pc left right peer dest phase row release_age dp_age horizontal
""".split()
TAIL_FIELDS = """
ri_before ri_after vi_after dpc current pending ack sp_status sp_pc mem dram rd wr guard0 guard1
data0 data1 data2 data3 settled0 settled1 settled2 settled3
command_hash color_hash depth_hash first_pixels second_pixels surface_guards
""".split()


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size:
        raise ValueError("truncated QRV3 capture")
    p = dict(zip(HEAD_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"]) != (b"QRV3", 1, ROW.size):
        raise ValueError("invalid QRV3 header")
    if (p["completed"] > p["count"] or len(raw) != HEADER.size + p["completed"] * ROW.size
            or p["profile"] not in (0, 1) or p["count"] != (1 + p["profile"]) * p["per_visit"]):
        raise ValueError("invalid QRV3 size or count")
    if mailbox:
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (2838, p["profile"], 0):
            raise ValueError("unexpected QRV3 mailbox selection")
        p["guest_result"] = mailbox["result"]
    p["magic"] = "QRV3"
    rows = p["rows"] = []
    for index, fields in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        visit, arm, lane, age, loops, source, flags = fields[:7]
        if arm >= len(ARMS) or lane >= 2 or visit != index // p["per_visit"]:
            raise ValueError("invalid QRV3 visit selector")
        c = fields[7:53]
        r = dict(zip(TAIL_FIELDS, fields[53:], strict=True))
        r.update(index=index, visit=visit, arm=ARMS[arm], lane=lane, age=age, loops=loops,
                 source=source, flags=flags, before_beam=c[9], beam=c[10], beam_stamps=c[11:13],
                 end_stamps=c[13:15], done=c[45])
        for name, pos in (("release", 15), ("cpu", 18), ("sp_old", 21), ("sp_new", 24),
                          ("dp_old", 27), ("dp_new", 30)):
            r[name] = c[pos:pos + 3]
        if not c[14]:
            rows.append(r)
            continue
        r["aperture"] = interval(c[13], c[14], c[11], c[12])
        if r["release"][2]:
            r["release_age"] = interval(r["release"][0], r["release"][2], *r["end_stamps"])
        for label in ("dp", "sp"):
            before, after = r[f"{label}_old"], r[f"{label}_new"]
            if before[2] and after[2]:
                r[f"{label}_irq"] = interval(before[0], after[2], *r["end_stamps"])
        if r["cpu"][2]:
            r["sample"] = interval(r["cpu"][0], r["cpu"][2], *r["end_stamps"])
            r["painted"] = int(r["cpu"][1] != BG)
        if arm >= 3 and "sp_irq" in r:
            r["painted"] = sum((r[f"data{i}"] != BG) << i for i in range(4))
            if r["arm"] == "sp-drain":
                # One scalar RSP slot per cycle at most, three slots per
                # iteration and 3/4 CP0 Count per RSP cycle. The drain
                # marker bounds completion and only supplies an upper
                # bound on when the qword was sampled.
                r["sample"] = [r["release_age"][0] + 9 * loops // 4, r["sp_irq"][1]]
        rows.append(r)
    return p


def matched(*rows, sp=False):
    return (all(not r["flags"] and "aperture" in r for r in rows)
            and len({(r["ri_before"], r["beam"], r["before_beam"]) for r in rows}) == 1
            and shared(*(r["aperture"] for r in rows)) is not None
            and (not sp or shared(*(r["release_age"] for r in rows)) is not None))


def scan(p):
    cohorts = defaultdict(list)
    for r in p["rows"]:
        if r["flags"] or "aperture" not in r:
            continue
        if "sample" in r:
            cohorts[r["visit"], r["arm"], r["lane"], r["ri_before"], r["beam"]].append(r)
    for (visit, arm, lane, ri, beam), rows in cohorts.items():
        for halfword in range(4 if arm == "sp-drain" else 1):
            old = [r for r in rows if not r["painted"] & (1 << halfword)]
            new = [r for r in rows if r["painted"] & (1 << halfword)]
            pairs = [(a, b) for a in old for b in new if matched(a, b)]
            if pairs:
                a, b = min(pairs, key=lambda pair: pair[1]["sample"][1] - pair[0]["sample"][0])
                bracket = [a["sample"][0], b["sample"][1]]
            else:
                a = max(old, key=lambda r: r["sample"][0], default=None)
                b = min(new, key=lambda r: r["sample"][1], default=None)
                bracket = None
            yield dict(visit=visit, client=arm, lane=lane, halfword=halfword, ri=ri, beam=beam, visibility=bracket,
                       last_old=a["index"] if a else None, first_new=b["index"] if b else None,
                       end_aperture=shared(a["aperture"], b["aperture"]) if bracket is not None else None)


def compare(p):
    grouped = defaultdict(list)
    for r in p["rows"]:
        if not r["flags"]:
            grouped[r["age"]].append(r)
    for age, rows in grouped.items():
        for row in rows:
            if row["arm"] == "sp-drain":
                cuts = {}
                for name in ("sp-before", "sp-after"):
                    candidates = [r for r in rows if r["arm"] == name and r["lane"] == row["lane"]
                                  and "sp_irq" in r and matched(r, row, sp=True)]
                    if candidates:
                        r = min(candidates, key=lambda r: r["visit"] != row["visit"])
                        cuts[name] = dict(index=r["index"], irq=r["sp_irq"])
                if "sp-after" in cuts:
                    cuts["issue"] = [row["sample"][0], cuts["sp-after"]["irq"][1]]
                yield dict(kind="sp-events", age=age, lane=row["lane"], index=row["index"],
                           sample=row.get("sample"), drain=row.get("sp_irq"), **cuts)
            if row["arm"] != "parked-cpu" or "dp_irq" not in row:
                continue
            for name in ("sham-cpu", "peer-cpu", "sp-drain"):
                candidates = [r for r in rows if r["arm"] == name and r["lane"] == row["lane"]
                              and "dp_irq" in r and matched(r, row)]
                if candidates:
                    r = min(candidates, key=lambda r: r["visit"] != row["visit"])
                    yield dict(kind="dp-effect", age=age, lane=row["lane"], arm=name,
                               parked=row["index"], active=r["index"], dp_delta=delta(r["dp_irq"], row["dp_irq"]))


def mixed(p):
    grouped = defaultdict(list)
    for row in p["rows"]:
        if "sample" in row:
            grouped[row["arm"], row["age"], row["ri_before"], row["beam"]].append(row)
    for (arm, age, ri, beam), rows in grouped.items():
        for left in (r for r in rows if not r["lane"]):
            rights = [right for right in rows if right["lane"] and
                      (left["painted"] & 1) != (right["painted"] & 1) and
                      matched(left, right, sp=arm == "sp-drain") and
                      shared(left["sample"], right["sample"]) is not None]
            if rights:
                right = min(rights, key=lambda r: r["visit"] != left["visit"])
                yield dict(client=arm, age=age, ri=ri, beam=beam, left=left["index"],
                           right=right["index"], painted="left" if left["painted"] & 1 else "right")


def visibility_contrasts(visibility):
    groups = defaultdict(dict)
    for r in visibility:
        if r["halfword"] == 0 and r["visibility"] is not None and r["visibility"][0] <= r["visibility"][1]:
            groups[r["visit"], r["lane"], r["ri"], r["beam"]][r["client"]] = r
    pairs = (("sham-cpu", "parked-cpu"), ("peer-cpu", "parked-cpu"),
             ("sp-drain", "parked-cpu"), ("sp-drain", "sham-cpu"), ("sp-drain", "peer-cpu"))
    for (visit, lane, ri, beam), group in groups.items():
        for active, control in pairs:
            if active not in group or control not in group:
                continue
            a, b = group[active], group[control]
            aperture = shared(a["end_aperture"], b["end_aperture"])
            if aperture is not None:
                yield dict(visit=visit, lane=lane, ri=ri, beam=beam, end_aperture=aperture, active=active, control=control,
                           visibility_delta=delta(a["visibility"], b["visibility"]))


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.raw.read_bytes())
    if args.check and (p["flags"] or p["completed"] != p["count"]):
        raise SystemExit(f"QRV3 incomplete or failed, {p['completed']}/{p['count']}, flags {p['flags']:#x}")
    if args.check and "guest_result" in p:
        kind, value, low, high = p["guest_result"]
        if kind not in (1, 8) or not low <= value <= high:
            raise SystemExit(f"QRV3 guest verdict failed: {p['guest_result']}")
    p["visibility"] = list(scan(p))
    p["comparisons"] = list(compare(p))
    p["mixed"] = list(mixed(p))
    p["visibility_contrasts"] = list(visibility_contrasts(p["visibility"]))
    p["partial_qwords"] = [r["index"] for r in p["rows"]
                           if r["arm"].startswith("sp-") and r.get("painted") in range(1, 15)]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
