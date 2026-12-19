#!/usr/bin/env python3
"""Decode the #1434 AI/SP refill and AI reserve comparisons."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rsp_wide_imem import delta
from check_rsp_wide_single import aperture, intersection
from scope_mailbox import decode as mailbox


HEADER = struct.Struct(">17I")
ROW = struct.Struct(">55I")
MODES = ("cpu", "cpu+ai", "cpu+sp", "cpu+ai+sp")
TAPS = ("demand", "sp-cursor", "sp-status", "ai-len", "registers")
RESERVE = {0: "empty", 4: "single-ai", 1: "queued-ai"}
RESERVE_PLAN = tuple((mode, tap) for mode in RESERVE for tap in (0, 3, 4))
RESERVE_SCOUT_LEADS = (0, 2560, 2624, 2688, 2752, 2816, 2944)
RESERVE_LEADS = (0, 384, 768, 1280, 1792, 2048, 2304, 2432, 2560, 2624, 2688, 2752, 2816, 2944)
PLAN = ((0, 0), (1, 0), (2, 0), (3, 0), (2, 1), (3, 1), (2, 2), (3, 2), (1, 3), (3, 3))
LEADS = (0, 384, 2560, 2624, 2688, 2752, 2816, 2944)
ARMS = 2 * len(PLAN) * len(LEADS)


def audio(words):
    lo, hi, status, length, mi = words
    return dict(count=[lo, hi], status=status, length=length, mi=mi)


def decode(raw):
    if raw[:4] == b"ASMB":
        receipt, raw = mailbox(raw)
        if receipt["id"] != 1434 or receipt["parameter"] not in (0x28, 0x38, 0x3c) or receipt["status"]:
            raise ValueError("Expected the #1434 arbiter or AI reserve mailbox")
    reserve = raw[:4] == b"AQR1"
    schedule, leads = (RESERVE_PLAN, RESERVE_LEADS) if reserve else (PLAN, LEADS)
    if reserve and len(raw) == HEADER.size + 2 * len(RESERVE_PLAN) * len(RESERVE_SCOUT_LEADS) * ROW.size:
        leads = RESERVE_SCOUT_LEADS
    arms = len(schedule) * len(leads) * (1 if reserve else 2)
    if len(raw) != HEADER.size + 2 * arms * ROW.size or (not reserve and raw[:4] != b"WIA1"):
        raise ValueError("Invalid #1434 arbiter packet size or magic")
    (_, stride, planned, done, failed, code, access_pc, demand, victim,
     source, length, local, pcm0, pcm1, next_pcm, pcm_bytes, rate) = HEADER.unpack_from(raw)
    if (stride != ROW.size or planned != 2 * arms or done > planned or code & 31
            or not code <= access_pc < code + 0x1000 or access_pc & 3
            or (demand, victim, source, length, local) != (0x276a40, 0x570a40, 0x270330, 0xf80, 0x1080)
            or (pcm0, pcm1, next_pcm, pcm_bytes, rate) != (0x275800, 0x276800, 0x275000, 512, 1520)):
        raise ValueError("Unexpected WIA1 layout")
    rows = []
    for index in range(done):
        words = ROW.unpack_from(raw, HEADER.size + index * stride)
        visit, placement, lead, mode, tap, flags = words[:6]
        want_visit, arm = divmod(index, arms)
        if want_visit:
            arm = arms - 1 - arm
        plan, tap_id = divmod(arm, len(schedule))
        want_place, gate = divmod(plan, len(leads))
        if (visit, placement, lead, (mode, tap)) != (want_visit, 1 if reserve else want_place, leads[gate], schedule[tap_id]):
            raise ValueError(f"Unexpected WIA1 row order at {index}")

        previous, line = words[6:8]
        beam, release, offer, access = (list(words[i:i + 2]) for i in (8, 10, 12, 14))
        value, irq_lo, irq_hi, cause, tag_before, tag_after = words[16:22]
        late_fields = ("before", "mem", "dram", "rd_len", "wr_len", "after", "mi", "pc")
        final_fields = ("sp", "mi", "ack_mi", "work", "imem_hash", "source_hash", "resident_hash", "guards")
        row = dict(index=index, visit=visit, placement=placement, lead=lead, mode=(RESERVE if reserve else MODES)[mode],
                   tap=TAPS[tap], flags=flags, value=value, previous_line=previous, line=line,
                   beam=beam, release=release, offer=offer, queued_offer=list(words[22:24]), access=access,
                   irq=[irq_lo, irq_hi], cause=cause, tag_before=tag_before, tag_after=tag_after,
                   before_offer=audio(words[24:29]), observed=audio(words[29:34]),
                   initial=dict(zip(("dram", "mem", "rd_len"), words[34:37], strict=True)),
                   late_count=list(words[37:39]),
                   late=dict(zip(late_fields, words[39:47], strict=True)),
                   final=dict(zip(final_fields, words[47:55], strict=True)))
        if line & 0x3fe == 192:
            row.update(
                count=delta(access[1], access[0]),
                release_age=aperture(*release, beam),
                opening=aperture(access[0], access[0], beam),
                opening_from_release=aperture(access[0], access[0], release),
                offer_age=aperture(*offer, beam),
                queued_offer_age=aperture(*row["queued_offer"], beam),
                opening_from_offer=aperture(access[0], access[0], offer),
            )
        if tap == 1:
            row["sp_bytes"] = value - source if value != row["initial"]["dram"] else None
        if tap == 2:
            row["sp_busy"] = bool(value & 4)
        rows.append(row)
    return dict(magic=raw[:4].decode(), sha256=sha256(raw).hexdigest(), trials=planned, completed=done, failed=failed,
                code=code, access_pc=access_pc, demand=demand, victim=victim, source=source,
                length=length, local=local, pcm=[pcm0, pcm1], next_pcm=next_pcm,
                pcm_bytes=pcm_bytes, rate=rate, rows=rows)


def cohort_key(row):
    return row["visit"], row["placement"], row["lead"]


def common_opening(rows):
    fields = ("release_age", "opening", "opening_from_release")
    phase = {field: intersection(rows, field) for field in fields}
    offered = [row for row in rows if row["lead"] and "ai" in row["mode"]]
    if offered:
        fields = ("offer_age", "opening_from_offer")
        if all(row["mode"] not in RESERVE.values() for row in offered):
            fields += ("queued_offer_age",)
        for field in fields:
            phase[field] = intersection(offered, field)
    return phase


def matched(phase):
    return all(span is not None for span in phase.values())


def contrasts(capture):
    groups = defaultdict(dict)
    for row in capture["rows"]:
        groups[cohort_key(row)][row["mode"], row["tap"]] = row
    comparisons = []
    for k, group in groups.items():
        demand = [group.get((mode, "demand")) for mode in MODES]
        if any(row is None or row["flags"] or "count" not in row for row in demand):
            continue
        cpu, a, sp, all_three = (row["count"] for row in demand)
        phase = common_opening(demand)
        witnesses = []
        for (mode, tap), witness in group.items():
            if tap == "demand" or witness["flags"]:
                continue
            opening = common_opening([group[mode, "demand"], witness])
            witnesses.append(dict(index=witness["index"], phase_match=matched(opening), phase=opening))
        combo = [group.get(("cpu+ai+sp", tap)) for tap in ("sp-cursor", "sp-status", "ai-len")]
        combined = None
        if all(row is not None and not row["flags"] for row in combo):
            cursor, status, length = combo
            sp_active = status["sp_busy"] and cursor["sp_bytes"] is not None and 0 < cursor["sp_bytes"] < capture["length"]
            combined_phase = common_opening([*demand, *combo])
            combined = dict(phase=combined_phase, phase_match=matched(combined_phase), sp_active=sp_active,
                            sp_bytes=cursor["sp_bytes"], ai_length=length["value"],
                            ai_initial_length=length["before_offer"]["length"])
        comparisons.append(dict(
            visit=k[0], placement=k[1], lead=k[2], rows=[row["index"] for row in demand],
            absolute=[cpu, a, sp, all_three], a_minus_cpu=a - cpu, sp_minus_cpu=sp - cpu,
            all_minus_cpu=all_three - cpu, excess_over_additive=all_three - a - sp + cpu,
            phase_match=matched(phase), phase=phase, witnesses=witnesses, combined_taps=combined,
        ))
    return comparisons


def reserve_contrasts(capture):
    groups = defaultdict(dict)
    for row in capture["rows"]:
        if not row["flags"] and "count" in row:
            groups[cohort_key(row)][row["mode"], row["tap"]] = row
    result = []
    for (visit, _, lead), group in sorted(groups.items()):
        modes = tuple(RESERVE.values())
        try:
            demand = [group[mode, "demand"] for mode in modes]
            length = [group[mode, "ai-len"] for mode in modes]
            dry = [group[mode, "registers"] for mode in modes]
        except KeyError:
            continue
        empty, single, queued = (r["count"] for r in demand)
        demand_phase = common_opening(demand)
        # An equal public LEN at a matching opening is a progression
        # control. It does not give an individual AI fetch timestamp.
        length_phase = common_opening([*demand, *length])
        result.append(dict(visit=visit, lead=lead, demand_phase=demand_phase, length_phase=length_phase,
                           demand_matched=matched(demand_phase), length_matched=matched(length_phase),
                           rows=[r["index"] for r in demand + length + dry],
                           length=[r["value"] for r in length],
                           post_length=[r["observed"]["length"] for r in demand],
                           same_active_length=length[1]["value"] == length[2]["value"],
                           absolute=[empty, single, queued], single_minus_empty=single-empty,
                           queued_minus_empty=queued-empty, queued_minus_single=queued-single))
    return result


def reserve_transitions(capture):
    groups = defaultdict(list)
    for row in capture["rows"]:
        if (row["mode"] != "empty" and row["tap"] == "ai-len" and row["lead"] and
                not row["flags"] and "opening_from_offer" in row):
            groups[row["visit"], row["mode"]].append(row)
    changes = []
    for (visit, mode), rows in sorted(groups.items()):
        ordered = sorted(rows, key=lambda row: row["lead"])
        for a, b in zip(ordered, ordered[1:]):
            if a["value"] != b["value"]:
                changes.append(dict(visit=visit, mode=mode, rows=[a["index"], b["index"]],
                                    length=[a["value"], b["value"]],
                                    sampled_age=[a["opening_from_offer"], b["opening_from_offer"]]))
    return changes


def absolute_bands(capture):
    groups = defaultdict(list)
    for row in capture["rows"]:
        if row["tap"] == "demand" and "count" in row:
            groups[row["placement"], row["lead"], row["mode"]].append(row)
    return [dict(placement=placement, lead=lead, mode=mode,
                 count=[min(row["count"] for row in group), max(row["count"] for row in group)],
                 visits=len(group), flagged=sum(bool(row["flags"]) for row in group))
            for (placement, lead, mode), group in groups.items()]


def placement_contrasts(capture, cohorts):
    near = {(row["visit"], row["lead"]): row for row in cohorts if row["placement"] == 1}
    by_index = {row["index"]: row for row in capture["rows"]}
    pairs = []
    for far in (row for row in cohorts if row["placement"] == 0):
        local = near.get((far["visit"], far["lead"]))
        if local is None:
            continue
        rows = [by_index[i] for i in (far["rows"] + local["rows"])]
        phase = common_opening(rows)
        pairs.append(dict(visit=far["visit"], lead=far["lead"], phase=phase, phase_match=matched(phase),
                          near_minus_far=[b - a for a, b in zip(far["absolute"], local["absolute"], strict=True)],
                          excess_over_additive=local["excess_over_additive"] - far["excess_over_additive"]))
    return pairs


def cross_capture(current, reference):
    index = {(cohort_key(row), row["mode"], row["tap"]): row for row in reference["rows"]}
    matches = []
    for row in current["rows"]:
        prior = index.get((cohort_key(row), row["mode"], row["tap"]))
        if not prior or "count" not in row or "count" not in prior or row["flags"] or prior["flags"]:
            continue
        phase = common_opening([row, prior])
        matches.append(dict(current=row["index"], reference=prior["index"],
                            count=row["count"] - prior["count"], phase_match=matched(phase), phase=phase))
    return dict(reference=reference["sha256"], signed=matches)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="Require the guest verdict and all planned visits")
    args = parser.parse_args()
    capture = decode(args.packet.read_bytes())
    reserve = capture["magic"] == "AQR1"
    capture["contrasts"] = reserve_contrasts(capture) if reserve else contrasts(capture)
    capture["absolute_bands"] = absolute_bands(capture)
    if reserve:
        capture["length_transitions"] = reserve_transitions(capture)
    else:
        capture["placement_contrasts"] = placement_contrasts(capture, capture["contrasts"])
    capture["capture_minus_reference"] = [
        cross_capture(capture, decode(path.read_bytes())) for path in args.reference
    ]
    print(json.dumps(capture, indent=2))
    return int(args.check and (capture["failed"] or capture["completed"] != capture["trials"]))


if __name__ == "__main__":
    raise SystemExit(main())
