#!/usr/bin/env python3
"""Decode #1457 SFI1 single-store refresh apertures in CPU clocks."""

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_local_strobe import MARK, MARKERS, delta, fit_group, read_marker, signed, triplets
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">21I")
ROW = Struct(">37I")
PROFILES = (0x5C, 0x60)
FOCUS_PROFILES = (0x64, 0x68)
SLOTS = (8, *range(162, 169), 171)
ARMS = 1 + 2 * len(SLOTS)
CROSSING_VISITS = 13 * ARMS
VISITS = CROSSING_VISITS + 2 * ARMS
FOCUS_SLOT = 166
FOCUS_STEPS, FOCUS_ROUNDS, FOCUS_ARMS = 8, 11, 3
FOCUS_CROSSING = FOCUS_STEPS * FOCUS_ROUNDS * FOCUS_ARMS
FOCUS_VISITS = FOCUS_CROSSING + 2 * FOCUS_ARMS
DEST = (0xA4000400, 0xA4001400)
FOCUS_TARGETS = {DEST[0]: (-1, 3), DEST[1]: (-2, -1, 0, 2, 3, 5, 6)}
PERIOD = (3094 * 963 + 500) // 1000
TERMINAL = 173
LANDING = 89
PADDING = 300
RETURN = 3
WINDOWS = ((-1.5, 1.5), (10.5, 12))


def read_row(words, index):
    return dict(index=index, opening=words[:3], closing=words[3:6], bank=words[6:8], ri=words[8:10],
                primer=words[11], ledger=words[12], entry=words[13], padding=words[14], marker=words[15],
                done=words[17], after=words[18:21], flags=words[21], lead=words[22], age=words[23],
                destination=words[24], slot=words[25], terminal=words[26], clocks=words[27], line=words[28],
                guest_edge=[signed(x) for x in words[29:31]], words=(words[31:34], words[34:37]))


def slot_control(slot):
    if not slot:
        return "ALU"
    if slot == SLOTS[0]:
        return "early SW"
    if slot == SLOTS[-1]:
        return "late SW"
    return "moving SW"


def regions(edge, windows):
    """Classify the enclosing edge against periodic half-open windows."""
    regions = [(start + 30 * n, end + 30 * n)
               for n in range(edge[0] // 30 - 1, edge[1] // 30 + 2) for start, end in windows]
    if any(a <= edge[0] <= edge[1] < b for a, b in regions):
        return "inside"
    if all(edge[1] < a or edge[0] >= b for a, b in regions):
        return "outside"
    return "ambiguous"


def reduce_edge(edge):
    cut = (edge[0] + 6) // 30 * 30
    first, end = edge[0] - cut, edge[1] - cut
    return [[float(first), float(end)]] if end < 24 else [
        [float(first), 24], [-6, float(end - 30)],
    ]


def visit_plan(profile, index):
    if profile in FOCUS_PROFILES:
        i = FOCUS_VISITS - 1 - index if profile == FOCUS_PROFILES[1] else index
        quiet = i >= FOCUS_CROSSING
        block, arm = divmod(i, FOCUS_ARMS)
        if quiet:
            return quiet, 3 * (block - FOCUS_CROSSING // FOCUS_ARMS), DEST[arm == 2], FOCUS_SLOT if arm else 0
        step = (block + block // FOCUS_STEPS) % FOCUS_STEPS
        return quiet, 3 * step, DEST[arm != 1], FOCUS_SLOT

    i = VISITS - 1 - index if profile == PROFILES[1] else index
    quiet = i >= CROSSING_VISITS
    arm = i % ARMS
    slot = SLOTS[(arm - 1) % len(SLOTS)] if arm else 0
    dest = DEST[arm > len(SLOTS)]
    lead = 3 * ((i - CROSSING_VISITS) // ARMS if quiet else i // ARMS)
    return quiet, lead, dest, slot


def interaction_slot(lo, hi):
    """Classify closed bounds in half CPU clocks against half-open RCP slots."""
    k = lo // 3
    return k if hi < 3 * (k + 1) else None


def fit_row(row, group, clock, line, check):
    quiet, lead, dest, slot = visit_plan(group["profile"], row["index"])
    total, start_half, close_half = triplets(row["opening"] + row["closing"])
    first = row["opening"][2]
    phase = 2 * (delta(first, group["origin"]) % 3) + start_half
    if ((lead, dest, slot, 48 if quiet else 384, total, line) != (
            row["lead"], row["destination"], row["slot"], row["age"], row["clocks"], row["line"])
            or phase != lead % 6):
        raise ValueError(f"Visit {row['index']} did not realize the requested plan")
    if check:
        for bank, a in enumerate(DEST):
            for n, word in enumerate(row["words"][bank]):
                expected = 0x9B6239D5 if n == 1 and a == dest and slot else 0x5F217F64 ^ ((3 * bank + n) * 0x183D)
                if word != expected:
                    raise ValueError(f"Visit {row['index']} destination/guard mismatch")

    q = 4 * (delta(first, group["fit_base"]) - line * group["period"]) + 2 * start_half
    edge = tuple(x - q for x in clock.at(line))
    if check and not row["guest_edge"][0] <= edge[0] <= edge[1] <= row["guest_edge"][1]:
        raise ValueError(f"Visit {row['index']} edge falls outside the guest projection")
    half_cpu = edge
    edge = tuple(x / 2 for x in edge)
    # Single Count taps admit either CPU half. Use the fixed landing
    # interval and the quiet terminal/padding/return suffix to infer
    # a half only when it agrees with the individual recorded stamp.
    offsets = dict(entry=LANDING, terminal=total - RETURN - PADDING, padding=total - RETURN)
    tap_counts = {name: delta(row[name], first) for name in offsets}
    halves = {name: [offset + start_half - 2 * tap_counts[name]]
              if offset + start_half - 2 * tap_counts[name] in (0, 1) else [0, 1]
              for name, offset in offsets.items()}
    if row["flags"] or edge[0] <= offsets["terminal"] <= edge[1]:
        halves["terminal"] = halves["padding"] = [0, 1]
    tap_cpu = {name: [2 * tap_counts[name] + half - start_half for half in possible]
               for name, possible in halves.items()}
    intrinsic = (9 if dest == DEST[1] else 3) if slot else 0
    residual = {name: [value - nominal for value in tap_cpu[name]] for name, nominal in (
        ("entry", LANDING), ("terminal", LANDING + 30 * TERMINAL + intrinsic),
        ("padding", LANDING + 30 * TERMINAL + intrinsic + PADDING),
    )}
    fetch_clock = LANDING + 30 * slot if slot else None
    relative = tuple(x - 2 * (fetch_clock + 1) for x in half_cpu) if slot and not quiet else ()
    return dict(**row, phase=phase, quiet=quiet, treatment=slot_control(slot),
                opening_half=start_half, closing_half=close_half, tap_half_candidates=halves,
                tap_cpu=tap_cpu, tap_cpu_residual=residual, quiet_store_cost_cpu=intrinsic,
                edge_cpu=[float(x) for x in edge],
                edge_half_cpu=[str(x) for x in half_cpu], edge_mod30_cpu=reduce_edge(edge),
                edge_from_nominal_sw_cpu=[float(x - fetch_clock) for x in edge] if slot else None,
                interaction_edge_half_cpu=[str(x) for x in relative],
                interaction_slot=interaction_slot(*relative) if relative else None,
                original_windows=regions(edge, WINDOWS) if not quiet else "no-crossing",
                shifted_windows=regions(edge, [(a + intrinsic, b + intrinsic) for a, b in WINDOWS])
                if not quiet else "no-crossing",
                excess_cpu=total - (LANDING + 30 * TERMINAL + intrinsic + PADDING + RETURN))


def decode(data, check):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 1457, "SFI1"):
            raise ValueError("Expected #1457 SFI1 mailbox")
    if len(data) != HEADER.size + ROW.size * VISITS + MARK.size * MARKERS:
        raise ValueError("Invalid SFI1 payload length")
    h = HEADER.unpack_from(data)
    _, version, profile, flags, elapsed, count, markers, origin, fit_base, ri, period = h[:11]
    profiles = {1: PROFILES, 2: FOCUS_PROFILES}
    visits = FOCUS_VISITS if version == 2 else VISITS
    if (data[:4] != b"SFI1" or profile not in profiles.get(version, ())
            or count > visits or markers > MARKERS):
        raise ValueError("Invalid SFI1 packet header")
    if mailbox and mailbox["parameter"] != profile:
        raise ValueError("SFI1 mailbox selector differs from packet")
    rows = [read_row(ROW.unpack_from(data, HEADER.size + i * ROW.size), i) for i in range(count)]
    start = HEADER.size + ROW.size * VISITS
    shots = [read_marker(MARK.unpack_from(data, start + i * MARK.size), i) for i in range(markers)]
    group = dict(version=version, profile=profile, flags=flags, count=count, elapsed=elapsed, period=period, origin=origin,
                 fit_base=fit_base, ri=ri, mailbox=mailbox, visits=rows, markers=shots)
    if check and (flags or count != visits or markers != MARKERS or period != PERIOD or h[15:17] != h[17:19]
                  or h[19:] != (0, 0x03FF0000) or any(row["flags"] for row in rows)
                  or mailbox and not passing_result(mailbox["result"])):
        bad_rows = [(row["index"], row["flags"]) for row in rows if row["flags"]]
        raise ValueError(f"SFI1 selector {profile:#x} flags {flags:#x}, visits {count}, markers {markers}, rows {bad_rows}")
    try:
        clock, lines = fit_group(group, visits)
        fitted = [fit_row(row, group, clock, line, check) for row, line in zip(rows, lines, strict=True)]
        if version == 2:
            apply_quiet_controls(fitted, check)
        group["fitted"] = fitted
        group["clock"] = clock.report()
    except ValueError as exc:
        if check:
            raise
        group["fit_error"] = str(exc)
    return group


def apply_quiet_controls(rows, check):
    quiet = {(row["destination"], row["slot"], row["phase"]): row for row in rows if row["quiet"]}
    for row in rows:
        control = quiet.get((row["destination"], row["slot"], row["phase"]))
        if control is None:
            if check:
                raise ValueError(f"Visit {row['index']} has no matching quiet control")
            row["excess_cpu"] = None
            continue
        expected = LANDING + 30 * TERMINAL + row["quiet_store_cost_cpu"] + PADDING + RETURN
        if check and control["clocks"] != expected:
            raise ValueError(f"Quiet visit {control['index']} has invalid duration")
        row["quiet_index"] = control["index"]
        row["quiet_clocks"] = control["clocks"]
        row["excess_cpu"] = row["clocks"] - control["clocks"]


def report_focus(packets):
    resolved = defaultdict(list)
    targets = []
    straddles = []
    for packet_index, packet in enumerate(packets):
        if packet["profile"] not in FOCUS_PROFILES:
            continue
        counts = defaultdict(Counter)
        for row in packet.get("fitted", []):
            if row["quiet"]:
                continue
            visit = dict(packet=packet_index, index=row["index"], excess_cpu=row["excess_cpu"])
            dest, k = row["destination"], row["interaction_slot"]
            if k is None:
                straddles.append(visit)
            else:
                resolved[dest, k].append(visit)
                counts[dest, k][row["excess_cpu"]] += 1
        for dest, slots in FOCUS_TARGETS.items():
            for k in slots:
                targets.append(dict(packet=packet_index, destination=dest, k=k, excess_counts=dict(counts[dest, k])))
    slots = [dict(destination=dest, k=k, visits=visits,
                  disagreement=len({v["excess_cpu"] for v in visits}) > 1)
             for (dest, k), visits in sorted(resolved.items())]
    return dict(targets=targets, resolved=slots, straddles=straddles)


def summarize(packets):
    samples = defaultdict(Counter)
    for packet in packets:
        for row in packet.get("fitted", []):
            key = (packet["profile"], row["quiet"], row["destination"], row["slot"])
            samples[key][row["excess_cpu"]] += 1
    return [dict(profile=profile, quiet=quiet, dest=dest, slot=slot, residual_counts=dict(counts))
            for (profile, quiet, dest, slot), counts in sorted(samples.items())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packets = [decode(p.read_bytes(), args.check) for p in args.packets]
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(dict(packets=packets, summary=summarize(packets), focus=report_focus(packets)), indent=2))


if __name__ == "__main__":
    main()
