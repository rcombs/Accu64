#!/usr/bin/env python3
"""Decode #1211 RWR1 and grade independent BANK clocks and quiet costs."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_ri_collision import BANK, difference
from check_ros1_ram_admission import Clock, ISSUE, PERIOD_LABEL, PHASE_CORRECTION
from check_ros1_ram_admission import clock_bound, marker_interval, timeline, validation
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s43I")
ROW = Struct(">63I")
ARMS = ("marker", "first", "pair", "triple", "eight", "gap1", "gap3", "gap6",
        "pair-ri", "pair-sham", "eight-ri", "eight-sham", "low", "rra-near", "rra-far")
FINE = (1, 2, 5, 6, 7)
DEEP = (4, 10, 11)
CONTROLS = (1, 12, 13, 14)
PURE_GAPS = dict(first=0, pair=0, triple=0, eight=0, gap1=0, gap3=2, gap6=4)
EARLY, LATE = -420, 144
MARKS = 60
RI_REFRESH = 0xa4700010
RING, PRIME, SHAM = 0xa0276000, 0xa0276400, 0x80276410
OBSERVERS = {8: RI_REFRESH, 9: SHAM, 10: RI_REFRESH, 11: SHAM}
WORDS = (0, 1, 2, 3, 8, 2, 2, 2, 2, 2, 8, 8, 1, 1, 1)
TARGETS = {12: (0xa01b2800, 0xa01b2c00), 13: (0xa01b2a00, 0xa01b2b00), 14: (0xa01b2a00, 0xa01b2e00)}


def schedule(profile, version):
    arms = CONTROLS if profile >= 3 else range(1, 12)
    quiet_arms = (*arms, 2, 4) if profile >= 3 and version >= 2 else arms
    shots = [(a, offset, p, None) for offset, p, a in product((EARLY, LATE), range(6), quiet_arms)]
    if profile >= 3:
        shots += [(a, offset, p, None) for offset, p, a in product(range(-28, 19, 2), (1, 4), arms)]
        if version >= 2:
            shots += [(2, offset, p, None) for offset, p in product(range(-52, -25, 2), (1, 4))]
            shots += [(4, offset, p, None) for offset, p in product(range(-254, -215, 2), (1, 4))]
    else:
        shots += [(a, offset, 1, None) for offset, a in product(range(-90, 13, 6), arms)]
        shots += [(a, offset, 4, None) for offset, a in product(range(-22, 9, 2), FINE)]
        shots += [(a, offset, 1, None) for offset, a in product(range(-270, -101, 12), DEEP)]
    total = MARKS + len(shots)
    for bank in (0, 1):
        for i in range(total):
            mark = i * MARKS // total
            if (i + 1) * MARKS // total == mark:
                yield bank, *shots[i - mark]
            else:
                step, residue = divmod(mark, 3)
                offset = -480 if step == 0 else 220 if step == 1 else 7 * (step - 2) % 31 - 22
                yield bank, 0, offset, residue + 3 * (step & 1), mark


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (1211, 0, "RWR1"):
            raise ValueError("Expected the #1211 RWR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RWR1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, expected, count, flags, elapsed, origin, code, first, ri, final_ri = h[:12]
    ring, primer, sham, marker_pc = h[40:]
    plan = list(schedule(profile, version))
    if (magic != b"RWR1" or version not in (1, 2) or profile not in (1, 2, 3, 4)
            or expected != len(plan) or count > expected
            or len(data) != HEADER.size + count * ROW.size or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Inconsistent RWR1 layout or selection")
    if (ring, primer, sham) != (RING, PRIME, SHAM):
        raise ValueError("Inconsistent RWR1 ring")
    if profile % 2 == 0:
        plan.reverse()
    rows = []
    for i, w in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        bank, arm, offset, phase, marker = plan[i]
        observer = int(marker % 5 == 4) if not arm else OBSERVERS.get(arm, 0)
        target, prime = TARGETS.get(arm, (ring, primer) if arm else (RI_REFRESH, 0xa01b2b00))
        if (w[41], w[42], w[43], w[44], difference(w[45], 0), w[47], w[52], w[53], w[59]) != (
                origin, phase, target, bank * BANK, offset, prime, PERIOD_LABEL, arm, observer):
            raise ValueError(f"Inconsistent RWR1 row coordinates at {i}")
        opening, closing, sync = w[27:30], w[30:33], w[54:57]
        half = difference(opening[1], opening[0]) - 1
        close_half = difference(closing[1], closing[0]) - 1
        sync_half = difference(sync[1], sync[0]) - 1
        phase_ok = (half in (0, 1) and close_half in (0, 1) and sync_half in (0, 1)
                    and difference(opening[2], opening[0]) == 4
                    and difference(closing[2], closing[0]) == difference(sync[2], sync[0]) == 3
                    and (2 * ((opening[0] - origin) & 0xffffffff) + half + ISSUE) % 6 == phase
                    and 2 * difference(closing[0], opening[2]) + close_half - half == w[50])
        pre = [w[j:j + 3] for j in range(0, 12, 3)]
        post = [w[j:j + 3] for j in range(12, 21, 3)]
        confirm = [w[j:j + 3] for j in range(21, 27, 3)]
        old, observed, next_bank = (int(bool(value & BANK)) for value in (pre[-1][1], confirm[0][1], confirm[1][1]))
        toggles = ("alternated" if old != observed and old == next_bank else
                   "retained" if old == observed and old != next_bank else "unresolved")
        rows.append(dict(index=i, bank=bank, old_bank=old, confirmed_bank=observed, next_bank=next_bank,
                         transition=toggles, arm=ARMS[arm], words=WORDS[arm], marker=marker,
                         heldout=not arm and bool(observer), offset=offset, phase=phase, half=half,
                         phase_ok=phase_ok, opening=opening, closing=closing, synced=sync,
                         clocks=w[50], stage=w[40], flags=w[51], forecast=w[39],
                         drain=2 * difference(sync[0], closing[2]) + sync_half - close_half,
                         pre=pre, post=post, confirm=confirm, prime=w[33:36], value=w[36], port=target,
                         observer=observer if arm else 0, returned=w[60], tags=w[61:63]))
    return dict(version=version, profile=profile, expected=expected, count=count, flags=flags, elapsed=elapsed,
                origin=origin, code=code, first=first, marker_pc=marker_pc, ring=ring, primer=primer,
                sham=sham, ri=(ri, final_ri), boot=h[12:16], saved=h[16:24], video=h[24:32],
                restored=h[32:40], mailbox=mailbox, rows=rows)


def reference(rows):
    _, anchors = timeline(rows)
    raw = Clock([(x["line"], x["lo"], x["hi"]) for x in anchors if not x["withheld"] and x["row"] % 12 == 0])
    held_edges = [x for x in anchors if x["withheld"]]
    incompatible = [x["row"] for x in held_edges
                    if validation(raw.at(x["line"]), (x["lo"], x["hi"])) == "contradiction"]
    train, held = [], []
    for r in rows:
        if r["marker"] is None or r["skipped_toggle"]:
            continue
        span = marker_interval(r)
        if span is None:
            raise ValueError(f"Inconsistent register marker at row {r['index']}")
        (held if r["heldout"] else train).append((r, span))
    training = Clock([clock_bound(r, span) for r, span in train])
    checks = Counter()
    for r, span in held:
        age = training.age(r["corrected_issue"], r["line"])
        r["withheld_verdict"] = validation(age, span)
        checks[r["withheld_verdict"]] += 1
    full = Clock([clock_bound(r, span) for r, span in train + held])
    compatible = max(raw.rates[0], full.rates[0]) <= min(raw.rates[1], full.rates[1])
    verified = ({r["bank"] for r, _ in held} == {0, 1} and compatible
                and not checks["contradiction"] and not incompatible)
    return full, dict(verified=verified, training=len(train), heldout=len(held), classifications=dict(checks),
                      marker_clock=full.report(), raw_clock=raw.report(), raw_holdout=len(held_edges),
                      incompatible_edges=incompatible)


def isolated_cost(slot, hold, phase):
    """The RRA1 single KSEG1 LW law, with two extra clocks for the cut branch."""
    skipped = hold - slot if 0 <= slot < hold else 0
    return (75 + 3 * skipped - PHASE_CORRECTION[phase % 3] + 1) // 2


def chain_extra(words, gap, edge):
    """Return the terminal excess and the victim word for one RCP slot."""
    due, release = 0, edge
    for i in range(words):
        if edge <= due:
            delay = max(0, 54 + max(edge, release) - due)
            adjacent = i + 1 < words and (i != 0 or gap == 0)
            clocks = 3 * ((delay + 1) // 2) if adjacent else (3 * delay + 1) // 2
            return clocks, i + 1 if delay else 0
        release = due + 12
        due += 22 + (gap if i == 0 else 0)
    return 0, 0


def analyze(rows, clock, profile, version):
    quiet = defaultdict(set)
    for r in rows:
        if r["marker"] is None and r["offset"] in (EARLY, LATE):
            quiet[r["phase"], r["arm"]].add(r["clocks"])
    expected_arms = len(CONTROLS) + 2 * (version >= 2) if profile >= 3 else 11
    quiet_ok = len(quiet) == 6 * expected_arms and all(len(cost) == 1 for cost in quiet.values())
    rows_by_slot = defaultdict(lambda: defaultdict(list))
    for r in rows:
        age = clock.age(r["corrected_issue"], r["line"])
        r["age_half"] = list(map(float, age))
        if r["marker"] is not None:
            continue
        first = int(age[0] // 3)
        last = int(-(-age[1] // 3) - 1)
        r["slots"] = [first, last]
        cost = quiet[r["phase"], r["arm"]]
        if len(cost) == 1:
            r["excess"] = r["clocks"] - next(iter(cost))
        if r["words"] == 1 and r["transition"] == "alternated":
            for label, hold in (("equal", 54), ("rra", 54 + 2 * r["confirmed_bank"])):
                possible = {isolated_cost(s, hold, r["phase"]) for s in range(first, last + 1)}
                r[f"isolated_{label}"] = sorted(possible)
                r[f"{label}_model"] = ("contradiction" if r["clocks"] not in possible else
                                       "contained" if len(possible) == 1 else "ambiguous")
        if (r["arm"] in PURE_GAPS and r["phase"] % 3 == 1 and r["transition"] == "alternated"
                and "excess" in r):
            possible = {chain_extra(r["words"], PURE_GAPS[r["arm"]], -slot) for slot in range(first, last + 1)}
            clocks = sorted({excess for excess, _ in possible})
            state = "contradiction" if r["excess"] not in clocks else "unique" if len(clocks) == 1 else "compatible"
            r["chain"] = dict(clocks=clocks, victim_words=sorted({word for _, word in possible}), verdict=state)
        if first == last and "excess" in r:
            rows_by_slot[r["phase"], r["old_bank"], first][r["arm"]].append((r, age))

    comparisons = []
    for (phase, bank, slot), arms in sorted(rows_by_slot.items()):
        for a, b in (("first", "pair"), ("first", "gap1"), ("first", "gap3"), ("first", "gap6"),
                     ("pair", "triple"), ("pair", "eight"), ("triple", "eight"),
                     ("pair-sham", "pair-ri"), ("eight-sham", "eight-ri"),
                     ("first", "low"), ("first", "rra-near"), ("low", "rra-far"), ("rra-near", "rra-far")):
            for (left, lo), (right, hi) in product(arms[a], arms[b]):
                comparisons.append(dict(phase=phase, old_bank=bank, slot=slot,
                                        left=left["index"], right=right["index"], arms=[a, b],
                                        transitions=[left["transition"], right["transition"]],
                                        age_overlap=max(lo[0], hi[0]) < min(lo[1], hi[1]),
                                        excess_delta=right["excess"] - left["excess"]))
    return dict(quiet_ok=quiet_ok, quiet=[dict(phase=p, arm=a, clocks=sorted(x))
                                          for (p, a), x in sorted(quiet.items())],
                single_models=[dict(arm=a, model=m, state=s, visits=n)
                               for (a, m, s), n in sorted(Counter((r["arm"], m, r[f"{m}_model"])
                                                                 for r in rows for m in ("equal", "rra")
                                                                 if f"{m}_model" in r).items())],
                chain_models=[dict(arm=a, state=s, visits=n) for (a, s), n in sorted(Counter(
                    (r["arm"], r["chain"]["verdict"]) for r in rows if "chain" in r).items())],
                chain_contradictions=[r["index"] for r in rows if r.get("chain", {}).get("verdict") == "contradiction"],
                location_contradictions=[r["index"] for r in rows
                                         if r["port"] in (0xa01b2800, 0xa01b2a00)
                                         and r.get("rra_model") == "contradiction"],
                transitions=[dict(arm=a, old_bank=b, state=s, visits=n)
                             for (a, b, s), n in sorted(Counter((r["arm"], r["old_bank"], r["transition"])
                                                               for r in rows).items())],
                comparisons=comparisons)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path, help="save raw timing witnesses and slot comparisons")
    parser.add_argument("--check", action="store_true", help="check the ROM verdict, quiet controls and BANK reference")
    args = parser.parse_args()
    try:
        p = decode(args.capture.read_bytes())
        valid = [r for r in p["rows"] if r["stage"] and r["phase_ok"] and not r["flags"]]
        if len(valid) == p["expected"]:
            try:
                clock, p["reference"] = reference(valid)
                p["analysis"] = analyze(valid, clock, p["profile"], p["version"])
            except ValueError as error:
                p["reference"] = dict(error=str(error))
        print(f'RWR1 /{p["profile"]:02x} {p["count"]}/{p["expected"]}, flags {p["flags"]:#x}')
        print(json.dumps({k: v for k, v in p.get("reference", {}).items() if not k.endswith("_clock")}))
        if "analysis" in p:
            print(f'Isolated word models {p["analysis"]["single_models"]}')
            print(f'Dependent chain models {p["analysis"]["chain_models"]}')
        if args.json:
            args.json.write_text(json.dumps(p, indent=2) + "\n")
        if args.check and (p["flags"] or len(valid) != p["expected"] or
                           not p.get("reference", {}).get("verified") or not p["analysis"]["quiet_ok"] or
                           p["mailbox"] and not passing_result(p["mailbox"]["result"])):
            raise ValueError("RWR1 ROM, quiet controls or independent BANK reference failed")
        if args.check and p["analysis"]["chain_contradictions"]:
            i = p["analysis"]["chain_contradictions"][0]
            r = p["rows"][i]
            raise ValueError(f'RWR1 row {i} excess {r["excess"]} contradicts {r["chain"]["clocks"]}')
        if args.check and p["analysis"]["location_contradictions"]:
            i = p["analysis"]["location_contradictions"][0]
            r = p["rows"][i]
            raise ValueError(f'RWR1 row {i} isolated duration {r["clocks"]} contradicts {r["isolated_rra"]}')
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
