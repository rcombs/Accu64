#!/usr/bin/env python3
"""Decode cached zeroing and indexed writeback/invalidate under VI scanout."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import VI_NAMES

MAGIC, VERSION = 0x44495631, 1
VISITS, STORE_BYTES, INDICES, LINE = 4, 65536, 512, 192
APERTURES = ("blank", "visible")
DIRTY = (-1, 0, 16, 128, 512)
ARMS = ("invalid", "clean", "dirty16", "dirty128", "dirty512")
CONTROL, H_VISIBLE = 0x13016, 0x006c02ec
HEADER = struct.Struct(">24I")
ROW = struct.Struct(">7Ii44I")
TOTAL = VISITS * len(APERTURES) * len(ARMS)
SIZE = HEADER.size + TOTAL * ROW.size
DEVICES = ("sp", "dpc", "start", "end", "current", "clock", "cmd_busy", "pipe_busy",
           "ai_len", "ai_status", "pi", "si", "mi")
EVENTS = ("store", "store_sync", "sweep", "sweep_sync")

# First two cold SC64 boots. Use 256 Count of slack rounded out
# to 64 for zeroing. Use 64 rounded out to 16 for the index sweep.
STORE_BANDS = {"blank": (140928, 141504), "visible": (160320, 161024),
               "visible_minus_blank": (19136, 19840)}
SWEEP_BANDS = {
    "blank": {"invalid": (1984, 2128), "clean": (2496, 2640), "dirty16": (2624, 2768),
              "dirty128": (3248, 3392), "dirty512": (5424, 5584)},
    "visible": {"invalid": (1984, 2128), "clean": (2496, 2640), "dirty16": (2624, 2784),
                "dirty128": (3440, 3600), "dirty512": (6512, 6704)},
    "visible_minus_blank": {"invalid": (-80, 64), "clean": (-80, 80), "dirty16": (-80, 80),
                            "dirty128": (112, 288), "dirty512": (1008, 1200)},
}


def elapsed(a, b):
    return (a - b) & 0xffffffff


def epoch(words):
    lo, hi, previous, current, start, issued, drained = words
    return dict(edge=[lo, hi], lines=[previous, current], stamps=[start, issued, drained],
                from_edge=[elapsed(start, hi), elapsed(start, lo)],
                issued=elapsed(issued, start), sync=elapsed(drained, issued))


def row(words):
    fields = ("failed", "h_start", "mode_write_line", "control", "prefix_errors",
              "tail_errors", "guard_errors", "dirty")
    return dict(zip(fields, words[:8], strict=True),
                before=dict(zip(DEVICES, words[8:21], strict=True)),
                after=dict(zip(DEVICES, words[21:34], strict=True)),
                zeroing=epoch(words[34:41]), index=epoch(words[41:48]),
                cached_before=words[48], backing_before=words[49],
                writeback_errors=words[50], stale_errors=words[51])


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    header = HEADER.unpack_from(raw)
    if header[:3] != (MAGIC, VERSION, 1):
        raise ValueError("Missing completed indexed D-cache VI report")
    trials = iter(ROW.iter_unpack(raw[HEADER.size:]))
    return dict(
        failed=header[3], tv=header[4], complete=header[5], store_bytes=header[6],
        indices=header[7], data=header[8], framebuffer=header[9],
        vi=dict(zip(VI_NAMES, header[10:], strict=True)),
        visits=[{mode: {arm: row(next(trials)) for arm in ARMS} for mode in APERTURES}
                for _ in range(VISITS)],
    )


def quiet(d):
    return (d["sp"] & 0xd == 1 and not d["dpc"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3)


def functional_issues(data):
    problems = []
    if (data["failed"], data["tv"], data["complete"], data["store_bytes"], data["indices"]) != (
        0, 1, TOTAL, STORE_BYTES, INDICES
    ):
        problems.append(f"Setup {data['failed']:#x}, {data['complete']}/{TOTAL} completed")
    vi = data["vi"]
    if (not data["data"] or data["data"] & 8191 or not data["framebuffer"] or
            (vi["control"], vi["origin"], vi["width"], vi["v_sync"], vi["h_sync"],
             vi["leap"], vi["h_start"], vi["v_start"], vi["x_scale"], vi["y_scale"]) != (
                CONTROL, data["framebuffer"], 320, 525, 3093, 0x0c150c15, 0, 0x002501ff, 512, 1024)):
        problems.append("NTSC scanout or data placement")
    for number, visit in enumerate(data["visits"], 1):
        for mode, rows in visit.items():
            for arm, expected in zip(ARMS, DIRTY, strict=True):
                r = rows[arm]
                label = f"Visit {number} {mode} {arm}"
                if not r["zeroing"]["issued"] and not r["index"]["issued"]:
                    problems.append(f"{label}: no timing samples")
                    continue
                if (r["failed"] or r["dirty"] != expected or r["control"] != CONTROL
                        or r["h_start"] != (H_VISIBLE if mode == "visible" else 0)
                        or r["mode_write_line"] & 0x3fe != 522):
                    problems.append(f"{label}: guest flags {r['failed']:#x} or setup")
                if any(r[key] for key in ("prefix_errors", "tail_errors", "guard_errors", "cached_before",
                                          "backing_before", "writeback_errors", "stale_errors")):
                    problems.append(f"{label}: data writeback, invalidation or guards")
                if (not quiet(r["before"]) or not quiet(r["after"])
                        or any(r["before"][k] != r["after"][k] for k in ("start", "end", "current"))):
                    problems.append(f"{label}: unexpected device activity")
                for event in ("zeroing", "index"):
                    e = r[event]
                    if ([x & 0x3fe for x in e["lines"]] != [LINE - 2, LINE]
                            or not 0 <= e["from_edge"][0] <= e["from_edge"][1] <= 192
                            or not 0 < e["issued"] < 2000000 or not 0 < e["sync"] < 1024):
                        problems.append(f"{label}: invalid {event} bracket")
    return problems


def measurements(r):
    store, sweep = r["zeroing"], r["index"]
    return dict(store=store["issued"], store_sync=store["sync"],
                sweep=sweep["issued"], sweep_sync=sweep["sync"])


def paired(visit):
    arms = {mode: {arm: measurements(r) for arm, r in rows.items()} for mode, rows in visit.items()}
    scanout = {arm: {e: arms["visible"][arm][e] - arms["blank"][arm][e] for e in EVENTS}
               for arm in ARMS}
    versus_clean = {
        mode: {arm: {e: rows[arm][e] - rows["clean"][e] for e in EVENTS} for arm in ARMS if arm != "clean"}
        for mode, rows in arms.items()
    }
    return dict(absolute=arms, visible_minus_blank=scanout, versus_clean=versus_clean)


def ranges(rows):
    return {e: [min(r[e] for r in rows), max(r[e] for r in rows)] for e in EVENTS}


def timing_issues(visits):
    problems = []
    for number, visit in enumerate(visits, 1):
        measurements = {**visit["absolute"], "visible_minus_blank": visit["visible_minus_blank"]}
        for mode, arms in measurements.items():
            for arm, sample in arms.items():
                for event, band in (("store", STORE_BANDS[mode]), ("sweep", SWEEP_BANDS[mode][arm])):
                    lo, hi = band
                    actual = sample[event]
                    if not lo <= actual <= hi:
                        problems.append(f"Visit {number} {mode} {arm} {event} {actual}, expected [{lo}, {hi}]")
    return problems


def summary(data):
    visits = [paired(v) for v in data["visits"]]
    problems = functional_issues(data)
    return dict(
        complete=data["complete"], functional_issues=problems,
        timing_issues=timing_issues(visits) if not problems else None,
        qualified_bands=dict(store=STORE_BANDS, sweep=SWEEP_BANDS),
        absolute={mode: {arm: ranges([v["absolute"][mode][arm] for v in visits]) for arm in ARMS}
                  for mode in APERTURES},
        visible_minus_blank={arm: ranges([v["visible_minus_blank"][arm] for v in visits]) for arm in ARMS},
        versus_clean={mode: {arm: ranges([v["versus_clean"][mode][arm] for v in visits])
                             for arm in ARMS if arm != "clean"} for mode in APERTURES},
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="verify geometry, data and device controls")
    parser.add_argument("--check-timing", action="store_true", help="score hardware-qualified timing bands")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_timing:
            problems = functional_issues(data)
            if args.check_timing and not problems:
                problems = timing_issues([paired(v) for v in data["visits"]])
            if problems:
                raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
