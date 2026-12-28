#!/usr/bin/env python3
"""Decode DCC1 through DCC3 and compare DMEM copy costs at matched phases."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">39I")
ROW = Struct(">45I")
ARMS = ("alu", "lw", "sw", "copy", "local-walk", "cart-walk", "walk-alu", "cart-independent")
PROFILES = (0x84, 0x88)
FIRST_PROFILES = (0x8C, 0x90)
ODD_PROFILES = (0x94, 0x98)
CHUNK = 336
ROWS = 456
FIRST_ARMS = ("walk-alu", "local-walk", "cart-independent", "cart-walk")
FIRST_COUNTS = (1, 2, 4)
FIRST_LATS = (0x40, 0x42)
FIRST_TAPS = 3
ODD_LATS = (0x40, 0x41, 0x42, 0x43)
ODD_TAPS = 2
PHASES = 6
FIRST_CELLS = len(FIRST_ARMS) * len(FIRST_COUNTS)
SUPPLY_SHAPES = {
    0x44434332: (FIRST_PROFILES, FIRST_TAPS, FIRST_LATS),
    0x44434333: (ODD_PROFILES, ODD_TAPS, ODD_LATS),
}
QUIET_AGE = 384
SLOPE = 32


def half(taps, last):
    value = taps[1] - taps[0] - 1
    if value not in (0, 1) or taps[2] - taps[0] != last:
        raise ValueError("Malformed cached Count triplet")
    return value


def decode_row(words, origin):
    arm, count, source, phase, age, flags = words[:6]
    opened, closed = words[6:9], words[9:12]
    entry, terminal, drain, value, expected = words[12:17]
    sp, pi, mi, ri, cause = (words[i:i + 2] for i in range(17, 27, 2))
    bank = [words[i:i + 3] for i in range(27, 42, 3)]
    period_low, period_high, ordinal = words[42:]
    result = dict(arm=ARMS[arm], count=count, source=source, phase=phase, launch_age=age, flags=flags,
                  open=opened, close=closed, entry=entry, terminal=terminal, drain=drain, value=value,
                  expected=expected, sp=sp, pi=pi, mi=mi, ri=ri, cause=cause, bank=bank,
                  period_q8_count=[period_low, period_high], last_bank_ordinal=ordinal)
    if flags & ~SLOPE:
        return result
    open_half, close_half = half(opened, 4), half(closed, 3)
    if (2 * ((opened[2] - origin) % 3) + open_half != phase or value != expected
            or not opened[2] < entry < terminal < drain < closed[0]):
        raise ValueError("DCC1 timing or payload guards disagree with guest verdict")
    base_lo, base_hi, _ = bank[3]
    low = base_lo + period_low // 256 - 1
    high = base_hi + (period_high + 255) // 256 + 1
    turn = "inside" if entry < low and high < terminal else "after" if terminal < low else "unresolved"
    result.update(
        open_half=open_half, close_half=close_half, opening_age_count=[opened[2] - base_hi, opened[2] - base_lo],
        first_turn_relative_to_entry_count=[low - entry, high - entry], first_turn=turn,
        enclosing_clocks=2 * (closed[0] - opened[2]) + close_half - open_half,
        loop_clocks=[2 * (terminal - entry) + d for d in (-1, 1)],
        enter_clocks=[2 * (entry - opened[2]) - open_half + d for d in (0, 1)],
        drain_clocks=[2 * (drain - terminal) + d for d in (-1, 1)],
        return_clocks=[2 * (closed[0] - drain) + close_half - d for d in (1, 0)],
    )
    return result


def decode(data, strict):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"]) != (0, 1457) or mailbox["raw_magic"] not in ("DCC1", "DCC2", "DCC3"):
            raise ValueError("Expected a #1457 DCC mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DCC1 header")
    names = ("magic version profile flags complete expected stride pc source dest origin h_sync leap vi h_start v_start "
             "ri first old_count new_count compare_before compare_after pi_page cart cart_index cart_page cart_set "
             "pi_save0 pi_save1 pi_save2 pi_save3 pi_live0 pi_live1 pi_live2 pi_live3 "
             "pi_restore0 pi_restore1 pi_restore2 pi_restore3").split()
    info = dict(zip(names, HEADER.unpack_from(data), strict=True))
    supply = SUPPLY_SHAPES.get(info["magic"])
    if supply:
        profiles, taps, lats = supply
        expected = FIRST_CELLS * PHASES * taps * len(lats)
    elif info["magic"] == 0x44434331:
        profiles, expected = PROFILES, ROWS
    else:
        raise ValueError("Unknown DCC packet")
    if (info["version"] != 1 or info["profile"] not in profiles
            or info["stride"] != ROW.size or info["expected"] != expected or info["complete"] > expected
            or len(data) != HEADER.size + ROW.size * info["complete"]):
        raise ValueError("Invalid DCC packet layout")
    if mailbox and mailbox["parameter"] != info["profile"]:
        raise ValueError("Invalid DCC1 selector")
    rows = [decode_row(words, info["origin"]) for words in ROW.iter_unpack(data[HEADER.size:])]
    if supply:
        for step, row in enumerate(rows):
            index = expected - 1 - step if info["profile"] == profiles[1] else step
            cell = index % FIRST_CELLS
            arm = FIRST_ARMS[cell % len(FIRST_ARMS)]
            count = FIRST_COUNTS[cell // len(FIRST_ARMS)]
            phase = index // FIRST_CELLS % PHASES
            source = info["cart"] if arm.startswith("cart-") else info["source"]
            if (row["arm"], row["count"], row["phase"], row["source"], row["launch_age"]) != (
                    arm, count, phase, source, QUIET_AGE):
                raise ValueError("Invalid DCC supply schedule")
            row["tap_lead"] = index // (FIRST_CELLS * PHASES) % taps
            row["lat"] = lats[index // (FIRST_CELLS * PHASES * taps)]
    if strict and (info["flags"] or info["complete"] != expected or any(row["flags"] for row in rows)
                   or mailbox and not passing_result(mailbox["result"])):
        raise ValueError("DCC guest checks failed")
    return dict(info, mailbox=mailbox, rows=rows)


def contrast(start, end):
    trips = end["count"] - start["count"]
    enclosing = end["enclosing_clocks"] - start["enclosing_clocks"]
    lo = end["loop_clocks"][0] - start["loop_clocks"][1]
    hi = end["loop_clocks"][1] - start["loop_clocks"][0]
    return dict(arm=end["arm"], phase=end["phase"], age=end["launch_age"], source=end["source"],
                prefix=[start["count"], end["count"]],
                turn=[start["first_turn"], end["first_turn"]],
                enclosing_clocks=enclosing, loop_clocks=[lo, hi],
                enclosing_clocks_per_trip=str(Fraction(enclosing, trips)),
                loop_clocks_per_trip=[str(Fraction(lo, trips)), str(Fraction(hi, trips))])


def summarize_first(packet):
    rows = {(r["lat"], r["tap_lead"], r["phase"], r["arm"], r["count"]): r
            for r in packet["rows"] if "enclosing_clocks" in r}
    packet["slopes"] = []
    packet["tap_minus_adjacent"] = []
    packet["lat_minus_primary"] = []
    packet["dependent_minus_independent"] = []
    if packet["profile"] in ODD_PROFILES:
        packet["odd_minus_even"] = []
    for (lat, lead, phase, arm, count), row in rows.items():
        clocks = row["enclosing_clocks"]
        other = rows.get((lat, lead, phase, arm, count // 2))
        if other is not None:
            packet["slopes"].append(dict(lat=lat, tap_lead=lead, **contrast(other, row)))
        if lead and (other := rows.get((lat, 0, phase, arm, count))) is not None:
            packet["tap_minus_adjacent"].append(dict(lat=lat, tap_lead=lead, phase=phase, arm=arm, count=count,
                                                      enclosing_clocks=clocks - other["enclosing_clocks"]))
        if lat != FIRST_LATS[0] and (other := rows.get((FIRST_LATS[0], lead, phase, arm, count))) is not None:
            packet["lat_minus_primary"].append(dict(lat=lat, tap_lead=lead, phase=phase, arm=arm, count=count,
                                                     enclosing_clocks=clocks - other["enclosing_clocks"]))
        if arm == "cart-walk" and (other := rows.get((lat, lead, phase, "cart-independent", count))) is not None:
            packet["dependent_minus_independent"].append(dict(lat=lat, tap_lead=lead, phase=phase, count=count,
                                                               enclosing_clocks=clocks - other["enclosing_clocks"]))
        if lat & 1 and (other := rows.get((lat - 1, lead, phase, arm, count))) is not None:
            difference = clocks - other["enclosing_clocks"]
            end = rows.get((lat, lead, phase, arm, count // 2))
            start = rows.get((lat - 1, lead, phase, arm, count // 2))
            step = None if end is None or start is None else (
                difference - (end["enclosing_clocks"] - start["enclosing_clocks"]))
            packet["odd_minus_even"].append(dict(lat=lat, even_lat=lat - 1, tap_lead=lead, phase=phase, arm=arm,
                                                 count=count, enclosing_clocks=difference, prefix_clocks=step))


def compare_first(packet, references):
    def row_key(row):
        return tuple(row[field] for field in ("lat", "tap_lead", "phase", "arm", "count"))

    def slope_key(row):
        return tuple(row[field] for field in ("lat", "tap_lead", "phase", "arm")) + tuple(row["prefix"])

    def bounds(packet, refs, key, field):
        by_phase = {}
        for reference in refs:
            for row in reference:
                if field in row:
                    by_phase.setdefault(key(row), []).append(row[field])
        for row in packet:
            if field not in row or key(row) not in by_phase:
                continue
            result = row[field]
            control = by_phase[key(row)]
            if isinstance(result, list):
                residual = [result[0] - max(x[1] for x in control), result[1] - min(x[0] for x in control)]
            else:
                residual = [result - max(control), result - min(control)]
            row[f"{field}_minus_reference"] = residual

    geometry = ("pc", "source", "dest", "cart", "h_sync", "leap", "pi_page")
    if packet["magic"] not in SUPPLY_SHAPES or any(
            ref["magic"] != packet["magic"] or any(ref[k] != packet[k] for k in geometry)
            for ref in references):
        raise ValueError("Expected matching DCC supply packets with identical measurement geometry")
    for field in ("enclosing_clocks", "enter_clocks", "loop_clocks", "drain_clocks", "return_clocks"):
        bounds(packet["rows"], [ref["rows"] for ref in references], row_key, field)
    bounds(packet["slopes"], [ref["slopes"] for ref in references], slope_key, "enclosing_clocks")


def summarize(packet):
    if packet["magic"] in SUPPLY_SHAPES:
        summarize_first(packet)
        return
    groups = {}
    apertures = {}
    for r in packet["rows"]:
        if "enclosing_clocks" in r:
            key = r["arm"], r["phase"], r["launch_age"], r["source"]
            groups.setdefault(key, []).append(r)
            key = r["arm"], r["phase"], r["source"], r["count"]
            apertures.setdefault(key, {})[r["launch_age"]] = r
    packet["slopes"] = []
    for group in groups.values():
        series = sorted(group, key=lambda r: r["count"])
        packet["slopes"].extend(contrast(a, b) for a, b in zip(series, series[1:]))
    packet["late_minus_early"] = []
    for group in apertures.values():
        if len(group) != 2 or QUIET_AGE not in group:
            continue
        early, late = (group[age] for age in sorted(group))
        packet["late_minus_early"].append(dict(
            arm=late["arm"], count=late["count"], source=late["source"], phase=late["phase"],
            turn=[early["first_turn"], late["first_turn"]],
            enclosing_clocks=late["enclosing_clocks"] - early["enclosing_clocks"],
            loop_clocks=[late["loop_clocks"][0] - early["loop_clocks"][1],
                         late["loop_clocks"][1] - early["loop_clocks"][0]],
        ))
    walks = {}
    for r in packet["rows"]:
        if r["arm"] == "cart-walk" and r["count"] == CHUNK and "enclosing_clocks" in r:
            walks.setdefault((r["phase"], r["launch_age"]), []).append(r)
    packet["walk_chunks"] = [
        dict(phase=phase, age=age, word_count=sum(r["count"] for r in rows),
             chunks=[dict(source=r["source"], clocks=r["loop_clocks"]) for r in sorted(rows, key=lambda r: r["source"])],
             aggregate_body_clocks=[sum(r["loop_clocks"][i] for r in rows) for i in (0, 1)])
        for (phase, age), rows in sorted(walks.items())
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--reference", action="append", default=[], type=Path,
                        help="Reference supply packet for signed per-phase absolute and prefix residuals")
    args = parser.parse_args()
    outputs = []
    try:
        references = [decode(path.read_bytes(), True) for path in args.reference]
        for reference in references:
            summarize(reference)
        for path in args.packets:
            packet = decode(path.read_bytes(), args.check)
            summarize(packet)
            if references:
                compare_first(packet, references)
            outputs.append(dict(path=str(path), **packet))
    except ValueError as error:
        parser.error(str(error))
    print(json.dumps(outputs, indent=2))


if __name__ == "__main__":
    main()
