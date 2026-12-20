#!/usr/bin/env python3
"""Decode DPC ownership around the old range's raw FullSync interrupt."""

import argparse
import json
from pathlib import Path
import re

from check_text import batches

ID = 1163
MI_DP, CMD_BUSY = 0x20, 0x40
WATCH_COUNT = 4096
PAINT, SENTINEL = 0x913f913f, 0x11231123
HEADER = ("failed epoch old_start old_end next_start next_end command_hash vi_control horizontal beam "
          "accepted_start accepted_end offer_mi second_mi old_ack new_ack").split()
PIXELS = "before_sync old_color old_depth first last errors guard_before guard_after".split()
STATE = "lo hi mi_before current status mi_after".split()
EDGES = ("old_current", "successor_offer", "old_dp", "fullsync_offer", "new_dp")
HOLD_FIELDS = (*STATE, "pixel")
HOLD_SAMPLES = ("initial", "last")
STAGES = ("offer", "first_advance", "first_end", "old_dp", "old_ack", "new_dp")
NUM_OFFERS = 9


def delta(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def pending(sample):
    return bool((sample["mi_before"] | sample["mi_after"]) & MI_DP)


def bracket(sample):
    return [sample["lo"], sample["hi"]]


def signed_observations(run):
    edges, states = run["edges"], run["states"]
    first_end = states["first_end"]
    result = dict(
        old_end_to_current=delta(edges["old_current"], run["offers"][-1]),
        old_current_to_offer=delta(edges["successor_offer"], edges["old_current"]),
        old_current_to_old_dp=delta(edges["old_dp"], edges["old_current"]),
        successor_fullsync_to_new_dp=delta(edges["new_dp"], edges["fullsync_offer"]),
        successor_end_seen_before_old_dp=bool(first_end["hi"] and not pending(first_end)),
    )
    for name, stage in (("advance", "first_advance"), ("end", "first_end")):
        sample = states[stage]
        if sample["hi"] and not pending(sample):
            result[f"successor_{name}_observation_to_old_dp"] = delta(edges["old_dp"], bracket(sample))
    if hold := run.get("post_ack"):
        initial, last = hold["initial"], hold["last"]
        if initial["hi"] and last["hi"]:
            result["post_ack_sample_span"] = delta(bracket(last), bracket(initial))
            if deferred_paint(last, run["next_end"], completed=False):
                result["old_dp_to_last_pending_paint_observation"] = delta(bracket(last), edges["old_dp"])
    return result


def deferred_paint(sample, end, *, completed):
    return (sample["current"] == end and not pending(sample)
            and bool(sample["status"] & CMD_BUSY) == (not completed)
            and sample["pixel"] == (PAINT if completed else SENTINEL))


def decode(text, generation=None):
    group = dict(batches(text))
    if generation is None:
        generation = next(reversed(group))
    if generation not in group or ID not in group[generation]:
        raise ValueError("Missing the requested ownership result")
    batch = text.split(f"ACCU64/1 BEGIN {generation} ", 1)[1].split(f"ACCU64/1 END {generation}\n", 1)[0]
    records = {}
    for line in batch.splitlines():
        if match := re.fullmatch(r"ACCU64/1 RDPOWNER([A-Z]*) (.*)", line):
            kind, body = match.groups()
            words = body.split()
            keys = 2 if kind in ("END", "STATE", "HOLD") else 1
            key = (kind, *map(int, words[:keys]))
            formats = {"": "d" + "x" * 15, "PIXEL": "xxxxxdxx", "STATE": "ddxxxx",
                       "HOLD": "ddxxxxx", "EDGE": "d" * 10, "END": "dd"}[kind]
            record = [int(w, 16 if fmt == "x" else 10) for w, fmt in zip(words[keys:], formats, strict=True)]
            if key in records:
                raise ValueError(f"Duplicate ownership record {key}")
            records[key] = record

    result = group[generation][ID]
    arms = []
    for i in range(8):
        if ("", i) not in records:
            continue
        run = dict(zip(HEADER, records["", i], strict=True))
        run.update(visit=i // 2, completed=bool(i & 1), visible=i >= 4, reversed=bool(i & 2),
                   edges={name: records["EDGE", i][2 * k:2 * k + 2] for k, name in enumerate(EDGES)},
                   offers=[records["END", i, n] for n in range(NUM_OFFERS)],
                   states={name: dict(zip(STATE, records["STATE", i, k], strict=True))
                           for k, name in enumerate(STAGES)},
                   pixels=dict(zip(PIXELS, records["PIXEL", i], strict=True)))
        if any(("HOLD", i, k) in records for k in range(len(HOLD_SAMPLES))):
            run["post_ack"] = {name: dict(zip(HOLD_FIELDS, records["HOLD", i, k], strict=True))
                               for k, name in enumerate(HOLD_SAMPLES)}
        run["absolute_count"] = {name: [(run["epoch"] + count) & 0xffffffff for count in bounds]
                                 for name, bounds in run["edges"].items() if bounds[1]}
        run["signed_count"] = signed_observations(run)
        arms.append(run)
    return dict(generation=generation, result=result, arms=arms)


def check(report, *, check_fetch=False, check_chronology=False):
    if report["result"][:2] != ("MATCH", (0, 0, 0)) or len(report["arms"]) != 8:
        raise ValueError(f"Ownership test did not complete all arms: {report['result']}")
    for run in report["arms"]:
        completed, visible = run["completed"], run["visible"]
        start, end = run["next_start"], run["next_end"]
        edges, states, px = run["edges"], run["states"], run["pixels"]
        tag = f"Visit {run['visit']} {'after IRQ' if completed else 'early'}"
        if (run["failed"] or run["old_end"] - run["old_start"] != 7536
                or start - run["old_start"] != 0x3000 or end - start != 40
                or (run["accepted_start"], run["accepted_end"]) != (start, end)
                or run["vi_control"] != 0x13016 or run["horizontal"] != (0x006c02ec if visible else 0)
                or run["beam"] & 0x3fe != 192):
            raise ValueError(f"{tag}: environment or accepted range")
        if not all(0 < a <= b < 2000000 for a, b in edges.values()):
            raise ValueError(f"{tag}: invalid Count edge bracket")
        for n, (lo, hi) in enumerate(run["offers"]):
            target = 2048 + 8192 * n
            if not target <= lo <= target + 128 or hi < lo:
                raise ValueError(f"{tag}: END offer {n} timing")
        if not run["offers"][-1][0] <= edges["old_current"][0] <= edges["old_current"][1] <= edges["successor_offer"][0]:
            raise ValueError(f"{tag}: successor offer precedes old terminal CURRENT")
        offer = states["offer"]
        status_mask = 0x703 if completed else 0x763
        observed_mi = [run["offer_mi"], offer["mi_before"], offer["mi_after"]]
        settled = states["first_end"] if completed else None
        has_settled = bool(settled and settled["hi"])
        offer_cursor_matches = start <= offer["current"] <= end if has_settled else (
            offer["current"] == (end if completed else start))
        if (not offer_cursor_matches
                or offer["status"] & status_mask != (0 if completed else 0x160)
                or any(bool(mi & MI_DP) != completed for mi in observed_mi)):
            raise ValueError(f"{tag}: unexpected ownership or raw MI.DP at the offer")
        if has_settled and (settled["current"] != end or settled["status"] & status_mask
                            or not settled["mi_before"] & settled["mi_after"] & MI_DP
                            or not 256 <= settled["lo"] - edges["successor_offer"][1] <= 320
                            or not settled["lo"] <= settled["hi"] <= states["old_ack"]["lo"]):
            raise ValueError(f"{tag}: late-aperture terminal cursor or raw MI.DP")
        if completed and edges["old_dp"][1] > edges["successor_offer"][0]:
            raise ValueError(f"{tag}: missing completed FullSync before the offer")
        if not completed and edges["old_dp"][1] < offer["hi"]:
            raise ValueError(f"{tag}: unexpected early FullSync")
        if any(run[field] & MI_DP for field in ("old_ack", "new_ack", "second_mi")) or (
                pending(states["old_ack"]) or states["old_ack"]["current"] != end
                or not pending(states["old_dp"]) or not pending(states["new_dp"])
                or edges["old_dp"][1] > states["old_ack"]["lo"]
                or states["old_ack"]["hi"] > edges["fullsync_offer"][0]
                or edges["fullsync_offer"][0] > edges["new_dp"][0]):
            raise ValueError(f"{tag}: missing independently acknowledged DP assertions")
        if (px["old_color"], px["old_depth"], px["first"], px["last"], px["errors"],
            px["guard_before"], px["guard_after"]) != (0x438d4965, 0x16f0eec5, PAINT, PAINT, 0, SENTINEL, SENTINEL):
            raise ValueError(f"{tag}: original render or successor marker/guards")
        for stage in ("first_advance", "first_end"):
            sample = states[stage]
            if not sample["hi"] or has_settled and stage == "first_end":
                continue
            if (completed or pending(sample) or not start < sample["current"] <= end
                    or stage == "first_end" and sample["current"] != end
                    or not offer["hi"] <= sample["lo"] <= sample["hi"] <= edges["old_dp"][1]):
                raise ValueError(f"{tag}: invalid pre-interrupt {stage} sample")
        if ((check_fetch or check_chronology) and not completed
                and not run["signed_count"]["successor_end_seen_before_old_dp"]):
            raise ValueError(f"{tag}: successor END was never observed with old raw DP clear")
        if check_chronology:
            if not (hold := run.get("post_ack")):
                raise ValueError(f"{tag}: missing post-ACK paint observations")
            initial, last = hold["initial"], hold["last"]
            if ({k: initial[k] for k in STATE} != states["old_ack"]
                    or px["before_sync"] != last["pixel"]
                    or (completed and initial != last)):
                raise ValueError(f"{tag}: inconsistent post-ACK endpoints")
            for sample in (initial, last):
                if (not edges["old_dp"][1] <= sample["lo"] <= sample["hi"] <= edges["fullsync_offer"][0]
                        or not deferred_paint(sample, end, completed=completed)):
                    raise ValueError(f"{tag}: successor paint or CMD_BUSY disagrees with old IRQ order")
            if not completed and (last["lo"] < initial["hi"] or last["hi"] - initial["lo"] < WATCH_COUNT):
                raise ValueError(f"{tag}: incomplete post-ACK observation window")
    for early, completed in zip(report["arms"][::2], report["arms"][1::2], strict=True):
        for name in ("old_start", "old_end", "next_start", "next_end", "command_hash", "vi_control", "horizontal"):
            if early[name] != completed[name]:
                raise ValueError(f"Visit {early['visit']}: paired {name} differs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("transcript", type=Path)
    parser.add_argument("--generation", type=int)
    parser.add_argument("--check", action="store_true", help="verify ownership, data and two DP assertions")
    parser.add_argument("--check-fetch", action="store_true", help="also require early successor fetch before old raw DP")
    parser.add_argument("--check-chronology", action="store_true",
                        help="require pre-IRQ successor fetch and the matched post-ACK paint/CMD_BUSY contrast")
    args = parser.parse_args()
    try:
        report = decode(args.transcript.read_text(), args.generation)
        if args.check or args.check_fetch or args.check_chronology:
            check(report, check_fetch=args.check_fetch, check_chronology=args.check_chronology)
    except (KeyError, OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
