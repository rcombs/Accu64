#!/usr/bin/env python3
"""Decode the #2471 CLO1 cartridge load and DPC_CLOCK reference visits."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_cart_sp_turn_gap import SOURCES, STORE_VALUE, signed
from check_cart_vi_store import CACHED, DOM1, ROW, VI, aperture, decode_rows, valid_row
from check_icache_index_restart import relative
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


HEADER = Struct(">4s110I")
REFERENCE = Struct(">8I")
ROW_BYTES = ROW.size + REFERENCE.size
TARGETS = {**SOURCES, "clock": (0xa4100010, 0x4b6d8971)}
MASK = 0xffffff
PHASES = range(6)
EDGE_PROFILES = (16, 17)
RETURNS = ("stream", "slot", "before-jr", "before-gap", "resumed")
EDGE_CACHED = CACHED + 0xa0


def visit_plan(stores):
    cart = [("cartridge", lat) for lat in range(0x40, 0x42 if stores else 0x44)]
    groups = cart if stores else [*cart, ("cached", 0x40)]
    for (route, lat), source, gap, extra, load, phase in product(
            groups, TARGETS, range(3 if stores else 2), range(2), range(2), PHASES):
        dependent, store = (0, extra) if stores else (extra, 0)
        variant = 6 * gap + 4 * store + 2 * dependent + load
        yield dict(route=route, lat=lat, source=source, gap=gap, dependent=dependent,
                   load=load, store=store, phase=phase, variant=variant)


def edge_plan():
    groups = [("cartridge", lat) for lat in range(0x40, 0x44)] + [("cached", 0x40)]
    for route, lat in groups:
        forms = RETURNS if route == "cartridge" else RETURNS[:-1]
        for source, form, load, phase in product(TARGETS, forms, range(2), PHASES):
            variant = load if form == "stream" else 21 + 2 * (RETURNS.index(form) - 1) + load
            yield dict(route=route, lat=lat, source=source, form=form, gap=0, dependent=0,
                       load=load, store=0, phase=phase, variant=variant)


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, 2471, "CLO1"):
            raise ValueError("Expected a #2471 CLO1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated CLO1 header")
    magic, version, profile, expected, complete, flags, stride, rom, origin, *extra = HEADER.unpack_from(data)
    stores = profile in (14, 15)
    plan = list(edge_plan() if profile in EDGE_PROFILES else visit_plan(stores))
    if (magic != b"CLO1" or version != 1 or profile not in range(12, 18) or expected != len(plan)
            or complete > expected or stride != ROW_BYTES or len(data) != HEADER.size + complete * ROW_BYTES
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("Invalid CLO1 layout or selector")
    body = data[HEADER.size:]
    payloads = [body[offset:offset + ROW_BYTES] for offset in range(0, len(body), ROW_BYTES)]
    rows = decode_rows(b"".join(row[:ROW.size] for row in payloads), plan, profile in (13, 15, 17), "CLO1")
    for r, payload in zip(rows, payloads, strict=True):
        lo, first, hi, half, lo2, last, hi2, half2 = REFERENCE.unpack_from(payload, ROW.size)
        r["clock_reference"] = ((lo, first, hi, half), (lo2, last, hi2, half2))
        r["opening_half"] = relative(r["stamps"][1], r["stamps"][0]) - 1
        r["closing_half"] = relative(r["stamps"][4], r["stamps"][3]) - 1
        if r["source"] == "clock" and r["load"]:
            r["clock_sample"] = clock_sample(r)
    return dict(profile=profile, expected=expected, complete=complete, flags=flags, rom=rom, origin=origin,
                identity=tuple(extra[:5]), vi=tuple(extra[5:10]), mi_version=extra[10], domain_set=extra[11],
                original=tuple(extra[12:20]), restored=tuple(extra[20:28]),
                active=[tuple(extra[k:k + 8]) for k in range(28, 60, 8)],
                closed=[tuple(extra[k:k + 8]) for k in range(60, 92, 8)],
                saved_imem=tuple(extra[92:100]), dmem=tuple(extra[100:102]), mailbox=mailbox, rows=rows)


def clock_sample(row):
    """Use half CPU clocks relative to opening. Keep the unknown sample aperture."""
    opening = row["stamps"][2]
    half = row["opening_half"]
    before, after = row["clock_reference"]
    tick = row["reads"][1]
    first = 3 * ((tick - before[1]) & MASK) - 4 * relative(opening, before[0]) - 2 * half
    second = 4 * relative(after[0], opening) - 3 * ((after[1] - tick) & MASK) - 2 * half
    start = 4 * relative(row["taps"][0], opening) - 2 * half
    end = 4 * relative(row["taps"][1], opening) + 2 - 2 * half
    lo = max(first - 2, second - 2, start)
    hi = min(first + 4 * relative(before[2], before[0]) + 2,
             second + 4 * relative(after[2], after[0]) + 2, end)
    return dict(tick=tick, projections=(first, second), aperture=(lo, hi) if lo <= hi else None)


def clock_ok(row, origin):
    before, after = row["clock_reference"]
    width = relative(before[2], before[0])
    return (relative(before[3], before[0]) == relative(after[3], after[0]) == 1
            and 0 < width <= 64 and width == relative(after[2], after[0])
            and before[1] <= MASK and after[1] <= MASK
            and relative(before[0], origin) % 3 == relative(after[0], origin) % 3 == 2
            and relative(row["stamps"][0], before[2]) <= 128
            and relative(after[0], row["after"]) <= 256
            and relative(after[2], row["edge"][0]) < 2910
            and 0 < 3 * ((after[1] - before[1]) & MASK) == 4 * relative(after[0], before[0]))


def check(packet):
    if (packet["flags"] or packet["complete"] != packet["expected"] or not passing_result(packet["mailbox"])
            or packet["vi"] != VI or packet["mi_version"] != TARGETS["mi"][1] or packet["domain_set"] != 1
            or packet["original"] != packet["restored"] or packet["active"] != packet["closed"]
            or packet["dmem"][0] != packet["dmem"][1] or packet["rom"] % 512
            or not 0x10000000 <= packet["rom"] < 0x14000000):
        raise ValueError(f"CLO1 incomplete or rejected by ROM, flags {packet['flags']:#x}")
    active = 2 if packet["profile"] in (14, 15) else 4
    for i, timing in enumerate(packet["active"]):
        if timing != ((0x40 + i, *DOM1[1:], *packet["original"][4:]) if i < active else (0,) * 8):
            raise ValueError(f"CLO1 incorrect LAT state at index {i}")
    for r in packet["rows"]:
        address, value = TARGETS[r["source"]]
        cached_entry = CACHED if r.get("form", "stream") == "stream" else EDGE_CACHED
        entry = cached_entry if r["route"] == "cached" else packet["rom"] + 0xa0000000 + r["variant"] * 512
        settled = tuple(STORE_VALUE if r["store"] and i == 2 else 0xd04a1e83 ^ (0x231 * i) for i in range(8))
        word = r["reads"][1]
        sample = r.get("clock_sample")
        if (not valid_row(r, packet["origin"]) or not clock_ok(r, packet["origin"])
                or r["beam"] != (0, 0) or r["entry"] != entry or r["addresses"] != (address,) * 4
                or r["expected"] != (STORE_VALUE, value, value, r["phase"])
                or (sample is None and word != value) or (sample is not None and (word > MASK or sample["aperture"] is None))
                or r["reads"] != (STORE_VALUE, word, word if r["dependent"] else value, r["phase"])
                or r["settled"] != settled):
            raise ValueError(f"CLO1 row {r['cell']} failed")
    if any(group["bank_age"] is None for group in contrasts(packet)):
        raise ValueError("CLO1 contrast has no common BANK aperture")


def contrasts(packet):
    if packet["profile"] in EDGE_PROFILES:
        yield from edge_contrasts(packet)
        return
    index = {}
    fields = ("route", "lat", "source", "phase")
    stores = packet["profile"] in (14, 15)
    for r in packet["rows"]:
        key = tuple(r[field] for field in fields)
        index.setdefault(key, {})[r["gap"], r["store"] if stores else r["dependent"], r["load"]] = r
    for key, rows in sorted(index.items()):
        gap_count = 3 if stores else 2
        if len(rows) != gap_count * 4:
            continue
        result = dict(zip(fields, key), bank_age=aperture(rows.values()), gaps=[])
        for gap in range(gap_count):
            a, b, c, d = (rows[gap, extra, load] for extra, load in product(range(2), repeat=2))
            baseline = signed(b, a)
            comparison = signed(d, c)
            pair = dict(gap=gap, load=baseline, interaction=signed(comparison, baseline))
            pair["store" if stores else "dependent"] = signed(d, b)
            if key[2] == "clock":
                pair["clock_sample"] = (b["clock_sample"], d["clock_sample"])
                pair["clock_projection_difference"] = d["clock_sample"]["projections"][0] - b["clock_sample"]["projections"][0]
            result["gaps"].append(pair)
        if not stores:
            result["shifted_load"] = signed(result["gaps"][1]["load"], result["gaps"][0]["load"])
        yield result


def edge_contrasts(packet):
    fields = ("route", "lat", "source", "phase")
    groups = {}
    for row in packet["rows"]:
        key = tuple(row[field] for field in fields)
        groups.setdefault(key, {}).setdefault(row["form"], {})[row["load"]] = row
    for key, forms in groups.items():
        cohort = [row for pair in forms.values() for row in pair.values()]
        age = aperture(cohort)
        result = dict(zip(fields, key), bank_age=age, forms={})
        for form, pair in forms.items():
            if set(pair) != {0, 1}:
                continue
            sham, load = pair[0], pair[1]
            guarded = bool(age and all(valid_row(r, packet["origin"]) and clock_ok(r, packet["origin"])
                                       for r in pair.values()))
            sample = load.get("clock_sample")
            guarded &= sample is None or sample["aperture"] is not None
            result["forms"][form] = dict(valid=guarded, load=signed(load, sham) if guarded else None,
                                         sham_clocks=sham["clocks"], clock_sample=sample)
        baseline = result["forms"].get("stream")
        if baseline and baseline["valid"]:
            for form in result["forms"].values():
                if form["valid"]:
                    form["sham_minus_stream"] = form["sham_clocks"] - baseline["sham_clocks"]
                    form["load_minus_stream"] = {k: v - baseline["load"][k] for k, v in form["load"].items()}
                    if baseline["clock_sample"] is not None:
                        form["projection_minus_stream"] = (form["clock_sample"]["projections"][0]
                                                           - baseline["clock_sample"]["projections"][0])
        yield result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--raw", action="store_true", help="Decode even if the ROM verdict fails")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    output = []
    for path in args.packets:
        packet = decode(path.read_bytes())
        if not args.raw:
            check(packet)
        if args.json:
            packet["contrasts"] = list(contrasts(packet))
            output.append(packet)
        else:
            print(f"{path}: CLO1 {packet['profile']:#04x}, {packet['complete']}/{packet['expected']} visits, flags {packet['flags']:#x}")
    if args.json:
        print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
