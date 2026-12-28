#!/usr/bin/env python3
"""Decode #1286 and #4010 PWS1 posted-store turns near two locked-window loads."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s43I")
ROW = Struct(">IIii36I")
ARMS = ("nop", "imem", "dmem", "after-imem", "after-dmem")
PHASES, GAPS = 6, 6
TOTAL = GAPS * len(ARMS) * PHASES
PROFILES = (5, 6)
LEGACY_POSITION_PROFILES = (7, 8)
POSITION_PROFILES = (0x0B, 0x0C)
RESIDUE_PROFILES = (9, 10)
CUT_PROFILES = (0x0D, 0x0E)
REGISTER_PROFILES = (0x15, 0x16)
POSITIONS = range(-1, GAPS + 1)
POSITION_ARMS = (
    ("nop", None),
    *((bank, slot) for bank in ("dmem", "imem") for slot in POSITIONS),
    *(("rdram", slot) for slot in (-1, 0, 3, 4, 5, GAPS)),
)
POSITION_TOTAL = len(POSITION_ARMS) * PHASES
RESIDUE_ARMS = (("nop", None), *((bank, slot) for bank in ("dmem", "imem") for slot in (1, 2, 3)),
                ("rdram", 0), ("rdram", 3))
RESIDUE_BLOCK = (
    *((arm, slot, phase) for arm, slot in RESIDUE_ARMS for phase in range(PHASES)),
    *((bank, -1, 0) for bank in ("dmem", "imem")),
)
REHEARSAL_BLOCK = (
    *(("nop", None, phase) for phase in range(PHASES)),
    *((bank, slot, 0) for bank in ("dmem", "imem") for slot in (-1, 2, 3)),
)
RESIDUE_CASES = (
    *((arm, slot, phase, 0, late) for late in (False, True) for arm, slot, phase in RESIDUE_BLOCK),
    *((arm, slot, phase, delay, False) for delay in range(1, 6) for arm, slot, phase in REHEARSAL_BLOCK),
)
RESIDUE_TOTAL = len(RESIDUE_CASES)
DEFAULT_PROFILES = (0, 1, 2)
DEFAULT_ARMS = (("nop", None), *((bank, slot) for bank in ("dmem", "imem") for slot in (1, 3)),
                ("rdram", 0), ("rdram", 3))
DEFAULT_TOTAL = len(DEFAULT_ARMS) * PHASES
CUT_CASES = (
    *((arm, slot, phase) for arm, slots in (("nop", (1, 2, 3)), ("dmem", (1, 2, 3)),
                                           ("imem", (1, 2, 3)), ("rdram", (0, 1, 2, 3)))
      for slot in slots for phase in range(PHASES)),
    *((arm, slot, 0) for arm in ("nop", "dmem", "imem") for slot in (-2, -1)),
)
CUT_TOTAL = len(CUT_CASES)
REGISTER_SLOTS = (-1, 1, 2, 3, 4, 5, GAPS)
REGISTER_TARGETS = {"dmem": 0xA4000A00, "vi-intr": 0xA440000C, "sp-pc": 0xA4080000}
REGISTER_CASES = (
    *(("nop", None, phase, False) for phase in range(PHASES)),
    *((arm, slot, phase, False) for arm in REGISTER_TARGETS for slot in REGISTER_SLOTS for phase in range(PHASES)),
    *((arm, slot, 0, True) for arm in ("vi-intr", "sp-pc") for slot in REGISTER_SLOTS),
)
REGISTER_TOTAL = len(REGISTER_CASES)
REGISTER_STATE = Struct(">6I")
POSITION_HEADER = Struct(">9I")
RCP_ORIGIN = Struct(">I")
POSITION_WORDS = Struct(">3I")
PI_SAMPLE = Struct(">15I")
PI_SWEEP_BYTES = RCP_ORIGIN.size + PHASES * PI_SAMPLE.size
MASK = 0xFFFFFFFF
BANKS = ((0x37EAB552, 0x79318F26, 0xC94A174E), (0xA9C54163, 0xD60259C8, 0x27B193DE))
RDRAM = (0xB8F0DB13, 0x426F5E9B, 0xF9436005)
MARK = 0x5A91D3C7


def residue_blocks(rows):
    blocks = []
    for late, delay in ((False, 0), (True, 0), *((False, clocks) for clocks in range(1, 6))):
        visits = [row for row in rows if row["late"] == late and row["delay"] == delay]
        boundary = sorted((row for row in visits if not row["timing_scored"]),
                          key=lambda row: (row["arm"], row["slot"], row["phase"]))
        blocks.append(dict(late=late, delay=delay, visits=len(visits),
                           anchor_issue_phases=sorted({r["anchor_issue_phase"] for r in visits}),
                           anchor_close_phases=sorted({r["anchor_rcp_phase"] for r in visits}),
                           anchor_grid=sorted({r["anchor_grid"] for r in visits}),
                           ri_banks=sorted({(r["ri"][0] >> 16) & 1 for r in visits}),
                           boundary_vector=[(r["arm"], r["slot"], r["phase"], r.get("contrast")) for r in boundary]))
    return blocks


def half(taps):
    return ((taps[1] - taps[0]) & MASK) - 1


def valid(taps):
    return half(taps) in (0, 1) and ((taps[2] - taps[0]) & MASK) == 3


def between(a, i, b, j):
    return 2 * ((b[j] - a[i]) & MASK) + half(b) - half(a)


def position_profiles(profile):
    return LEGACY_POSITION_PROFILES if profile in LEGACY_POSITION_PROFILES else POSITION_PROFILES


def pi_sweep(data, origin):
    status, = RCP_ORIGIN.unpack_from(data)
    rows = []
    for phase, sample in enumerate(PI_SAMPLE.iter_unpack(data[RCP_ORIGIN.size:])):
        a, b, c, d = ((sample[i + 1] - sample[i]) & MASK for i in (0, 1, 3, 4))
        measured = 2 * ((sample[3] - sample[2]) & MASK) + c - a
        relative = (2 * ((sample[2] - origin) & MASK) + a - 1) % PHASES
        ok = (not status & 3 and a in (1, 2) and a + b == 4 and b in (2, 3)
              and c in (1, 2) and c + d == 3
              and sample[7] and (sample[7] - sample[6]) & MASK <= 96
              and (sample[8] ^ sample[9]) == 0x10000 and sample[8] & 0x20000
              and sample[11] == 0x624EA18B and sample[12] == sample[13] == status
              and 2 * (sample[2] % 3) + a - 1 == phase
              and measured == 27 + (relative % 3 == 0))
        rows.append(dict(phase=phase, relative=relative, clocks=measured, ok=bool(ok), sample=sample))
    slow = [r for r in rows if r["clocks"] == 28]
    origin_count = None
    if len(slow) == 2 and slow[1]["phase"] - slow[0]["phase"] == 3:
        origin_count = next(r["sample"][2] for r in slow if not r["phase"] % 2)
    return dict(status=status, origin_count=origin_count, rows=rows)


def cut_contrast(arm, slot, residue):
    if arm == "nop":
        return 0
    if slot == 3:
        return 18 if arm == "rdram" else 6
    if (arm, slot) == ("rdram", 0):
        return 12
    if arm != "rdram" and slot == 1:
        return 0
    if residue == 1:
        return None
    if arm == "rdram":
        return 18
    return 6 if slot == -1 or residue == 2 else 0


def register_contrast(arm, slot, phase, residue):
    if arm == "nop" or slot in (1, GAPS):
        return 0
    if slot == 2 or (slot == -1 and phase == 0):
        return None if residue == 1 else 6 if residue == 2 else 0
    return 6


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["status"] != 0 or mailbox["raw_magic"] != "PWS1":
            raise ValueError("Expected a completed PWS1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PWS1 header")
    magic, version, profile, count, flags, elapsed, code, first, store, slots, drain, *state = HEADER.unpack_from(data)
    position = version >= 3
    residue = version == 5
    compact = version == 6
    cuts = version == 7
    registers = version == 8
    rehearsed = residue or compact or cuts or registers
    total = (REGISTER_TOTAL if registers else CUT_TOTAL if cuts else DEFAULT_TOTAL if compact else RESIDUE_TOTAL if residue
             else POSITION_TOTAL if position else TOTAL)
    profiles = (REGISTER_PROFILES if registers else CUT_PROFILES if cuts else DEFAULT_PROFILES if compact else RESIDUE_PROFILES if residue
                else position_profiles(profile) if position else PROFILES)
    rows_end = HEADER.size + count * ROW.size
    words_start = rows_end + (POSITION_HEADER.size if position else 0) + (RCP_ORIGIN.size if version >= 4 else 0)
    words_end = words_start + (count * POSITION_WORDS.size if position else 0)
    pi_start = words_end + (RCP_ORIGIN.size + count * POSITION_WORDS.size if rehearsed else 0)
    register_start = pi_start + (2 * PI_SWEEP_BYTES if cuts or registers else 0)
    packet_size = register_start + (2 * (1 + count) * REGISTER_STATE.size if registers else 0)
    if (magic != b"PWS1" or version not in (1, 2, 3, 4, 5, 6, 7, 8) or profile not in profiles or count > total
            or len(data) != packet_size or mailbox and (
                mailbox["id"], mailbox["parameter"]) != (4010 if compact else 1286, profile)):
        raise ValueError("Incorrect PWS1 layout or selector")
    layout = None
    if position:
        before, second, rdram, *saved = POSITION_HEADER.unpack_from(data, rows_end)
        layout = dict(before_pc=before, second_pc=second, rdram_address=rdram,
                      original=saved[:3], restored=saved[3:])
        if version >= 4:
            layout["rcp_origin"], = RCP_ORIGIN.unpack_from(data, rows_end + POSITION_HEADER.size)
        if rehearsed:
            layout["rcp_origin_after"], = RCP_ORIGIN.unpack_from(data, words_end)
        if cuts or registers:
            layout["pi"] = [pi_sweep(data[pi_start:pi_start + PI_SWEEP_BYTES], layout["rcp_origin"]),
                            pi_sweep(data[pi_start + PI_SWEEP_BYTES:register_start], layout["rcp_origin_after"])]
        if registers:
            layout["register_original"] = REGISTER_STATE.unpack_from(data, register_start)
            layout["register_restored"] = REGISTER_STATE.unpack_from(data, register_start + REGISTER_STATE.size)
    rows = []
    for i, raw in enumerate(ROW.iter_unpack(data[HEADER.size:rows_end])):
        cell, errors, clocks, contrast = raw[:4]
        if cell != (total - 1 - i if profile == profiles[-1] else i):
            raise ValueError(f"Unexpected PWS1 cell {cell} at row {i}")
        phase, delay, late = cell % PHASES, 0, False
        if registers:
            arm, slot, phase, marker = REGISTER_CASES[cell]
            gap = GAPS
        elif cuts:
            arm, slot, phase = CUT_CASES[cell]
            gap = GAPS
        elif residue:
            arm, slot, phase, delay, late = RESIDUE_CASES[cell]
            gap = GAPS
        elif position:
            arm, slot = (DEFAULT_ARMS if compact else POSITION_ARMS)[cell // PHASES]
            gap = GAPS
        else:
            gap, arm = cell // (len(ARMS) * PHASES), ARMS[cell // PHASES % len(ARMS)]
        pre, pre_mi, quiet = raw[10:13]
        anchor_open, anchor_close, anchor_value = raw[13:16], raw[16:19], raw[19]
        opening, closing = raw[20:23], raw[23:26]
        witness, beam, first_nonzero, second_nonzero, post, post_mi, end = raw[26:33]
        line0, line1, ri_before, ri_start, ri_after, ri_end, odd = raw[33:]
        offset = between(anchor_close, 0, opening, 2)
        pre_cut = cuts and slot < 0
        phase_ok = (all(valid(t) for t in (anchor_open, anchor_close, opening, closing))
                    and offset + position == 1152 + phase and odd == phase % 2
                    and ((anchor_open[2] - quiet) & MASK) >= 8192
                    and ((anchor_close[0] - anchor_open[2]) & MASK) <= 2048
                    and ((closing[0] - opening[2]) & MASK) <= 1024
                    and ((end - closing[2]) & MASK) <= 512 and between(opening, 2, closing, 0) == clocks)
        age = 600 if late else 256
        clear = (0 < ((line1 - line0) & MASK) <= (96 if registers else 48) and ((ri_start - line1) & MASK) >= age
                 and ((ri_end - line0) & MASK) <= 2979 - 128 and ((ri_end - closing[2]) & MASK) <= 128
                 and ri_before == ri_after and ri_before & 0x20000 and (not registers or ri_before & 0x10000))
        rows.append(dict(cell=cell, gap=gap, arm=arm, phase=phase, offset=offset, half=half(opening),
                         phase_ok=bool(phase_ok), clear=bool(clear), clocks=clocks, guest_contrast=contrast,
                         flags=errors, banks=raw[4:10], witness=(first_nonzero, second_nonzero, witness),
                         anchor_open=anchor_open, anchor_close=anchor_close, anchor_value=anchor_value,
                         opening=opening, closing=closing, line=(line0, line1), ri=(ri_before, ri_after),
                         ri_start=ri_start, ri_end=ri_end, elapsed_after_line=(ri_end - line0) & MASK,
                         quiet=quiet, end=end, si=(pre, post), mi=(pre_mi, post_mi)))
        if position:
            destination = {**REGISTER_TARGETS, "imem": 0xA4001A00, "rdram": layout["rdram_address"]}
            rows[-1].update(slot=slot, nominal_first_offset=offset + 2 + pre_cut,
                            store_address=destination.get(arm),
                            store_pc=({-2: first - 8, -1: before, GAPS: drain}.get(slot, store + 4 * slot)
                                      if arm != "nop" else None),
                            rdram=POSITION_WORDS.unpack_from(data, words_start + i * POSITION_WORDS.size))
            if version >= 4:
                rows[-1]["anchor_rcp_phase"] = (2 * ((anchor_close[0] - layout["rcp_origin"]) & MASK)
                                               + half(anchor_close)) % 6
                rows[-1]["timing_scored"] = arm not in ("dmem", "imem") or (
                    slot != 2 and (slot != -1 or phase != 0))
            if compact:
                excess = (12 if slot == 0 else 18) if arm == "rdram" else 6 if slot == 3 else 0
                rows[-1].update(expected_clocks=722 - phase + excess, expected_contrast=excess)
            if cuts or registers:
                residue_class = rows[-1]["anchor_rcp_phase"] % 3
                excess = (register_contrast(arm, slot, phase, residue_class) if registers
                          else cut_contrast(arm, slot, residue_class))
                pi_origin = layout["pi"][0]["origin_count"]
                pi_phase = ((2 * ((anchor_close[0] - pi_origin) & MASK) + half(anchor_close)) % 6
                            if pi_origin is not None else None)
                rows[-1].update(timing_scored=excess is not None,
                                anchor_pi_phase=pi_phase,
                                expected_clocks=722 - phase + excess if excess is not None else None,
                                expected_contrast=excess)
            if registers:
                start = register_start + 2 * (1 + i) * REGISTER_STATE.size
                rows[-1].update(marker=marker, register_before=REGISTER_STATE.unpack_from(data, start),
                                register_after=REGISTER_STATE.unpack_from(data, start + REGISTER_STATE.size),
                                opening_rcp_phase=(2 * ((opening[2] - layout["rcp_origin"]) & MASK)
                                                   + half(opening)) % 6)
            if rehearsed:
                stamp = POSITION_WORDS.unpack_from(data, words_end + RCP_ORIGIN.size + i * POSITION_WORDS.size)
                stamps_ok = valid(stamp) and between(stamp, 2, anchor_open, 0) == 10 + delay
                rows[-1].update(
                    delay=delay, late=late, beam=beam, rehearsal=stamp, anchor_runway=between(stamp, 2, anchor_open, 0),
                    measured_clocks=between(opening, 2, closing, 0),
                    anchor_issue_phase=(2 * ((anchor_open[0] - layout["rcp_origin"]) & MASK)
                                        + half(anchor_open)) % 6,
                    anchor_grid=between(rows[0]["anchor_close"], 0, anchor_close, 0) % 96,
                    phase_ok=bool(phase_ok and stamps_ok and (beam == 0x10000 if registers else 64 <= beam <= 480)),
                    clear=bool(clear and ((ri_start - line1) & MASK) <= age + 16),
                )

    def baseline_key(row):
        if cuts:
            return row["phase"], 3 if row["slot"] == 0 else row["slot"]
        return row["gap"], row["phase"], row.get("delay", 0), row.get("late", False)

    baseline = {baseline_key(r): r["clocks"] for r in rows if r["arm"] == "nop" and r["phase_ok"]}
    for r in rows:
        key = baseline_key(r)
        if r["phase_ok"] and key in baseline:
            r["contrast"] = r["clocks"] - baseline[key]
    return dict(version=version, profile=profile, count=count, flags=flags, elapsed=elapsed,
                code=code, first=first, store=store, slots=slots, drain=drain, window=state[:3],
                ram=state[3:5], before=state[5:13], after=state[13:21], original=state[21:27],
                restored=state[27:33], mailbox=mailbox, position=layout, rows=rows,
                residue_blocks=residue_blocks(rows) if residue else None)


def check(packet):
    layout = packet["position"]
    residue = packet["version"] == 5
    compact = packet["version"] == 6
    cuts = packet["version"] == 7
    registers = packet["version"] == 8
    total = (REGISTER_TOTAL if registers else CUT_TOTAL if cuts else DEFAULT_TOTAL if compact else RESIDUE_TOTAL if residue
             else POSITION_TOTAL if layout else TOTAL)
    if (packet["count"] != total or packet["flags"]
            or packet["mailbox"] and not passing_result(packet["mailbox"]["result"])):
        bad = [(r["cell"], r["flags"]) for r in packet["rows"] if r["flags"]]
        raise ValueError(f"PWS1 selector {packet['profile']} flags {packet['flags']:#x}, failing cells {bad[:8]}")
    if (packet["window"] != [3093, 0, 0x03FF0000] or packet["before"] != packet["after"]
            or packet["ram"][0] != packet["ram"][1] or packet["original"] != packet["restored"]):
        raise ValueError("PWS1 device or scratch state changed")
    si_status, mi_interrupts = packet["before"][:2]
    if (compact or cuts or registers) and (si_status & 0x1003 or mi_interrupts):
        raise ValueError("PWS1 SI or SP was active before the check")
    if layout and (layout["original"] != layout["restored"] or layout["rdram_address"] != 0xA020EBA4
                   or layout["before_pc"] != packet["first"] - 4
                   or layout["second_pc"] != packet["slots"] + 4 * (GAPS - 1)):
        raise ValueError("PWS1 fixed-pair layout or RDRAM restoration changed")
    if (residue or compact or cuts or registers) and ((layout["rcp_origin_after"] - layout["rcp_origin"]) & MASK) % 3:
        raise ValueError("PWS1 DPC reference moved across the crossover")
    if (cuts or registers) and any(sweep["origin_count"] is None or not all(r["ok"] for r in sweep["rows"])
                    for sweep in layout["pi"]):
        raise ValueError("PWS1 PI clock witness failed its fixture check")
    if registers and layout["register_original"] != layout["register_restored"]:
        raise ValueError("PWS1 register snapshot failed restoration")
    anchor = packet["rows"][0]["anchor_close"]
    for r in packet["rows"]:
        words = [list(bank) for bank in BANKS]
        if r["arm"] in ("dmem", "imem", "after-dmem", "after-imem"):
            words[int(r["arm"].endswith("imem"))][1] = MARK
        if (r["flags"] or not r["phase_ok"] or not r["clear"] or any(r["witness"])
                or r["anchor_value"] != packet["ram"][0] or r["banks"] != tuple(words[0] + words[1])
                or (not residue and between(anchor, 0, r["anchor_close"], 0) % 96)):
            raise ValueError(f"PWS1 cell {r['cell']} failed its fixture check")
        if (compact or cuts or registers) and (r["si"] != (si_status, si_status)
                        or any(value & 3 != mi_interrupts for value in r["mi"])):
            raise ValueError(f"PWS1 cell {r['cell']} changed the inherited SI or SP state")
        if (cuts or registers) and r["anchor_pi_phase"] != r["anchor_rcp_phase"]:
            raise ValueError(f"PWS1 cell {r['cell']} has different SI close labels from PI and DPC")
        if registers:
            irq = r["mi"][0]
            sp_pc = packet["before"][5]
            intr = 0x3FC if r["marker"] and r["arm"] == "vi-intr" else 0x3FE
            expected_pc = sp_pc ^ 4 if r["marker"] and r["arm"] == "sp-pc" else sp_pc
            if (r["mi"][1] != irq or r["register_before"] != (0, 0x3FE, 0, sp_pc, irq, 0)
                    or r["register_after"] != (0, intr, 0, expected_pc, irq, 0)):
                raise ValueError(f"PWS1 cell {r['cell']} failed the register delivery or idle audit")
        if layout:
            expected = (RDRAM[0], MARK if r["arm"] == "rdram" else RDRAM[1], RDRAM[2])
            if r["rdram"] != expected:
                raise ValueError(f"PWS1 cell {r['cell']} changed the RDRAM guards or missed the store")
        if packet["version"] >= 2 and r["guest_contrast"] != r["contrast"]:
            raise ValueError(f"PWS1 cell {r['cell']} failed its timing contrast")
        if (compact or cuts or registers) and r["timing_scored"] and (
                r["clocks"] != r["expected_clocks"] or r["contrast"] != r["expected_contrast"]):
            raise ValueError(f"PWS1 cell {r['cell']} failed its absolute timing or same-phase contrast")


def outcomes(packet):
    outcomes = {}
    for r in packet["rows"]:
        timing = r["clocks"] if r.get("timing_scored", True) else None
        if packet["version"] in (7, 8):
            # Reciprocal cold boots can legitimately select different SI
            # close classes. Each scored arm must match its own prediction.
            timing = ((r["clocks"] - r["expected_clocks"], r["contrast"] - r["expected_contrast"])
                      if r["timing_scored"] else (0, 0))
        outcomes[r["cell"]] = timing, r["witness"], r["banks"], r.get("rdram")
    return outcomes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reciprocal", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes()) for p in args.packets]
        print(json.dumps(packets, indent=2))
        if args.check:
            for packet in packets:
                check(packet)
        if args.reciprocal:
            if len(packets) != 2:
                raise ValueError("Two reciprocal PWS1 captures are required")
            first = packets[0]
            if first["version"] == 6:
                profiles = (next((p["profile"] for p in packets if p["profile"] in (0, 1)), -1), 2)
                total = DEFAULT_TOTAL
            elif first["version"] == 5:
                profiles, total = RESIDUE_PROFILES, RESIDUE_TOTAL
            elif first["version"] == 7:
                profiles, total = CUT_PROFILES, CUT_TOTAL
            elif first["version"] == 8:
                profiles, total = REGISTER_PROFILES, REGISTER_TOTAL
            else:
                profiles, total = (position_profiles(first["profile"]), POSITION_TOTAL) if first["position"] else (PROFILES, TOTAL)
            if ({p["profile"] for p in packets} != set(profiles) or any(p["count"] != total for p in packets)
                    or outcomes(packets[0]) != outcomes(packets[1])):
                raise ValueError("Reciprocal PWS1 outcomes differ")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
