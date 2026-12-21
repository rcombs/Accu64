#!/usr/bin/env python3
"""Check a fresh FullSync after an acknowledged prior list."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import subtract

HEADER = struct.Struct(">16I")
ROW = struct.Struct(">66I")
PROFILES = ("short", "mixed")
TAILS = ("fullsync", "tilesync")
VISITS = 4
QWORDS = (9, 414)
MI_DP, MI_SP, SP_STATE = 0x20, 1, 0xd
SNAPSHOTS = ("prior", "opening", "first_terminal", "first_dp", "settled", "recovery")


def snapshot(words):
    lo, hi, current, end, status, mi, sp, tmem = words
    return dict(count=[lo, hi], current=current, end=end, status=status,
                mi=mi, sp=sp, tmem=tmem)


def decode(raw):
    size = HEADER.size + ROW.size * VISITS * len(PROFILES) * len(TAILS)
    if len(raw) != size:
        raise ValueError(f"Expected {size} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if (h[0] != 0x4c445031 or h[1] not in (1, 2, 3) or h[2] != 1
            or h[10:14] != (3750000, VISITS, 2, 2)):
        raise ValueError("Invalid late FullSync header")
    rows = iter(ROW.iter_unpack(raw[HEADER.size:]))
    visits = []
    for _ in range(VISITS):
        profiles = {}
        for profile in PROFILES:
            arms = {}
            for tail in TAILS:
                r = next(rows)
                offer, fetched, irq = (list(r[i:i + 2]) for i in (12, 14, 16))
                arms[tail] = dict(
                    failed=r[0], ordinal=r[1], profile=r[2], tile=r[3], qwords=r[4],
                    prefix_hash=r[5], tail_opcode=r[6], prior_ack=r[7], measured_ack=r[8],
                    recovery_ack=r[9], pixel_errors=r[10], source_errors=r[11],
                    offer=offer, fetched=fetched, irq=irq,
                    end_to_current=subtract(fetched, offer) if fetched[1] else None,
                    end_to_irq=subtract(irq, offer) if irq[1] else None,
                    current_to_irq=subtract(irq, fetched) if irq[1] and fetched[1] else None,
                    **{name: snapshot(r[18 + 8 * i:26 + 8 * i])
                       for i, name in enumerate(SNAPSHOTS)})
            profiles[profile] = arms
        visits.append(profiles)
    return dict(version=h[1], failed=h[3], tv=h[4], complete=h[5], primer=h[6], start=h[7], texture=h[8],
                frame=h[9], hold=h[10], sp_initial=h[14], refresh_age=h[15], visits=visits)


def functional(data):
    errors = []
    if (data["failed"], data["complete"], data["tv"], data["sp_initial"] & SP_STATE) != (0, 16, 1, 1):
        errors.append(f"setup {data['failed']:#x}, {data['complete']}/16 completed")
    start, prime = data["start"], data["primer"]
    if (start & 63 or prime & 63 or data["frame"] & 63 or data["texture"] & 2047
            or start <= prime < start + 8 * (QWORDS[-1] + 1)):
        errors.append("command, texture or framebuffer placement")
    for v, profiles in enumerate(data["visits"]):
        for p, profile in enumerate(PROFILES):
            arms = profiles[profile]
            if arms["fullsync"]["prefix_hash"] != arms["tilesync"]["prefix_hash"]:
                errors.append(f"visit {v + 1} {profile}: list prefixes differ")
            for i, tail in enumerate(TAILS):
                r = arms[tail]
                label = f"visit {v + 1} {profile} {tail}"
                slot = 2 * p + i
                ordinal = 1 + 4 * v + (3 - slot if v & 1 else slot)
                if (r["ordinal"], r["profile"], r["tile"], r["qwords"], r["tail_opcode"]) != (
                        ordinal, p, i, QWORDS[p], 0xe8000000 if i else 0xe9000000):
                    errors.append(f"{label}: wrong command schedule or tail")
                if r["failed"] or r["pixel_errors"] or r["source_errors"]:
                    errors.append(f"{label}: guest {r['failed']:#x} or data")
                if any(r[a] & MI_DP for a in ("prior_ack", "measured_ack", "recovery_ack")):
                    errors.append(f"{label}: ACK did not clear DP")
                end = start + 8 * QWORDS[p]
                for name, target in (("prior", prime + 8), ("recovery", end + 8)):
                    s = r[name]
                    if (s["current"] != target or s["end"] != target or not s["mi"] & MI_DP
                            or s["status"] & 0x702):
                        errors.append(f"{label}: {name} IRQ or cursor")
                o = r["opening"]
                if (not 0 <= r["offer"][0] <= r["offer"][1] <= o["count"][0] <= o["count"][1]
                        or o["end"] != end or not start <= o["current"] <= end or o["current"] & 7
                        or o["status"] & 2):
                    errors.append(f"{label}: opening END/CURRENT or bracket")
                if data["version"] >= 3 and not data["refresh_age"] <= r["offer"][0] < data["refresh_age"] + 32:
                    errors.append(f"{label}: END missed the refresh opening")
                for name in SNAPSHOTS:
                    s = r[name]
                    if i and name == "first_dp":
                        continue
                    if s["sp"] & SP_STATE != 1 or s["mi"] & MI_SP:
                        errors.append(f"{label}: unexpected {name} SP work")
                done, settled = (r[n] for n in ("first_terminal", "settled"))
                if (not r["fetched"][1] or done["current"] != end or done["end"] != end
                        or settled["current"] != end or settled["end"] != end
                        or not r["offer"][0] <= r["fetched"][0] <= done["count"][0]
                        <= r["fetched"][1] == done["count"][1] <= settled["count"][1]):
                    errors.append(f"{label}: terminal CURRENT or bracket")
                if (i or data["version"] >= 2) and settled["count"][0] - r["offer"][1] < data["hold"]:
                    errors.append(f"{label}: missing 80 ms hold")
                irq = r["first_dp"]
                if i:
                    if r["irq"][1] or (o["mi"] | settled["mi"] | irq["mi"]) & MI_DP:
                        errors.append(f"{label}: unexpected fresh IRQ")
                elif (not (irq["mi"] & settled["mi"] & MI_DP) or not r["irq"][1]
                      or irq["end"] != end or irq["current"] != end
                      or not r["offer"][0] <= r["irq"][0] <= irq["count"][0]
                      <= r["irq"][1] == irq["count"][1] <= settled["count"][1]):
                    errors.append(f"{label}: fresh FullSync IRQ or bracket")
    return errors


def status_issues(data):
    errors = []
    for v, profiles in enumerate(data["visits"], 1):
        for profile, arms in profiles.items():
            for tail, r in arms.items():
                settled = r["settled"]
                expected = 0xa8 if tail == "tilesync" else 0x80
                if settled["count"][1] and settled["status"] != expected:
                    errors.append(f"visit {v} {profile} {tail} settled: "
                                  f"STATUS {settled['status']:03x} expected {expected:03x}")
    return errors


def extent(intervals):
    values = [value for ends in intervals for value in ends]
    return [min(values), max(values)]


def summary(*runs):
    result = {}
    for profile in PROFILES:
        visits = [v[profile] for d in runs for v in d["visits"]]
        result[profile] = {}
        for tail in TAILS:
            trials = [v[tail] for v in visits]
            stats = {k: extent(r[k] for r in trials if r[k] is not None)
                     for k in ("end_to_current", "end_to_irq", "current_to_irq")
                     if any(r[k] is not None for r in trials)}
            stats.update(opening_current=sorted({r["opening"]["current"] - runs[0]["start"]
                                                  for r in trials}),
                         opening_status=sorted({r["opening"]["status"] for r in trials}),
                         settled_status=sorted({r["settled"]["status"] for r in trials}))
            if tail == "fullsync":
                stats["first_irq_status"] = sorted({r["first_dp"]["status"] for r in trials if r["irq"][1]})
            result[profile][tail] = stats
    return result


def timing_issues(data, reference):
    errors = []
    for profile in PROFILES:
        brackets = [row[profile]["fullsync"]["end_to_irq"] for row in data["visits"]]
        if any(bracket is None for bracket in brackets):
            errors.append(f"{profile}: missing END to MI.DP bracket")
            continue
        a, b = reference[profile]
        for n, (lo, hi) in enumerate(brackets):
            if lo > b or hi < a:
                errors.append(f"{profile}: visit {n} END to MI.DP [{lo}, {hi}] outside [{a}, {b}]")
    return errors


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--summary", action="store_true")
    cli.add_argument("--timing-reference", type=Path)
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    data["functional_issues"] = functional(data)
    data["status_issues"] = status_issues(data)
    data["summary"] = summary(data)
    data["timing_issues"] = []
    if args.timing_reference:
        reference = json.loads(args.timing_reference.read_text())
        data["timing_issues"] = timing_issues(data, reference)
        data["signed_irq_deviation"] = {
            p: subtract(data["summary"][p]["fullsync"]["end_to_irq"], reference[p])
            for p in PROFILES if "end_to_irq" in data["summary"][p]["fullsync"]}
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    if args.summary:
        print(json.dumps(data["summary"], indent=2))
        if "signed_irq_deviation" in data:
            print("END to MI.DP minus console", data["signed_irq_deviation"])
    for issue in data["functional_issues"] + data["status_issues"] + data["timing_issues"]:
        print(issue)
    print(f"{data['complete']}/16 complete, {len(data['functional_issues'])} functional issues, "
          f"{len(data['status_issues'])} STATUS issues, {len(data['timing_issues'])} timing issues")
    return bool(data["functional_issues"] or data["status_issues"] or data["timing_issues"])


if __name__ == "__main__":
    raise SystemExit(main())
