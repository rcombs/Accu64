#!/usr/bin/env python3
"""Check SMT1 and align the four read/write arms on the fitted edge."""

import argparse
from collections import defaultdict
from fractions import Fraction
from functools import lru_cache
from itertools import product
import json
from math import ceil
from pathlib import Path

from check_ifetch_sp_pause_aperture import (
    BAD_APERTURE, GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, PHASES, VISIT,
    constraint, decode_row, delta, markers, train, triplets,
)
from check_ifetch_sp_pause_mixed import STORE_VALUE, locate, verify_pause
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, witness
from check_pi_read_admission import passing_result
from ros_slot_fit import add_bound
from scope_mailbox import decode as decode_mailbox

FIRST, LAST = 0xBC, 0xC5
LATE_FIRST, LATE_LAST, LATE_FIRST_AGE = 0xCC, 0xD1, 492
TIGHT_FIRST, TIGHT_LAST, TIGHT_FIRST_AGE = 0xEE, 0xF9, 392
LEAD_FIRST, LEAD_LAST, LEAD_FIRST_AGE = 0xFA, 0xFF, 350
LEAD_SCOUT_FIRST_AGE = 362
REDIRECT_FIRST, REDIRECT_DMEM, STRAIGHT_DMEM, REDIRECT_LAST = 0x100, 0x102, 0x104, 0x105
XOR_FIRST, XOR_LAST, XOR_FIRST_AGE, XOR_STEP, XOR_AGES = 0x106, 0x111, 386, 40, 42
XOR_ARMS = (0, 1, 2, 2, 3, 3)
XOR_TREATMENTS = ("alu", "stores", "reads-independent", "reads-dependent",
                  "stores-reads-independent", "stores-reads-dependent")
FOCUS_FIRST, FOCUS_LAST, FOCUS_SWEEP = 0x112, 0x113, 7
OPERAND_FIRST, OPERAND_LAST = 0x114, 0x115
ROUTE_FIRST, ROUTE_LAST = 0x116, 0x117
EXACT_SLOT, CENTER_SELECTED = 0x100, 0x200
OPERAND_SLOT_SHIFT = 10
OPERAND_SLOT_MASK = 3 << OPERAND_SLOT_SHIFT
OPERAND_SLOTS = range(18, 22)
OPERAND_CENTERS = (18, 19, 20, 21, 20, 18, 19, 20, 21, 20)
OPERAND_AGES = FOCUS_SWEEP + len(OPERAND_CENTERS)
OPERAND_TREATMENTS = tuple(range(10))
ROUTE_TREATMENTS = tuple(range(16))
ROUTE_DEPENDENT, ROUTE_DMEM, ROUTE_TAKEN, ROUTE_STORE = 1, 2, 4, 8
ROUTE_CUTS = ((461, 0, 0), (462, 0, 0), (459, 0, 46), (461, 0, 47), (462, 0, 48), (464, 0, 49),
              (430, 2, 0), (431, 2, 0), (429, 2, 25), (430, 2, 26), (432, 2, 27), (433, 2, 28))
ROUTE_QUIET_ROWS = 2 * len(ROUTE_TREATMENTS) * PHASES
ROUTE_SLOTS = {0: range(46, 50), 2: range(25, 29)}
FOCUS_TREATMENTS = ("immediate-independent", "immediate-dependent",
                    "delayed-independent", "delayed-dependent")
# Arm, first age, opening phase, normalized slot, automatic refresh, excess.
FOCUS_CASES = ((2, 418, 5, 20, 1, 6), (3, 459, 0, 48, 0, 0))
TURN_FIRST_SLOT = -18
FIRST_AGE, AGE_STEP, AGES, POST_TAP = 416, 60, 66, 24
ARMS = ("alu", "stores", "reads", "stores-reads")
COSTS = (0, 18, 54, 72)
TIGHT_COSTS = (0, 9, 27, 36)
REDIRECT_COSTS = (-30, -21, -3, 6)
ROWS = (AGES + PHASES) * len(ARMS) * 2
PAIRS = ((0xA4001400, 0xA4001404), (0xA4001600, 0xA4001604))
PCS = (0xA4001828, 0xA4001830, 0xA400183C, 0xA4001840)


def operand_treatment(treatment):
    load, source = "t1" if treatment & 2 else "s4", "t1" if treatment & 1 else "s4"
    port = "rt" if treatment & 4 else "rs"
    opcode = "addu" if treatment & 8 else "xor"
    return dict(operand_index=treatment, load_gpr=load, source_gpr=source, port=port,
                opcode=opcode, dependent=load == source)


def visit_layout(version):
    if version >= 13:
        return len(ROUTE_CUTS), ROUTE_TREATMENTS, 1
    if version >= 11:
        return OPERAND_AGES, OPERAND_TREATMENTS, 1
    if version >= 9:
        return FOCUS_SWEEP + (version == 10), FOCUS_TREATMENTS, len(FOCUS_CASES)
    if version >= 6:
        return XOR_AGES, XOR_TREATMENTS, 1
    return AGES, ARMS, 1


def route_position(index, reverse, visits):
    quiet = index < ROUTE_QUIET_ROWS
    begin, end = (0, ROUTE_QUIET_ROWS) if quiet else (ROUTE_QUIET_ROWS, visits)
    walk = end - 1 - index if reverse else index - begin
    point, treatment = divmod(walk // 2, len(ROUTE_TREATMENTS))
    slot = len(ROUTE_CUTS) + point if quiet else point
    return walk, slot, treatment


def route_metadata(row, slot, treatment):
    classification = row["classification"]
    quiet = slot >= len(ROUTE_CUTS)
    age, phase, center = (1900, slot - len(ROUTE_CUTS), 0) if quiet else ROUTE_CUTS[slot]
    slot_bits = classification & OPERAND_SLOT_MASK
    certified = bool(classification & EXACT_SLOT)
    if (quiet and certified) or (slot_bits and not certified):
        raise ValueError(f"Visit {row['index']} has an invalid route certificate")
    return dict(route_consumer=True, taken=bool(treatment & ROUTE_TAKEN), dmem=bool(treatment & ROUTE_DMEM),
                dependent=bool(treatment & ROUTE_DEPENDENT), stores=bool(treatment & ROUTE_STORE),
                focus_ages=len(ROUTE_CUTS), planned_phase=phase, centered=bool(center),
                center_selected=bool(classification & CENTER_SELECTED), target_slot=center or None,
                requested_edge_age=age,
                certified_slot=ROUTE_SLOTS[phase].start + (slot_bits >> OPERAND_SLOT_SHIFT) if certified else None,
                classification=classification & ~(EXACT_SLOT | CENTER_SELECTED | OPERAND_SLOT_MASK))


def decode(data):
    mailbox = None
    if data[:4] != b"SMT1":
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    original = FIRST <= profile <= LAST
    late_loads = LATE_FIRST <= profile <= LATE_LAST
    tight = TIGHT_FIRST <= profile <= TIGHT_LAST
    leading = LEAD_FIRST <= profile <= LEAD_LAST
    new_geometry = REDIRECT_FIRST <= profile <= REDIRECT_LAST
    operand_matrix = OPERAND_FIRST <= profile <= OPERAND_LAST
    route_consumer = ROUTE_FIRST <= profile <= ROUTE_LAST
    focused = FOCUS_FIRST <= profile <= FOCUS_LAST or operand_matrix
    xor_load = XOR_FIRST <= profile <= XOR_LAST or focused or route_consumer
    redirect = new_geometry and profile < STRAIGHT_DMEM
    dmem = new_geometry and profile >= REDIRECT_DMEM
    if (magic, groups) != (0x534D5431, 1) or not (
            original and version in (1, 2) or late_loads and version == 2
            or tight and version in (3, 4, 5) or (leading or new_geometry) and version in (4, 5)
            or XOR_FIRST <= profile <= XOR_LAST and version in (6, 7, 8)
            or focused and not operand_matrix and version in (9, 10)
            or operand_matrix and version in (11, 12) or route_consumer and version in (13, 14)):
        raise ValueError("Invalid SMT1 header")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 1457, profile):
        raise ValueError("Mailbox and SMT1 selector disagree")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    end = start + MARKERS * MARK.size
    ages, arms, cases = visit_layout(version)
    focus_rows = 2 * len(arms) * (ages + PHASES)
    visits = cases * focus_rows
    if trained > MARKERS or count > visits or len(data) != end + count * STRIDE:
        raise ValueError("Invalid SMT1 packet dimensions")
    start_profile = (ROUTE_FIRST if route_consumer else OPERAND_FIRST if operand_matrix else
                     FOCUS_FIRST if focused else XOR_FIRST if xor_load else
                     REDIRECT_FIRST if new_geometry else LEAD_FIRST if leading else
                     TIGHT_FIRST if tight else LATE_FIRST if late_loads else FIRST)
    variant, reverse = divmod(profile - start_profile, 2)
    panel, gap = (divmod(variant, 2) if xor_load else (0, 1) if new_geometry else
                  divmod(variant, 3) if tight or leading else (variant, None))
    if xor_load:
        base_age = XOR_FIRST_AGE
    elif leading:
        base_age = LEAD_SCOUT_FIRST_AGE if version == 4 else LEAD_FIRST_AGE
    else:
        base_age = TIGHT_FIRST_AGE if version >= 3 else LATE_FIRST_AGE if late_loads else FIRST_AGE
    first_age = base_age + panel * (XOR_STEP if xor_load else AGE_STEP)
    rows = []
    for i in range(count):
        offset = end + i * STRIDE
        walk = visits - 1 - i if reverse else i
        case, local = divmod(walk, focus_rows) if focused else (None, walk)
        slot, treatment = divmod(local // 2, len(arms))
        if route_consumer:
            walk, slot, treatment = route_position(i, reverse, visits)
            arm = 3 if treatment & ROUTE_STORE else 2
        elif focused:
            arm, first_age, phase, target_slot, automatic, cost = FOCUS_CASES[case]
        else:
            arm = XOR_ARMS[treatment] if xor_load else treatment
        start_witness = offset + VISIT.size + WORDS.size
        witnesses = [witness(data, start_witness + j * WITNESS.size, i * 4 + j) for j in range(4)]
        row = decode_row(data, offset, i, witnesses)
        row["load_results"] = row.pop("warm"), row.pop("requested_count")
        rows.append(dict(
            row, words=WORDS.unpack_from(data, offset + VISIT.size), arm=arm, treatment=arms[treatment],
            planned_slot=slot, planned_automatic=1 - walk % 2,
            requested_edge_age=first_age + slot if slot < ages else 1900,
        ))
        if route_consumer:
            rows[-1].update(route_metadata(row, slot, treatment))
            rows[-1]["loaded_word"], rows[-1]["xor_result"] = row["load_results"]
        elif operand_matrix:
            classification = row["classification"]
            centered = FOCUS_SWEEP <= slot < ages
            slot_bits = classification & OPERAND_SLOT_MASK
            exact_slot = OPERAND_SLOTS.start + (slot_bits >> OPERAND_SLOT_SHIFT) if classification & EXACT_SLOT else None
            if slot_bits and exact_slot is None:
                raise ValueError(f"Visit {i} recorded an uncertified operand slot")
            rows[-1].update(operand_treatment(treatment), focus_ages=ages,
                            planned_phase=phase if slot < ages else slot - ages,
                            centered=centered, center_selected=bool(classification & CENTER_SELECTED),
                            target_slot=OPERAND_CENTERS[slot - FOCUS_SWEEP] if centered else None,
                            requested_edge_age=None if centered else rows[-1]["requested_edge_age"],
                            certified_slot=exact_slot,
                            classification=classification & ~(EXACT_SLOT | CENTER_SELECTED | OPERAND_SLOT_MASK),
                            register_outputs=(row["load_results"][0], VISIT.unpack_from(data, offset)[8]),
                            consumer_result=row["load_results"][1])
        elif focused:
            classification = row["classification"]
            centered = version == 10 and slot == FOCUS_SWEEP
            rows[-1].update(focus_case=case, target_slot=target_slot, target_refresh=automatic,
                            target_excess=cost, planned_phase=phase if slot < ages else slot - ages,
                            dependent=bool(treatment & 1), delayed=treatment >= 2,
                            centered=centered, center_selected=bool(classification & CENTER_SELECTED),
                            focus_ages=ages,
                            requested_edge_age=None if centered else rows[-1]["requested_edge_age"],
                            quiet_interlock=arm == 3 and treatment == 1,
                            classification=classification & ~(EXACT_SLOT | CENTER_SELECTED),
                            certified=bool(classification & EXACT_SLOT))
            rows[-1]["loaded_word"], rows[-1]["xor_result"] = row["load_results"]
        elif xor_load:
            rows[-1]["dependent"] = treatment in (3, 5)
            rows[-1]["quiet_interlock"] = rows[-1]["dependent"] and (version == 6 or arm == 3 and gap == 0)
            rows[-1]["loaded_word"], rows[-1]["xor_result"] = row["load_results"]
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, rows=rows, training=markers(data, start, trained))
    pcs = PCS[:2] + tuple(pc + 4 for pc in PCS[2:]) if late_loads else PCS
    packet = dict(profile=profile, version=version, flags=flags, elapsed=elapsed, saved=saved,
                  group=group, mailbox=mailbox, panel=panel, late_loads=late_loads,
                  reverse=bool(reverse), data_pairs=PAIRS, pcs=pcs, focused=focused,
                  operand_matrix=operand_matrix, route_consumer=route_consumer)
    if version >= 3:
        load_pc = 0xA4001830
        packet.update(intervening_alus=0 if redirect else gap, pcs=(load_pc - 4 * (1 + gap), load_pc),
                      data_addresses=(PAIRS[0][0], 0xA4000600 if dmem else PAIRS[1][0]))
    if version >= 4:
        packet.update(redirect=redirect, load_bank="dmem" if dmem else "imem",
                      branch_pc=load_pc - 12 if redirect else None)
    if xor_load:
        packet["xor_pc"] = (load_pc + 4, load_pc + 8) if focused and not operand_matrix else load_pc + 4
    if route_consumer:
        packet.update(store_pcs=(0xA400182C, 0xA4001828), source_addresses=(0xA4001600, 0xA4000600),
                      branch_pc=0xA4001824, sentinel_pc=0xA400182C)
    return packet


def verify_row(row, group, allowed_flags=0, tight=False, redirect=False, dmem=False):
    index, slot, arm = row["index"], row["planned_slot"], row["arm"]
    xor_load = "dependent" in row
    ages = row.get("focus_ages", XOR_AGES) if xor_load else AGES
    clocks, half, close_half = triplets(row["opening"] + row["closing"])
    phase = 2 * (delta(row["opening"][2], group["origin"]) % 3) + half
    classification = 2 if slot < ages else 1
    if ((row["slot"], row["automatic"], row["phase"], row["half"], row["clocks"], row["classification"])
            != (slot, row["planned_automatic"], row.get("planned_phase", slot % PHASES), half, clocks, classification)
            or not row["complete"] or row["flags"] & ~allowed_flags
            or phase != row["phase"] or row["opening"][2] != row["target"]):
        raise ValueError(f"Visit {index} failed the qualified opening")
    verify_pause(row, group)
    seed = tuple(0x5F217F64 ^ (k * 0x183D) for k in ((1, 2, 9, 10) if dmem else (1, 2, 5, 6)))
    expected = ((STORE_VALUE, seed[1] if tight else 0x6A71) if arm & 1 else seed[:2]) + seed[2:]
    loaded = (seed[2], 0x6212 if tight else seed[3]) if arm & 2 else (0x6211, 0x6212)
    if xor_load:
        loaded = loaded[0], seed[2] ^ STORE_VALUE
    if "operand_index" in row:
        result = (seed[2] + STORE_VALUE) & 0xffffffff if row["opcode"] == "addu" else loaded[1]
        loaded = seed[2], result
        if row["register_outputs"] != (seed[2], seed[2]):
            raise ValueError(f"Visit {index} failed its renamed GPR outputs")
    if (row["words"] != expected or row["load_results"] != loaded or row["vi"]
            or row["prime"] != STORE_VALUE or row["tag"] != 0x54BC):
        raise ValueError(f"Visit {index} failed its load or data guards")
    cost = clocks - 1232 - LAUNCH_BIAS[phase % 3]
    costs = REDIRECT_COSTS if redirect else TIGHT_COSTS if tight else COSTS
    if slot >= ages and not row.get("route_consumer") and cost != costs[arm] + (3 if row.get("quiet_interlock") else 0):
        raise ValueError(f"Visit {index} disagrees with the quiet schedule")
    if tight:
        # Reconstruct the independent Count tap check on the retained half.
        tap = (89 + LAUNCH_BIAS[phase % 3] + half + 30 * POST_TAP + cost) // 2
        if delta(row["interior"][1], row["opening"][2]) != tap:
            raise ValueError(f"Visit {index} disagrees with the post-operation Count tap")
    row["closing_half"] = close_half
    row["cost_over_alu_quiet"] = cost


def predicted_costs(row, edge, late_loads):
    """Project both endpoints of the independent closed BANK bracket."""
    bias = LAUNCH_BIAS[row["phase"] % 3]
    lo, hi = (ceil((Fraction(e) - 2 * bias) / 3) - 260 for e in edge)
    arm = row["arm"]
    exposed = {26, 27, 34, 45, 46, 60} if arm & 1 else {20, 21, 28, 40, 41, 48}
    offset = 12 if arm & 1 else 0
    first = 80 if late_loads else 60
    turns = [60] if first != 60 and arm & 2 else []
    if arm & 2:
        turns.extend(range(first, first + 4 * 19, 19))
        regular = first + 4 * 19
    else:
        regular = 60
    turns.extend(range(regular, hi - offset + 1, 20))
    exposed.update(origin + offset + turn for origin in turns for turn in (0, 1, 8))
    costs = sorted({3 if slot in exposed else 0 for slot in range(lo, hi + 1)})
    return (lo, hi), costs


def score_matches(row, costs):
    bias = LAUNCH_BIAS[row["phase"] % 3]
    tap = 89 + bias + row["half"] + 30 * POST_TAP + COSTS[row["arm"]]
    return any(row["excess_clocks"] == extra and
               delta(row["interior"][1], row["opening"][2]) == (tap + extra) // 2
               for extra in costs)


def tight_slot_cost(slot, gap, arm):
    """Predict from the isolated turns plus the adjacent two-slot witness."""
    if arm & 2:
        adjacent = arm == 3 and gap == 0
        first = 19 + 6 * (arm & 1)
        after = first + 39
        if slot >= after:
            return 3 if (slot - after) % 20 in (0, 1, 8) else 0
        if adjacent and slot >= 18:
            if slot in (20, 46):
                return 6
            return 3 if slot in (18, 19, 33, 34, 44, 45, 52, 53) else 0
        if slot >= first:
            return 3 if slot < after - 1 and (slot - first) % 19 in (0, 1, 8) else 0
    if arm & 1:
        offset = slot - (20 - 20 * gap)
        if -1 <= offset < 26:
            return 3 if offset in (-1, 0, 14) else 0
        if offset >= 26:
            return 3 if (offset - 26) % 20 in (0, 1, 8) else 0
    return 3 if slot % 20 in (0, 1, 8) else 0


def tight_edge_slots(edge, phase):
    bias = LAUNCH_BIAS[phase % 3]
    return tuple(ceil((Fraction(e) - 2 * bias) / 3) - 260 for e in edge)


def tight_prediction(edge, phase, gap, arm):
    lo, hi = tight_edge_slots(edge, phase)
    return (lo, hi), sorted({tight_slot_cost(k, gap, arm) for k in range(lo, hi + 1)})


@lru_cache
def xor_references():
    path = Path(__file__).with_name("ifetch_sp_xor_slots.inc")
    if not path.exists():
        path = path.parent.parent / "src/icache" / path.name
    entries = {}
    for line in path.read_text().splitlines():
        if not line.startswith("SMT_XOR_SLOT("):
            continue
        body = line.removeprefix("SMT_XOR_SLOT(").removesuffix(")")
        gap, arm, slot, cost, paused, enabled = (int(word, 0) for word in body.split(","))
        for automatic, mask in enumerate((paused, enabled)):
            for phase in range(PHASES):
                if mask & (1 << phase):
                    key = gap, arm, phase, automatic, slot
                    if key in entries:
                        raise ValueError(f"Duplicate dependent XOR grade at {key}")
                    entries[key] = cost
    return entries


def dependent_grade(slots, phase, automatic, gap, arm, references):
    values = {references.get((gap, arm, phase, automatic, slot)) for slot in range(slots[0], slots[1] + 1)}
    return values.pop() if len(values) == 1 else None


@lru_cache
def operand_references():
    path = Path(__file__).with_name("ifetch_sp_operand_slots.inc")
    if not path.exists():
        path = path.parent.parent / "src/icache" / path.name
    entries = {}
    for line in path.read_text().splitlines():
        if not line.startswith("SMT_OPERAND_SLOT("):
            continue
        args = line.removeprefix("SMT_OPERAND_SLOT(").removesuffix(")")
        slot, cost, paused, enabled = (int(word, 0) for word in args.split(","))
        for automatic, mask in enumerate((paused, enabled)):
            for treatment in OPERAND_TREATMENTS:
                if mask & (1 << treatment):
                    key = slot, automatic, treatment
                    if key in entries:
                        raise ValueError(f"Duplicate operand grade at {key}")
                    entries[key] = cost
    return entries


@lru_cache
def route_references():
    path = Path(__file__).with_name("ifetch_sp_consumer_redirect_slots.inc")
    if not path.exists():
        path = path.parent.parent / "src/icache" / path.name
    quiet, cells = {}, {}
    for line in path.read_text().splitlines():
        if line.startswith("SMR_QUIET_COST("):
            args = line.removeprefix("SMR_QUIET_COST(").removesuffix(")")
            treatment, cost = (int(word, 0) for word in args.split(","))
            quiet[treatment] = cost
        elif line.startswith("SMR_SLOT("):
            args = line.removeprefix("SMR_SLOT(").removesuffix(")")
            phase, translated, slot, cost, paused, enabled = (int(word, 0) for word in args.split(","))
            for automatic, mask in enumerate((paused, enabled)):
                for treatment in ROUTE_TREATMENTS:
                    if mask & (1 << treatment):
                        key = phase, translated, slot, automatic, treatment
                        if key in cells:
                            raise ValueError(f"Duplicate redirect grade at {key}")
                        cells[key] = cost
    return quiet, cells


def bank_slot_excludes_outside(bounds, rates, line, end):
    """Check whether the independent clock can place the edge outside (end - 3, end]."""
    lowers = [(n, lo) for n, lo, _ in bounds if lo is not None]
    uppers = [(n, hi) for n, _, hi in bounds if hi is not None]
    for lower, upper in product(lowers, uppers):
        rates = add_bound(rates, lower, upper, False)
        if rates is None:
            raise ValueError("Inconsistent exact BANK witnesses")
    below = above = rates
    for lower in lowers:
        if below is not None:
            below = add_bound(below, lower, (line, end - 3), False)
    for upper in uppers:
        if above is not None:
            above = add_bound(above, (line, end), upper, True)
    return below is None and above is None


def focus_slot_certified(row, group, slot, shift=0):
    """Rebuild the guest feasibility check with the retained enabled BANK witnesses."""
    line, base, period = row["line"], group["base"], group["period"]
    opening = 4 * (delta(row["opening"][2], base) - line * period) + 2 * row["half"]
    end = opening + 2 * (LAUNCH_BIAS[row["phase"] % 3] + shift) + 3 * (slot + 260)
    rates = tuple((Fraction(n, d), bool(strict)) for n, d, strict, _ in
                  (group["rates"][:4], group["rates"][4:]))
    scale = 1 << 16
    center = 4 * period * scale + int(Fraction(sum(int(rate * scale) for rate, _ in rates), 2))
    bounds = []
    for marker in row["witnesses"]:
        ordinal = (4 * delta(marker["pre"][-1][2], base) * scale + center // 2) // center + 1
        bounds.append(constraint(marker, ordinal, base, period))
    bounds.append((line, *(opening + edge for edge in row["guest_edge"])))
    return bank_slot_excludes_outside(bounds, rates, line, end)


def analyze_route_visit(row, group, cells, ages, scored):
    if row["classification"] == 1:
        if scored and row["quiet_cost"] != route_references()[0][row["treatment"]]:
            raise ValueError(f"Visit {row['index']} disagrees with the route quiet calibration")
        return
    phase = row["phase"]
    anchor_mode = (row["treatment"] & ROUTE_STORE) | (ROUTE_TAKEN if phase == 2 else 0)
    anchor = cells[None, ages + phase, row["automatic"], anchor_mode]
    shift = row["quiet_cost"] - anchor["cost_over_alu_quiet"] if row["centered"] else 0
    row["quiet_shift"] = shift
    row["anchor_quiet_index"] = anchor["index"]
    row["fallback_edge_age"] = row["requested_edge_age"] + shift
    row["guest_slots"] = tight_edge_slots(row["guest_edge"], phase)
    row["fitted_slots"] = tight_edge_slots(row["edge_half_cpu_clocks"], phase)
    row["aligned_guest_slots"] = tight_edge_slots((x - 2 * shift for x in row["guest_edge"]), phase)
    row["aligned_fitted_slots"] = tight_edge_slots((Fraction(x) - 2 * shift for x in row["edge_half_cpu_clocks"]), phase)
    lo, hi = row["aligned_guest_slots"]
    exact = next((slot for slot in ROUTE_SLOTS[phase] if lo <= slot <= hi
                  and focus_slot_certified(row, group, slot, shift)), None)
    if row["certified_slot"] != exact:
        raise ValueError(f"Visit {row['index']} disagrees with the route BANK certificate")
    if row["center_selected"] and not row["centered"]:
        raise ValueError(f"Visit {row['index']} used a centered schedule outside its dedicated visit")
    key = phase, row["centered"], exact, row["automatic"], row["treatment"]
    expected = route_references()[1].get(key) if scored and exact is not None else None
    row["expected_route_cost"] = expected
    if (expected is not None and row["excess_clocks"] != expected) != bool(row["flags"] & BAD_APERTURE):
        raise ValueError(f"Visit {row['index']} has an inconsistent routed timing verdict")


def analyze(packet, allow_model_mismatch=False):
    group = packet["group"]
    tight = packet["version"] >= 3
    xor_load = packet["version"] >= 6
    focused = packet.get("focused", False)
    operand_matrix = packet.get("operand_matrix", False)
    route_consumer = packet.get("route_consumer", False)
    ages, arms, cases = visit_layout(packet["version"])
    redirect = packet.get("redirect", False)
    dmem = packet.get("load_bank") == "dmem"
    allowed_flags = BAD_APERTURE if packet["version"] in (2, 5, 6, 7, 8, 9, 10, 12, 14) and allow_model_mismatch else 0
    visits = cases * 2 * len(arms) * (ages + PHASES)
    if (packet["flags"] != group["flags"] or packet["flags"] & ~allowed_flags
            or group["horizontal"] != 2047 or group["leap"] != 0x07FF07FF
            or len(group["rows"]) != visits or len(group["training"]) != MARKERS
            or packet["mailbox"] and passing_result(packet["mailbox"]) != (packet["flags"] == 0)):
        raise ValueError(f"SMT1 incomplete or failed ({packet['flags']:#x})")
    training = train(group)
    if (focused or route_consumer) and tuple(Fraction(group["rates"][i], group["rates"][i + 1]) for i in (0, 4)) != training.rates:
        raise ValueError("The focused SMT1 training rates disagree with the guest")
    group["period_cpu_clocks"] = [str((4 * group["period"] + x) / 2) for x in training.rates]
    cells = {}
    for row in group["rows"]:
        verify_row(row, group, allowed_flags, tight, redirect, dmem)
        locate(row, group, training, False, POST_TAP, verify_ordinary=not redirect)
        row["edge_cpu_clocks"] = [str(Fraction(x) / 2) for x in row["edge_half_cpu_clocks"]]
        row["profile"] = packet["profile"]
        cells[row.get("focus_case"), row["slot"], row["automatic"], row["treatment"]] = row
    for row in group["rows"]:
        quiet = cells[row.get("focus_case"), ages + row["phase"], row["automatic"], row["treatment"]]
        row["quiet_index"] = quiet["index"]
        row["quiet_cost"] = quiet["cost_over_alu_quiet"]
        row["excess_clocks"] = row["clocks"] - quiet["clocks"]
        if route_consumer:
            analyze_route_visit(row, group, cells, ages, scored=packet["version"] == 14)
            continue
        if row["classification"] == 2 and not tight:
            row["guest_slots"], row["guest_costs"] = predicted_costs(
                row, row["guest_edge"], packet["late_loads"])
            row["fitted_slots"], row["fitted_costs"] = predicted_costs(
                row, row["edge_half_cpu_clocks"], packet["late_loads"])
            row["model_excludes"] = not score_matches(row, row["fitted_costs"])
            rejected = not score_matches(row, row["guest_costs"])
            if packet["version"] == 2 and rejected != bool(row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent guest aperture verdict")
        if row["classification"] == 2 and tight and not redirect and not dmem and not operand_matrix and not row.get("dependent"):
            gap, arm = packet["intervening_alus"], row["arm"]
            row["guest_slots"], row["guest_costs"] = tight_prediction(row["guest_edge"], row["phase"], gap, arm)
            row["fitted_slots"], row["fitted_costs"] = tight_prediction(
                row["edge_half_cpu_clocks"], row["phase"], gap, arm)
            row["model_excludes"] = row["excess_clocks"] not in row["fitted_costs"]
            row["graded_turn"] = (packet["version"] >= 5 and row["guest_slots"][0] >= TURN_FIRST_SLOT
                                  and len(row["guest_costs"]) == 1)
            rejected = row["graded_turn"] and row["excess_clocks"] not in row["guest_costs"]
            if packet["version"] >= 5 and row["arm"] and rejected != bool(row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent tight-turn verdict")
        if operand_matrix:
            crossing = row["classification"] == 2
            if row["center_selected"] and not row["centered"]:
                raise ValueError(f"Visit {row['index']} selected a center outside its dedicated visit")
            phase = row["phase"]
            row["guest_slots"] = tight_edge_slots(row["guest_edge"], phase)
            row["fitted_slots"] = tight_edge_slots(row["edge_half_cpu_clocks"], phase)
            lo, hi = row["guest_slots"]
            slot = next((k for k in OPERAND_SLOTS if crossing and lo <= k <= hi and focus_slot_certified(row, group, k)), None)
            if row["certified_slot"] != slot:
                raise ValueError(f"Visit {row['index']} disagrees with the operand BANK certificate")
            expected = None
            if packet["version"] == 12 and slot is not None:
                expected = operand_references().get((slot, row["automatic"], row["operand_index"]))
            row["expected_operand_cost"] = expected
            rejected = expected is not None and row["excess_clocks"] != expected
            if rejected != bool(row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent operand timing verdict")
        elif focused:
            crossing = row["classification"] == 2
            if row["center_selected"] and not row["centered"]:
                raise ValueError(f"Visit {row['index']} selected a center outside its dedicated visit")
            exact = crossing and focus_slot_certified(row, group, row["target_slot"])
            if row["certified"] != exact:
                raise ValueError(f"Visit {row['index']} disagrees with the exact BANK certificate")
            row["guest_slots"] = tight_edge_slots(row["guest_edge"], row["phase"])
            row["fitted_slots"] = tight_edge_slots(row["edge_half_cpu_clocks"], row["phase"])
            grade = exact and row["dependent"] and not row["delayed"] and row["automatic"] == row["target_refresh"]
            row["guest_dependent_cost"] = row["target_excess"] if grade else None
            if row["dependent"] and (grade and row["excess_clocks"] != row["target_excess"]) != bool(
                    row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent focused verdict")
        elif row["classification"] == 2 and packet["version"] >= 8 and row["dependent"]:
            phase = row["phase"]
            row["guest_slots"] = tight_edge_slots(row["guest_edge"], phase)
            row["fitted_slots"] = tight_edge_slots(row["edge_half_cpu_clocks"], phase)
            args = phase, row["automatic"], packet["intervening_alus"], row["arm"], xor_references()
            row["guest_dependent_cost"] = dependent_grade(row["guest_slots"], *args)
            row["fitted_dependent_cost"] = dependent_grade(row["fitted_slots"], *args)
            expected = row["guest_dependent_cost"]
            rejected = expected is not None and row["excess_clocks"] != expected
            if rejected != bool(row["flags"] & BAD_APERTURE):
                raise ValueError(f"Visit {row['index']} has an inconsistent dependent-turn verdict")
    if bool(group["flags"] & BAD_APERTURE) != any(row["flags"] & BAD_APERTURE for row in group["rows"]):
        raise ValueError("SMT1 waveform flags disagree with its visits")


def common_edge(rows, shifts):
    """Match after translating each whole edge interval, in half CPU clocks."""
    edges = [tuple(Fraction(t) - 2 * shift for t in row["edge_half_cpu_clocks"])
             for row, shift in zip(rows, shifts, strict=True)]
    lo, hi = max(lo for lo, _ in edges), min(hi for _, hi in edges)
    slots = {t // 3 for edge in edges for t in edge}
    if lo > hi:
        return None, None
    return [str(lo / 2), str(hi / 2)], next(iter(slots)) if len(slots) == 1 else None


def comparisons(packets):
    """Compare each reciprocal order on a common pre- or post-operation axis."""
    # These translations use the measured quiet cost of each pair, and
    # compare the actual BANK intervals independently of requested age.
    # The shift is a control hypothesis for the named turnaround, not
    # a timestamp of any individual fetch, data request or return.
    views = (
        ("equal-opening", (0, 1, 2, 3), (0, 0, 0, 0)),
        ("mixed-minus-stores-at-equal-opening", (1, 3), (0, 0)),
        ("after-first-store", (0, 1, 2, 3), (0, 9, 0, 9)),
        ("read-turn-after-stores", (2, 3), (0, COSTS[1])),
        ("after-store-pair", (0, 1, 2, 3), (0, COSTS[1], 0, COSTS[1])),
        ("after-first-read", (0, 1, 2, 3), (0, COSTS[1], 27, COSTS[1] + 27)),
        ("after-reads-relative-to-store-only", (1, 3), (0, COSTS[2])),
        ("after-both-pairs", (0, 1, 2, 3), COSTS),
    )
    result = {}
    for name, arms, shifts in views:
        # The partial pair shifts are the isolated SPP1/SPL1 costs.
        # An odd three-clock translation rotates the Count half but
        # preserves the CPU/RCP residue. Keep both measured phases.
        phase_modulus = 3 if any(shift % PHASES for shift in shifts) else PHASES
        by_order = [defaultdict(lambda: defaultdict(list)), defaultdict(lambda: defaultdict(list))]
        for packet in packets:
            for row in packet["group"]["rows"]:
                arm = row["arm"]
                if row["slot"] >= AGES or arm not in arms:
                    continue
                age = row["requested_edge_age"] - shifts[arms.index(arm)]
                key = (packet["late_loads"], age, row["phase"] % phase_modulus, row["automatic"])
                by_order[packet["reverse"]][key][arm].append(row)
        contrast = []
        for reverse, groups in enumerate(by_order):
            for (late_loads, age, phase, automatic), arms_at_edge in sorted(groups.items()):
                if any(arm not in arms_at_edge for arm in arms):
                    continue
                for rows in product(*(arms_at_edge[arm] for arm in arms)):
                    edge, slot = common_edge(rows, shifts)
                    values = [row["excess_clocks"] for row in rows]
                    signed = values[-1] - values[0] if len(rows) == 2 else values[3] - values[2] - values[1] + values[0]
                    contrast.append(dict(
                        reverse=bool(reverse), late_loads=late_loads,
                        requested_aligned_age=age, phase=phase, automatic=automatic,
                        phases=[r["phase"] for r in rows],
                        visits=[[r["profile"], r["index"]] for r in rows], excess=values,
                        common_edge_cpu_clocks=edge, closed_slot=slot,
                        signed_excess=signed if slot is not None else None, shifts=shifts,
                    ))
        result[name] = contrast
    return result


def tight_comparisons(packets):
    """Compare measured singles with the mixed visit on a common BANK axis."""
    at_edge = defaultdict(list)
    for packet in packets:
        if packet["version"] not in (3, 4, 5):
            continue
        body = (packet.get("redirect", False), packet.get("load_bank", "imem"), packet["intervening_alus"])
        for row in packet["group"]["rows"]:
            if row["classification"] == 2:
                key = (*body, packet["reverse"], row["automatic"],
                       row["requested_edge_age"], row["phase"] % 3, row["arm"])
                at_edge[key].append(row)

    results = {}
    for view, shifts in (("equal-opening", (0, 0, 0, 0)),
                         ("compose-singles-after-store", (9, 0, 9, 0))):
        panel = []
        for (redirect, bank, gap, reverse, automatic, age, phase, arm), mixed in sorted(at_edge.items()):
            if arm != 3:
                continue
            groups = [at_edge.get((redirect, bank, gap, reverse, automatic, age - shift, phase, a), [])
                      for a, shift in enumerate(shifts[:3])]
            for rows in product(*groups, mixed):
                if any((r["phase"] + shift) % 6 != rows[3]["phase"]
                       for r, shift in zip(rows, shifts, strict=True)):
                    continue
                edge, slot = common_edge(rows, [-shift for shift in shifts])
                alu, store, load, both = (row["excess_clocks"] for row in rows)
                panel.append(dict(
                    redirect=redirect, load_bank=bank, intervening_alus=gap, reverse=reverse,
                    automatic=automatic, age=age,
                    phase=rows[3]["phase"], phases=[r["phase"] for r in rows],
                    visits=[[r["profile"], r["index"]] for r in rows],
                    excess=[alu, store, load, both], common_edge_cpu_clocks=edge, closed_slot=slot,
                    composed_excess=store + load - alu if slot is not None else None,
                    signed_residual=both - store - load + alu if slot is not None else None,
                ))
        results[view] = panel
    return results


def xor_predictions(slots):
    """Counterfactuals for the adjacent mixed body, above its own quiet cost."""
    lo, hi = slots
    # Each selected turn and all later turns move by the two RCP slots
    # corresponding to the measured three CPU-clock quiet interlock.
    return {
        name: sorted({tight_slot_cost(k - (2 if k >= first else 0), 0, 3)
                      for k in range(lo, hi + 1)})
        for name, first in (("unchanged", hi + 1), ("second-turn", 44), ("both-turns", 18))
    }


def xor_comparisons(packets):
    pairs, predictions = [], []
    for packet in packets:
        gap = packet["intervening_alus"]
        visits = {(r["slot"], r["arm"], r["automatic"], r["dependent"]): r
                  for r in packet["group"]["rows"] if r["classification"] == 2}
        for (slot, arm, automatic, dependent), active in visits.items():
            if not dependent:
                continue
            control = visits[slot, arm, automatic, False]
            edge, _ = common_edge((control, active), (0, 0))
            first = tight_edge_slots(control["edge_half_cpu_clocks"], control["phase"])
            last = tight_edge_slots(active["edge_half_cpu_clocks"], active["phase"])
            resolved = edge is not None and first == last and first[0] == first[1]
            signed = active["excess_clocks"] - control["excess_clocks"]
            pairs.append(dict(
                profile=packet["profile"], intervening_alus=gap, reverse=packet["reverse"],
                requested_edge_age=active["requested_edge_age"], phase=active["phase"], automatic=automatic,
                arm=arm, visits=[control["index"], active["index"]], common_edge_cpu_clocks=edge,
                slots=[first, last], closed_slot=first[0] if resolved else None,
                excess=[control["excess_clocks"], active["excess_clocks"]],
                signed_excess=signed if resolved else None,
            ))
            if gap == 0 and arm == 3:
                costs = xor_predictions(last)
                predictions.append(dict(profile=packet["profile"], visit=active["index"], slots=last,
                                        excess=active["excess_clocks"], costs=costs,
                                        excludes=[name for name, values in costs.items()
                                                  if active["excess_clocks"] not in values]))
    return dict(pairs=pairs, adjacent_predictions=predictions)


def focus_coverage(packet):
    rows = [row for row in packet["group"]["rows"] if row["classification"] == 2]
    exact = [row for row in rows if row["certified"]]
    fields = ("index", "arm", "automatic", "phase", "treatment", "centered", "center_selected", "requested_edge_age",
              "target_slot", "quiet_cost", "excess_clocks", "guest_slots", "fitted_slots",
              "edge_half_cpu_clocks", "guest_dependent_cost")
    graded = sum(row["guest_dependent_cost"] is not None for row in exact)
    return dict(profile=packet["profile"], reverse=packet["reverse"], path=packet.get("path"),
                crossings=len(rows), unlocated=len(rows) - len(exact),
                graded_dependent=graded,
                ungraded_dependent=sum(row["dependent"] for row in rows) - graded,
                centered_offers=sum(row["center_selected"] for row in rows),
                target_observations=[{key: row[key] for key in fields} for row in exact])


def operand_coverage(packet):
    rows = [row for row in packet["group"]["rows"] if row["classification"] == 2]
    resolved = [row for row in rows if row["certified_slot"] is not None]
    fields = ("index", "opcode", "load_gpr", "source_gpr", "port", "dependent", "operand_index",
              "automatic", "phase", "centered", "center_selected", "requested_edge_age", "target_slot",
              "certified_slot", "quiet_cost", "excess_clocks", "guest_slots", "fitted_slots",
              "edge_half_cpu_clocks", "register_outputs", "consumer_result", "expected_operand_cost")
    graded = sum(row["expected_operand_cost"] is not None for row in resolved)
    return dict(profile=packet["profile"], reverse=packet["reverse"], path=packet.get("path"),
                crossings=len(rows), unlocated=len(rows) - len(resolved),
                graded=graded, ungraded=len(rows) - graded,
                observations=[{key: row[key] for key in fields} for row in resolved])


def route_comparisons(packets):
    coverage, groups = [], defaultdict(lambda: ([], []))
    fields = ("index", "requested_edge_age", "fallback_edge_age", "quiet_cost", "quiet_shift",
              "excess_clocks", "guest_slots", "aligned_fitted_slots", "edge_half_cpu_clocks", "expected_route_cost")
    for packet in packets:
        rows = [row for row in packet["group"]["rows"] if row["classification"] == 2]
        resolved = [row for row in rows if row["certified_slot"] is not None]
        graded = sum(row.get("expected_route_cost") is not None for row in rows)
        coverage.append(dict(profile=packet["profile"], path=packet.get("path"), reverse=packet["reverse"],
                             crossings=len(rows), unlocated=len(rows) - len(resolved),
                             graded=graded, ungraded=len(rows) - graded))
        for row in resolved:
            key = (row["phase"], row["automatic"], row["centered"], row["certified_slot"],
                   row["taken"], row["dmem"], row["stores"])
            observation = {field: row[field] for field in fields}
            observation.update(profile=packet["profile"], path=packet.get("path"), reverse=packet["reverse"])
            groups[key][row["dependent"]].append(observation)
    pairs = []
    for (phase, automatic, centered, slot, taken, dmem, stores), (independent, dependent) in sorted(groups.items()):
        differences = sorted({b["excess_clocks"] - a["excess_clocks"] for a, b in product(independent, dependent)})
        pairs.append(dict(phase=phase, automatic=automatic, centered=centered, slot=slot, taken=taken,
                          dmem=dmem, stores=stores, independent=independent, dependent=dependent,
                          signed_excess=differences))
    return dict(coverage=coverage, pairs=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true", help="verify guest checks and refit BANK edges")
    parser.add_argument("--allow-model-mismatch", action="store_true",
                        help="with --check, decode provisional aperture failures")
    parser.add_argument("--compare", action="store_true", help="show translated comparisons instead of raw visits")
    args = parser.parse_args()
    packets = []
    for path in args.packets:
        try:
            packet = decode(path.read_bytes())
            if args.check or args.compare:
                analyze(packet, args.allow_model_mismatch)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")
        packets.append(dict(packet, path=str(path)))
    if args.compare:
        original = [p for p in packets if p["version"] < 3]
        results = comparisons(original) if original else {}
        tight = [p for p in packets if p["version"] in (3, 4, 5)]
        consumers = [p for p in packets if 6 <= p["version"] <= 8]
        focused = [p for p in packets if p["focused"] and not p["operand_matrix"]]
        operands = [p for p in packets if p["operand_matrix"]]
        route = [p for p in packets if p["route_consumer"]]
        if tight:
            results["tight"] = tight_comparisons(tight)
        if consumers:
            results["xor"] = xor_comparisons(consumers)
        if focused:
            results["focused_xor"] = [focus_coverage(packet) for packet in focused]
        if operands:
            results["operand_matrix"] = [operand_coverage(packet) for packet in operands]
        if route:
            results["consumer_routes"] = route_comparisons(route)
    else:
        results = packets
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
