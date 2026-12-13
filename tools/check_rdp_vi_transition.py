#!/usr/bin/env python3
"""Decode VDT1 and VDT2 independent DPC, MI.DP and CPU observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_depth_footprint import difference, intersection, signed

HEADER = Struct(">20I")
ROW = Struct(">76I")
WORK_ROW = Struct(">79I")
VISITS = 2
ARMS = 28
WORK_ARMS = 32
WORK_DRAW_COUNTS = (12, 24)
LATE_DELAY = 12288
GROUP_WORDS = 274
VDT1, VDT2 = 0x56445431, 0x56445432
WORK = ("nop", "draw-0e", "idle")
OBS = ("current", "mi-dp", "load-ring")
TREATMENTS = ("h-rewrite", "h-zero", "type-rewrite", "type-zero")
HD = ("magic version stride total completed flags code plan list scan ring color depth texture "
      "line write_age offer_age ring_age step words").split()
IDENTITY = ("sequence visit workload treatment flags vi_control h_start v_start origin scale "
            "ri_before sp_before").split()
FINAL = ("ack sp_after ri_after ai_len ai_status pi_si commands texture color depth pixel "
         "background guards").split()
H_VISIBLE, CONTROL, V_VISIBLE, BG = 0x006C02EC, 0x13016, 0x002501FF, 0x2A53


def mapping(fields, data):
    return dict(zip(fields.split(), data, strict=True))


def triple(data):
    return mapping("lo value hi", data)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Truncated VI transition header")
    p = dict(zip(HD, HEADER.unpack_from(raw), strict=True))
    formats = {VDT1: (ROW, ARMS), VDT2: (WORK_ROW, WORK_ARMS)}
    if p["magic"] not in formats:
        raise ValueError("Unrecognized VI transition packet")
    row, arms = formats[p["magic"]]
    if ((p["version"], p["stride"], p["total"]) != (1, row.size, VISITS * arms)
            or len(raw) != HEADER.size + VISITS * arms * row.size):
        raise ValueError("Unexpected VI transition layout")
    p.update(sha256=sha256(raw).hexdigest(), rows=[])
    for index, w in enumerate(row.iter_unpack(raw[HEADER.size:])):
        if not w[0]:
            continue
        r = dict(zip(IDENTITY, w[:12], strict=True))
        r.update(mapping("start end observer register value ring", w[12:18]))
        r["edge"] = mapping("lo hi previous line", w[18:22])
        r["offer"] = list(w[22:24])
        r["pre"] = mapping("lo current end status raw_mi beam hi", w[24:31])
        r["write"] = list(w[31:33])
        r["ordered"] = w[33]
        r["first"], r["last"], r["event"] = (triple(w[i:i + 3]) for i in (34, 37, 40))
        r["loads"], r["pointers"] = list(w[43:47]), list(w[47:50])
        r["echo"] = mapping("lo hi control h_start beam", w[50:55])
        r["final"] = mapping("lo hi start end current status raw_mi beam", w[55:63])
        r.update(zip(FINAL, w[63:76], strict=True))
        if row is WORK_ROW:
            r.update(mapping("draws delay prefix", w[76:]))
            r["pre_cursor_bytes"] = r["pre"]["current"] - r["start"]
            r["unread_bytes"] = r["end"] - r["pre"]["current"]
        r["index"] = index
        r["write_age"] = relative(r["write"], r["edge"])
        r["offer_age"] = relative(r["offer"], r["edge"]) if r["end"] else None
        r["pre_age"] = relative([r["pre"]["lo"], r["pre"]["hi"]], r["edge"])
        r["first_age"] = relative(r["loads"][:2] if r["observer"] == 2 else
                                  [r["first"]["lo"], r["first"]["hi"]], r["edge"])
        if r["observer"] == 2:
            r["elapsed"] = [signed(stamp, r["loads"][0]) for stamp in r["loads"][1:]]
        else:
            lower = r["last"]["lo"] if r["last"]["hi"] else r["pre"]["lo"]
            r["elapsed"] = [signed(lower, r["write"][1]), signed(r["event"]["hi"], r["write"][0])]
            r["from_end"] = [signed(lower, r["offer"][1]), signed(r["event"]["hi"], r["offer"][0])]
        p["rows"].append(r)
    return p


def relative(window, edge):
    return [signed(window[0], edge["hi"]), signed(window[1], edge["lo"])]


def functional(p):
    issues = []
    work_sweep = p["magic"] == VDT2
    arms = WORK_ARMS if work_sweep else ARMS
    if (p["code"], p["plan"], p["ring"], p["line"], p["write_age"], p["offer_age"], p["ring_age"], p["step"], p["words"]) != (
            0x801A8000, 0x801A8800, 0 if work_sweep else 0x1A2000, 400, 2420, 2080,
            0 if work_sweep else 2644, 128, 2194):
        issues.append(("fixed geometry or schedule",))
    if tuple(p[key] for key in ("list", "scan", "color", "depth", "texture")) != (
            0x1B3800, 0x1D3800, 0x1B6820, 0x1C5020, 0x1B6000):
        issues.append(("fixed surface or command placement",))
    if p["completed"] != p["total"] or len(p["rows"]) != p["total"] or p["flags"]:
        issues.append(("guest", p["completed"], p["flags"]))
    witnesses = {}
    for r in p["rows"]:
        v, i = divmod(r["index"], arms)
        if work_sweep:
            cut, layout = divmod(i, len(WORK_DRAW_COUNTS) * 2 * len(TREATMENTS))
            length = layout // (2 * len(TREATMENTS))
            work, observer = 1, i // len(TREATMENTS) % 2
            draws, delay = WORK_DRAW_COUNTS[length], cut * LATE_DELAY
            if (r["draws"], r["delay"]) != (draws, delay):
                issues.append((r["sequence"], "length or late gate"))
            word_count = draws // 6 * GROUP_WORDS + 2
            beam = r["pre"]["beam"] & 0x3fe
            if not 400 <= beam <= (420 if delay else 400):
                issues.append((r["sequence"], "pre-write beam"))
        else:
            work, observer = (i // 12, i // 4 % 3) if i < 24 else (2, 2)
            word_count = p["words"]
            if r["pre"]["beam"] & 0x3fe != 400:
                issues.append((r["sequence"], "pre-write beam"))
        treatment = i % len(TREATMENTS)
        seq = v * arms + (arms - i if v else i + 1)
        if (r["sequence"], r["visit"], r["workload"], r["observer"], r["treatment"]) != (seq, v, work, observer, treatment):
            issues.append((seq, "visit metadata"))
        if r["flags"]:
            issues.append((seq, "guest row", r["flags"]))
        echo_control = CONTROL & ~3 if treatment == 3 else CONTROL
        echo_horizontal = 0 if treatment == 1 else H_VISIBLE
        wanted_register = 0xA4400024 if treatment < 2 else 0xA4400000
        if ((r["vi_control"], r["h_start"], r["v_start"], r["origin"], r["scale"])
                != (CONTROL, H_VISIBLE, V_VISIBLE, p["scan"], 0x1C0)
                or (r["echo"]["control"], r["echo"]["h_start"]) != (echo_control, echo_horizontal)
                or (r["register"], r["value"]) != (wanted_register, echo_horizontal if treatment < 2 else echo_control)):
            issues.append((seq, "VI state or written bits"))
        if ((r["edge"]["previous"] & 0x3FE, r["edge"]["line"] & 0x3FE)
                != (398, 400) or r["ack"] & 0x20 or r["ai_len"] or r["ai_status"] & 0xC0000000
                or r["pi_si"] or (r["sp_before"] & 0xD, r["sp_after"] & 0xD) != (1, 1)
                or not r["ri_before"] & r["ri_after"] & 0x20000):
            issues.append((seq, "beam or device state"))
        end = p["list"] + word_count * 4
        if work == 2:
            if r["start"] or r["end"] or r["final"]["raw_mi"] & 0x20:
                issues.append((seq, "idle DPC"))
        elif ((r["start"], r["end"], r["final"]["start"], r["final"]["end"], r["final"]["current"])
              != (p["list"], end, p["list"], end, end)
              or not r["final"]["raw_mi"] & 0x20 or r["pre"]["raw_mi"] & 0x20
              or not p["list"] <= r["pre"]["current"] < end or r["pre"]["end"] != end):
            issues.append((seq, "live DPC range"))
        if observer == 2:
            base = 0xA0000000 | p["ring"]
            if r["pointers"] != [base + 16, base + 128, base] or any(r["event"].values()):
                issues.append((seq, "load control"))
        elif any(r["loads"]) or (r["event"]["value"] != end if observer == 0 else not r["event"]["value"] & 0x20):
            issues.append((seq, "independent completion witness"))
        signature = tuple(r[k] for k in ("commands", "texture", "color", "depth", "pixel"))
        if r["guards"] or r["background"] != BG or (r["pixel"] != BG) != (work == 1):
            issues.append((seq, "surface witnesses"))
        if signature != witnesses.setdefault((work, word_count), signature):
            issues.append((seq, "changed witnesses"))
        if work_sweep:
            shared = r["prefix"], *signature[1:]
            if shared != witnesses.setdefault("work_sweep_shared", shared):
                issues.append((seq, "changed prefix, texture or surface"))
    return issues


def paired(p):
    rows = {(r["visit"], r["workload"], r["observer"], r.get("draws"), r.get("delay"), r["treatment"]): r
            for r in p["rows"]}
    for (v, work, obs, draws, delay, treatment), after in rows.items():
        # Use the rewrite of the same register for a treatment. Retain
        # the two same-value writes as an independent register control.
        ref = {1: 0, 2: 0, 3: 2}.get(treatment)
        if ref is None or (v, work, obs, draws, delay, ref) not in rows:
            continue
        before = rows[v, work, obs, draws, delay, ref]
        pair = dict(visit=v, workload=WORK[work], observer=OBS[obs], treatment=TREATMENTS[treatment],
                    reference=TREATMENTS[ref], sequences=[before["sequence"], after["sequence"]],
                    offer=intersection(before["offer_age"], after["offer_age"]) if work != 2 else None,
                    write=intersection(before["write_age"], after["write_age"]),
                    tap=intersection(before["first_age"], after["first_age"]),
                    pre=intersection(before["pre_age"], after["pre_age"]),
                    pre_cursor=[before["pre"]["current"], after["pre"]["current"]],
                    same_pre_cursor=before["pre"]["current"] == after["pre"]["current"])
        if draws is not None:
            pair.update(draws=draws, delay=delay, pre_beam=[before["pre"]["beam"], after["pre"]["beam"]],
                        unread_bytes=[before["unread_bytes"], after["unread_bytes"]])
        if obs == 2:
            pair["load_count"] = [b - a for a, b in zip(before["elapsed"], after["elapsed"], strict=True)]
        else:
            pair["event_count"] = difference(after["elapsed"], before["elapsed"])
            pair["from_end_count"] = difference(after["from_end"], before["from_end"])
            if obs == 0:
                pair["first_cursor_bytes"] = after["first"]["value"] - before["first"]["value"]
        yield pair


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    p = decode(args.packet.read_bytes())
    p["issues"] = functional(p)
    p["paired"] = list(paired(p))
    label = "VDT2" if p["magic"] == VDT2 else "VDT1"
    print(f'{label} {p["completed"]}/{p["total"]} visits, flags {p["flags"]:#x}, {len(p["issues"])} issues')
    for issue in p["issues"][:12]:
        print(issue)
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    return bool(args.check and p["issues"])


if __name__ == "__main__":
    raise SystemExit(main())
