#!/usr/bin/env python3
"""Decode SRI1, SPS1, SRL1, SRP1 and SRA1 BANK projections and SP taps."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

try:
    from .check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from .check_sp_word_offer_phase import EXTRA, MARKER_SLOT, PRECISE_SHARED_ORIGIN, precise_clocks
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
except ImportError:
    from check_sp_bank_eligibility import HEADER, ROW, count_delta, decode_visit
    from check_sp_word_offer_phase import EXTRA, MARKER_SLOT, PRECISE_SHARED_ORIGIN, precise_clocks
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

ID = 2856
ACCEPT_ID = 4123
# Submitted receipts used 7 and 8 before SRI1 moved after the SMF1 profiles.
REVERSE_BY_PROFILE = {7: False, 8: True, 11: False, 12: True}
STROBES = 120
PHASES = (1, 2, 4)
OFFSETS = (6, 8, 10, 14)
ARMS = ("marker", "dry", "len-12", "len-20", "len-22", "len-23", "len-24", "len-25", "len-28",
        "busy-20", "busy-28", "word-20", "word-28", "bank-read")
SLOTS = (0, 0, 12, 20, 22, 23, 24, 25, 28, 20, 28, 20, 28, 0)
VISITS = 4 * len(OFFSETS) * len(PHASES) * (len(ARMS) - 1)
STROBE_LATTICE = Struct(">I4i")
STROBE_FOOTER = Struct(">5I2i3I2i")
LATTICE = {1: Struct(">2I2i"), 2: STROBE_LATTICE, 3: STROBE_LATTICE}
FOOTER = {1: Struct(">5I2i"), 2: STROBE_FOOTER, 3: STROBE_FOOTER}
CLOCK_OFFSET = ROW.size + EXTRA.size + PRECISE_SHARED_ORIGIN.size
SERVICE_ARMS = ("marker", "dry", "length", "word", "busy", "retired", "retired-dry")
SERVICE_FIXED_SLOT = 96
SERVICE_CONTROLS = (0, 1, 5, 6, 2)
SERVICE_VISITS_PER_GROUP = 39
LENGTH_SINGLES = (12, 40, *range(20, 26))
LENGTH_ARMS = ("marker", "dry", *(f"len-{slot}" for slot in LENGTH_SINGLES), "dense", "even", "odd")
LENGTH_TRAINS = ((12, *range(20, 26), 40), (12, 20, 22, 24, 40), (12, 21, 23, 25, 40))
LENGTH_VISITS = 8 * len(PHASES) * len(LENGTH_ARMS)
LENGTH_SPILLS = Struct(">8I")
PREFIX_ARMS = ("marker", "dry", "guards", "target", "len1", "len1-target", "len2", "len2-target",
               "status2", "status2-target", "dry-guards", "dry-len2", "dry-len2-target")
PREFIX_FLANK = ("guards", "target", "len2", "len2-target")
PREFIX_CASES = (*((22, arm) for arm in PREFIX_ARMS),
                *((slot, arm) for slot in (21, 23) for arm in PREFIX_FLANK))
PREFIX_VISITS = 8 * len(PHASES) * len(PREFIX_CASES)
ACCEPT_PROFILES = {0: False, **{p: (p - 0x31) % 2 == 1 for p in range(0x31, 0x39)}}
ACCEPT_OFFSETS = (-120, -24, -12, 16)
ACCEPT_NAMES = ("nop", "length", "one", "one-length", "two", "two-length", "dram", "busy", "word")
ACCEPT_DRY = ("dry-length", "dry-one", "dry-two", "dry-dram", "dry-busy", "dry-word")
ACCEPT_COMPACT = (
    (0, "nop"), *((slot, "length") for slot in (18, 21, 24, 26)),
    *((21, name) for name in ("one", "one-length", "two", "two-length")),
    (22, "dram"), (18, "busy"), (18, "word"), (24, "busy"), (24, "word"),
    (22, "dry-length"), (22, "dry-two"),
)
ACCEPT_BUDGET_COMPACT = (
    (21, "length"), (21, "dram"), (21, "busy"), (21, "word"),
    (24, "busy"), (24, "word"), (22, "dry-two"),
)
ACCEPT_MAIN = ((0, "nop"), *((slot, name) for slot in range(18, 27) for name in ACCEPT_NAMES[1:]))
ACCEPT_EARLY = tuple((slot, name) for slot in (12, 14, 16) for name in ("length", "dram", "busy", "word"))
ACCEPT_TAIL = tuple((22, name) for name in ACCEPT_DRY)


def plan(cell):
    if cell < STROBES // 2 or cell >= STROBES // 2 + VISITS:
        strobe = cell if cell < STROBES // 2 else cell - VISITS
        shot = strobe // 2
        return len(ARMS) - 1, (strobe ^ shot) & 1, 170 + 29 * shot % (STROBES // 2), 0, shot % 6
    cell -= STROBES // 2
    arms = len(ARMS) - 1
    group, arm = cell // (2 * arms), cell // 2 % arms
    trial = group // len(PHASES)
    return arm, (cell ^ group ^ arm) & 1, OFFSETS[trial // 2], trial & 1, PHASES[group % len(PHASES)]


def service_plan(cell, version):
    cell -= STROBES // 2
    group, index = cell // (2 * SERVICE_VISITS_PER_GROUP), cell // 2 % SERVICE_VISITS_PER_GROUP
    source = group & 1
    peak = group < 4
    if index < len(SERVICE_CONTROLS):
        arm = SERVICE_CONTROLS[index]
        slot = 60 if arm == 2 else 0
    else:
        step, peer = divmod(index - len(SERVICE_CONTROLS), 2)
        arm = 3 + peer
        if version == 2:
            slot = (38 if peak else 25) - 4 * source + 3 * step
        else:
            steps = (-15, -10, *range(-6, 7), 10, 15)
            slot = (70 if peak else 50) - 5 * source + steps[step]
    return arm, (cell ^ group ^ index) & 1, -8 if peak else 8, (1, 2)[group // 2 % 2], slot, source


def length_plan(cell):
    cell -= STROBES // 2
    group, arm = cell // (2 * len(LENGTH_ARMS)), cell // 2 % len(LENGTH_ARMS)
    pad = group & 1
    single = 2 <= arm < 2 + len(LENGTH_SINGLES)
    slot = LENGTH_SINGLES[arm - 2] - pad if single else 0
    return arm, (cell ^ group ^ arm) & 1, 8, pad, PHASES[group // 2 % len(PHASES)], slot, group // (2 * len(PHASES))


def prefix_plan(cell):
    cell -= STROBES // 2
    group, index = cell // (2 * len(PREFIX_CASES)), cell // 2 % len(PREFIX_CASES)
    target, name = PREFIX_CASES[index]
    arm = PREFIX_ARMS.index(name)
    return (arm, (cell ^ group ^ index) & 1, 8, group & 1, PHASES[group // 2 % len(PHASES)],
            target if arm >= 2 else 0, group // (2 * len(PHASES)))


def prefix_reads(row, values, sample_pc):
    name = row["arm"]
    if name in ("marker", "dry"):
        return []
    target = row["slot"]
    taps = [(0, 12, "length"), (4, 40, "length")]
    if "len" in name or name.startswith("status"):
        kind = "status" if name.startswith("status") else "length"
        taps.append((1, target - 2, kind))
        if "len1" not in name:
            taps.append((2, target - 1, kind))
    if name == "target" or name.endswith("-target"):
        taps.append((3, target, "length"))
    taps.sort()
    reads = length_reads(row, [slot - row["pad"] for _, slot, _ in taps],
                         [values[index] for index, _, _ in taps], sample_pc)
    for read, (index, slot, kind) in zip(reads, taps, strict=True):
        read.update(nominal_slot=slot, register=kind, target=index == 3)
    return reads


def accept_plan(cell, profile, cases, budget_compact=False):
    cohort, index = divmod(cell - STROBES // 2, len(cases))
    slot, name = cases[index]
    arm = ACCEPT_NAMES.index(name) if name in ACCEPT_NAMES else len(ARMS) + ACCEPT_DRY.index(name)
    offset = ACCEPT_OFFSETS[(profile - 0x31) // 2 if profile else 0]
    if budget_compact:
        bank, phase = (cohort ^ (index >= 4)) & 1, PHASES[cohort]
    else:
        bank, phase = (cohort ^ index) & 1, PHASES[cohort // 2]
    return arm, bank, offset, 0, phase, slot, name


def accept_reads(row, values, sample_pc):
    name, slot = row["arm"], row["slot"]
    taps = []
    if name.startswith(("one", "two")) or name in ("dry-one", "dry-two"):
        taps.append((1, slot - 2, "length"))
    if name.startswith("two") or name == "dry-two":
        taps.append((2, slot - 1, "length"))
    if name not in ("nop", "one", "two"):
        kind = name.removeprefix("dry-")
        taps.append((3, slot, kind if kind in ("dram", "busy", "word") else "length"))
    reads = length_reads(row, [tap for _, tap, _ in taps], [values[i] for i, _, _ in taps], sample_pc)
    for read, (index, _, kind) in zip(reads, taps, strict=True):
        read.update(nominal_slot=read["slot"], register=kind, target=index == 3)
    return reads


def length_reads(row, slots, values, sample_pc):
    if not slots or "marker_from_issue_qcount" not in row or row["cutoff_open"] is None or row["missed_bank"]:
        return [dict(slot=slot, value=value) for slot, value in zip(slots, values)]
    cut_lo, cut_hi = row["cutoff_open"]
    mark_lo, mark_hi = row["marker_from_issue_qcount"]
    reads = []
    for slot, value in zip(slots, values):
        distance = 3 * (slot + row["pad"] - MARKER_SLOT)
        reads.append(dict(slot=slot, value=value,
                          causal_issue_master=[cut_lo + 3 * (sample_pc // 4 + slot + row["pad"]),
                                               cut_hi + mark_hi + distance],
                          marker_projection_master=[cut_lo + mark_lo + distance, cut_hi + mark_hi + distance]))
    return reads


def decode(raw):
    mailbox = None
    if raw.startswith(MAILBOX_MAGIC):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["status"] != 0 or
                mailbox["raw_magic"] not in ("SRI1", "SPS1", "SRL1", "SRP1", "SRA1")):
            raise ValueError("expected a #2856 refresh mailbox")
    if len(raw) < HEADER.size + FOOTER[1].size:
        raise ValueError("truncated SRI1 packet")
    (magic, version, profile, count, expected, stride, errors, period, source, destination,
     dram_pc, offer_pc, sample_pc, end_pc, code, release_pc, initial_ri, final_ri, *video) = HEADER.unpack_from(raw)
    service = magic == b"SPS1"
    length = magic == b"SRL1"
    prefix = magic == b"SRP1"
    acceptance = magic == b"SRA1"
    # Version 1 SRA1 packets are archived from the #2856 scout.
    if mailbox and mailbox["id"] != (ACCEPT_ID if acceptance and version == 2 else ID):
        raise ValueError("unexpected refresh mailbox test ID")
    profiles = (ACCEPT_PROFILES if acceptance else {17: False, 18: True} if prefix else {15: False, 16: True} if length else
                {13: False, 14: True} if service else REVERSE_BY_PROFILE)
    # Version 2 retains the same wire layout. Its compact schedule is
    # identified by the full planned count, even in a partial packet.
    budget_compact = (acceptance and version == 2 and not profile
                      and expected == STROBES + len(PHASES) * len(ACCEPT_BUDGET_COMPACT))
    if budget_compact:
        accept_cases = ACCEPT_BUDGET_COMPACT
    elif not profile:
        accept_cases = ACCEPT_COMPACT
    else:
        accept_cases = ACCEPT_MAIN + (ACCEPT_EARLY if version == 2 else ()) + ACCEPT_TAIL
    accept_cohorts = len(PHASES) if budget_compact else 2 * len(PHASES)
    visits = (accept_cohorts * len(accept_cases) if acceptance else
              PREFIX_VISITS if prefix else LENGTH_VISITS if length else VISITS)
    fixed_slot = SERVICE_FIXED_SLOT if service else MARKER_SLOT
    length_family = length or prefix or acceptance
    layout = 2 if length_family else version
    lattice, footer = LATTICE.get(layout), FOOTER.get(layout)
    spill_bytes = LENGTH_SPILLS.size if length_family else 0
    if (not lattice or not footer or magic not in (b"SRI1", b"SPS1", b"SRL1", b"SRP1", b"SRA1") or
            version not in ((1, 2) if acceptance else (1,) if length_family else (2, 3) if service else (1, 2)) or
            (stride, expected) != (CLOCK_OFFSET + lattice.size, STROBES + visits) or
            profile not in profiles or count > expected or (mailbox and mailbox["parameter"] != profile) or
            len(raw) != HEADER.size + count * (stride + spill_bytes) + footer.size):
        raise ValueError("invalid #2856 refresh packet layout or selection")
    if (period, source, destination, dram_pc, offer_pc, sample_pc, end_pc) != (
            2979, 0x1e0000, 0x380, 0x448, 0x44c, 0x450, 0x55c + 4 * (fixed_slot - MARKER_SLOT) + spill_bytes):
        raise ValueError("unexpected SP worker layout")
    idle, origin, training, models, width, rate_lo, rate_hi, *cutoff = footer.unpack_from(raw, len(raw) - footer.size)
    cut_training, cut_models, cut_width, cut_rate_lo, cut_rate_hi = cutoff or (0, 0, 0, 0, 0)
    rows = []
    for index in range(count):
        start = HEADER.size + index * stride
        words = ROW.unpack_from(raw, start)
        pad, slot = EXTRA.unpack_from(raw, start + ROW.size)
        clock_at = start + ROW.size + EXTRA.size
        proof = (origin, *PRECISE_SHARED_ORIGIN.unpack_from(raw, clock_at))
        ages = lattice.unpack_from(raw, start + CLOCK_OFFSET)
        if layout == 1:
            line, post_line, lo, hi = ages
            cut_lo, cut_hi = 0, 0
        else:
            line, lo, hi, cut_lo, cut_hi = ages
            post_line = None
        cell = expected - 1 - index if profiles[profile] else index
        strobe = cell < STROBES // 2 or cell >= STROBES // 2 + visits
        selected_source = source
        if service and not strobe:
            arm, bank, offset, phase, expected_slot, device = service_plan(cell, version)
            selected_source += 0x200000 * device
            expected_pad, name = 0, SERVICE_ARMS[arm]
        elif acceptance and not strobe:
            arm, bank, offset, expected_pad, phase, expected_slot, name = accept_plan(
                cell, profile, accept_cases, budget_compact)
        elif (length or prefix) and not strobe:
            profile_plan = prefix_plan if prefix else length_plan
            arm, bank, offset, expected_pad, phase, expected_slot, device = profile_plan(cell)
            selected_source += 0x200000 * device
            name = (PREFIX_ARMS if prefix else LENGTH_ARMS)[arm]
        else:
            arm, bank, offset, expected_pad, phase = plan(cell + VISITS - visits if cell >= STROBES // 2 + visits else cell)
            expected_slot, name = SLOTS[arm], ARMS[arm]
        if (*words[:3], pad, slot, proof[1]) != (arm, bank, offset, expected_pad, expected_slot, phase):
            raise ValueError(f"unexpected {magic.decode()} coordinates at row {index}")
        row = decode_visit(words, name)
        row.update(index=index, pad=pad, slot=slot, line=line, post_line=post_line,
                   projected_open=[lo, hi] if models else None, heldout=index % 5 == 4,
                   missed_bank=((row["post_begin"][2] >> 16) & 1) != bank,
                   cutoff_open=[cut_lo, cut_hi] if cut_models else None)
        release = precise_clocks(row, proof)
        row.update(release)
        if prefix or acceptance:
            row.pop("probe_from_edge_qcount", None)
        if service or length_family:
            row["source"] = selected_source
        retirement = service and name in ("retired", "retired-dry")
        if strobe or retirement:
            op0, op1, opening, closing, cl1, cl2 = row["release_stamps"]
            half, close_half = row["release_half"], row["close_half"]
            row["precise_valid"] = (release["actual_phase"] == phase and 0 <= release["advance_cpu"] < 6 and
                                   all(h in (0, 1) for h in (release["bank_half"], half, close_half)) and
                                   count_delta(opening, op0) == 4 and count_delta(cl2, closing) == 3)
            if strobe:
                row["read_phase"] = (phase + 1) % 6
                row["bank_read_window_master"] = [0, 4 * count_delta(closing, opening) + 2 * (close_half - half - 2)]
            elif row["irq_from_release"]:
                first, last = row["irq_from_release"]
                issue = 2 * (half + 1)
                row["retirement_from_issue_master"] = [4 * first - issue, 4 * last + 3 - issue]
                if cut_models and not row["missed_bank"]:
                    a, b = row["retirement_from_issue_master"]
                    row["retirement_cutoff_master"] = [cut_lo + a, cut_hi + b]
        elif models and release["precise_valid"] and not row["missed_bank"]:
            marker = 3 * (sample_pc // 4 + fixed_slot)
            # Issue is causally after CLEAR_HALT and before the later
            # marker becomes visible in Cause. A stall can only add time.
            tail = hi + row["marker_from_issue_qcount"][1] - marker
            offer = 3 * (offer_pc // 4 + pad)
            row["offer_age_master"] = [lo + offer, tail + offer]
            if cut_models:
                first, last = row["marker_from_issue_qcount"]
                row["offer_cutoff_master"] = [cut_lo + first - marker + offer, cut_hi + last - marker + offer]
            if slot and not (prefix or acceptance):
                tap = 3 * (sample_pc // 4 + slot + pad)
                row["tap_age_master"] = [lo + tap, tail + tap]
                if cut_models:
                    row["tap_cutoff_master"] = [cut_lo + first - marker + tap, cut_hi + last - marker + tap]
        if length_family and not strobe:
            if acceptance or prefix or name in ("dense", "even", "odd"):
                values = LENGTH_SPILLS.unpack_from(raw, HEADER.size + count * stride + index * spill_bytes)
                row["spills"] = values
                if acceptance:
                    row["reads"] = accept_reads(row, values, sample_pc)
                elif prefix:
                    row["reads"] = prefix_reads(row, values, sample_pc)
                else:
                    nominal = LENGTH_TRAINS[arm - 2 - len(LENGTH_SINGLES)]
                    row["reads"] = length_reads(row, [tap - pad for tap in nominal], values, sample_pc)
            else:
                row["reads"] = length_reads(row, (slot,) if slot else (), (row["sample"],), sample_pc)
        rows.append(row)
    return dict(mailbox=mailbox, magic=magic.decode(), version=version, profile=profile,
                count=count, expected=expected, errors=errors, period=period,
                release_pc=release_pc, ri=[initial_ri, final_ri], video=video, origin=origin, idle_mi=idle,
                rate_master=[4 * period + d / 4096 for d in (rate_lo, rate_hi)] if models else None,
                training=training, models=models, max_bank_width_master=width, rows=rows,
                cutoff_training=cut_training, cutoff_models=cut_models, max_cutoff_width_master=cut_width,
                cutoff_rate_master=[4 * period + d / 4096 for d in (cut_rate_lo, cut_rate_hi)] if cut_models else None)


def paired_reads(report):
    groups = defaultdict(dict)
    for r in report["rows"]:
        if not r["errors"] and r.get("offer_age_master"):
            key = r["offset"], r["pad"], r["phase"], r["bank"]
            groups[key][r["arm"]] = r
    for (offset, pad, phase, bank), rows in sorted(groups.items()):
        yield dict(offset=offset, pad=pad, phase=phase, bank=bank,
                   arms={name: dict(row=r["index"], value=r["sample"], offer=r["offer_age_master"],
                                    tap=r.get("tap_age_master"), offer_cutoff=r.get("offer_cutoff_master"),
                                    tap_cutoff=r.get("tap_cutoff_master")) for name, r in rows.items()})


def service_groups(report):
    groups = defaultdict(lambda: defaultdict(list))
    for row in report["rows"]:
        if row["arm"] != "bank-read":
            key = row["offset"], row["source"], row["phase"], row["bank"]
            groups[key][row["arm"]].append(row)
    for (offset, source, phase, bank), arms in sorted(groups.items()):
        summary = dict(offset=offset, source=source, phase=phase, bank=bank, counts={})
        retired = arms.get("retired", [])
        dry = arms.get("retired-dry", [])
        if retired and dry:
            a, b = retired[0], dry[0]
            if a["irq_from_release"] and b["irq_from_release"]:
                summary["retired_minus_dry_count"] = a["irq_from_release"][1] - b["irq_from_release"][1]
            if "retirement_cutoff_master" in a and "retirement_cutoff_master" in b:
                lo, hi = a["retirement_cutoff_master"]
                dry_lo, dry_hi = b["retirement_cutoff_master"]
                summary["retired_minus_dry_cutoff_master"] = [lo - dry_hi, hi - dry_lo]
        if report["version"] >= 3 and arms.get("marker"):
            marker = arms["marker"][0]
            if "marker_from_issue_qcount" in marker and not marker["missed_bank"]:
                closing = marker["marker_from_issue_qcount"][1]
                old_end, new_start = (220, 258) if source == 0x3e0000 else (240, 274)
                for arm in ("word", "busy"):
                    counts = Counter()
                    for row in arms.get(arm, []):
                        if row["cutoff_open"] is None or row["missed_bank"]:
                            continue
                        shift = closing + 3 * (row["slot"] - SERVICE_FIXED_SLOT)
                        lo, hi = row["cutoff_open"]
                        lo, hi = lo + shift - 4, hi + shift + 4
                        grade = "old" if hi <= old_end else "new" if lo >= new_start else "ambiguous"
                        row.update(grade_tap_cutoff_master=[lo, hi], grade=grade)
                        counts[grade] += 1
                    summary["counts"][arm] = dict(counts)
        yield summary


def length_brackets(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        if row["arm"] != "bank-read":
            groups[row["source"], row["pad"], row["phase"], row["bank"]][row["arm"]] = row
    for row in report["rows"]:
        if row["arm"] not in ("dense", "even", "odd"):
            continue
        key = row["source"], row["pad"], row["phase"], row["bank"]
        old = [tap for tap in row["reads"] if tap["value"] == 0]
        new = [tap for tap in row["reads"] if tap["value"] == 0xff8]
        controls = groups[key]
        marker = row.get("marker_from_issue_qcount")
        reference = controls.get("marker", {}).get("marker_from_issue_qcount")
        old, new = old[-1] if old else None, new[0] if new else None
        comparison = []
        for tap in row["reads"]:
            single = controls.get(f"len-{tap['slot'] + row['pad']}")
            if single is None or "marker_projection_master" not in tap or "tap_cutoff_master" not in single:
                continue
            lo, hi = row["cutoff_open"]
            solo_lo, solo_hi = single["cutoff_open"]
            comparison.append(dict(slot=tap["slot"], single_row=single["index"],
                                   release_overlap=max(lo, solo_lo) <= min(hi, solo_hi),
                                   single_value=single["sample"], train_value=tap["value"]))
        yield dict(row=row["index"], source=key[0], pad=key[1], phase=key[2], bank=key[3], arm=row["arm"],
                   cutoff_open=row["cutoff_open"], actual_phase=row["actual_phase"],
                   marker_minus_control_master=marker[1] - reference[1] if marker and reference else None,
                   last_old=old, first_new=new, isolated_comparison=comparison)


def prefix_pairs(report):
    groups = defaultdict(dict)
    for row in report["rows"]:
        if row["arm"] != "bank-read":
            groups[row["source"], row["pad"], row["phase"], row["bank"]][row["slot"], row["arm"]] = row
    cases = {
        "guards": ("marker",), "target": ("guards",), "len1": ("guards",), "len1-target": ("len1", "target"),
        "len2": ("guards", "len1"), "len2-target": ("len2", "target"), "status2": ("len2",),
        "status2-target": ("status2", "len2-target"), "dry-guards": ("dry",), "dry-len2": ("dry-guards",),
        "dry-len2-target": ("dry-len2",),
    }

    def marker_contrast(row, reference):
        if marker := row.get("marker_from_issue_qcount"):
            if base := reference.get("marker_from_issue_qcount"):
                return dict(close_minus_control=marker[1] - base[1],
                            difference_bracket=[marker[0] - base[1], marker[1] - base[0]])
        return dict(close_minus_control=None, difference_bracket=None)

    for (source, pad, phase, bank), rows in sorted(groups.items()):
        for (target, name), row in sorted(rows.items()):
            baseline = rows.get((0, "dry" if name.startswith("dry-") else "marker"))
            for control in cases.get(name, ()):
                reference = rows.get((0 if control in ("marker", "dry") else target, control))
                if reference is None or baseline is None:
                    continue
                bracket = row["cutoff_open"]
                ref_bracket = reference["cutoff_open"]
                overlap = (max(bracket[0], ref_bracket[0]) <= min(bracket[1], ref_bracket[1])
                           if bracket and ref_bracket and not (row["missed_bank"] or reference["missed_bank"]) else None)
                yield dict(source=source, pad=pad, phase=phase, bank=bank, target_slot=target, arm=name,
                           reference=control, row=row["index"], control_row=reference["index"],
                           actual_phase=row["actual_phase"], control_phase=reference["actual_phase"],
                           cutoff_open=bracket, control_cutoff_open=ref_bracket, release_overlap=overlap,
                           marker_minus_nop_master=marker_contrast(row, baseline)["close_minus_control"],
                           target_read=next((tap for tap in row["reads"] if tap["target"]), None),
                           control_read=next((tap for tap in reference["reads"] if tap["target"]), None),
                           **marker_contrast(row, reference))


def mailbox_passed(mailbox):
    if mailbox is None:
        return True
    kind, *words = mailbox["result"]
    if kind == 1:
        return words == [0, 0, 0]
    value, lo, hi = Struct(">3i").unpack(Struct(">3I").pack(*words))
    return kind == 8 and lo <= value <= hi


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"{report['magic']} /{report['profile']} {report['count']}/{report['expected']} visits, flags {report['errors']:#x}")
    print(f"Clock fits {report['training']} training, {report['models']} after holdout, rate {report['rate_master']} master ticks per opportunity")
    print(f"Largest projected BANK interval {report['max_bank_width_master']} master ticks")
    if report["cutoff_models"]:
        print(f"RI strobe cutoff fits {report['cutoff_training']} training, {report['cutoff_models']} after holdout; "
              f"largest interval {report['max_cutoff_width_master']} master ticks")
    report["pairs"] = list(paired_reads(report)) if report["magic"] == "SRI1" else []
    if report["magic"] == "SPS1":
        report["service_groups"] = list(service_groups(report))
        for group in report["service_groups"]:
            print(group)
    elif report["magic"] == "SRL1":
        report["length_brackets"] = list(length_brackets(report))
        for bracket in report["length_brackets"]:
            print(bracket)
    elif report["magic"] == "SRP1":
        report["prefix_pairs"] = list(prefix_pairs(report))
        for pair in report["prefix_pairs"]:
            print(pair)
    for group in report["pairs"]:
        args_at_open = tuple(group[name] for name in ("offset", "pad", "phase", "bank"))
        print(args_at_open, {name: (f"{arm['value']:#x}", arm['tap']) for name, arm in group["arms"].items()})
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    if args.check and (report["errors"] or report["count"] != report["expected"] or not report["models"] or
                       any(r["errors"] or not r["precise_valid"] for r in report["rows"]) or
                       not mailbox_passed(report["mailbox"])):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
