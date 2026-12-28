#!/usr/bin/env python3
"""Decode DCC1 and compare incremental DMEM copy costs at matched phases."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">39I")
ROW = Struct(">45I")
ARMS = ("alu", "lw", "sw", "copy", "local-walk", "cart-walk")
PROFILES = (0x84, 0x88)
CHUNK = 336
ROWS = 456
QUIET_AGE = 384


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
    if flags:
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
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1457, "DCC1"):
            raise ValueError("Expected #1457 DCC1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated DCC1 header")
    names = ("magic version profile flags complete expected stride pc source dest origin h_sync leap vi h_start v_start "
             "ri first old_count new_count compare_before compare_after pi_page cart cart_index cart_page cart_set "
             "pi_save0 pi_save1 pi_save2 pi_save3 pi_live0 pi_live1 pi_live2 pi_live3 "
             "pi_restore0 pi_restore1 pi_restore2 pi_restore3").split()
    info = dict(zip(names, HEADER.unpack_from(data), strict=True))
    if (info["magic"] != 0x44434331 or info["version"] != 1 or info["profile"] not in PROFILES
            or info["stride"] != ROW.size or info["expected"] != ROWS or info["complete"] > ROWS
            or len(data) != HEADER.size + ROW.size * info["complete"]):
        raise ValueError("Invalid DCC1 packet layout")
    if mailbox and mailbox["parameter"] != info["profile"]:
        raise ValueError("Invalid DCC1 selector")
    rows = [decode_row(words, info["origin"]) for words in ROW.iter_unpack(data[HEADER.size:])]
    if strict and (info["flags"] or info["complete"] != ROWS or any(row["flags"] for row in rows)
                   or mailbox and not passing_result(mailbox["result"])):
        raise ValueError("DCC1 guest checks failed")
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


def summarize(packet):
    groups = {}
    apertures = {}
    for r in packet["rows"]:
        if not r["flags"]:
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
        if r["arm"] == "cart-walk" and r["count"] == CHUNK and not r["flags"]:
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
    args = parser.parse_args()
    outputs = []
    try:
        for path in args.packets:
            packet = decode(path.read_bytes(), args.check)
            summarize(packet)
            outputs.append(dict(path=str(path), **packet))
    except ValueError as error:
        parser.error(str(error))
    print(json.dumps(outputs, indent=2))


if __name__ == "__main__":
    main()
