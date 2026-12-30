#!/usr/bin/env python3
"""Retain cold emulator loop deltas and the independent warm #4057 holdouts."""

import argparse
from collections import defaultdict
from fractions import Fraction
from hashlib import sha256
import json
from math import ceil, floor
from pathlib import Path

from analyze_reset_bank_phase import fit, forecast, period_window, project, raw_interval, shaped_interval, take
from check_ipl_watch_phase import check as check_iwr_phase, decode as decode_iwr_phase
from check_reset_timing import check, decode
from scope_mailbox import decode as decode_mailbox


CUTS = ("ae", "ac", "ad", "a7")
LEGS = ("response4", "response4_to_loop", "loop", "loop_to_offer5", "offer5_to_response5",
        "response5_to_response11", "response11_to_first_fetch")


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def receipt(path):
    return json.loads(path.read_bytes())


def read_native_loop(path):
    pcs = defaultdict(list)
    for row in path.with_suffix(".cuts").read_text().splitlines():
        tag, pc, _count, master = row.split()
        if tag != "P":
            raise ValueError(f"Unexpected PC trace record in {path}")
        pcs[pc].append(int(master))
    si = [tuple(map(int, line.split()[1:3])) for line in path.with_suffix(".si").read_text().splitlines()][:11]
    loop = pcs["a40011f8"]
    if (len(loop) != 1008 or len(si) != 11 or not all(a < b for a, b in zip(loop, loop[1:]))
            or len(pcs["a4000040"]) != 1):
        raise ValueError(f"Missing loop or serial witness in {path}")
    legs = (si[3][1], loop[0] - si[3][1], loop[-1] - loop[0], si[4][0] - loop[-1], si[4][1] - si[4][0],
            si[10][1] - si[4][1], pcs["a4000040"][0] - si[10][1])
    return dict(legs=legs, loop=loop, serial=si, first_fetch=pcs["a4000040"][0])


def cold_loop(root, name):
    a, m = [read_native_loop(root / f"{e}805_{name}") for e in "am"]
    identities = {}
    for engine, prefix in (("ares", "a"), ("mupen", "m")):
        path = root / f"{prefix}805_{name}-entryclock.json"
        manifest = digest(root / f"{prefix}805-manifest.json")
        if receipt(path)["reference_build"]["manifest"] != manifest:
            raise ValueError(f"Cold trace manifest differs for {engine} {name}")
        identities[engine] = dict(manifest_sha256=manifest, entry_clock_sha256=digest(path))
    differences = [m1 - m0 - a1 + a0 for a0, a1, m0, m1 in zip(a["loop"], a["loop"][1:], m["loop"], m["loop"][1:])]
    prefix = [b - m["loop"][0] - (a1 - a["loop"][0]) for a1, b in zip(a["loop"], m["loop"], strict=True)]
    legs = dict(zip(LEGS, (b - a1 for a1, b in zip(a["legs"], m["legs"], strict=True)), strict=True))
    return dict(h_sync=2047, master_ticks_per_count=4, ares=a, mupen=m, legs_mupen_minus_ares=legs,
                prefix_mupen_minus_ares=prefix, first_differing_steps=[(i + 1, x) for i, x in enumerate(differences) if x][:8],
                delta_offer5=legs["response4"] + legs["response4_to_loop"] + legs["loop"] + legs["loop_to_offer5"],
                delta_response5=sum(legs[k] for k in LEGS[:5]),
                entry_clock_manifests=identities)


def freeze_launch(packet):
    predictions = []
    # The declared prior, launch reads and ranks constrain the fit. The
    # terminal read timestamps and vector stamp enter only the holdout.
    period = period_window(packet)
    for rotation in (None, 0, 1, 2):
        interval = raw_interval if rotation is None else lambda row: shaped_interval(row, rotation)
        train = [(row, interval(row)) for row in packet["launch"]]
        held = [(row, interval(row)) for row in packet["terminal_train"]]
        regions = fit(train, period)
        if regions:
            # Re-label the independent BANK holdout from its first read
            # bracket. The observer's vector time never selects a rank.
            start = held[0][0]["rank"]
            (lo, hi), = raw_interval(held[0][0])
            ranks = [(t - phase) / slope for poly in regions for slope, phase in poly for t in (lo, hi)]
            aliases = []
            for rank in range(ceil(min(ranks)), floor(max(ranks)) + 1):
                rows = [(dict(row, rank=row["rank"] + rank - start), brackets) for row, brackets in held]
                aliases.append(dict(first_rank=rank, first_held_cutoff=project(regions, rank), held=forecast(regions, rows)))
            next_cut = project(regions, 1)
            vector = 4 * packet["duration"]
            predictions.append(dict(rotation=rotation, launch_cutoff=project(regions, 0),
                                    next_cutoff=next_cut, terminal_rank_aliases=aliases,
                                    closing_minus_next_cutoff_count=(-next_cut[1] / 4, (2 - next_cut[0]) / 4),
                                    vector_minus_next_cutoff_count=((vector - next_cut[1]) / 4,
                                                                     (vector + 2 - next_cut[0]) / 4)))
    return predictions


def warm_visit(root, selector):
    visit = root / "scoped" / f"reset-{selector}"
    capture = receipt(visit / "receipt.json")
    rom = digest(root / "scoped" / f"{selector}.z64")
    if capture["rom"] != rom:
        raise ValueError(f"Original ROM identity differs for {selector}")
    path = visit / "mailbox.bin"
    data = path.read_bytes()
    hardware = decode(data)
    check(hardware, int(capture["nonce"], 16))
    if sha256(decode_mailbox(data)[1]).hexdigest() != capture["packet_sha256"]:
        raise ValueError(f"Original packet identity differs for {selector}")
    console = take(path)
    native = {}
    for profile in ("common", "warm"):
        native[profile] = {}
        for engine in ("ares", "mupen"):
            key = f"{profile}-{engine}-{selector}"
            directory = root / "native"
            if engine == "ares":
                path = directory / f"proof-{key}" / "mailbox.bin"
                metadata = receipt(directory / (key + ".json"))
                if metadata["boot"]["packet_sha256"] != digest(path):
                    raise ValueError(f"Native packet does not match its receipt for {key}")
            else:
                path = directory / (key + ".mailbox.bin")
                metadata = receipt(directory / (key + ".receipt.json"))
            if metadata["rom"] != rom:
                raise ValueError(f"Native ROM identity differs for {key}")
            replay = take(path)
            if replay["profile"] != console["profile"] or replay["video_ticks"] != console["video_ticks"]:
                raise ValueError(f"Native launch geometry differs for {key}")
            native[profile][engine] = dict(duration=replay["duration"], launch=replay["raw_launch_age"], receipt=metadata)
    return dict(rom_sha256=rom, console=console, handlers=hardware["split"]["stages"],
                provenance=capture, frozen_launch=freeze_launch(console), native=native)


def contrasts(warm):
    results = []
    for name, first, last in (("near_head_to_middle", "ae", "ac"), ("far_middle_to_tail", "ad", "a7"),
                              ("middle_far_minus_near", "ac", "ad")):
        a, b = warm[first], warm[last]
        physical = b["console"]["duration"] - a["console"]["duration"]
        variants = {profile: {engine: b["native"][profile][engine]["duration"] - a["native"][profile][engine]["duration"]
                              for engine in ("ares", "mupen")} for profile in ("common", "warm")}
        residuals = {profile: {engine: value - physical for engine, value in engines.items()}
                     for profile, engines in variants.items()}
        results.append(dict(contrast=name, visits=(first, last), physical_count=physical,
                            physical_half_bound_count=(physical - 1, physical + 1), native_count=variants,
                            native_minus_physical_count=residuals,
                            residual_half_bounds={profile: {engine: (v - 2, v + 2) for engine, v in engines.items()}
                                                  for profile, engines in residuals.items()}))
    return results


def short_reissue(root):
    result = []
    for selector in range(0xc0, 0xc6):
        visit = root / "physical" / f"visit-{selector:x}"
        path = visit / "mailbox.bin"
        meta = receipt(visit / "receipt.json")
        rom = root / ("rom" if selector < 0xc4 else "rom-outer") / f"{selector:x}.z64"
        data = path.read_bytes()
        hardware = decode(data)
        check(hardware, int(meta["nonce"], 16))
        if digest(rom) != meta["rom"] or sha256(decode_mailbox(data)[1]).hexdigest() != meta["packet_sha256"]:
            raise ValueError(f"Reissue identity differs for {selector:x}")
        p = take(path)
        # ERET is at least five CPU clocks after the leave stamp. The
        # second vector's Count is an upper bound on a *trapped* fetch.
        result.append(dict(selector=selector, provenance=meta, leave=p["leave"], vector=p["terminal"],
                           video_ticks=p["video_ticks"], raw_launch_age=p["raw_launch_age"],
                           close_to_vector_count=p["duration"],
                           handlers=hardware["split"]["stages"],
                           trapped_acquisition_after_leave_count=(Fraction(5, 2), Fraction(2 * p["duration"] + 1, 2)),
                           frozen_launch=freeze_launch(p)))
    return result


def portable_controls(root):
    results = []
    for selector in (8, 9):
        visit = root / "qualified" / f"visit-{selector}"
        data = (visit / "mailbox.bin").read_bytes()
        meta = receipt(visit / "receipt.json")
        check_iwr_phase(decode_iwr_phase(data))
        if (meta["rom"] != digest(root / f"sel-{selector}.z64") or
                sha256(decode_mailbox(data)[1]).hexdigest() != meta["packet_sha256"]):
            raise ValueError(f"Portable IWR identity differs for {selector}")
        results.append(meta)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("interior", type=Path)
    parser.add_argument("phase_transfer", type=Path)
    parser.add_argument("cold_trace", type=Path)
    parser.add_argument("--portable-control", type=Path)
    args = parser.parse_args()
    try:
        warm = {cut: warm_visit(args.interior, cut) for cut in CUTS}
        result = dict(cold=[cold_loop(args.cold_trace, phase) for phase in ("h61", "h38")], warm=warm,
                      warm_contrasts=contrasts(warm), short_reissue=short_reissue(args.phase_transfer))
        if args.portable_control:
            result["portable_controls"] = portable_controls(args.portable_control)
        print(json.dumps(result, indent=2, default=str))
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
