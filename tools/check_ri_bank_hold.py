#!/usr/bin/env python3
"""Decode #2497 RBH1 and fit the BANK cutoff and parked RAM interval."""

import argparse
from collections import Counter, defaultdict
import json
from math import floor
from pathlib import Path
from struct import Struct

from check_ri_collision import BANK, difference
from check_ri_collision_demand import VISIT
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s23I")
OFFSETS = (-144, -56, -44, -36, -28, -24, -20, -18, -16, -14, -12, -10, -8, -6, -4, -2,
           0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38,
           40, 42, 44, 48, 56, 64, 144)
ARMS = ("BANK", "parked", "resident")
PORTS = (0xA4700010, 0xA01A6308, 0x801A6308)
MODES = ("stopped", "empty V")
MARKERS = (-12, -8, -6, -4, -2, 0, 4)
SWEEP = len(OFFSETS) * 12
PERIOD = 2979
SCALE = 16384
CUTS = ("bank", "onset", "settled", "release")


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2497, 0, "RBH1"):
            raise ValueError("Expected the #2497 RBH1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated RBH1 header")
    (magic, version, profile, expected, count, errors, duration, ri, ri_after, select, code, pc,
     origin, target, prime_port, h_start, v_start, h_sync, v_sync, leap, off, empty,
     pi_before, pi_after) = HEADER.unpack_from(data)
    per_mode = SWEEP if version == 1 else SWEEP + len(MARKERS) * 4
    if magic != b"RBH1" or version not in (1, 2, 3) or profile not in (8, 9) or expected != 2 * per_mode or (
            count > expected or len(data) != HEADER.size + count * VISIT.size or
            (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Unexpected RBH1 layout or selection")

    rows = []
    for i, words in enumerate(VISIT.iter_unpack(data[HEADER.size:])):
        mode, slot = divmod(i, per_mode)
        mode ^= profile == 9
        marker = slot >= SWEEP
        if marker:
            cell = slot - SWEEP
            group = len(MARKERS) * 4 - 1 - cell if profile == 9 else cell
            arm, planned_offset = 0, MARKERS[group // 4]
        else:
            cell = SWEEP - 1 - slot if profile == 9 else slot
            group, arm = divmod(cell, len(ARMS))
            planned_offset = OFFSETS[group // 4]
        samples = [list(words[j:j + 3]) for j in range(0, 27, 3)]
        stamp = list(words[27:33])
        prime = list(words[33:36])
        (value, before, after, edge, stage, anchor, phase, port, bank, offset, kind,
         row_prime, edge_lo, edge_hi, clocks, flags) = words[36:52]
        if (anchor, phase, port, bank, offset, kind, row_prime) != (
                origin, 3 * (group // 2 % 2), PORTS[arm], BANK * (group % 2), planned_offset,
                2 if arm == 2 else 0, prime_port):
            raise ValueError(f"Unexpected RBH1 visit at row {i}")

        half = difference(stamp[1], stamp[0]) - 1
        issue = 2 * difference(stamp[2], edge) + half + 1
        opening = [issue - 2 * edge_hi - 1, issue - 2 * edge_lo] if stage and not flags else None
        old_bank = samples[3][1] & BANK
        rows.append(dict(index=i, mode=mode, arm=arm, bank=bank >> 16, phase=phase, offset=offset,
                         issue=issue, clocks=clocks, opening=opening, edge=[edge_lo, edge_hi],
                         close=[bound + clocks for bound in opening] if opening else None,
                         stamps=stamp, prime=prime, pre=samples[:4], post=samples[4:7], confirm=samples[7:],
                         marker=marker, forecast=edge,
                         changed=bool((value & BANK) ^ old_bank) if arm == 0 else None,
                         confirm_changed=[bool((e[1] & BANK) ^ old_bank) for e in samples[7:]],
                         stage=stage, errors=flags, value=value, tag=[before, after]))
    return dict(version=version, profile=profile, expected=expected, count=count, errors=errors, duration=duration,
                ri=[ri, ri_after], select=select, code=code, pc=pc, origin=origin, target=target,
                prime_port=prime_port, video=[off, empty, h_start, v_start, h_sync, v_sync, leap],
                pi=[pi_before, pi_after], mailbox=mailbox, rows=rows)


def cutoff(before, after):
    if not before or not after:
        return None
    return [max(r["opening"][0] for r in before), min(r["opening"][1] for r in after)]


def contrast(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a and b else None


def fit(rows):
    groups = defaultdict(lambda: ([], [], []))
    for row in rows:
        if row["opening"]:
            groups[row["mode"], row["bank"], row["phase"]][row["arm"]].append(row)
    fits = {}
    for key, (bank, loads, resident) in sorted(groups.items()):
        old = [r for r in bank if not r["changed"]]
        new = [r for r in bank if r["changed"]]
        bit = cutoff(old, new)
        quiet = sorted({r["clocks"] for r in loads if abs(r["offset"]) == 144})
        initial = [r for r in loads if r["offset"] <= 20 and r["clocks"] <= max(quiet)] if quiet else []
        delayed = [r for r in loads if r["clocks"] > max(quiet)] if quiet else []
        final = [r for r in loads if r["offset"] > 20 and r["clocks"] <= max(quiet)] if quiet else []
        onset, settled = cutoff(initial, delayed), cutoff(delayed, final)
        returns = [[r["close"][0] - max(quiet), r["close"][1] - min(quiet)] for r in delayed]
        release = [max(a for a, _ in returns), min(b for _, b in returns)] if returns else None
        fits[key] = dict(bank=bit, onset=onset, settled=settled, release=release, quiet=quiet,
                         resident=sorted({r["clocks"] for r in resident}),
                         onset_vs_bank=contrast(onset, bit), release_vs_bank=contrast(release, bit),
                         opening_width=max(r["opening"][1] - r["opening"][0] for r in loads) if loads else None)
    return fits


def lattice(rows):
    """Estimate the fractional cadence before subtracting paired opening cutoffs."""
    base = rows[0]["pre"][0][0]

    def time(stamp, half=0):
        delta = difference(stamp, base)
        nominal = 16 * PERIOD + 3
        line = (16 * delta + nominal // 2) // nominal
        return line, (2 * (delta - line * PERIOD) + half) * SCALE

    edges = []
    groups = defaultdict(lambda: defaultdict(list))
    for row in rows:
        for lo, _, hi in row["pre"] + row["post"]:
            line, last = time(hi, 3)
            first = (2 * (difference(lo, base) - line * PERIOD) - 2) * SCALE
            edges.append((line, first, last))
        line = time(row["forecast"])[0]
        stamp = row["stamps"]
        half = difference(stamp[1], stamp[0])
        issue = (2 * (difference(stamp[2], base) - line * PERIOD) + half) * SCALE
        g = groups[row["bank"], row["phase"]]
        point = line, issue
        if row["arm"] == 0:
            g["new" if row["changed"] else "old"].append(point)
        if row["arm"] == 1:
            if row["clocks"] > 37:
                g["held"].append(point)
                if 12 <= row["offset"] <= 30:
                    g["return"].append((line, issue + (row["clocks"] - 37) * SCALE))
            else:
                g["before" if row["offset"] <= 20 else "after"].append(point)
    if len(groups) != 4 or any(not all(g[k] for k in ("new", "old", "held", "return", "before", "after"))
                               for g in groups.values()):
        return None

    line, first, last = edges[-1]
    start = floor((first - edges[0][2] - SCALE) / line) - 1
    end = floor((last + 3 * SCALE) / line) + 1
    results = defaultdict(lambda: defaultdict(list))
    fractions = []
    for fraction in range(start, end + 1):
        lo = max(l - n * fraction for n, l, _ in edges)
        hi = min(h - n * fraction for n, _, h in edges)
        if lo > hi:
            continue
        points = {}
        for key, group in groups.items():
            g = {k: [v - n * fraction for n, v in p] for k, p in group.items()}
            bit = max(g["old"]) - SCALE, min(g["new"]) + SCALE
            onset = max(g["before"]) - SCALE, min(g["held"]) + SCALE
            settled = max(g["held"]) - SCALE, min(g["after"]) + SCALE
            release = min(g["return"]), max(g["return"])
            if any(a > b for a, b in (bit, onset, settled)):
                break
            points[key] = (bit, onset, settled, release)
        if len(points) != 4:
            continue
        fractions.append(fraction)
        for key, bands in points.items():
            bit = bands[0]
            for name, band in zip(CUTS, bands, strict=True):
                origin = (lo, hi) if name == "bank" else bit
                results[key][name].append(contrast(band, origin))
    if not fractions:
        return None
    bands = {key: {name: [min(lo for lo, _ in spans) / SCALE, max(hi for _, hi in spans) / SCALE]
                   for name, spans in cuts.items()} for key, cuts in results.items()}
    return dict(period=[PERIOD + fractions[0] / (2 * SCALE), PERIOD + fractions[-1] / (2 * SCALE)],
                bands=bands)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    try:
        packet = decode(args.raw.read_bytes())
    except (OSError, ValueError) as exc:
        cli.exit(1, f"{exc}\n")
    print(f"RBH1 parameter {packet['profile']} {packet['count']}/{packet['expected']} visits, "
          f"flags {packet['errors']:#x}, mailbox {packet['mailbox'] and packet['mailbox']['result']}")
    if failed := Counter(r["errors"] for r in packet["rows"] if r["errors"]):
        print("Visit error masks", dict(failed))
    fits = fit(packet["rows"])
    for key, result in fits.items():
        mode, bank, phase = key
        print(MODES[mode], "rise" if bank else "fall", "phase", phase, json.dumps(result))
        if mode and (0, bank, phase) in fits:
            ref = fits[0, bank, phase]
            print("  Empty V minus stopped", {name: contrast(result[name], ref[name])
                                                 for name in ("bank", "onset", "settled", "release",
                                                              "onset_vs_bank", "release_vs_bank")})
    lattice_results = []
    if packet["version"] >= 2 and packet["count"] == packet["expected"] and not packet["errors"]:
        for mode in range(2):
            result = lattice([r for r in packet["rows"] if r["mode"] == mode])
            lattice_results.append(result)
            print(MODES[mode], "late BANK reference fit", result and result["period"])
            if result:
                for key, bands in sorted(result["bands"].items()):
                    print("  BANK, onset, first settled, release", key,
                          {name: [round(a, 2) for a in band] for name, band in bands.items()})
        if all(lattice_results):
            off, empty = (f["bands"] for f in lattice_results)
            for key in sorted(off):
                print("  Empty V minus stopped relative to BANK", key,
                      {name: [round(a, 2) for a in contrast(empty[key][name], off[key][name])]
                       for name in CUTS[1:]})
    if args.json:
        projected = [dict(period=f["period"], bands=[dict(group=key, **b) for key, b in f["bands"].items()])
                     if f else None for f in lattice_results]
        args.json.write_text(json.dumps(dict(packet=packet, fits=[dict(group=key, **f) for key, f in fits.items()],
                                             projected=projected), indent=2) + "\n")
    meta = packet["mailbox"]
    grade = meta["result"] if meta else None
    passed = not grade or (grade[0] == 8 and grade[2] <= grade[1] <= grade[3]) or (
        grade[0] == 1 and grade[1] == grade[2])
    return int(args.check and (packet["errors"] or packet["count"] != packet["expected"] or not passed or
                               not all(lattice_results)))


if __name__ == "__main__":
    raise SystemExit(main())
