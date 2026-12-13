#!/usr/bin/env python3
"""Decode and compare the RSC1 CPU/RSP mapped-fetch clock observations."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct


MODES = ("halted", "arithmetic", "current")
SLOTS = 16
ROWS = 48
HEADER_WORDS = 29
ROW_WORDS = 312
REPLY = 0x100
DMA = 0xC
MI_DP = 0x20
GUARD = 0x94C81BE7
SHAM = 0x5CA1
UNWRITTEN = 0xCA42BD51


def signed(value):
    return ((value + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)


def sample(words):
    return dict(zip(("lo", "value", "hi"), words, strict=True))


def decode(data):
    if len(data) != 4 * (HEADER_WORDS + ROWS * ROW_WORDS):
        raise ValueError("Unexpected RSC1 packet size")
    words = struct.unpack(f">{len(data) // 4}I", data)
    if words[:3] != (0x52534331, 2, ROWS) or words[5] != 4 * ROW_WORDS:
        raise ValueError("Unexpected RSC1 header")
    report = dict(zip(("magic", "version", "count", "complete", "flags", "stride", "start", "end",
                       "bytes", "page", "scan", "code", "cpu_tap", "rsp_tap", "hash"), words[:15]))
    report.update(sha256=sha256(data).hexdigest(), vi=words[15:29], rows=[])
    for at in range(HEADER_WORDS, len(words), ROW_WORDS):
        w = words[at:at + ROW_WORDS]
        row = dict(zip(("sequence", "flags", "visit", "mode", "phase", "rsp_first", "dp_before",
                        "sp_before", "mi_before", "refresh_before", "ai_before", "pi_si_before",
                        "end", "current", "status", "mi", "ack", "sp", "sp_pc", "refresh",
                        "beam", "command_hash", "guard", "release", "offered_end", "shift",
                        "order", "epoch", "beam_lo", "beam_before", "beam_after"), w[:31]))
        row.update(run=sample(w[31:34]), offer=sample(w[34:37]), echo=sample(w[37:40]), cuts=[])
        for slot in range(SLOTS):
            begin = 40 + slot * 15
            cut = {key: sample(w[begin + k * 3:begin + (k + 1) * 3])
                   for k, key in enumerate(("request", "before", "current", "mi", "after"))}
            cut["rsp"] = w[-SLOTS + slot]
            row["cuts"].append(cut)
        report["rows"].append(row)
    return report


def age(stamp, origin):
    return [signed(stamp["lo"] - origin["hi"]), signed(stamp["hi"] - origin["lo"])]


def span(stamp):
    return signed(stamp["hi"] - stamp["lo"])


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def bracket_edge(row, name, positive):
    last = None
    for cut in row["cuts"]:
        stamp = cut[name]
        if positive(stamp["value"]):
            offer = row["offer"]
            lo = 0 if last is None else max(0, age(last, offer)[0])
            return dict(count=[lo, age(stamp, offer)[1]], negative=last, positive=stamp)
        last = stamp
    return dict(count=[age(last, row["offer"])[0], None], negative=last, positive=None)


def has_reply(stamp, slot):
    return (stamp["value"] & REPLY and not stamp["value"] & 0x80
            and (stamp["value"] >> 9) & 15 == slot)


def observed_order(row, cut, slot):
    if row["mode"] != 2:
        return "control"
    if cut["rsp"] == UNWRITTEN:
        return "missing"
    if row["rsp_first"] and has_reply(cut["before"], slot):
        if signed(cut["current"]["lo"] - cut["before"]["hi"]) >= 0:
            return "rsp_first"
    elif not row["rsp_first"] and has_reply(cut["after"], slot):
        if signed(cut["request"]["lo"] - cut["current"]["hi"]) >= 0:
            return "cpu_first"
    return "unresolved"


def functional(report):
    errors = []
    if report["complete"] != ROWS or report["flags"]:
        errors.append(["guest", report["complete"], report["flags"]])
    start, end = report["start"], report["end"]
    if (end - start != report["bytes"] or start & 2047 or report["page"] != start + 2048
            or report["vi"][1] != report["scan"] or report["vi"][9] != 0x006C02EC):
        errors.append(["configuration"])
    sequences = set()
    for row in report["rows"]:
        seq, mode = row["sequence"], row["mode"]
        if not seq:
            continue
        sequences.add(seq)
        if (row["flags"] or row["beam_before"] & 0x3FE != 190 or row["beam_after"] & 0x3FE != 192
                or row["echo"]["value"] != end or row["end"] != end or row["current"] != end
                or not row["mi"] & MI_DP or row["ack"] & (MI_DP | 1) or row["guard"] != GUARD
                or row["command_hash"] != report["hash"]):
            errors.append([seq, "postconditions"])
        prior = start
        for i, cut in enumerate(row["cuts"]):
            stamps = (cut[k] for k in ("request", "before", "current", "mi", "after"))
            cur, rsp = cut["current"]["value"], cut["rsp"]
            if (any(span(s) < 0 for s in stamps)
                    or not prior <= cur <= end or cur & 7
                    or (cut["before"]["value"] | cut["after"]["value"]) & DMA
                    or mode == 0 and rsp != UNWRITTEN or mode == 1 and rsp != SHAM
                    or mode == 2 and (not start <= rsp <= end or rsp & 7)):
                errors.append([seq, i, "cut"])
            prior = cur
    if sequences != set(range(1, report["complete"] + 1)):
        errors.append(["sequences"])
    return errors


def trajectories(report):
    result = []
    for r in report["rows"]:
        if not r["sequence"]:
            continue
        end, start = report["end"], report["start"]
        cuts = [dict(slot=i, cpu_bytes=c["current"]["value"] - start,
                     rsp_bytes=c["rsp"] - start if r["mode"] == 2 and c["rsp"] != UNWRITTEN else None,
                     cpu=age(c["current"], r["offer"]), mi=age(c["mi"], r["offer"]),
                     request=age(c["request"], r["offer"]), before=age(c["before"], r["offer"]),
                     after=age(c["after"], r["offer"]), order=observed_order(r, c, i))
                for i, c in enumerate(r["cuts"])]
        result.append(dict(sequence=r["sequence"], visit=r["visit"], mode=MODES[r["mode"]],
                           phase=r["phase"], rsp_first=r["rsp_first"], beam=r["beam_after"],
                           beam_edge=[signed(r["beam_lo"] - r["epoch"]), 0],
                           release=[signed(r["run"][k] - r["epoch"]) for k in ("lo", "hi")],
                           offer=[signed(r["offer"][k] - r["epoch"]) for k in ("lo", "hi")],
                           terminal=bracket_edge(r, "current", lambda value: value == end),
                           irq=bracket_edge(r, "mi", lambda value: bool(value & MI_DP)), cuts=cuts))
    return result


def edge_delta(a, b):
    (alo, ahi), (blo, bhi) = a["count"], b["count"]
    if ahi is None or bhi is None:
        return None
    return [alo - bhi, ahi - blo]


def comparisons(rows):
    groups = defaultdict(dict)
    for r in rows:
        groups[r["visit"], r["phase"], r["rsp_first"]][r["mode"]] = r
    result = []
    for key, group in sorted(groups.items()):
        for a, b in (("arithmetic", "halted"), ("current", "arithmetic")):
            if a not in group or b not in group:
                continue
            ca, cb = group[a], group[b]
            common_offer = intersection(ca["offer"], cb["offer"])
            cuts = [dict(slot=x["slot"], common=intersection(x["cpu"], y["cpu"]),
                         bytes_delta=x["cpu_bytes"] - y["cpu_bytes"], order=x["order"])
                    for x, y in zip(ca["cuts"], cb["cuts"], strict=True)]
            result.append(dict(key=key, modes=[a, b], common_offer=common_offer, cuts=cuts,
                               terminal_delta=edge_delta(ca["terminal"], cb["terminal"]),
                               irq_delta=edge_delta(ca["irq"], cb["irq"])))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    errors = functional(report)
    if args.summary:
        rows = trajectories(report)
        report = dict(report, rows=rows, comparisons=comparisons(rows))
    print(json.dumps(dict(report, errors=errors), indent=2))
    return bool(args.check and errors)


if __name__ == "__main__":
    raise SystemExit(main())
