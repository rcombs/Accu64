#!/usr/bin/env python3
"""Compare PI publication and halted IMEM service at a held-out BANK edge."""

import argparse
from fractions import Fraction
import json
from pathlib import Path
from struct import Struct

from check_ifetch_sp_pause_aperture import (
    GROUP, HEADER, LAUNCH_BIAS, MARK, MARKERS, RI_BANK, RI_ENABLE, VISIT,
    decode_row, delta, markers, predict_excess, train, triplets, witness_interval,
)
from check_ifetch_sp_pause_pair import STRIDE, WITNESS, WORDS, witness
from check_pi_read_admission import passing_result
from scope_mailbox import decode as decode_mailbox


ARMS = ("fetch", "bank-before", "bank-edge", "bank-after", "ram-before", "ram-edge", "ram-after", "ram-late")
ADDITIONAL_HEADER = Struct(">38I")
APPEND = Struct(">9I")
DRAIN = Struct(">4I")
EMPTY = 0xAFE9267D


def decode(data):
    mailbox = None
    if not data.startswith(b"RBS1"):
        mailbox, data = decode_mailbox(data)
    magic, version, profile, flags, groups, elapsed, *saved = HEADER.unpack_from(data)
    # The initial RBS1 receipts predate the allocation of 0x12c/0x12d to SIP1.
    if (magic != 0x52425331 or version not in (1, 2, 3, 4) or groups != 1
            or profile not in (0x12C, 0x12D, 0x134, 0x135)):
        raise ValueError("Invalid RBS1 header")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1457, profile, 0):
        raise ValueError("RBS1 selector does not match mailbox")
    h, leap, period, ri, base, origin, trained, count, guard, *rates = GROUP.unpack_from(data, HEADER.size)
    start = HEADER.size + GROUP.size
    cart_at = start + MARKERS * MARK.size
    cart, first, page, configured, *registers = ADDITIONAL_HEADER.unpack_from(data, cart_at)
    end = cart_at + ADDITIONAL_HEADER.size
    failed_marker = None
    if version >= 2:
        failed_visit = Struct(">I").unpack_from(data, end)[0]
        if failed_visit:
            failed_marker = markers(data, end + 4, 1)[0]
            failed_marker["visit_and_witness"] = failed_visit - 1
        end += 4 + MARK.size
    payload_failure = None
    if version >= 3:
        row, mask, address, value = Struct(">4I").unpack_from(data, end)
        if mask:
            payload_failure = dict(row=row, mask=mask, address=address, value=value)
        end += 16
    expected = 512 if version >= 3 else 384
    stride = STRIDE + APPEND.size + (DRAIN.size if version >= 4 else 0)
    if trained > MARKERS or count > expected or len(data) != end + count * stride:
        raise ValueError("Invalid RBS1 packet size")
    rows = []
    for i in range(count):
        offset = end + i * stride
        anchor = offset + VISIT.size + WORDS.size
        visits = [witness(data, anchor + j * WITNESS.size, i * 4 + j) for j in range(4)]
        r = decode_row(data, offset, i, visits)
        active, no_cross, lead, arm, value, offer, offer_close, pi, mi = APPEND.unpack_from(data, offset + STRIDE)
        r.update(active=active, no_cross=no_cross, lead=lead, arm=ARMS[arm], value=value,
                 offer=[offer, offer_close], pi=pi, mi=mi)
        if version >= 4:
            opened, closed, first, last = DRAIN.unpack_from(data, offset + STRIDE + APPEND.size)
            r.update(drain_bracket=[opened, closed], pi_first=first, pi_last=last)
        rows.append(r)
    group = dict(horizontal=h, leap=leap, period=period, ri=ri, base=base, origin=origin, flags=guard,
                 rates=rates, training=markers(data, start, trained), rows=rows)
    return dict(profile=profile, version=version, expected=expected, flags=flags, elapsed=elapsed, saved=saved,
                mailbox=mailbox, group=group, payload_failure=payload_failure,
                cart=cart, cart_first=first, page=page, configured=configured,
                cart_timing=registers[:12], destination=registers[12], failed_marker=failed_marker)


def analyze(packet):
    group = packet["group"]
    rows = group["rows"]
    if (packet["flags"] or group["flags"] or group["horizontal"] != 3093 or len(rows) != packet["expected"]
            or len(group["training"]) != MARKERS or not packet["mailbox"]
            or not passing_result(packet["mailbox"]["result"])):
        raise ValueError(f"Incomplete RBS1 packet. Flags {packet['flags']:#x}, visits {len(rows)}/{packet['expected']}")
    fit = train(group)
    period = group["period"]
    period_half = 4 * period + sum(fit.rates) / 2
    cells = {}
    for r in rows:
        clocks, half, end_half = triplets(r["opening"] + r["closing"])
        actual_phase = 2 * (delta(r["opening"][2], group["origin"]) % 3) + half
        if (r["flags"] or not r["complete"] or not r["automatic"] or not r["ri_before"] & RI_ENABLE
                or r["phase"] != actual_phase or r["half"] != half or r["clocks"] != clocks):
            raise ValueError(f"RBS1 visit {r['index']} failed its guard")
        shift = 4 * (delta(r["opening"][2], group["base"]) - r["line"] * period) + 2 * half
        independent, residuals = witness_interval(group, r, period_half, fit.rates)
        bounds = tuple(op(guest, other - shift) for op, guest, other in
                       zip((max, min), r["guest_edge"], independent, strict=True))
        if bounds[0] > bounds[1]:
            raise ValueError(f"RBS1 visit {r['index']} missed the independent edge enclosure")
        r["edge"] = tuple(map(str, bounds))
        r["withheld_witness_residuals"] = residuals
        r["ending_half"] = end_half
        r["offer_cpu"] = [2 * delta(stamp, r["opening"][2]) - half for stamp in r["offer"]]
        r["offer_cpu"] = [x - (1 << 33) if x >= (1 << 32) else x for x in r["offer_cpu"]]
        if r["arm"] == "fetch":
            r["fetch_extra"] = clocks - 1232 - LAUNCH_BIAS[r["phase"] % 3]
            r["expected_from_clock"] = 0 if r["no_cross"] else predict_excess(bounds, r["phase"])
        else:
            r["tap_cpu"] = [2 * delta(stamp, r["opening"][2]) - half for stamp in r["interior"]]
            r["tap_cpu"][1] += 1
            r["tap_width_count"] = delta(r["interior"][1], r["interior"][0])
            if r["arm"].startswith("bank"):
                new_bank = not ((r["line"] - r["guard_line"]) & 1)
                r["observed"] = bool(r["value"] & RI_BANK) == new_bank
            else:
                r["observed"] = r["value"] != EMPTY
        cells[r["slot"], r["no_cross"], r["lead"], r["arm"], r["active"]] = r
    group["period_cpu_clocks"] = tuple(str((4 * period + rate) / 2) for rate in fit.rates)
    pairs = []
    for (slot, no_cross, lead, arm, active), r in cells.items():
        if not active:
            continue
        off = cells[slot, no_cross, lead, arm, 0]
        twin = cells[slot, 1 - no_cross, lead, arm, 1]
        a, b = (tuple(map(Fraction, row["edge"])) for row in (r, off))
        common = max(a[0], b[0]) <= min(a[1], b[1])
        pair = dict(live=r["index"], off=off["index"], opposite_geometry=twin["index"],
                    common_edge=common, same_offer=r["offer_cpu"] == twin["offer_cpu"])
        if arm == "fetch":
            pair["live_minus_off_fetch_cpu"] = r["fetch_extra"] - off["fetch_extra"] if common else None
        else:
            pair["live_minus_off_tap_width_count"] = r["tap_width_count"] - off["tap_width_count"]
            pair["same_tap"] = r["tap_cpu"] == twin["tap_cpu"]
        pairs.append(pair)
    packet["pairs"] = pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.path.read_bytes())
    if args.check:
        analyze(packet)
    print(json.dumps(packet, indent=2))


if __name__ == "__main__":
    main()
