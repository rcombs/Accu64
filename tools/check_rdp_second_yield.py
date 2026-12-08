#!/usr/bin/env python3
"""Check fixed audio slots and a conditional second RSP yield during visible RDP work."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

if __package__:
    from .check_vi_mailbox_deadline import difference
else:
    from check_vi_mailbox_deadline import difference

HEADER = struct.Struct(">18I")
ROW = struct.Struct(">826I")
CUTS = ("release1", "request1", "audio1", "release2", "request2", "audio2", "release3")
DEADLINES = (640, 2200, 8500, 14000, 29000, 58000, 65000)
IRQS = ("yield1", "audio_end1", "yield2", "audio_end2", "final_sp", "dp")
MILESTONES = ("old_tail", "successor", "terminal")
ARMS = ("live_wrap", "live_linear", "short_wrap")
BUSY, PENDING, PIPE, SP, DP = 0x740, 0x600, 0x20, 1, 0x20
SURFACE = (0x6a08d715, 0xf162b2b5, 0xf001, 0x067f, 0x2a00, 0x2a00)
LIST_HASHES = (0xa088ab05, 0x89a7fd8d)


def named(words, names):
    return dict(zip(names.split(), words, strict=True))


def state(words):
    return dict(count=list(words[:2]), **named(words[2:11],
                "start end current status sp mi_before mi_after beam old_z"),
                starts=list(words[11:13]), offered=list(words[13:17]))


def event(words):
    return dict(count=list(words[:2]), before=state(words[2:19]), seen=state(words[19:36]))


def irq(words):
    return dict(raw=list(words[:2]), ack=list(words[2:4]), seen=state(words[4:21]),
                pc=words[21], after_ack=words[22])


def timing(r):
    c, m, i = r["cut"], r["milestone"], r["irq"]
    def interval(a, b):
        return difference(a, b) if a[1] and b[1] else None
    return dict(
        yield1_minus_request1=interval(i["yield1"]["raw"], c["request1"]["count"]),
        yield2_minus_request2=interval(i["yield2"]["raw"], c["request2"]["count"]),
        final_sp_minus_request2=interval(i["final_sp"]["raw"], c["request2"]["count"]),
        audio1_minus_request1=interval(c["audio1"]["count"], c["request1"]["count"]),
        audio2_minus_request2=interval(c["audio2"]["count"], c["request2"]["count"]),
        third_release_to_final_sp=interval(i["final_sp"]["raw"], c["release3"]["count"]),
        lower_offer_minus_request2=interval(r["offer"][2]["count"], c["request2"]["count"]),
        lower_offer_to_successor=interval(m["successor"]["count"], r["offer"][2]["count"]),
        final_sp_to_successor=interval(m["successor"]["count"], i["final_sp"]["raw"]),
        final_sp_to_terminal=interval(m["terminal"]["count"], i["final_sp"]["raw"]),
        final_sp_to_dp=interval(i["dp"]["raw"], i["final_sp"]["raw"]),
        terminal_to_dp=interval(i["dp"]["raw"], m["terminal"]["count"]),
        dp_to_ack=interval(i["dp"]["ack"], i["dp"]["raw"]))


def decode(raw):
    if len(raw) != HEADER.size + 6 * ROW.size:
        raise ValueError(f"Incorrect report size {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x47593231, 1, 1):
        raise ValueError("Missing completed conditional-yield report")
    out = named(h[3:], "setup tv completed stride upper lower old_bytes next_bytes color depth scan "
                      "yield_pc1 yield_pc2 final_pc audio_pc")
    out["packet_sha256"] = sha256(raw).hexdigest()
    out["rows"] = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        r = named(w[:8], "visit arm sequence errors epoch previous_line new_line successor")
        r.update(want=list(w[8:12]), **named(w[12:21],
                 "color_hash depth_hash guard_errors old_pixel next_pixel old_z next_z upper_hash lower_hash"),
                 beam=list(w[21:23]))
        events = [event(w[offset:offset+36]) for offset in range(23, 671, 36)]
        r["cut"] = dict(zip(CUTS, events[:7], strict=True))
        r["offer"], r["accepted"] = events[7:11], events[11:15]
        r["milestone"] = dict(zip(MILESTONES, events[15:], strict=True))
        r["irq"] = {name: irq(w[671+23*i:694+23*i]) for i, name in enumerate(IRQS)}
        r["final"] = state(w[809:])
        r["timing"] = timing(r)
        r["offer_to_accept"] = [
            difference(accepted["count"], offered["count"]) if accepted["count"][1] else None
            for offered, accepted in zip(r["offer"], r["accepted"], strict=True)]
        out["rows"].append(r)
    return out


def well_bracketed(pair):
    return 0 < pair[0] <= pair[1]


def verify(data):
    issues = {"setup": [], "sp": [], "offers": [], "dp": [], "render": []}
    if (data["setup"], data["tv"], data["completed"], data["stride"]) != (0, 1, 6, ROW.size):
        issues["setup"].append(f"Setup {data['setup']:#x}, {data['completed']}/6 complete")
        return issues
    upper, lower, width, next_bytes = (data[k] for k in ("upper", "lower", "old_bytes", "next_bytes"))
    if (width, next_bytes) != (3456, 3464) or lower >= upper or (lower | upper | data["scan"]) & 2047:
        issues["setup"].append("Unexpected linear/wrapped layout")
    for index, r in enumerate(data["rows"]):
        visit, seq = divmod(index, len(ARMS))
        arm = len(ARMS) - 1 - seq if visit else seq
        label = f"visit {visit + 1}, {ARMS[arm]}"
        linear = arm == 1
        successor = upper + width if linear else lower
        want = [upper + width // 2, upper + width, successor + width // 2, successor + next_bytes]
        c, i, final = r["cut"], r["irq"], r["final"]
        two_yields = bool(i["yield2"]["raw"][1])
        if ((r["visit"], r["sequence"], r["arm"]) != (visit, seq, arm) or
                (r["previous_line"] & 0x3fe, r["new_line"] & 0x3fe) != (190, 192) or r["errors"]):
            issues["setup"].append(f"{label}: beam, errors or reciprocal order")
        for cut, due in zip(c.values(), DEADLINES, strict=True):
            if cut is c["release3"] and not two_yields:
                if cut["count"] != [0, 0] or cut["seen"]["count"][0] < due:
                    issues["sp"].append(f"{label}: skipped third release or its sample")
            elif not due <= cut["count"][0] <= cut["count"][1] <= due + 5000:
                issues["sp"].append(f"{label}: invalid scheduled store bracket at {due}")
        if two_yields and i["yield2"]["raw"][1] < c["request2"]["count"][0]:
            issues["sp"].append(f"{label}: second yield before request")
        for name, pc, signals, triggered_by in (
            ("yield1", data["yield_pc1"], 0x100, "request1"),
            ("audio_end1", data["audio_pc"], 0, "audio1"),
            ("yield2", data["yield_pc2"], 0x100, "request2"),
            ("audio_end2", data["audio_pc"], 0, "audio2"),
            ("final_sp", data["final_pc"], 0x200, "release3" if two_yields else "release2"),
        ):
            if name == "yield2" and not two_yields:
                continue
            edge = i[name]
            if (not well_bracketed(edge["raw"]) or edge["raw"][1] < c[triggered_by]["count"][0]
                    or edge["pc"] != pc or edge["seen"]["sp"] & 0x34f != (signals | 0x43)
                    or not edge["seen"]["mi_after"] & SP or edge["after_ack"] & SP
                    or not well_bracketed(edge["ack"])
                    or edge["ack"][0] < edge["seen"]["count"][1]):
                issues["sp"].append(f"{label}: {name} raw edge, PC, signals or ACK")
        for name, until in (("yield1", "audio1"), ("audio_end1", "release2"),
                            ("yield2" if two_yields else "final_sp", "audio2"),
                            ("audio_end2", "release3")):
            edge = c[until]["count"] if c[until]["count"][1] else c[until]["seen"]["count"]
            if i[name]["ack"][1] > edge[0]:
                issues["sp"].append(f"{label}: {name} ACK overlaps {until}")

        if (r["successor"], r["want"], final["offered"], final["starts"]) != (
                successor, want, want, [upper, 0 if linear else lower]):
            issues["offers"].append(f"{label}: RSP START/END log")
        for n, (offered, accepted) in enumerate(zip(r["offer"], r["accepted"], strict=True)):
            if not well_bracketed(offered["count"]) or offered["seen"]["offered"][n] != want[n]:
                issues["offers"].append(f"{label}: END {n + 1} issue not bracketed")
            if accepted["count"][1] and (
                    accepted["seen"]["end"] != want[n] or accepted["seen"]["status"] & PENDING):
                issues["offers"].append(f"{label}: END {n + 1} acceptance state")
        dp = i["dp"]
        if (not well_bracketed(dp["raw"]) or not dp["seen"]["mi_after"] & DP or dp["after_ack"] & DP
                or not well_bracketed(dp["ack"])):
            issues["dp"].append(f"{label}: FullSync edge or independent ACK")
        if ((final["start"], final["end"], final["current"]) != (upper if linear else lower, want[-1], want[-1])
                or final["status"] & (BUSY | 3) or final["mi_after"] & (DP | SP)
                or not r["milestone"]["successor"]["count"][1] or not r["milestone"]["terminal"]["count"][1]):
            issues["dp"].append(f"{label}: successor, terminal fetch or idle endpoint")
        if (tuple(r[k] for k in ("color_hash", "depth_hash", "old_pixel", "next_pixel", "old_z", "next_z"))
                != SURFACE or r["guard_errors"] or (r["upper_hash"], r["lower_hash"]) != LIST_HASHES):
            issues["render"].append(f"{label}: complete color/depth, guard or list witness")
    return issues


def checkpoints(r):
    """Retain cursor region, pending latches and an independent old-depth observation."""
    states = {"request2": r["cut"]["request2"]["before"], "yield2": r["irq"]["yield2"]["seen"],
              "third_slot": r["cut"]["release3"]["before"],
              "successor": r["milestone"]["successor"]["seen"], "old_tail": r["milestone"]["old_tail"]["seen"]}
    result = {}
    midpoint, end = r["want"][:2]
    start = 2 * midpoint - end
    for name, s in states.items():
        if not s["count"][1]:
            result[name] = None
            continue
        in_old = start <= s["current"] <= end
        result[name] = dict(current=s["current"], end=s["end"], old_unread=end - s["current"] if in_old else None,
                            old_at_end=s["current"] == end, pending=s["status"] & PENDING,
                            pipe_busy=bool(s["status"] & PIPE), old_z=s["old_z"],
                            old_z_matches_final=s["old_z"] == r["old_z"],
                            mi_dp=[bool(s[k] & DP) for k in ("mi_before", "mi_after")])
    return result


def contrasts(data):
    pairs = {(row["visit"], row["arm"]): row for row in data["rows"]}
    return {str(visit): {
        f"{ARMS[arm]}_minus_{ARMS[control]}": {
            k: difference(span, pairs[visit, control]["timing"][k])
            for k, span in pairs[visit, arm]["timing"].items() if span and pairs[visit, control]["timing"][k]}
        for arm, control in ((0, 1), (2, 0))}
        for visit in range(2)}


def comparisons(data, refs):
    """Keep exact paired signed observations, with separate aperture and event grades."""
    if not refs:
        return {}, []
    result = {}
    issues = []
    for other in refs:
        if any(verify(other).values()):
            raise ValueError("Reference failed the functional checker")
        pairs = []
        for r, ref in zip(data["rows"], other["rows"], strict=True):
            if r["want"] != ref["want"]:
                raise ValueError("Reference and candidate use different command addresses")
            pairs.append(dict(visit=r["visit"], arm=r["arm"], candidate=checkpoints(r), physical=checkpoints(ref),
                              signed={k: difference(span, ref["timing"][k])
                                      for k, span in r["timing"].items() if span and ref["timing"][k]}))
        result[other["packet_sha256"]] = pairs

    for r in data["rows"]:
        label = f"{r['visit'] + 1}/{ARMS[r['arm']]}"
        peers = [p for other in refs for p in other["rows"] if p["arm"] == r["arm"]]
        expected_yields = r["arm"] != 2
        if bool(r["irq"]["yield2"]["raw"][1]) != expected_yields:
            issues.append(f"{label}: second SIG0 deadline disposition")
        if r["arm"] != 1:
            cut = checkpoints(r)["third_slot"]
            if any(checkpoints(p)["third_slot"]["pending"] == PENDING for p in peers) and (
                    cut is None or not cut["old_unread"] or cut["pending"] != PENDING):
                issues.append(f"{label}: pending lower range at the third slot")
        for key in ("final_sp_minus_request2", "lower_offer_to_successor", "final_sp_to_terminal",
                    "final_sp_to_dp", "terminal_to_dp"):
            physical = [p["timing"][key] for p in peers if p["timing"][key]]
            span = r["timing"][key]
            if (not span or not physical or span[0] > max(p[1] for p in physical)
                    or span[1] < min(p[0] for p in physical)):
                issues.append(f"{label}: {key} outside reciprocal console envelope")
    return result, issues


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-reference", action="store_true")
    args = cli.parse_args()
    if args.check_reference and not args.reference:
        cli.error("--check-reference requires a cold --reference")
    report = decode(args.packet.read_bytes())
    report["issues"] = verify(report)
    if report["completed"] == 6:
        report["contrasts"] = contrasts(report)
        report["checkpoints"] = [checkpoints(r) for r in report["rows"]]
        refs = [decode(path.read_bytes()) for path in args.reference]
        report["reference"], report["reference_issues"] = comparisons(report, refs)
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    for key, issues in report["issues"].items():
        for issue in issues:
            print(f"{key}: {issue}")
    for issue in report.get("reference_issues", []):
        print(f"reference: {issue}")
    count = sum(map(len, report["issues"].values()))
    print(f"{report['completed']}/6 arms, {count} functional differences")
    return bool(count or (args.check_reference and report.get("reference_issues")))


if __name__ == "__main__":
    raise SystemExit(main())
