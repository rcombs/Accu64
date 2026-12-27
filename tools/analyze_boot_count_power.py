#!/usr/bin/env python3
"""Compare CP0 Count power-history hypotheses for paired BCD1 captures."""

import argparse
from hashlib import sha256
import json
import math
from pathlib import Path

from analyze_boot_divider import COUNT_MASK, count_offset, decode, fit
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox

NANOSECONDS = 1_000_000_000
COUNT_MODULUS = COUNT_MASK + 1


def time_at(event):
    return event["monotonic_ns"]


def rate_window(boot):
    first, final = boot["first_live_count"], boot["final_live_count"]
    earliest = time_at(final["before"]) - time_at(first["reply"])
    latest = time_at(final["reply"]) - time_at(first["before"])
    delta = (final["count"] - first["count"]) & COUNT_MASK
    if not 0 < earliest <= latest or not delta:
        raise ValueError("expected two distinct late Count samples on one boot")
    return [NANOSECONDS * delta / latest, NANOSECONDS * delta / earliest]


def count_range(ns, rate):
    # A Count read can fall on either half of the two-cycle tick.
    return [max(0, math.floor(ns[0] * rate[0] / NANOSECONDS) - 1),
            math.ceil(ns[1] * rate[1] / NANOSECONDS) + 1]


def first_bounds(boot):
    return [0, time_at(boot["first_heartbeat"]) - time_at(boot["on"]["before"])]


def count_compatible(observed, bounds):
    laps = max(0, (bounds[0] - observed + COUNT_MASK) // COUNT_MODULUS)
    return observed + laps * COUNT_MODULUS <= bounds[1]


def power_models(departing, arriving, first, rate):
    final = departing["final_live_count"]
    off, on = departing["off"], arriving["on"]
    tail = [time_at(off["before"]) - time_at(final["reply"]),
            time_at(off["ack"]) - time_at(final["before"])]
    head = first_bounds(arriving)
    off_dwell = [time_at(on["before"]) - time_at(off["ack"]),
                 time_at(on["ack"]) - time_at(off["before"])]
    continuous = [time_at(on["before"]) - time_at(final["reply"]),
                  time_at(arriving["first_heartbeat"]) - time_at(final["before"])]
    if not (0 <= tail[0] <= tail[1] and 0 <= off_dwell[0] <= off_dwell[1] and head[1] >= 0):
        raise ValueError("power or live Count acknowledgments are out of order")
    delta = (first - final["count"]) & COUNT_MASK
    observed = dict(elapsed_only=first, retained_while_off=delta, advancing_while_off=delta)
    windows = dict(elapsed_only=count_range(head, rate),
                   retained_while_off=count_range([tail[0], tail[1] + head[1]], rate),
                   advancing_while_off=count_range(continuous, rate))
    return dict(departing_tail_ns=tail, relay_off_ns=off_dwell, arriving_to_first_ns=head,
                models={name: dict(observed_count=obs, possible_count=windows[name],
                                   compatible=count_compatible(obs, windows[name]))
                        for name, obs in observed.items()})


def analyze_boot(path, period, elapsed_only):
    packet = decode(path)
    count = packet["kernel_count"]
    if (packet["count"] != 60 or packet["failed"] or packet["flags"]
            or not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"{path}: expected a passing three-group BCD1 receipt")
    if packet["vi"][0] & 3 or packet["vi"][1:] != (2047, 0):
        raise ValueError(f"{path}: capture does not match the blank VI line-rate control")
    if (packet["first"], packet["reset"][1], packet["reset"][2]) != (
            count["first"], count["before_reset"], count["after_reset"]):
        raise ValueError(f"{path}: BCD1 and ACCT copies disagree")
    first = packet["first"]
    offset = count_offset(packet)["count"]
    # Lift the pre-reset interval relative to the first tap across a
    # possible rollover of the inherited Count value.
    start = (offset[0] - first) & COUNT_MASK
    first_tap = [start, start + offset[1] - offset[0]]
    epochs = dict(original_zero=[first + v for v in first_tap], first_tap=first_tap,
                  elapsed_only=[min(first_tap) + elapsed_only[0], max(first_tap) + elapsed_only[1]])
    admitted = [region for region in fit(packet, period, True, epochs) if region["predicts_held_out_block"]]
    return dict(first=first, pre_reset=count["before_reset"], post_reset=count["after_reset"],
                first_to_reset=(count["before_reset"] - first) & COUNT_MASK,
                # These late checkpoints are witnesses. They do not enter
                # the marker fit or its projections.
                late={name: count[name] for name in ("stage2_offer", "stage2_entry", "elf_count")},
                independent_period=period, admitted=admitted)


def common_phase(boots, epoch):
    spans = [[0, math.inf]]
    for boot in boots:
        windows = []
        for r in boot["admitted"]:
            phase = r["epochs"][epoch]["phase"]
            windows.extend([[0, r["period"][1]]] if phase is None else [v["phase_count"] for v in phase])
        spans = [[max(lo, clo), min(hi, chi)] for lo, hi in spans for clo, chi in windows
                 if max(lo, clo) <= min(hi, chi)]
    return sorted({tuple(span) for span in spans})


def analyze_pair(directory, period):
    receipt = json.loads((directory / "receipt.json").read_text())
    if not receipt["one_debugger"] or not receipt["lease"]:
        raise ValueError(f"{directory}: continuity requires one debugger and one lease")
    for name in ("departing", "arriving"):
        raw = (directory / name / "raw.bin").read_bytes()
        mailbox, embedded = decode_mailbox((directory / name / "mailbox.bin").read_bytes())
        if (sha256(raw).hexdigest() != receipt[name]["packet_sha256"]
                or mailbox != receipt[name]["mailbox"] or embedded != raw):
            raise ValueError(f"{directory}: {name} does not match its raw receipt")
        for which in ("first", "final"):
            live = (directory / name / f"{which}-live-count.bin").read_bytes()
            if len(live) != 4 or int.from_bytes(live, "big") != receipt[name][f"{which}_live_count"]["count"]:
                raise ValueError(f"{directory}: {name} {which} live Count does not match its raw reply")
    departing, arriving = receipt["departing"], receipt["arriving"]
    rate = {name: rate_window(receipt[name]) for name in ("departing", "arriving")}
    union = [min(v[0] for v in rate.values()), max(v[1] for v in rate.values())]
    boots = {name: analyze_boot(directory / name / "mailbox.bin", period,
                                count_range(first_bounds(receipt[name]), rate[name]))
             for name in ("departing", "arriving")}
    models = power_models(departing, arriving, boots["arriving"]["first"], union)
    return dict(pair=directory.name, lease=receipt["lease"], rom=receipt["rom"], rate_count_per_second=rate,
                model_rate_envelope=union, boots=boots, **models)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pairs", type=Path, nargs="+")
    parser.add_argument("--period", type=float, nargs=2, required=True, metavar=("MIN", "MAX"),
                        help="Independent blank VI horizontal period bounds in Count")
    args = parser.parse_args()
    if not 0 < args.period[0] < args.period[1] < math.inf:
        parser.error("expected positive, increasing and finite period bounds")
    try:
        pairs = [analyze_pair(directory, args.period) for directory in args.pairs]
        boots = [boot for pair in pairs for boot in pair["boots"].values()]
        if len({pair["rom"] for pair in pairs}) != 1 or len({pair["lease"] for pair in pairs}) != len(pairs):
            raise ValueError("expected the same image and an independent lease for each pair")
        shared = {name: common_phase(boots, name) for name in ("original_zero", "first_tap", "elapsed_only")}
        print(json.dumps(dict(period=args.period, pairs=pairs, common_phase_if_shared=shared), indent=2))
    except (OSError, KeyError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
