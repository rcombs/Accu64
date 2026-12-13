#!/usr/bin/env python3
"""Decode the fixed-LW manual RDRAM placement and history crossover."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_mode_manual import ADDRESSES, ANCHOR, FIELDS, GUARDS, PATTERNS, aperture, quiet
from check_rdram_mode_width import TRACE, delta

HEADER = Struct(">47I")
ROW = Struct(">66I")
HEAD = ("magic version ready failed count stride completed pc entry mode type automatic base0 base1 anchor").split()
IDENTITY = ("sequence visit code pattern area offset address history store phase failed mi_before mi_after "
            "ri_before ri_after").split()
TRACE_FIELDS = (*TRACE, *(
    "preseed_repeat_lo preseed_repeat_hi preseed_repeat_hi_data preseed_repeat_lo_data "
    "written_repeat_lo written_repeat_hi written_repeat_hi_data written_repeat_lo_data "
    "setup_gate store_gate tap_gate setup_lo setup_hi anchor_value preseed_a preseed_b"
).split())
FINAL = ("guard0", "guard1", "guard2", "guard3", "peer_changed", "anchor_after", "restored_mask")
SEEDS = tuple((code, p) for code in (9, 10) for p in range(len(PATTERNS))) + ((64, 0),)
GATES = ((96, 448, 736), (512, 912, 1184))
ARMS = len(GATES) * len(SEEDS) * 8 * 4
WEAK_BYTE = 0x00ff0000
MASK = 0xffffffff


def span(trace, name):
    return [trace[name + "_lo"], trace[name + "_hi"]]


def decode(data):
    header = HEADER.unpack_from(data)
    p = dict(zip(HEAD, header[:len(HEAD)], strict=True))
    if ((p["magic"], p["version"], p["stride"], p["count"]) != (0x524d5031, 1, ROW.size, 2 * ARMS)
            or len(data) != HEADER.size + p["count"] * ROW.size or p["completed"] > p["count"]):
        raise ValueError("Unexpected manual placement report")
    p["before"] = dict(zip(FIELDS, header[15:31], strict=True))
    p["after"] = dict(zip(FIELDS, header[31:], strict=True))
    p.update(sha256=sha256(data).hexdigest(), rows=[])
    for i, words in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        if not words[0]:
            continue
        r = dict(zip(IDENTITY, words[:15], strict=True))
        t = dict(zip(TRACE_FIELDS, words[15:-7], strict=True))
        r.update(zip(FINAL, words[-7:], strict=True))
        r.update(index=i, trace=t, raw=t["raw_lo"], expected=PATTERNS[r["pattern"]][r["offset"] // 4 & 1])
        r["mode_open"] = aperture([t["tap_lo"], t["tap_lo"]], span(t, "mode"))
        r["mode_age"] = aperture(span(t, "tap"), span(t, "mode"))
        r["store_age"] = aperture(span(t, "tap"), span(t, "write"))
        r["setup_age"] = aperture(span(t, "setup"), span(t, "mode"))
        r["elapsed"] = delta(t["tap_hi"], t["tap_lo"])
        r["survived"] = r["raw"] & r["expected"]
        r["outside_weak"] = r["survived"] & ~WEAK_BYTE
        r["unexpected"] = r["raw"] & ~r["expected"]
        bank = "preseed" if r["offset"] < 16 else "written"
        word = "lo" if r["offset"] & 4 else "hi"
        r["auto_first"] = t[f"{bank}_{word}_data"]
        r["auto_repeat"] = t[f"{bank}_repeat_{word}_data"]
        p["rows"].append(r)
    return p


def functional(p):
    issues = []
    if not p["ready"] or p["failed"] or p["completed"] != 2 * ARMS or len(p["rows"]) != p["completed"]:
        issues.append(("guest", p["completed"], p["failed"]))
    if not quiet(p["before"]) or not quiet(p["after"]):
        issues.append(("quiet setup or restore",))
    if (p["pc"], p["mode"], p["base0"], p["base1"], p["anchor"]) != (0xa40018b0, 0xa3f0100c, *ADDRESSES, 0x501040):
        issues.append(("fixed sampler and source placement",))

    for r in p["rows"]:
        v, i = divmod(r["index"], ARMS)
        time_seed, j = divmod(i, 8 * 4)
        phase, seed = divmod(time_seed, len(SEEDS))
        area, sub = divmod(j // 4, 4)
        offset = 8 + sub * 4
        if (r["sequence"], r["visit"], r["phase"], r["code"], r["pattern"], r["area"],
            r["offset"], r["address"], r["history"], r["store"]) != (
                v * ARMS + (ARMS - i if v else i + 1), v, phase, *SEEDS[seed], area, offset,
                ADDRESSES[area] + offset, i >> 1 & 1, i & 1):
            issues.append((r["index"], "row identity"))
        t = r["trace"]
        if (r["failed"] or tuple(r[f"guard{i}"] for i in range(4)) != GUARDS or r["peer_changed"]
                or r["restored_mask"] or r["anchor_after"] != ANCHOR
                or r["mi_before"] != p["before"]["mi_mode"] & 0x7f or r["mi_before"] != r["mi_after"]
                or (r["ri_before"] ^ r["ri_after"]) & ~0x10000 or not r["ri_after"] & 0x20000
                or t["restore"] != p["automatic"] or not t["auto"] & 0x02000000):
            issues.append((r["index"], "device or scratch guards"))
        gates = tuple(t[f"{k}_gate"] for k in ("setup", "store", "tap"))
        clocks = [delta(clock, t["mode_lo"]) for name in (
            "mode", "setup", "write", "tap", "weak", "restore", "preseed", "written", "auto",
            "preseed_repeat", "written_repeat")
                  for clock in span(t, name)]
        if gates != GATES[phase] or clocks != sorted(clocks) or clocks[-1] >= 25000 or clocks[11] >= 5000:
            issues.append((r["index"], "count plan"))
        if (t["raw_hi"] != (MASK if r["raw"] & (1 << 31) else 0)
                or (r["code"] == 64 and (r["raw"], r["auto_repeat"]) != (r["expected"], r["expected"]))):
            issues.append((r["index"], "signed LW or AUTO control"))
    return issues


def intersection(x, y):
    lo, hi = max(x[0], y[0]), min(x[1], y[1])
    return [lo, hi] if lo <= hi else None


def compare_row(before, after):
    return dict(sequences=[before["sequence"], after["sequence"]],
                addresses=[before["address"], after["address"]],
                before_open=before["mode_open"], after_open=after["mode_open"],
                mode_open=intersection(before["mode_open"], after["mode_open"]),
                mode_age=intersection(before["mode_age"], after["mode_age"]),
                raw=[before["raw"], after["raw"]],
                outside_weak=[before["outside_weak"], after["outside_weak"]],
                bits_delta=after["outside_weak"].bit_count() - before["outside_weak"].bit_count(),
                lw_span_delta=after["elapsed"] - before["elapsed"],
                open_after_mode_delta=after["mode_open"][0] - before["mode_open"][0],
                auto_repeat=[before["auto_repeat"], after["auto_repeat"]])


def comparisons(p):
    fields = ("visit", "phase", "code", "pattern", "area", "offset", "history", "store")
    grouped = {tuple(r[k] for k in fields): r for r in p["rows"]}
    for key, after in grouped.items():
        for field, reference, label in (
            (4, 0, "far-minus-near"), (5, after["offset"] - 8, "written-pair-minus-preseed"),
            (6, 0, "setup-minus-sham"), (7, 0, "store-minus-sham"),
        ):
            if key[field] == reference or (field == 5 and after["offset"] < 16):
                continue
            before = grouped.get((*key[:field], reference, *key[field + 1:]))
            if before:
                yield dict(kind=label, **dict(zip(fields, key, strict=True)), **compare_row(before, after))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    p = decode(args.packet.read_bytes())
    issues = functional(p)
    print(f'RMP1 {p["completed"]}/{p["count"]} visits, flags {p["failed"]:#x}, {len(issues)} issues')
    for issue in issues[:12]:
        print(issue)
    if args.json:
        p.update(issues=issues, comparisons=list(comparisons(p)))
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    return bool(args.check and issues)


if __name__ == "__main__":
    raise SystemExit(main())
