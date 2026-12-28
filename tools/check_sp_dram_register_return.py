#!/usr/bin/env python3
"""Decode MRG1 paired installed-register, local, and sham apertures."""

import argparse
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">46I")
ROWS = {1: Struct(">27I"), 2: Struct(">29I")}
ISSUERS = ("dmem", "imem", "cached")
ARMS = ("mode", "type", "manufacturer", "local", "sham", "local-ungated", "sham-ungated")
STATE = ("sp", "pc", "full", "busy", "dpc", "vi", "h_start", "ai_ctl", "ai_len",
         "ai_status", "pi", "si", "ri_mode", "ri_select", "refresh", "mi")


def delta(end, start):
    return (end - start) & 0xffffffff


def taps_half(interval, clocks):
    half = interval - clocks // 2
    return half if half in (0, 1) else None


def decode_row(w, anchor, origin_known, version):
    issuer, step, gap, arm, target, lo, hi, lead, bank_lo, bank_hi, bank = w[:11]
    first_open, middle, opening, first, first_tail, second, second_tail, ordered = w[11:19]
    first_value, second_value, mi, guard = w[19:23]
    local, mi_before, mi_after, flags = w[-4:]
    release = w[23:25] if version == 2 else None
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
    return dict(issuer=ISSUERS[issuer], step=step, gap=gap, arm=ARMS[arm], flags=flags, target=target,
                outer=[lo, hi], lead=lead, bank=[bank_lo, bank_hi, bank],
                bank_age=[delta(opening, bank_hi), delta(opening, bank_lo)],
                opening=[first_open, middle, opening], first=[first, first_tail],
                second=[second, second_tail], ordered=ordered,
                phase=phase, half=half, opening_taps=opening_taps, release=release,
                release_half=release_half, release_phase=release_phase,
                values=[first_value, second_value], mi=[mi_before, mi, mi_after], guard=guard, local=local,
                count=dict(first=delta(first, opening), pair=delta(second, opening),
                           second_segment=delta(second, first), restore=delta(ordered, second)))


def contrasts(rows):
    cases = {(r["issuer"], r["step"], r["gap"], r["arm"]): r for r in rows}
    result = []
    for key, treatment in cases.items():
        issuer, step, gap, arm = key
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


def decode(raw):
    h = HEADER.unpack_from(raw)
    magic, version, profile, flags, expected, visits, origin, known = h[:8]
    if magic != 0x4d524731 or version not in ROWS or profile not in (0, 2, 3) or known > 1:
        raise ValueError("invalid MRG1 header")
    count = 3 * 6 * 4 * len(ARMS) if profile else 2 * 2 * len(ARMS)
    row = ROWS[version]
    if expected != count or visits > expected or len(raw) != HEADER.size + visits * row.size:
        raise ValueError("invalid MRG1 packet size or visit count")
    rows = [decode_row(w, origin, bool(known), version) for w in row.iter_unpack(raw[HEADER.size:])]
    return dict(version=version, profile=profile, flags=flags, expected=expected, visits=visits,
                origin=origin if known else None, phase_anchor=origin,
                reference=h[8:11], final=h[11:14],
                before=dict(zip(STATE, h[14:30], strict=True)), after=dict(zip(STATE, h[30:], strict=True)),
                rows=rows, signed=contrasts(rows))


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
        report = decode_legacy(raw)["register_gaps"]
    else:
        report = decode(raw)
    report["mailbox"] = mailbox
    print(json.dumps(report, indent=2))
    return int(report["flags"] != 0 or report["visits"] != report["expected"])


if __name__ == "__main__":
    raise SystemExit(main())
