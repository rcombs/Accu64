#!/usr/bin/env python3
"""Decode graphics yield and mapped DPC backlog records (Accu64 #1158)."""

import argparse
import json
from pathlib import Path

from check_text import batches

ID = 1158
ARMS = ("live", "no-yield", "drained")
SP_EVENTS = ("first", "final", "audio")
DPC_SAMPLES = ("yield", "before_resume", "after_resume", "middle_end",
               "final_sp", "before_audio", "dp")
LAYOUT = {
    "": ("failed segments launch_vi h_start origin ai_launch ai_audio request_lo request_hi prefix_lo prefix_hi",
         "xdxxxxxdddd"),
    "SP": ("release_lo release_hi lo hi pc status mi after_ack audio_lo audio_hi", "ddddxxxxdd"),
    "DPC": ("lo hi start end current status mi beam unread audio_lo audio_hi", "ddxxxxxxddd"),
    "DP": ("terminal_lo terminal_hi lo hi after_ack audio_lo audio_hi pixel0 pixel1 pixel2 pixel3 guard0 guard1",
           "ddddxddxxxxxx"),
}
MISSING = [-2147483648, -2147483648]


def interval(after, before):
    return [after[0] - before[1], after[1] - before[0]] if after[1] and before[1] else MISSING


def bracket(row, prefix=""):
    return [row[prefix + "lo"], row[prefix + "hi"]]


def decode(text, generation):
    groups = dict(batches(text))
    if generation is None:
        generation = next(reversed(groups))
    status = groups[generation][ID]
    packet = text.split(f"ACCU64/1 BEGIN {generation} ", 1)[1].split(f"ACCU64/1 END {generation}\n", 1)[0]
    trials = {}
    for line in packet.splitlines():
        if not line.startswith("ACCU64/1 GFXRESUME"):
            continue
        _, kind, ident, rep, arm, *words = line.split()
        kind = kind[len("GFXRESUME"):]
        if int(ident) != ID:
            raise ValueError(f"Unexpected test ID {ident}")
        key = (int(rep), int(arm))
        trial = trials.setdefault(key, {"repeat": key[0], "arm": ARMS[key[1]], "sp": {}, "dpc": {}})
        if kind in ("SP", "DPC"):
            index = int(words.pop(0))
            name = (SP_EVENTS if kind == "SP" else DPC_SAMPLES)[index]
            records = trial[kind.lower()]
        else:
            name = "dp" if kind == "DP" else "setup"
            records = trial
        if name in records:
            raise ValueError(f"Duplicate {key} {name}")
        fields, types = LAYOUT[kind]
        records[name] = dict(zip(fields.split(), (int(w, 16 if t == "x" else 10)
                                                   for w, t in zip(words, types, strict=True)), strict=True))

    for trial in trials.values():
        audio = bracket(trial["sp"].get("audio", {"release_lo": 0, "release_hi": 0}), "release_")
        for row in (*trial["sp"].values(), *trial["dpc"].values(), trial["dp"]):
            if interval(bracket(row), audio) != bracket(row, "audio_"):
                raise ValueError("Signed bracket differs from raw counts")
        for row in trial["dpc"].values():
            if row["unread"] != row["end"] - row["current"]:
                raise ValueError("Unread bytes differ from the raw cursors")
        trial["audio_release"] = audio
    return {"generation": generation, "result": status, "trials": list(trials.values())}


def check(report):
    result, values, _ = report["result"]
    trials = report["trials"]
    if result != "MATCH" or values[0] or len(trials) != 3 * len(ARMS):
        raise ValueError(f"Expected nine passing arms, got {result} {values} and {len(trials)} arms")
    sets = set()
    for trial in trials:
        setup, sp, dpc, dp = (trial[k] for k in ("setup", "sp", "dpc", "dp"))
        arm = trial["arm"]
        sets.add((trial["repeat"], arm))
        states = set(DPC_SAMPLES)
        if arm == "no-yield":
            states -= {"yield", "before_resume", "after_resume"}
        if (set(dpc) != states or set(sp) != set(SP_EVENTS) or setup["failed"] or setup["segments"] != 3
                or setup["h_start"] != 0x006c02ec or (setup["launch_vi"] & 0x3fe) != 192):
            raise ValueError(f"Incomplete {arm} record")
        if (dp["after_ack"] & 0x20 or not dpc["dp"]["mi"] & 0x20
                or dpc["dp"]["unread"]
                or any(row["after_ack"] & 1 or not row["mi"] & 1 for row in sp.values())):
            raise ValueError(f"IRQ or cursor control failed in {arm}")
        if arm == "no-yield" and sp["first"] != sp["final"]:
            raise ValueError("Unexpected yield in the no-yield control")
        if arm != "no-yield" and (dpc["yield"]["unread"] < 16 or sp["first"]["pc"] != 0x578):
            raise ValueError(f"Missing yield backlog in {arm}")
        if arm == "drained":
            if (not setup["prefix_hi"] or dp["audio_hi"] >= 0
                    or any(dpc[s]["unread"] for s in ("before_resume", "after_resume", "before_audio"))):
                raise ValueError("Drained control retained a backlog")
        else:
            if min(dpc[s]["unread"] for s in ("final_sp", "before_audio")) < 24 or dp["audio_lo"] <= 0:
                raise ValueError(f"Expected pending graphics at audio release in {arm}")
            if arm == "live" and any(dpc[s]["unread"] < 16 for s in ("before_resume", "after_resume")):
                raise ValueError("Live graphics resumed with no unread work")
    if sets != {(rep, arm) for rep in range(3) for arm in ARMS}:
        raise ValueError("Missing reciprocal repeat")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("transcript", type=Path)
    parser.add_argument("--generation", type=int)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = decode(args.transcript.read_text(), args.generation)
        print(json.dumps(report, indent=2))
        if args.check:
            check(report)
    except (IndexError, KeyError, StopIteration, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
