#!/usr/bin/env python3
"""Decode VFP1 bank selections and independent SP/CPU observation visits."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed

NAMES = """
magic version profile expected count flags stride elapsed origin code donor_pc
incumbent_pc follow_pc cpu_pc local_pc status_pc pitch config line port owns_bank
previous_ri final_ri
""".split()
NAMES += [f"{prefix}_{i}" for prefix in ("saved_video", "restored_video") for i in range(15)]
NAMES += [f"{prefix}_{i}" for prefix in ("previous_bank", "restored_bank") for i in range(128)]
BASE = """
mode block path focus donor competitor observer order placement flags source h v
before_port stop_port after_ri sp_status sp_dram sp_len mi opponent0 opponent1
guard_errors bank_errors
""".split()
CLOCK = """
step_count beam_lo beam_hi beam_before beam_at ri_lo ri_hi ri_before ri_at
stop_lo stop_hi stop_line done
""".split()
STEP = "age op address data_hi data_lo open close value".split()
HEADER = Struct(f">{len(NAMES)}I")
RECORD = Struct(f">{len(BASE) + 4 * len(STEP) + len(CLOCK) + 128}I")
PATHS = ("cal", "sp-with-donor", "sp-local", "cpu", "queued-donor", "queued-status", "queued-local",
         "cpu-donor", "sp-donor", "same-value", "disjoint", "sp-backing", "cpu-backing",
         "parked", "queued", "queue-status", "queue-local", "remote")
OPS = ("sham", "donor", "incumbent", "follow", "cpu", "local", "status", "write")
VIDEOS = ("ordinary", "shifted", "empty")
RAM = 0x4A1200E0
DONOR = 0xB7A600E0
SENTINEL = 0x952461E0
SP_TAG = 0x6F4800E0
SP_OLD = 0x235A904C
BAD_BANK = 8


def phase(row, first, last, origin):
    return [signed(first - row[origin]), signed(last - row[origin])]


def aperture(row, count, origin):
    return [signed(count - row[f"{origin}_hi"]), signed(count - row[f"{origin}_lo"])]


def bank_choice(block, values):
    offset = (1 - block) * 64
    word = block * 32
    seen = values[offset:offset + 2]
    old = [RAM | (word << 8), RAM | ((word + 1) << 8)]
    new = [DONOR | (word << 8), DONOR | ((word + 1) << 8)]
    seeded = [SENTINEL | (offset << 8), SENTINEL | ((offset + 1) << 8)]
    return next((label for label, pair in (("old", old), ("new", new), ("seed", seeded))
                 if seen == pair), "mixed")


def decode(raw, *, race=False):
    header = dict(zip(NAMES, HEADER.unpack_from(raw), strict=True))
    magic = 0x56465231 if race else 0x56465031
    if (header["magic"], header["version"], header["stride"]) != (magic, 1, RECORD.size):
        raise ValueError("Invalid VI fetch header")
    if len(raw) != HEADER.size + header["count"] * RECORD.size:
        raise ValueError("Unexpected VFP1 packet length")
    rows = []
    for words in RECORD.iter_unpack(raw[HEADER.size:]):
        row = dict(zip(BASE, words[:len(BASE)], strict=True))
        start = len(BASE)
        steps = words[start:start + 4 * len(STEP)]
        start += len(steps)
        row.update(zip(CLOCK, words[start:start + len(CLOCK)], strict=True))
        row["banks"] = list(words[-128:])
        row["path_name"] = PATHS[row["path"]]
        row["video"] = VIDEOS[row["mode"]]
        row["head"] = bank_choice(0, row["banks"])
        row["continuation"] = bank_choice(1, row["banks"])
        row["steps"] = []
        for index in range(row["step_count"]):
            start = index * len(STEP)
            step = dict(zip(STEP, steps[start:start + len(STEP)], strict=True))
            step["name"] = OPS[step["op"]]
            if row["done"]:
                step["from_beam_hi"] = phase(row, step["open"], step["close"], "beam_hi")
                step["beam_open"] = aperture(row, step["open"], "beam")
                step["beam_aperture"] = [signed(step["open"] - row["beam_hi"]),
                                         signed(step["close"] - row["beam_lo"])]
                if row["ri_hi"]:
                    step["ri_open"] = aperture(row, step["open"], "ri")
                step["duration"] = signed(step["close"] - step["open"])
            if step["name"] == "local":
                step["data"] = {SP_OLD: "old", SP_TAG: "new"}.get(step["value"], "other")
            if step["name"] == "status":
                step["queued_and_busy"] = step["value"] & 12 == 12
            row["steps"].append(step)
        rows.append(row)
    return header, rows


def contrast(rows):
    cells = defaultdict(dict)
    for r in rows:
        if (r["flags"] & ~BAD_BANK or not r["done"] or
                r["path_name"] not in ("cpu", "sp-local", "queued-local", "queued-status")):
            continue
        step = r["steps"][-1]
        key = (r["path_name"], r["order"], r["placement"], r["focus"], r["block"],
               r["competitor"], r["observer"])
        cells[key][r["mode"]] = (r, step)
    pairs = []
    for key, cell in cells.items():
        if 2 not in cell:
            continue
        closed, baseline = cell[2]
        for mode in (0, 1):
            if mode not in cell:
                continue
            visible, active = cell[mode]
            same_bank = visible["ri_at"] == closed["ri_at"]
            active_open = active["beam_open"]
            baseline_open = baseline["beam_open"]
            pairs.append(dict(key=key, mode=VIDEOS[mode], same_bank=same_bank,
                              bank_checks_failed=bool((visible["flags"] | closed["flags"]) & BAD_BANK),
                              beam_overlap=bool(intersection(active_open, baseline_open)),
                              ri_overlap=bool(intersection(active["ri_open"], baseline["ri_open"])),
                              opening_delta=difference(active_open, baseline_open),
                              duration_delta=active["duration"] - baseline["duration"],
                              visible_value=active["value"], blank_value=baseline["value"]))
    return pairs


def donor_contrasts(rows):
    def key(row):
        return tuple(row[field] for field in ("order", "placement", "mode", "block", "donor"))

    quiet = {key(row): row for row in rows if not row["flags"] and row["path_name"] == "cal"}
    pairs = []
    for active in rows:
        if active["flags"] or active["path_name"] not in ("sp-with-donor", "queued-donor"):
            continue
        control = quiet.get(key(active))
        if control is None:
            continue
        donor = next(s for s in active["steps"] if s["name"] == "donor")
        baseline = next(s for s in control["steps"] if s["name"] == "donor")
        offer = next(s for s in active["steps"] if s["name"] == "follow")
        bank = ("head", "continuation")[active["block"]]
        pairs.append(dict(key=key(active), path=active["path_name"], offer=active["competitor"],
                          same_bank=active["ri_at"] == control["ri_at"],
                          beam_overlap=bool(intersection(donor["beam_open"], baseline["beam_open"])),
                          ri_overlap=bool(intersection(donor["ri_open"], baseline["ri_open"])),
                          donor_opening_delta=difference(donor["beam_open"], baseline["beam_open"]),
                          donor_minus_offer=difference(donor["from_beam_hi"], offer["from_beam_hi"]),
                          control=control[bank], active=active[bank]))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    raw = args.packet.read_bytes()
    if raw.startswith(b"ASMB"):
        from scope_mailbox import decode as mailbox
        _, raw = mailbox(raw)
    header, rows = decode(raw)
    print(json.dumps(dict(header=header, rows=rows, observer_contrasts=contrast(rows),
                          donor_contrasts=donor_contrasts(rows)), indent=2))
    if args.check and (header["flags"] or header["count"] != header["expected"] or not rows or
                       any(r["flags"] or not r["done"] for r in rows)):
        parser.exit(1, "VFP1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
