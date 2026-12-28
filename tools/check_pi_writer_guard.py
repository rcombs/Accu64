#!/usr/bin/env python3
"""Decode PGW1's PI tail guard, parked and independent Cause cuts."""

from argparse import ArgumentParser
from itertools import groupby
import json
from pathlib import Path
from struct import Struct

from check_pi_refresh_drain import BANK_COUNT, HEAD, FIELDS, POISON, signed
from check_pi_refresh_guard import EXTRA, project
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s32I")
ROW = Struct(">39I2i19Ii2I")
TAILS = (8, 16, 32, 64, 128)
SKEWS = (-64, 0, 24, 64)
AGES = (5920, 5956, 5968, 5984, 6080)
CAUSE_AGE = 5360
FULL_LEAD = 629
OFFSET = 264
CAUSE, PARKED, SHORT, TAIL = range(4)
COMPACT = 19
SCALE = 4096
EDGES = ("prior", "extra0", "extra1", "anchor", "follow")


def schedule(profile):
    compact = profile == COMPACT
    tails = (TAILS[0], TAILS[-1]) if compact else TAILS
    skews = SKEWS[:3] if compact else SKEWS
    ages = (AGES[2], AGES[-1]) if compact else AGES
    cells = []
    for bank in range(2):
        for skew in skews:
            cells.extend((bank, skew, tail, CAUSE, CAUSE_AGE) for tail in tails)
            for age in ages:
                cells.append((bank, skew, 128, PARKED, age))
                cells.extend((bank, skew, tail, arm, age) for tail in tails for arm in (SHORT, TAIL))
    for visit in range(1 if compact else 2):
        reverse = bool(visit) != (profile in (16, 18))
        yield from ((visit, *cell) for cell in (reversed(cells) if reverse else cells))


def decode_timing(r, p):
    compensation = (128 - r["tail"]) // 2 * (2 + p["pwd"] + p["rls"]) * 3 // 4
    r["compensation"] = compensation
    if r["done"]:
        issue_width = signed(r["issue_hi"], r["issue_lo"])
        launch = signed(r["issue_lo"], r["anchor_hi"])
        opening = 2 * signed(r["tap_lo"], r["anchor_hi"]) + signed(r["open1"], r["open0"]) - 1
        closing = 2 * signed(r["tap_hi"], r["anchor_hi"]) + signed(r["close1"], r["tap_hi"]) - 1
        edge_low, edge_high = r["edge_lo"], r["edge_hi"]
        r.update(launch_anchor=launch, launch_width=issue_width,
                 normalized_launch_anchor=launch - compensation,
                 dpc_phase=((r["issue_lo"] - p["origin"]) & 0xffffffff) % 3,
                 opening_phase=2 * (((r["tap_lo"] - p["origin"]) & 0xffffffff) % 3)
                 + signed(r["open1"], r["open0"]) - 1,
                 normalized_launch_bank=[-edge_high - compensation, issue_width - edge_low - compensation],
                 opening_cpu=opening, return_cpu=closing, duration_cpu=closing - opening,
                 opening_bank_cpu=[opening - 2 * (launch + edge_high) - 1,
                                   opening - 2 * (launch + edge_low)],
                 return_bank_cpu=[closing - 2 * (launch + edge_high) - 1,
                                  closing - 2 * (launch + edge_low)],
                 extended_edge=project(r, EDGES))
        if r["irq_mi"] & 0x10:
            r.update(cause_at_open=bool(r["cause_at_tap"] & 0x400),
                     cause_anchor=[signed(r[key], r["anchor_hi"]) for key in ("irq_lo", "irq_hi")],
                     cause_bank=[signed(r["irq_lo"], r["issue_lo"]) - edge_high,
                                 signed(r["irq_hi"], r["issue_lo"]) - edge_low])


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] not in (2513, 2865) or mailbox["status"] or mailbox["raw_magic"] != "PGW1":
            raise ValueError("expected a PGW1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated PGW1 header")
    keys = (*HEAD, "origin", "guard_address", "vertical", "vi_origin")
    p = dict(zip(keys, HEADER.unpack_from(data), strict=True))
    if ((p["magic"], p["stride"]) != (b"PGW1", ROW.size)
            or p["version"] not in (1, 2) or p["profile"] not in range(15, 20)):
        raise ValueError("unknown PGW1 layout")
    plan = list(schedule(p["profile"]))
    if (p["expected"] != len(plan) or p["complete"] > p["expected"]
            or len(data) != HEADER.size + p["complete"] * ROW.size
            or (mailbox and mailbox["parameter"] != (0 if mailbox["id"] == 2865 else p["profile"]))
            or (mailbox and mailbox["id"] == 2865 and p["profile"] != COMPACT)):
        raise ValueError("incorrect PGW1 packet size or selector")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = dict(zip((*FIELDS, *EXTRA, "skew", "tail", "arm"), words, strict=True))
        if tuple(r[k] for k in ("visit", "bank", "skew", "tail", "arm", "tap_age")) != plan[i]:
            raise ValueError(f"incorrect PGW1 schedule at row {i}")
        r["sequence"] = i
        decode_timing(r, p)
        rows.append(r)
    return p | {"magic": "PGW1", "mailbox": mailbox, "rows": rows}


def lattice(rows):
    """Fit the independent BANK witnesses before comparing any CPU timings."""
    origin = rows[0]["prior_lo"]
    edges = []
    for row in rows:
        for edge in EDGES:
            a, b = (signed(row[f"{edge}_{end}"], origin) for end in ("lo", "hi"))
            ordinal = round(b / BANK_COUNT)
            edges.append((ordinal, a - ordinal * BANK_COUNT, b - ordinal * BANK_COUNT))
    n, a, b = edges[-1]
    if not 32 <= n <= 15000:
        raise ValueError("Invalid BANK observation span")
    # Match pgw_fit_period, including C division toward zero.
    start = int((a - edges[0][2] - 4) * SCALE / n) - 1
    end = int((b + 4) * SCALE / n) + 1
    if end - start > 512 or start < -SCALE or end > SCALE:
        raise ValueError("Unbounded BANK period")
    fits = []
    for period in range(start, end + 1):
        lo = max((a - 1) * SCALE - n * period for n, a, _ in edges)
        hi = min((b + 1) * SCALE - n * period for n, _, b in edges)
        if lo <= hi:
            fits.append((period, lo, hi))
    if not fits:
        raise ValueError("No common fractional BANK period")

    def age(row, stamp, half=0):
        line = round(signed(row["anchor_hi"], origin) / BANK_COUNT) + 1
        relative = (signed(row[stamp], origin) - line * BANK_COUNT) * SCALE
        return [2 * min(relative - line * f - hi for f, _, hi in fits) / SCALE + half,
                2 * max(relative - line * f - lo for f, lo, _ in fits) / SCALE + half + 1]

    def paired(row, control, stamp, half=0):
        line = round(signed(row["anchor_hi"], control["anchor_hi"]) / BANK_COUNT)
        value = signed(row[stamp], control[stamp]) - line * BANK_COUNT
        ends = [2 * (value - line * f / SCALE) + half for f in (fits[0][0], fits[-1][0])]
        return sorted(ends)

    return [fits[0][0], fits[-1][0]], age, paired


def bank_fits(packet):
    """Keep each full reciprocal sweep local. Compact fits both banks together."""
    compact = packet["profile"] == COMPACT
    fits = {}
    for key, group in groupby(packet["rows"], lambda r: None if compact else (r["visit"], r["bank"])):
        sweep = list(group)
        if any(not r["done"] or r["flags"] for r in sweep):
            continue
        try:
            period, _, paired = lattice(sweep)
        except ValueError:
            # Preserve raw contrasts when a failed capture has no shared clock.
            continue
        fits[key] = period, paired
    return fits


def contrasts(packet):
    fits = bank_fits(packet)
    rows = {(r["visit"], r["bank"], r["skew"], r["tap_age"], r["tail"], r["arm"]): r
            for r in packet["rows"] if r["done"] and not r["flags"]}
    for key, active in rows.items():
        if active["arm"] != TAIL:
            continue
        visit, bank, skew, age, tail, _ = key
        short = rows.get((visit, bank, skew, age, tail, SHORT))
        parked = rows.get((visit, bank, skew, age, 128, PARKED))
        cause = rows.get((visit, bank, skew, CAUSE_AGE, tail, CAUSE))
        if not (short and parked and cause):
            continue
        lo = max(r["opening_bank_cpu"][0] for r in (active, short, parked))
        hi = min(r["opening_bank_cpu"][1] for r in (active, short, parked))
        launch_lo = max(r["normalized_launch_bank"][0] for r in (active, short, cause))
        launch_hi = min(r["normalized_launch_bank"][1] for r in (active, short, cause))
        fit = fits.get(None if packet["profile"] == COMPACT else (visit, bank))
        period = opening_shift = return_shift = None
        if fit:
            period, paired = fit
            open_half = signed(active["open1"], active["open0"]) - signed(short["open1"], short["open0"])
            close_half = signed(active["close1"], active["tap_hi"]) - signed(short["close1"], short["tap_hi"])
            opening_shift = paired(active, short, "tap_lo", open_half)
            return_shift = paired(active, short, "tap_hi", close_half)
        yield dict(visit=visit, bank=bank, skew=skew, tail=tail, age=age,
                   period_fraction=period, opening_shift=opening_shift, return_shift=return_shift,
                   sequences=[r["sequence"] for r in (active, short, parked, cause)],
                   opening_bank_cpu=[lo, hi], launch_bank_count=[launch_lo, launch_hi],
                   matched=lo <= hi and launch_lo <= launch_hi,
                   launch_anchor_difference=active["launch_anchor"] - short["launch_anchor"],
                   opening_cpu_difference=active["opening_cpu"] - short["opening_cpu"],
                   return_cpu_difference=active["return_cpu"] - short["return_cpu"],
                   tail_minus_short=active["duration_cpu"] - short["duration_cpu"],
                   tail_minus_parked=active["duration_cpu"] - parked["duration_cpu"],
                   tail_duration=active["duration_cpu"], short_duration=short["duration_cpu"],
                   parked_duration=parked["duration_cpu"],
                   cause_at_open=active["cause_at_open"], cause_only_anchor=cause["cause_anchor"])


def cause_contrasts(packet):
    rows = {(r["visit"], r["bank"], r["skew"], r["tail"]): r for r in packet["rows"]
            if r["arm"] == CAUSE and r["done"] and not r["flags"]}
    for (visit, bank, skew, tail), r in rows.items():
        quiet = rows.get((visit, bank, SKEWS[0], tail))
        if quiet is None or skew == SKEWS[0]:
            continue
        active = [signed(r[k], r["issue_lo"]) for k in ("irq_lo", "irq_hi")]
        baseline = [signed(quiet[k], quiet["issue_lo"]) for k in ("irq_lo", "irq_hi")]
        yield dict(visit=visit, bank=bank, skew=skew, tail=tail, sequences=[r["sequence"], quiet["sequence"]],
                   excess=[active[0] - baseline[1], active[1] - baseline[0]])


def check(p):
    if p["flags"] or p["complete"] != p["expected"]:
        failures = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"PGW1 flags {p['flags']:#x}, {p['complete']}/{p['expected']} complete, rows {failures[:16]}")
    if p["mailbox"]:
        kind, value, lo, hi = p["mailbox"]["result"]
        if kind not in (1, 8) or not signed(lo, 0) <= signed(value, 0) <= signed(hi, 0):
            raise ValueError("PGW1 guest verdict failed")
    if (p["vi_control"] & 3) != (2 if p["profile"] in (17, 18) else 0) or (
            p["vertical"], p["h_start"]) != (0x03ff0000, 0):
        raise ValueError("incorrect PGW1 scanout geometry")
    for r in p["rows"]:
        cause = r["arm"] == CAUSE
        expected_bytes = 0 if r["arm"] == PARKED else 128 if r["arm"] == SHORT else 128 + r["tail"]
        actual = r["opening_cpu"] - r["tap_age"] if r["done"] else -1
        valid_opening = (actual == 0 if p["version"] == 1 else
                         actual in (0, 2, 4) and r["opening_phase"] == (r["tap_age"] & 1))
        if (not r["done"] or r["dpc_phase"] or not valid_opening
                or r["bytes"] != expected_bytes
                or r["lead"] != FULL_LEAD + r["skew"] + r["compensation"]
                or tuple(r[k] for k in ("edge_lo", "edge_hi")) != r["extended_edge"]
                or r["tap_address"] != (POISON if cause else 0xa0000000 + p["guard_address"])
                or r["tap_data"] != POISON or r["guards"] or r["mismatches"]):
            raise ValueError(f"invalid PGW1 visit at row {r['sequence']}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["contrasts"] = list(contrasts(packet))
        packet["cause_contrasts"] = list(cause_contrasts(packet))
        print(json.dumps(packet))
        if args.check:
            check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
