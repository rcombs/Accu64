"""Decode DSR1 fixed-PC store train and its instruction refill."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s52I")
ROW = Struct(">34I")
SPACE_ROW = Struct(">35I")
PEN_ROW = Struct(">36I")
TAILS = (0, 8, 256)
EARLY = 128
NEAR = (1344, 1376, 1408, 1440, 1472)
PERIOD = 1972
PLANS = tuple((EARLY, tail, phase) for tail, phase in product(TAILS, range(6))) + tuple(
    (lead, 8, 0) for lead in NEAR
)
LADDER_CUTS = ((1, 1), (1, 2), (1, 4), (2, 4), (3, 4), (4, 4), (15, 4), (16, 4))
LADDER_PLANS = tuple((EARLY, 0, p) for _, p in product(LADDER_CUTS, range(6)))
PAIR_PROFILES = (11, 12)
PAIR_GEOMETRIES = (0, 1, 3)
PAIR_LEADS = (EARLY, 1516, 1540, *range(1556, 1566), 1588)
LATE_PROFILES = (13, 14)
LATE_LEADS = (EARLY, 1556, 1558, *range(1560, 1577), 1580, 1584, 1588)
LATE_BANK_PLANS = 6 * len(LATE_LEADS)
SPACE_PROFILES = (15, 16)
SPACE_LEADS = (EARLY, 1516, 1548, 1556, 1560, 1564, 1568, 1572, 1576, 1580, 1584, 1588, 1604)
SPACE_GAPS = (0, 12, 24, 48)
SPACE_ADVANCE = 33
SPACE_ROW_SHIFT = 0x2000
PEN_PROFILES = (17, 18)
PEN_LEADS = (EARLY, 1516, 1548, 1556, 1560, 1564, 1568, 1572, 1576, 1580, 1584, 1604)
PEN_BANK_PLANS = 6 * len(PEN_LEADS)
PEN_PLACEMENTS = ("local refill", "other refill", "resident store")
PEN_ADVANCE = 39
PEN_ALIGNMENT = (0, 4, -19)
PEN_REMOTE = 0x802384E0
GRID_PROFILES = (21, 22)
MIX_PROFILES = (19, 20, *GRID_PROFILES)
MIX_LEADS = (EARLY, 1548, 1568, 1578, 1586, 1594, 1602, 1624)
MIX_BANK_PLANS = 6 * len(MIX_LEADS)
MIX_MASKS = (0, 1, 3)
MIX_CUTS = ("before", "penultimate", "final")
STREAM_PROFILES = (23, 24)
STREAM_QUIET = 192
STREAM_LEADS = (STREAM_QUIET, 1696, 1728, 1752, 1776, 1784, 1792, 1800, 1816, 1832)
STREAM_PHASES = (0, 2, 4)
STREAM_PREFIXES = (7, 8, 9, 10, 12, 16, 24)
STREAM_HISTORIES = {24: "all-clean", 8: "clean-then-dirty", 0: "all-dirty"}
STREAM_BANK_PLANS = len(STREAM_PHASES) * len(STREAM_LEADS)
ADMIT_GEOMETRIES = ((0, 4, False), (1, 1, False), (2, 4, False), (1, 1, True), (2, 4, True))
ADMIT_LEADS = (
    (EARLY, *range(1516, 1589, 6)),
    (EARLY, *range(1356, 1429, 6)),
)


def relative(a, b):
    return (a - b + (1 << 31)) % (1 << 32) - (1 << 31)


def half(stamps):
    return relative(stamps[1], stamps[0]) - 1


def cycles(start, finish):
    return 2 * relative(finish[0], start[2]) + half(finish) - half(start)


def schedule(profile):
    plans = LADDER_PLANS if profile in (7, 8) else PLANS
    if profile in STREAM_PROFILES:
        arms = tuple(dirty for dirty, _ in product(STREAM_HISTORIES, STREAM_PREFIXES))
        cells = tuple((int(profile == 24), p, dirty, i)
                      for p, (i, dirty) in product(range(2 * STREAM_BANK_PLANS), enumerate(arms)))
        yield from (reversed(cells) if profile == 24 else cells)
        return
    if profile in MIX_PROFILES:
        cells = tuple((p, dirty, h * len(MIX_CUTS) + cut)
                      for p, (h, dirty), cut in product(
                          range(2 * MIX_BANK_PLANS), enumerate(MIX_MASKS), range(len(MIX_CUTS))))
    elif profile in PEN_PROFILES:
        cells = tuple(product(range(2 * PEN_BANK_PLANS), (0,), range(2 * len(PEN_PLACEMENTS))))
    elif profile in SPACE_PROFILES:
        cells = tuple(product(range(6 * len(SPACE_LEADS)), (0,), range(2 * len(SPACE_GAPS))))
    elif profile in LATE_PROFILES:
        cells = tuple(product(range(2 * LATE_BANK_PLANS), (0,), PAIR_GEOMETRIES))
    elif profile in PAIR_PROFILES:
        cells = tuple((plan, dirty, geometry)
                      for plan, geometry, dirty in product(range(6 * len(PAIR_LEADS)), PAIR_GEOMETRIES, range(2)))
    elif profile in (9, 10):
        cells = tuple(product(range(6 * len(ADMIT_LEADS[0])), range(2), range(len(ADMIT_GEOMETRIES))))
    else:
        cells = tuple(product(range(len(plans)), range(2), range(2)))
    for visit in range(2):
        reverse = bool(visit) != (profile in (6, 8, 10, 12, 14, 16, 18, 20, 22))
        for plan, dirty, cold in reversed(cells) if reverse else cells:
            yield visit, plan, dirty, cold


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2467, 0, "DSR1"):
            raise ValueError("Expected the #2467 DSR1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DSR1 header")
    h = HEADER.unpack_from(data)
    magic, version, profile, flags, complete, expected, stride, elapsed = h[:8]
    ladder = profile in (7, 8)
    spacing = profile in SPACE_PROFILES
    penultimate = profile in PEN_PROFILES
    mixed = profile in MIX_PROFILES
    stream = profile in STREAM_PROFILES
    grid = profile in GRID_PROFILES
    late = profile in LATE_PROFILES
    paired = profile in PAIR_PROFILES
    admission = late or paired or profile in (9, 10)
    plans = LADDER_PLANS if ladder else PLANS
    plan = tuple(schedule(profile))
    versions = (11,) if stream else (10,) if grid else (9,) if mixed else (8,) if penultimate else (7,) if spacing else (6,) if late else (
        (5,) if paired else (4,) if admission else (3,) if ladder else (1, 2))
    layout = PEN_ROW if penultimate else SPACE_ROW if spacing or stream else ROW
    profiles = (5, 6, 7, 8, 9, 10, *PAIR_PROFILES, *LATE_PROFILES, *SPACE_PROFILES, *PEN_PROFILES, *MIX_PROFILES,
                *STREAM_PROFILES)
    if (magic != b"DSR1" or version not in versions or profile not in profiles or
            stride != layout.size or expected != len(plan) or complete > expected or
            len(data) != HEADER.size + complete * layout.size or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect DSR1 layout or selection")
    code, store, restart, target, victim, origin, boot, vertical, horizontal = h[8:17]
    rows = []
    for i, w in enumerate(layout.iter_unpack(data[HEADER.size:])):
        visit, plan_id, arm, phase, bad, lead, tail, dirty = w[:8]
        if (visit, plan_id, dirty, arm) != plan[i]:
            raise ValueError(f"Unexpected DSR1 row {i}")
        if stream:
            lines = STREAM_PREFIXES[arm % len(STREAM_PREFIXES)]
            lead_index = plan_id % STREAM_BANK_PLANS // len(STREAM_PHASES)
            expected_plan = STREAM_LEADS[lead_index], lines, STREAM_PHASES[plan_id % len(STREAM_PHASES)]
            words, cold, dwell = 4, 0, False
        elif mixed:
            cut_index = arm % len(MIX_CUTS)
            expected_plan = MIX_LEADS[plan_id % MIX_BANK_PLANS // 6], cut_index, plan_id % 6
            lines, words, cold, dwell = 14 + cut_index, 1 if cut_index else 4, 0, False
        elif penultimate:
            nominal_lead = PEN_LEADS[plan_id % PEN_BANK_PLANS // 6]
            gate = nominal_lead if nominal_lead == EARLY else nominal_lead - PEN_ADVANCE - PEN_ALIGNMENT[arm // 2]
            expected_plan = gate, 1, plan_id % 6
            lines, words, cold, dwell = 15, 1, 0, False
        elif spacing:
            nominal_lead = SPACE_LEADS[plan_id // 6]
            expected_plan = nominal_lead if nominal_lead == EARLY else nominal_lead - SPACE_ADVANCE, 1, plan_id % 6
            lines, words, cold, dwell = 15, 1, 0, False
        elif admission:
            expected_tail, words, dwell = ADMIT_GEOMETRIES[arm]
            leads = LATE_LEADS if late else PAIR_LEADS if paired else ADMIT_LEADS[dirty]
            lead_index = (plan_id % LATE_BANK_PLANS if late else plan_id) // 6
            expected_plan = leads[lead_index], expected_tail, plan_id % 6
            lines, cold = 15, 0
        else:
            expected_plan = plans[plan_id]
            lines, words = LADDER_CUTS[plan_id // 6] if ladder else (16, 4)
            cold, dwell = arm, False
        if (lead, tail, phase) != expected_plan:
            raise ValueError(f"Unexpected DSR1 plan at row {i}")
        pre, op, cut, close, post, next_edge = [w[j:j + 3] for j in range(8, 26, 3)]
        done = w[33]
        metrics = None
        if done:
            age = [2 * relative(op[2], edge) + half(op) for edge in reversed(pre[:2])]
            next_age = [relative(edge, pre[1]) for edge in next_edge[:2]]
            next_index = (next_age[1] + PERIOD // 2) // PERIOD
            nominal_lo = max(0, (relative(post[0], pre[1]) - 16) // PERIOD)
            nominal_hi = max(0, (relative(post[1], pre[0]) + 16) // PERIOD)
            metrics = dict(prefix=None if mixed or stream else cycles(op, cut), tail=None if mixed or stream else cycles(cut, close),
                           total=cycles(op, close),
                           age=age, next_index=next_index, nominal=[nominal_lo, nominal_hi])
        row = dict(visit=visit, plan=plan_id, cold=cold, phase=phase, flags=bad, lead=lead,
                   geometry=arm if admission or spacing or penultimate or mixed or stream else None, dwell=dwell,
                   lines=lines, last_words=words, tail=tail, dirty=dirty,
                   pre=pre, opening=op, cut=cut, close=close, post=post,
                   next_edge=next_edge, i_tags=w[26:28], d_errors=w[28:30], words=w[30:33],
                   done=done, metrics=metrics)
        if grid:
            row["grid_bank"] = cut[0]
        if spacing:
            shift = SPACE_ROW_SHIFT if arm >= len(SPACE_GAPS) else 0
            row.update(gap=SPACE_GAPS[arm % len(SPACE_GAPS)], shift=shift,
                       nominal_lead=nominal_lead, offer=w[34], terminal=target + 15 * 16 + shift)
        if penultimate:
            placement = PEN_PLACEMENTS[arm // 2]
            terminal = target + 15 * 16
            row.update(gap=24 * (arm & 1), shift=0, nominal_lead=nominal_lead,
                       offer=w[34], terminal=terminal, placement=placement,
                       preceding=PEN_REMOTE if arm // 2 == 1 else terminal - 16,
                       falling=plan_id >= PEN_BANK_PLANS, prime_tag=w[35])
        if mixed:
            row.update(endpoint=MIX_CUTS[cut_index], falling=plan_id >= MIX_BANK_PLANS)
        if stream:
            actual_phase = (2 * relative(op[2], origin) % 6 + half(op)) % 6 if done else None
            if done and not bad and actual_phase != phase:
                raise ValueError(f"Unexpected DSR1 opening phase at row {i}")
            row.update(history=STREAM_HISTORIES[dirty], actual_phase=actual_phase,
                       falling=plan_id >= STREAM_BANK_PLANS, grid_bank=w[34])
            if done:
                metrics.update(drain=cycles(op, cut), terminal_to_drain=cycles(op, cut) - metrics["total"],
                               grid_open=2 * relative(op[2], w[34]) + half(op))
        rows.append(row)
    return dict(version=version, profile=profile, flags=flags, complete=complete,
                expected=expected, elapsed=elapsed, code=code, store=store, restart=restart,
                target=target, victim=victim, origin=origin, boot=boot, vertical=vertical,
                horizontal=horizontal, ri=h[17:19], busy=h[19:21], saved=h[21:29], before=h[29:37],
                after=h[37:45], restored=h[45:53], mailbox=mailbox, rows=rows)


def pairs(packet):
    if packet["profile"] in (9, 10, *PAIR_PROFILES, *LATE_PROFILES, *SPACE_PROFILES, *PEN_PROFILES, *MIX_PROFILES,
                             *STREAM_PROFILES):
        return
    groups = defaultdict(dict)
    for r in packet["rows"]:
        if r["done"] and not r["flags"]:
            groups[r["visit"], r["plan"], r["dirty"]][r["cold"]] = r
    for (visit, plan, dirty), by_cache in sorted(groups.items()):
        if len(by_cache) != 2:
            continue
        a, b = by_cache[0]["metrics"], by_cache[1]["metrics"]
        yield dict(visit=visit, plan=plan, dirty=dirty, lines=by_cache[0]["lines"],
                   last_words=by_cache[0]["last_words"],
                   overlap=max(a["age"][0], b["age"][0]) <= min(a["age"][1], b["age"][1]),
                   prefix=[r["prefix"] for r in (a, b)], tail=[r["tail"] for r in (a, b)],
                   nominal=[r["nominal"] for r in (a, b)], delta=b["tail"] - a["tail"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        if p["profile"] in STREAM_PROFILES:
            raise ValueError("Use check_ri_dirty_transition.py for the DSR1 transition stream")
        if p["profile"] in MIX_PROFILES:
            raise ValueError("Use check_ri_mixed_eviction.py for #2467/19 and /20")
        if p["profile"] in PEN_PROFILES:
            raise ValueError("Use check_ri_penultimate_bank.py for #2467/17 and /18")
        if p["profile"] in SPACE_PROFILES:
            raise ValueError("Use check_ri_store_spacing.py for #2467/15 and /16")
        if p["profile"] in LATE_PROFILES:
            raise ValueError("Use check_ri_store_plateau.py for #2467/13 and /14")
        if p["profile"] in PAIR_PROFILES:
            raise ValueError("Use check_ri_store_pairs.py for #2467/11 and /12")
        if p["profile"] in (9, 10):
            raise ValueError("Use check_ri_store_admission.py for #2467/9 and /10")
        groups = list(pairs(p))
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"DSR1 /{p['profile']} {p['complete']}/{p['expected']} visits, "
              f"flags {p['flags']:#x}, guest {result}")
        plans = LADDER_PLANS if p["profile"] in (7, 8) else PLANS
        for group in groups:
            lead, tail, phase = plans[group["plan"]]
            print("visit", group["visit"], "dirty", group["dirty"], "lead", lead,
                  "cut", group["lines"], "last words", group["last_words"], "resumed", tail,
                  "phase", phase, "prefix", group["prefix"], "tail", group["tail"],
                  "delta", group["delta"], "nominal opportunities", group["nominal"],
                  "overlap", group["overlap"])
        if args.json:
            args.json.write_text(json.dumps(dict(packet=p, pairs=groups), indent=2) + "\n")
        if args.check and (p["version"] not in (2, 3) or p["flags"] or len(groups) * 2 != p["expected"] or
                           not result or result[0] not in (3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("DSR1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
