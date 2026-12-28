#!/usr/bin/env python3
"""Decode RPR1 stock, elapsed-sham and guarded-refresh-pause captures."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import decode as decode_mailbox
else:
    from scope_mailbox import decode as decode_mailbox

HEADER = ("magic version stride expected count flags profile elapsed origin code owner_pc release_pc "
          "rsp_offer rsp_tap rsp_break h_sync leap ri ri_mode ri_config ri_select ri_final "
          "fit_lo fit_hi calibration_count").split()
WINDOW = ("arm guard_lo guard_hi guard_open guard_written rise_lo rise_hi forecast_lo forecast_hi "
          "ri_open restore_lo restore_hi halted_at").split()
SAMPLE = ("age mode geometry phase role observer offer tap flags source ri_before ri_after bank_before bank_after "
          "sp_status sp_pc sp_mem sp_dram pending ack observed data0 data1 tail guard_errors").split()
TRACE = ("rise0_lo rise0_hi rise0_ri fall1_lo fall1_hi fall1_ri rise2_lo rise2_hi rise2_ri epoch "
         "prime_lo prime_word prime_hi owner0 owner1 owner2 owner_end release0 release1 release2 release_end "
         "open0 open1 open2 close0 close1 close2 value irq_lo irq_hi witness_lo witness_hi witness_ri "
         "cause rejects have_irq_lo").split()
HEAD = Struct(">25I")
ROW = Struct(">74I")
CAL = Struct(">36I")
CALIBRATIONS = 6
VISITS = {1: 546, 2: 738}
ARMS = ("stock", "elapsed-sham", "pause")
MODES = ("solo-short", "solo-owner", "queued")
PROBES = ("follower", "tail", "full", "offer-marker", "tap-marker", "mid-before", "midpoint")
OLD = 0x69d75eb8


def delta(a, b):
    return (a - b + 0x80000000) % 0x100000000 - 0x80000000


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def intersects(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def times(row):
    trace = row["trace"]
    if not trace["cause"] & 0x400:
        return None

    def bracket(lo, hi):
        return [2 * delta(lo, trace["epoch"]), 2 * delta(hi, trace["epoch"]) + 1]

    def slot(prefix):
        a, b = (trace[prefix + suffix] for suffix in ("0", "1"))
        return 2 * delta(a, trace["epoch"]) + delta(b, a) - 1 + 10

    owner, release = slot("owner"), slot("release")
    irq = bracket(trace["irq_lo"], trace["irq_hi"])
    if not trace["have_irq_lo"]:
        irq[0] = None
    # The resident RSP path has 15 instructions before the offer and
    # another three before the programmed tap runway. At least 3/2
    # CPU clocks elapse per RSP cycle. Stalls only increase this floor.
    offer_floor = release + (3 * (15 + row["offer"]) + 1) // 2
    tap_floor = release + (3 * (18 + row["offer"] + row["tap"]) + 1) // 2
    fall = bracket(row["forecast_lo"], row["forecast_hi"])
    retired = bracket(row["halted_at"], row["halted_at"])
    return dict(owner=owner, release=release, fall=fall, irq=irq, offer_floor=offer_floor, tap_floor=tap_floor,
                owner_from_fall=difference([owner, owner], fall),
                release_from_fall=difference([release, release], fall),
                prime_from_fall=difference(bracket(trace["prime_lo"], trace["prime_hi"]), fall),
                retirement_upper=retired[1],
                guard_to_restore=bracket(row["guard_open"], row["restore_hi"]) if row["arm"] else None)


def series_key(row):
    return row["mode"], row["geometry"], row["observer"]


def matched_opening(a, b):
    for key in ("owner_from_fall", "release_from_fall", "prime_from_fall"):
        if not intersects(a[key], b[key]):
            return False
    return a["release"] - a["owner"] == b["release"] - b["owner"]


def publication_bounds(group):
    bounds = {}
    for arm in ARMS:
        samples = [s for s in group if s["arm"] == arm]
        bounds[arm] = {}
        for units in ("local_from_release", "local_from_fall"):
            bounds[arm][units] = [
                max((s[units][0] for s in samples if s["previous"]), default=None),
                min((s[units][1] for s in samples if not s["previous"]), default=None),
            ]
    signed = {}
    for label, a, b in (("stock_minus_pause", "stock", "pause"),
                       ("sham_minus_pause", "elapsed-sham", "pause"),
                       ("stock_minus_sham", "stock", "elapsed-sham")):
        for units in ("local_from_release", "local_from_fall"):
            x, y = bounds[a][units], bounds[b][units]
            if None not in (*x, *y) and x[0] <= x[1] and y[0] <= y[1]:
                signed[f"{label}:{units}"] = difference(x, y)
    return dict(bounds=bounds, signed=signed)


def summarize(rows):
    markers = {}
    offers = {}
    samples = defaultdict(dict)
    for row in rows:
        if row["flags"] or row["timing"] is None:
            continue
        key = (row["arm"], row["mode"], row["geometry"], row["tap"])
        if row["observer"] == 3:
            offers[key[:3]] = row
        elif row["observer"] == 4:
            markers[key] = row
        else:
            samples[series_key(row)][row["arm"], row["tap"]] = row

    results = []
    for key, series in sorted(samples.items()):
        mode, geometry, observer = key
        visits = []
        for (arm, tap), row in sorted(series.items()):
            marker = markers.get((arm, mode, geometry, tap))
            offer = offers.get((arm, mode, geometry))
            t = row["timing"]
            opening_match = marker and matched_opening(t, marker["timing"])
            offer_match = offer and matched_opening(t, offer["timing"])
            # Cause from the actual load path bounds the local sample.
            # The independent donor exposes any timing shift between
            # that load path and the otherwise identical marker slot.
            read = [t["tap_floor"], t["irq"][1]]
            observed_shift = None
            if opening_match:
                m = marker["timing"]
                if None not in (*t["irq"], *m["irq"]):
                    observed_shift = difference([x - t["release"] for x in t["irq"]],
                                                [x - m["release"] for x in m["irq"]])
            accepted = [t["offer_floor"], read[1]] if (observer == 2 and row["observed"] == 1) or (
                observer == 0 and row["observed"] != OLD) else None
            visits.append(dict(arm=ARMS[arm], tap=tap, value=row["observed"],
                               previous=(row["observed"] == (1 if observer == 2 else OLD)),
                               local_from_release=[v - t["release"] for v in read],
                               local_from_fall=difference(read, t["fall"]),
                               marker_irq=marker["timing"]["irq"] if opening_match else None,
                               sample_marker_shift=observed_shift,
                               offer_irq=offer["timing"]["irq"] if offer_match else None,
                               offer_floor=t["offer_floor"],
                               follower_acceptance=accepted,
                               retirement_upper=t["retirement_upper"]))
        paired = defaultdict(list)
        for tap in sorted({tap for _, tap in series}):
            group = [series.get((arm, tap)) for arm in range(len(ARMS))]
            if not all(group):
                continue
            first = group[0]["timing"]
            if not all(matched_opening(first, row["timing"]) for row in group[1:]):
                continue
            paired[first["release"] - first["owner"]].append(tap)
        cohorts = [dict(owner_to_release=gap, paired_taps=taps,
                        **publication_bounds([s for s in visits if s["tap"] in taps]))
                   for gap, taps in sorted(paired.items())]
        results.append(dict(mode=MODES[mode], geometry=geometry, probe=PROBES[observer],
                            cohorts=cohorts, visits=visits))
    return results


def decode(data):
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
    else:
        mailbox = None
    if len(data) < HEAD.size + CALIBRATIONS * CAL.size:
        raise ValueError("Truncated RPR1 packet")
    header = dict(zip(HEADER, HEAD.unpack_from(data), strict=True))
    start = HEAD.size + CALIBRATIONS * CAL.size
    if ((header["magic"], header["stride"]) != (0x52505231, ROW.size) or header["version"] not in VISITS
            or header["profile"] not in (3, 4, 5) or header["count"] > header["expected"]
            or header["calibration_count"] > CALIBRATIONS or len(data) != start + header["count"] * ROW.size):
        raise ValueError("Invalid RPR1 packet")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4031, header["profile"], 0):
        raise ValueError("Incorrect RPR1 mailbox selection")
    calibration = [dict(zip(TRACE, CAL.unpack_from(data, HEAD.size + i * CAL.size), strict=True))
                   for i in range(header["calibration_count"])]
    rows = []
    fields = (*WINDOW, *SAMPLE)
    for row in ROW.iter_unpack(data[start:]):
        item = dict(zip(fields, row[:len(fields)], strict=True))
        item["trace"] = dict(zip(TRACE, row[len(fields):], strict=True))
        item["timing"] = times(item)
        rows.append(item)
    return dict(header=header, calibration=calibration, rows=rows, evidence=summarize(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    header = data["header"]
    print(f"RPR1 {header['count']}/{header['expected']} visits, flags {header['flags']:#x}")
    return int(args.check and (
        header["count"] != header["expected"] or header["count"] != VISITS[header["version"]] or header["flags"] or
        len(data["calibration"]) != CALIBRATIONS or any(row["flags"] for row in data["rows"])))


if __name__ == "__main__":
    raise SystemExit(main())
