#!/usr/bin/env python3
"""Decode MRG1 and MRP1 installed-register, local, and sham apertures."""

import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">46I")
HEADER_V3 = Struct(">47I")
ROWS = {1: Struct(">27I"), 2: Struct(">29I"), 3: Struct(">31I")}
ISSUERS = ("dmem", "imem", "cached")
ARMS = ("mode", "type", "manufacturer", "local", "sham", "local-ungated", "sham-ungated")
PAIR_ARMS = ("sham", "mode-first", "mode-second", "mode-both", "local-first", "local-second",
             "local-both", "sham-ungated", "local-ungated", "type-lw", "type-lwu", "local-lwu",
             "type-lw-ungated", "type-lwu-ungated", "local-lwu-ungated",
             "type-lbu-hi", "type-lbu-lo", "type-lhu-hi", "type-lhu-lo",
             "local-lbu-hi", "local-lbu-lo", "local-lhu-hi", "local-lhu-lo")
STATE = ("sp", "pc", "full", "busy", "dpc", "vi", "h_start", "ai_ctl", "ai_len",
         "ai_status", "pi", "si", "ri_mode", "ri_select", "refresh", "mi")


def delta(end, start):
    return (end - start) & 0xffffffff


def taps_half(interval, clocks):
    half = interval - clocks // 2
    return half if half in (0, 1) else None


def decode_row(w, anchor, origin_known, version, arms):
    issuer, step, gap, arm, target, lo, hi, lead, bank_lo, bank_hi, bank = w[:11]
    first_open, middle, opening, first, first_tail, second, second_tail, ordered = w[11:19]
    first_value, second_value, mi, guard = w[19:23]
    rest = 25 if version >= 2 else 23
    local, mi_before, mi_after, flags = w[rest:rest + 4]
    release = w[23:25] if version >= 2 else None
    release_half = taps_half(delta(release[1], release[0]), 3) if release else None
    release_phase = ((2 * delta(release[0], anchor) + release_half) % 6
                     if release_half is not None else None)

    # Only the cached path has independently specified CPU-clock spacing.
    # Keep the full SP fetch triplet as the measured phase witness.
    opening_taps = [delta(middle, first_open), delta(opening, middle)]
    half = None
    if ISSUERS[issuer] == "cached" and sum(opening_taps) == 4:
        half = taps_half(opening_taps[0], 3)
    phase = (2 * delta(opening, anchor) + half) % 6 if origin_known and half is not None else None
    return dict(issuer=ISSUERS[issuer], step=step, gap=gap, arm=arms[arm], flags=flags, target=target,
                outer=[lo, hi], lead=lead, bank=[bank_lo, bank_hi, bank],
                bank_age=[delta(opening, bank_hi), delta(opening, bank_lo)],
                opening=[first_open, middle, opening], first=[first, first_tail],
                second=[second, second_tail], ordered=ordered,
                phase=phase, half=half, opening_taps=opening_taps, release=release,
                release_half=release_half, release_phase=release_phase,
                values=[first_value, second_value], mi=[mi_before, mi, mi_after], guard=guard, local=local,
                **({"upper_words": w[29:31]} if version == 3 else {}),
                count=dict(first=delta(first, opening), pair=delta(second, opening),
                           second_segment=delta(second, first), restore=delta(ordered, second)))


def contrasts(rows, paired):
    cases = {(r["issuer"], r["step"], r["gap"], r["arm"]): r for r in rows}
    result = []
    for key, treatment in cases.items():
        issuer, step, gap, arm = key
        if paired:
            control_names = ("sham",) if arm != "sham" else ("sham-ungated",)
            if arm == "local-both":
                control_names += ("local-ungated",)
            if arm.startswith(("type-lbu", "type-lhu")):
                control_names += ("type-lw", "local" + arm[4:])
            if arm.startswith(("local-lbu", "local-lhu")):
                control_names += ("local-both",)
            control_names += {
                "type-lwu": ("type-lw", "local-lwu"),
                "type-lw-ungated": ("type-lw", "local-ungated", "sham-ungated"),
                "type-lwu-ungated": ("type-lw-ungated", "type-lwu", "local-lwu-ungated", "sham-ungated"),
                "local-lwu": ("local-both",),
                "local-lwu-ungated": ("local-ungated",),
            }.get(arm, ())
        else:
            control_names = {
                "mode": ("local", "sham"), "type": ("mode", "sham"),
                "manufacturer": ("mode", "sham"), "local": ("local-ungated", "sham"),
                "sham": ("sham-ungated",),
            }.get(arm, ())
        controls = [(issuer, step, gap, name) for name in control_names]
        if gap:
            controls.append((issuer, step, 0, arm))
        for peer in controls:
            if peer not in cases:
                continue
            control = cases[peer]
            lower = max(treatment["bank_age"][0], control["bank_age"][0])
            upper = min(treatment["bank_age"][1], control["bank_age"][1])
            phase = treatment["phase"]
            result.append(dict(treatment=key, control=peer,
                               bank_overlap=[lower, upper] if lower <= upper else None,
                               same_opening_taps=treatment["opening_taps"] == control["opening_taps"],
                               phase_match=phase is not None and phase == control["phase"],
                               release_match=treatment["release_phase"] is not None
                               and treatment["release_phase"] == control["release_phase"],
                               count={k: v - control["count"][k] for k, v in treatment["count"].items()}))
    return result


def interactions(rows):
    cohorts = {}
    for r in rows:
        cohorts.setdefault((r["issuer"], r["step"], r["gap"]), {})[r["arm"]] = r
    result = []
    for cohort, arms in cohorts.items():
        for device in ("mode", "local"):
            names = ("sham", f"{device}-first", f"{device}-second", f"{device}-both")
            if not all(name in arms for name in names):
                continue
            quartet = [arms[name] for name in names]
            lower = max(r["bank_age"][0] for r in quartet)
            upper = min(r["bank_age"][1] for r in quartet)
            result.append(dict(cohort=cohort, device=device,
                               bank_overlap=[lower, upper] if lower <= upper else None,
                               release_match=len({r["release_phase"] for r in quartet}) == 1,
                               matching_openings=len({(r["phase"], *r["opening_taps"]) for r in quartet}) == 1,
                               count={k: quartet[3]["count"][k] - quartet[2]["count"][k]
                                         - quartet[1]["count"][k] + quartet[0]["count"][k]
                                      for k in quartet[0]["count"]}))
    return result


def packet_size(raw):
    _, version, _, _, _, visits = HEADER.unpack_from(raw)[:6]
    if version not in ROWS:
        raise ValueError("unknown register packet version")
    return (HEADER_V3 if version == 3 else HEADER).size + visits * ROWS[version].size


def decode(raw):
    h = HEADER.unpack_from(raw)
    magic, version, profile, flags, expected, visits, origin, known = h[:8]
    paired = magic == 0x4d525031
    if (magic not in (0x4d524731, 0x4d525031) or version not in ROWS
            or (paired and version != 3) or profile not in ((0, 4, 5) if paired else (0, 2, 3))
            or known > 1):
        raise ValueError("invalid MRG1 header")
    arms = PAIR_ARMS if paired else ARMS
    count = (3 * 6 * 2 * len(arms) if profile else 3 * (len(arms) + 9)) if paired else (
        3 * 6 * 4 * len(arms) if profile else 2 * 2 * len(arms))
    row = ROWS[version]
    header = HEADER_V3 if version == 3 else HEADER
    if expected != count or visits > expected or len(raw) != header.size + visits * row.size:
        raise ValueError("invalid MRG1 packet size or visit count")
    rows = [decode_row(w, origin, bool(known), version, arms) for w in row.iter_unpack(raw[header.size:])]
    return dict(version=version, profile=profile, flags=flags, expected=expected, visits=visits,
                origin=origin if known else None, phase_anchor=origin,
                reference=h[8:11], final=h[11:14],
                before=dict(zip(STATE, h[14:30], strict=True)), after=dict(zip(STATE, h[30:], strict=True)),
                rows=rows, signed=contrasts(rows, paired),
                **({"interactions": interactions(rows), "closed_type": header.unpack_from(raw)[46]} if paired else {}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if raw.startswith(b"MRD1"):
        from check_sp_mode_read import decode as decode_legacy
        legacy = decode_legacy(raw)
        report = legacy.get("register_pairs") or legacy["register_gaps"]
    else:
        report = decode(raw)
    report["mailbox"] = mailbox
    print(json.dumps(report, indent=2))
    return int(report["flags"] != 0 or report["visits"] != report["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
