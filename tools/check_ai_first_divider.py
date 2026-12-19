#!/usr/bin/env python3
"""Decode AFD1 and AWO1 cold AI divider observations."""

import argparse
import json
from pathlib import Path
from struct import iter_unpack

from check_ai_restart_train import COUNT_HZ, DAC_HZ, PERIOD, difference, divider_phase, interval


MODES = ("first", "sham", "rewrite", "rate-change")
ORDER_MODES = ("preset", "early", "late")
PRE_PAIRS = 16
POST_PAIRS = 128
ORDER_PAIRS = 4


def decode(data):
    arm_words = 68 + (PRE_PAIRS + POST_PAIRS) * 5
    order = data.startswith(b"AWO1")
    count = 1 if order else len(MODES)
    order_words = 4 + 5 * ORDER_PAIRS if order else 0
    if len(data) != 4 * (35 + count * arm_words + order_words):
        raise ValueError(f"unexpected AI divider packet size {len(data)}")
    words = (word for word, in iter_unpack(">I", data))

    def take(n):
        return [next(words) for _ in range(n)]

    def record(*keys):
        return dict(zip(keys, take(len(keys)), strict=True))

    def read():
        return record("lo", "value", "hi")

    def state():
        return record("lo", "status", "length", "confirmed", "mi", "mask", "hi")

    def pair():
        return record("lo", "status", "middle", "confirmed", "hi")

    report = record("magic", "version", "ready", "flags", "complete", "variant", "code", "source",
                    "boot_count", "boot_status", "boot_len", "boot_mi", "boot_metadata", "cpu_status")
    if report["magic"] != (0x41574F31 if order else 0x41464431) or report["version"] != 1:
        raise ValueError("unexpected AI divider header")
    report["vi"] = take(14)
    report["entry"] = state()
    report["arms"] = []
    for _ in range(count):
        arm = record("mode", "flags", "start_at", "offer_at", "address", "bitrate")
        for name in ("seed", "anchor", "dac", "bit", "enable"):
            arm[name] = take(2)
        arm["beam_before"], arm["beam_after"] = take(2)
        arm["counter"], arm["offer"] = pair(), take(2)
        arm["open_len"], arm["open_mi"] = read(), read()
        arm["cuts"] = [dict(old=read(), next=read(), status=read()) for _ in range(2)]
        arm["before_ack"], arm["ack"] = state(), take(2)
        arm["after_ack"], arm["drain"] = read(), state()
        arm["pre"] = [pair() for _ in range(PRE_PAIRS)]
        arm["post"] = [pair() for _ in range(POST_PAIRS)]
        if order:
            arm["rate"], arm["initial_delay"] = take(2)
            arm["late_bit"] = take(2)
            arm["apertures"] = [pair() for _ in range(ORDER_PAIRS)]
            arm["pre"] = arm["pre"][:2]
        report["arms"].append(arm)
    return report


def observations(pairs):
    for sample in pairs:
        yield sample["status"], (sample["lo"], sample["middle"])
        yield sample["confirmed"], (sample["middle"], sample["hi"])


def wraps_and_toggles(pairs, period=1522, bit=19):
    wraps, toggles = [], []
    previous, window = None, None
    # A last-negative opening and first-positive close bound each event.
    for value, now in observations(pairs):
        count = value & 0xffff
        if previous is not None:
            old = previous & 0xffff
            if count > old and count - old > period // 2:
                wraps.append(dict(edge=(window[0], now[1]), old=previous, new=value))
            if (value ^ previous) & (1 << bit):
                toggles.append(dict(edge=(window[0], now[1]), old=previous, new=value,
                                    wraps=len(wraps)))
        previous, window = value, now
    return wraps, toggles


def projection(value, stamps, reference, period):
    count = value & 0xffff
    if count >= period:
        return None
    delay = count * COUNT_HZ / (2 * DAC_HZ)
    return [round(difference(stamp, reference) + delay, 2) for stamp in stamps]


def arm_summary(arm):
    mode = MODES[arm["mode"]]
    dac, offer = arm["dac"], arm["offer"]
    wraps, toggles = wraps_and_toggles(arm["post"])
    counter = arm["counter"]
    countdown = (counter["status"] & 0xffff, counter["confirmed"] & 0xffff)
    projected = projection(counter["confirmed"], (counter["middle"], counter["hi"]), offer[0], 1522)
    if countdown[0] == countdown[1]:
        projected = None
    last = arm["pre"][-1]
    opening = arm["post"][0]
    programming_bit19 = (interval((last["middle"], opening["middle"]), dac)
                         if (last["confirmed"] ^ opening["status"]) & (1 << 19) else None)
    # These are raw-counter predictions from each side of DACRATE. The
    # first-write predecessor divider and its power-on value are unknown.
    prior = projection(last["confirmed"], (last["middle"], last["hi"]), dac[0],
                       1010 if mode == "rate-change" else 1522) if mode != "first" and projected else None
    successor = projection(opening["status"], (opening["lo"], opening["middle"]), dac[0], 1522) if projected else None
    shift = None
    delta = None
    reloads = []
    if prior and successor:
        delta = [round(successor[0] - prior[1], 2), round(successor[1] - prior[0], 2)]
        before, after = last["confirmed"] & 0xffff, opening["status"] & 0xffff
        if after <= before:
            shift = delta
        else:
            tick_count = COUNT_HZ / (2 * DAC_HZ)
            candidates = (1010, 1522) if mode == "rate-change" else (1522,)
            reloads = [ticks for ticks in candidates if after < ticks and
                       delta[0] - 4 * tick_count <= ticks * tick_count <= delta[1] + 4 * tick_count]
            if len(reloads) == 1:
                shift = [round(value - reloads[0] * tick_count, 2) for value in delta]
    cuts = []
    for cut in arm["cuts"]:
        before, after = cut["old"], cut["next"]
        time = (before["lo"], after["hi"])
        relative = interval(time, offer) if before["value"] else None
        cuts.append(dict(old=before["value"], new=after["value"], since_offer=relative,
                         time=time, width=difference(time[1], time[0]) if relative else None,
                         phase=divider_phase(relative, projected) if relative and projected else None,
                         status=cut["status"]["value"]))
    first_wrap = wraps[0]["edge"] if wraps else None
    # Count additional half-periods between the first captured wrap and
    # the wrap projected by the pre-offer STATUS sample.
    parity = None
    if first_wrap and projected:
        wrap_age = difference(offer[0], first_wrap[0])
        span = (wrap_age + projected[0] - difference(first_wrap[1], first_wrap[0]),
                wrap_age + projected[1])
        turns = [round(value / (PERIOD / 2)) for value in span]
        if turns[0] == turns[1]:
            parity = turns[0] % 2
    return dict(mode=mode, bitrate=arm["bitrate"], flags=arm["flags"],
                dac_from_anchor=interval(dac, arm["anchor"]),
                bit_from_dac=interval(arm["bit"], dac),
                offer_from_anchor=interval(offer, arm["anchor"]),
                beam=[arm["beam_before"], arm["beam_after"]],
                first_len=arm["open_len"]["value"], first_mi=arm["open_mi"]["value"],
                before_rate_status=last["confirmed"], after_rate_status=opening["status"],
                programming_bit19=programming_bit19,
                previous_wrap_prediction=prior, new_wrap_prediction=successor, raw_wrap_delta=delta,
                compatible_reload_ticks=reloads, projected_wrap_shift=shift,
                first_wrap_from_dac=interval(first_wrap, dac) if first_wrap else None,
                wraps=[dict(item, since_dac=interval(item["edge"], dac)) for item in wraps],
                bit19=[dict(item, since_dac=interval(item["edge"], dac)) for item in toggles],
                pre_offer_counter=countdown, projected_wrap_from_offer=projected,
                projected_wrap_parity=parity, cuts=cuts,
                spacing=interval(cuts[1]["time"], cuts[0]["time"])
                if all(cut["since_offer"] for cut in cuts) else None)


def conditional_origin(value, stamps, dac, period, slack_ticks=2):
    """Fold a projected wrap around the DACRATE window, in Count."""
    ticks = value & 0xFFFF
    if ticks >= period:
        return None
    lo, hi = interval(stamps, dac)
    count_per_tick = COUNT_HZ / (2 * DAC_HZ)
    lo += (ticks - slack_ticks) * count_per_tick
    hi += (ticks + slack_ticks) * count_per_tick
    orbit = period * count_per_tick
    shift = round((lo + hi) / (2 * orbit)) * orbit
    return lo - shift, hi - shift


def intersection(windows):
    if not windows or any(window is None for window in windows):
        return None
    lo, hi = max(w[0] for w in windows), min(w[1] for w in windows)
    return [round(lo, 3), round(hi, 3)] if lo <= hi else None


def order_summary(arm):
    dac, offer = arm["dac"], arm["offer"]
    mode = ORDER_MODES[arm["mode"]]
    period = arm["rate"] + 2
    stores = (arm["seed"], arm["bit"], arm["late_bit"])
    write = stores[arm["mode"]]
    early = list(observations(arm["apertures"]))
    tail = list(observations(arm["post"]))

    def origin(samples, reference=dac):
        return intersection([conditional_origin(value, stamps, reference, period) for value, stamps in samples])

    def view(value, stamps):
        raw_interval = conditional_origin(value, stamps, dac, period)
        return dict(value=value, low16=value & 0xffff, bit16=(value >> 16) & 1, bit19=(value >> 19) & 1,
                    since_dac=interval(stamps, dac), width=difference(stamps[1], stamps[0]),
                    conditional_origin=[round(n, 3) for n in raw_interval] if raw_interval else None,
                    before_bit=bool(difference(write[0], stamps[1]) >= 0),
                    after_bit=bool(difference(stamps[0], write[1]) >= 0))

    running = [p for p in arm["apertures"] if p["status"] & 0xffff] + arm["post"]
    wraps, toggles = wraps_and_toggles(running, period)
    _, bit16 = wraps_and_toggles(arm["pre"] + arm["apertures"] + arm["post"], period, bit=16)
    cuts = []
    for cut in arm["cuts"]:
        old, new = cut["old"], cut["next"]
        time = old["lo"], new["hi"]
        cuts.append(dict(old=old["value"], new=new["value"], status=cut["status"],
                         since_offer=interval(time, offer) if old["value"] else None,
                         since_dac=interval(time, dac) if old["value"] else None))
    return dict(mode=mode, rate=arm["rate"], bitrate=arm["bitrate"], first_read_delay=arm["initial_delay"],
                flags=arm["flags"], dac_from_anchor=interval(dac, arm["anchor"]),
                bit_from_dac=interval(write, dac), bit_slots=[interval(s, dac) for s in stores],
                pre=[view(*sample) for sample in observations(arm["pre"])],
                apertures=[view(*sample) for sample in early],
                dense_count=len(tail), dense_origin=origin(tail), all_post_origin=origin(early + tail),
                dense_bitrate_origin=origin(tail, write),
                before_bit_origin=origin([(value, stamps) for value, stamps in early
                                          if difference(write[0], stamps[1]) >= 0]),
                after_bit_origin=origin([(value, stamps) for value, stamps in early + tail
                                         if difference(stamps[0], write[1]) >= 0]),
                wraps=[dict(item, since_dac=interval(item["edge"], dac)) for item in wraps],
                bit16=[dict(item, since_dac=interval(item["edge"], dac)) for item in bit16],
                bit19=[dict(item, since_dac=interval(item["edge"], dac)) for item in toggles],
                offer_from_anchor=interval(offer, arm["anchor"]), beam=[arm["beam_before"], arm["beam_after"]],
                first_len=arm["open_len"]["value"], mi_before_ack=arm["before_ack"]["mi"],
                mi_after_ack=arm["after_ack"]["value"], cuts=cuts)


def summarize(report):
    keys = ("flags", "complete", "variant", "boot_count", "boot_status", "boot_len", "boot_mi", "boot_metadata", "entry")
    summary = order_summary if report["magic"] == 0x41574F31 else arm_summary
    return dict({key: report[key] for key in keys}, expected=len(report["arms"]),
                arms=[summary(arm) for arm in report["arms"] if arm["address"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require a passing guest result")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except ValueError as error:
        parser.error(str(error))
    expected = len(report["arms"])
    if args.check and (report["ready"], report["complete"], report["flags"]) != (1, expected, 0):
        parser.exit(1, f"AI divider flags {report['flags']:#x}, completed {report['complete']}/{expected}\n")
    print(json.dumps(summarize(report) if args.summary else report, indent=2))


if __name__ == "__main__":
    main()
