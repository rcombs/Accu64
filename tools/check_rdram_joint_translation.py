#!/usr/bin/env python3
"""Report RTJ1's phase-controlled SP/DPC page signatures and controls."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_pi_read_admission import passing_result
from check_rdram_three_crossover import HEADER, MASK, WITNESS
from scope_mailbox import decode as decode_mailbox

KEY = Struct(">4H5Bb2B")
STRIDE = KEY.size + WITNESS.size
ID = 4128


def age(stamp, half, origin, origin_half=0):
    return 2 * ((stamp - origin) & MASK) + half - origin_half


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, ID, "RTJ1"):
            raise ValueError("expected an RTJ1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("truncated RTJ1 header")
    head = HEADER.unpack_from(data)
    magic, version, stride, profile, planned, count, flags, origin = head[:8]
    if (magic != b"RTJ1" or version not in (1, 2) or stride != STRIDE or profile > 8
            or len(data) != HEADER.size + planned * stride or count > planned
            or mailbox and mailbox["parameter"] != profile):
        raise ValueError("invalid RTJ1 packet layout")
    reverse = profile and not profile % 2
    # The first two prototypes share v1. Only v2 has an authoritative
    # pre-shift deadline in the header, so infer the diagnostic v1
    # prefix from its first captured visit.
    open_delay = head[9] if version == 2 else None
    rows = []
    for index in range(planned - count if reverse else 0, planned if reverse else count):
        offset = HEADER.size + index * stride
        _, dp, tap, slot, mask, observer, target, swap, cohort, dp_half, shift, anchor = KEY.unpack_from(data, offset)
        w = WITNESS.unpack_from(data, offset + KEY.size)
        reference = (w[6], w[22], w[7])
        open_half = (w[4] - w[3] - 1) & MASK
        if open_delay is None:
            open_delay = (age(w[5], open_half, reference[2]) - shift) // 2 - 4
        halves = tuple((hi - lo - 1) & MASK for hi, lo in zip(w[29:32], (w[8], w[10], w[12])))
        probe_half = (2 - ((w[23] - w[18]) & MASK)) & MASK
        rows.append(dict(
            swap=swap, cohort=cohort, mask=mask, dp_age=dp, dp_half=dp_half, tap_age=tap,
            shift=shift, anchor=anchor, observer=observer, target=target, slot=slot,
            bank=w[:3], opening=w[3:6], reference=reference, count_half=open_half,
            sp=w[8:10], dp=w[10:12], tap=w[12:14], prime=(w[28], w[14], w[27]),
            marker=w[15:17], retire=w[17:19], state=w[19:22], row_probe=w[23:25],
            row_word=w[25], ri_end=w[26], half_taps=w[29:32],
            local=w[32], sp_cursor=w[33], pi=(w[34], w[35], w[36]),
            pending=w[37], ack=w[38], flags=w[39],
            observed_shift=age(w[5], open_half, reference[2]) - 2 * (open_delay + 4),
            release_age=age(w[8], halves[0], w[5], open_half),
            dp_offer_age=age(w[10], halves[1], w[5], open_half),
            sample_age=age(w[12], halves[2], w[5], open_half),
            probe_age=age(w[23], probe_half, w[5], open_half),
            probe_ticks=(w[24] - w[23]) & MASK,
        ))
    return dict(profile=profile, version=version, open_delay=open_delay,
                prime_delay=head[8] if version == 2 else None,
                planned=planned, count=count, flags=flags, origin=origin,
                launch_pcs=head[10:14], rsp_pcs=head[14:16], vi=head[16:19],
                ri=head[19], elapsed=head[24], mailbox=mailbox, rows=rows)


def signatures(rows):
    vectors = defaultdict(dict)
    for row in rows:
        if row["observer"]:
            continue
        fields = ("swap", "cohort", "mask", "dp_age", "dp_half", "shift", "anchor")
        key = tuple(row[f] for f in fields)
        vectors[key][row["target"]] = row["probe_ticks"]
    return [dict(zip(fields, key, strict=True), vector=[pages.get(0), pages.get(1)])
            for key, pages in vectors.items()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        packet["signatures"] = signatures(packet["rows"])
        print(json.dumps(packet, indent=2))
        if args.check and (packet["flags"] or not packet["rows"] or packet["planned"] != packet["count"]
                           or not passing_result(packet["mailbox"]) or any(row["flags"] for row in packet["rows"])):
            raise ValueError(f"RTJ1 scope failed with flags {packet['flags']:#x}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
