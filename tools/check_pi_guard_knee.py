#!/usr/bin/env python3
"""Decode PGK1 and compare compensated tail and 128-byte guard releases."""

import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_pi_refresh_drain import HEAD, FIELDS, POISON, signed
from check_pi_refresh_guard import EXTRA
from check_pi_writer_guard import CAUSE, PARKED, SHORT, TAIL, decode_timing
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s33I2i")
ROW = Struct(">39I2i19Ii6I")
AGES = (5956, 5968, 5984, 6080)
TAILS = ((8, 24, 32, 40, 48, 56, 64, 128), (8, 40, 128))
SHORT_CAUSE = 4
LINE = 2979
SCALE = 4096
EDGES = ("prior", "extra0", "extra1", "anchor", "follow")


def schedule(profile):
    cells = []
    for bank, device in product(range(2), repeat=2):
        cells.extend((bank, device, 128, PARKED, age) for age in AGES)
        for tail in TAILS[device]:
            cells.extend(((bank, device, tail, SHORT_CAUSE, 3500), (bank, device, tail, CAUSE, 5360)))
            cells.extend((bank, device, tail, arm, age) for age, arm in product(AGES, (SHORT, TAIL)))
    for visit in range(2):
        reverse = bool(visit) != (profile == 21)
        yield from ((visit, *cell) for cell in (reversed(cells) if reverse else cells))


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2513, 0, "PGK1"):
            raise ValueError("Expected the #2513 PGK1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated PGK1 header")
    p = dict(zip((*HEAD, "origin", "same_guard", "far_guard", "vertical", "prime_port", "period_lo", "period_hi"),
                 HEADER.unpack_from(data), strict=True))
    plan = list(schedule(p["profile"]))
    if (p["magic"], p["stride"]) != (b"PGK1", ROW.size) or p["version"] not in (1, 2, 3) or p["profile"] not in (20, 21) or (
            p["expected"] != len(plan) or p["complete"] > p["expected"] or
            len(data) != HEADER.size + p["complete"] * ROW.size or (mailbox and mailbox["parameter"] != p["profile"])):
        raise ValueError("Incorrect PGK1 packet layout or selection")
    rows = []
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        r = dict(zip((*FIELDS, *EXTRA, "skew", "tail", "arm", "prime_lo", "prime_hi", "prime_word", "device"),
                     words, strict=True))
        if tuple(r[k] for k in ("visit", "bank", "device", "tail", "arm", "tap_age")) != plan[i] or r["skew"]:
            raise ValueError(f"Incorrect PGK1 schedule at row {i}")
        r["sequence"] = i
        decode_timing(r, p)
        rows.append(r)
    return p | {"magic": "PGK1", "mailbox": mailbox, "rows": rows}


def lattice(rows):
    """Fit the independent BANK witnesses before comparing any CPU timings."""
    origin = rows[0]["prior_lo"]
    edges = []
    for row in rows:
        for edge in EDGES:
            a, b = (signed(row[f"{edge}_{end}"], origin) for end in ("lo", "hi"))
            ordinal = round(b / LINE)
            edges.append((ordinal, a - ordinal * LINE, b - ordinal * LINE))
    n, a, b = edges[-1]
    start = (a - edges[0][2] - 4) * SCALE // n - 1
    end = (b + 4) * SCALE // n + 1
    fits = []
    for period in range(start, end + 1):
        lo = max((a - 1) * SCALE - n * period for n, a, _ in edges)
        hi = min((b + 1) * SCALE - n * period for n, _, b in edges)
        if lo <= hi:
            fits.append((period, lo, hi))
    if not fits:
        raise ValueError("No common fractional BANK period")

    def age(row, stamp, half=0):
        line = round(signed(row["anchor_hi"], origin) / LINE) + 1
        relative = (signed(row[stamp], origin) - line * LINE) * SCALE
        return [2 * min(relative - line * f - hi for f, _, hi in fits) / SCALE + half,
                2 * max(relative - line * f - lo for f, lo, _ in fits) / SCALE + half + 1]

    def paired(row, control, stamp, half=0):
        line = round(signed(row["anchor_hi"], control["anchor_hi"]) / LINE)
        value = signed(row[stamp], control[stamp]) - line * LINE
        ends = [2 * (value - line * f / SCALE) + half for f in (fits[0][0], fits[-1][0])]
        return sorted(ends)

    return [fits[0][0], fits[-1][0]], age, paired


def contrasts(packet):
    valid = [r for r in packet["rows"] if r["done"] and not r["flags"]]
    if not valid:
        return None, []
    period, age, paired = lattice(valid)
    rows = {(r["visit"], r["bank"], r["device"], r["tail"], r["arm"], r["tap_age"]): r for r in valid}
    fits = []
    for tail in valid:
        if tail["arm"] != TAIL:
            continue
        device, length, tap = (tail[k] for k in ("device", "tail", "tap_age"))
        cohort = tail["visit"], tail["bank"], device
        short = rows.get((*cohort, length, SHORT, tap))
        cause = rows.get((*cohort, length, CAUSE, 5360))
        short_cause = rows.get((*cohort, length, SHORT_CAUSE, 3500))
        parked = rows.get((*cohort, 128, PARKED, tap))
        if not all((short, cause, short_cause, parked)):
            continue
        open_half = signed(tail["open1"], tail["open0"]) - 1
        short_half = signed(short["open1"], short["open0"]) - 1
        close_half = signed(tail["close1"], tail["tap_hi"])
        short_close_half = signed(short["close1"], short["tap_hi"])
        target = age(tail, "tap_lo", open_half)
        control = age(short, "tap_lo", short_half)
        parked_duration = parked["duration_cpu"]
        short_done = age(short_cause, "irq_hi")
        tail_done = age(cause, "irq_lo")
        fits.append(dict(visit=cohort[0], bank=cohort[1], device=device, tail=length, tap=tap,
                         visits=[older["sequence"] for older in (tail, short, parked, cause, short_cause)],
                         open=target, control_open=control, lead_shift=paired(tail, short, "issue_lo"),
                         opening_shift=paired(tail, short, "tap_lo", open_half - short_half),
                         duration=[tail["duration_cpu"], short["duration_cpu"], parked_duration],
                         return_shift=paired(tail, short, "tap_hi", close_half - short_close_half),
                         no_load_tail=tail_done, no_load_short=short_done,
                         tail_pending=not tail["cause_at_open"], short_pending=not short["cause_at_open"],
                         tail_only_clear_after=tail_done[0] > target[1]))
    return period, fits


def check(p):
    if p["flags"] or p["complete"] != p["expected"]:
        bad = [(r["sequence"], hex(r["flags"])) for r in p["rows"] if r["flags"]]
        raise ValueError(f"PGK1 flags {p['flags']:#x}, {p['complete']}/{p['expected']} complete, rows {bad[:16]}")
    if p["mailbox"]:
        kind, value, lo, hi = p["mailbox"]["result"]
        if kind not in (1, 8) or not signed(lo, 0) <= signed(value, 0) <= signed(hi, 0):
            raise ValueError("PGK1 guest verdict failed")
    if p["vi_control"] or p["h_start"] or p["vertical"] != 0x03ff0000:
        raise ValueError("Incorrect stopped VI setup")
    for r in p["rows"]:
        guard = p["far_guard"] if r["device"] else p["same_guard"]
        cause = r["arm"] in (CAUSE, SHORT_CAUSE)
        expected_bytes = 0 if r["arm"] == PARKED else 128 + (r["tail"] if r["arm"] in (TAIL, CAUSE) else 0)
        if (not r["done"] or r["dpc_phase"] or r["opening_phase"] != 0 or
                r["opening_cpu"] - r["tap_age"] not in (0, 2, 4) or r["bytes"] != expected_bytes or
                r["tap_address"] != (POISON if cause else 0xa0000000 + guard) or r["tap_data"] != POISON or
                r["guards"] or r["mismatches"] or (r["device"] and r["prime_word"] != 0x3d94c261)):
            raise ValueError(f"Invalid PGK1 visit at row {r['sequence']}")


def span(intervals):
    return [round(min(a for a, _ in intervals), 2), round(max(b for _, b in intervals), 2)]


def incremental(fits):
    indexed = {(f["visit"], f["bank"], f["device"], f["tap"], f["tail"]): f["return_shift"] for f in fits}
    result = defaultdict(list)
    for (visit, bank, device, tap, tail), charge in indexed.items():
        ref = (visit, bank, 0, tap, tail if device else 40)
        if ref in indexed and ref != (visit, bank, device, tap, tail):
            other = indexed[ref]
            result[device, tap, tail].append([charge[0] - other[1], charge[1] - other[0]])
    return dict(result)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
        print(f"PGK1 {packet['profile']} {packet['complete']}/{packet['expected']} visits, "
              f"flags {packet['flags']:#x}, result {packet['mailbox'] and packet['mailbox']['result']}")
        period, fits = contrasts(packet)
        print("Fitted fractional Count per line", period)
        grouped = defaultdict(list)
        for f in fits:
            grouped[f["device"], f["tap"], f["tail"]].append(f)
        print("Device, programmed tap, tail | tail / 128-only / parked CPU clocks | paired return | paired launch | pending")
        for key, group in sorted(grouped.items()):
            durations = [(min(values), max(values)) for values in zip(*(r["duration"] for r in group), strict=True)]
            print(key, durations, span([r["return_shift"] for r in group]), span([r["lead_shift"] for r in group]),
                  sum(r["tail_pending"] for r in group), sum(r["short_pending"] for r in group), len(group))
        print("Same-device growth relative to 40 bytes, and alternate-device charge minus same-device charge")
        for key, values in sorted(incremental(fits).items()):
            print(key, span(values), len(values))
        if args.json:
            args.json.write_text(json.dumps(dict(packet=packet, period=period, fits=fits), indent=2) + "\n")
        if args.check:
            check(packet)
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
