#!/usr/bin/env python3
"""Decode the scoped #1438 DELAY packet and check its guest verdict."""

import argparse
import json
from pathlib import Path
from struct import Struct

from check_mi_init_mode import QUIET


HEADER = Struct(">16I")
PARKED = Struct(f">{len(QUIET)}I")
SAMPLE = Struct(">24I")
ROW_HEADER = Struct(">3I")
VISITS = 4
ROW_SIZE = ROW_HEADER.size + SAMPLE.size
SURVEY = HEADER.size + 2 * PARKED.size
PACKET_SIZE = SURVEY + SAMPLE.size + VISITS * 2 * ROW_SIZE


def sample(words):
    (prime, offer_count, immediate, immediate_count, unselected, unselected_count,
     selected, selected_count, value_lo, value, value_hi, closed, closed_count,
     *profiles, final_mode, recovery, trailing_words) = words
    return dict(prime=prime, immediate=immediate, transition_count=[offer_count, immediate_count],
                unselected=unselected, unselected_count=unselected_count, selected=selected,
                selected_count=selected_count, value=value, value_count=[value_lo, value_hi],
                closed=closed, closed_count=closed_count, staged=profiles[:4],
                restored=profiles[4:], final_mode=final_mode, recovery=recovery,
                trailing_words=trailing_words)


def decode(packet):
    if len(packet) != PACKET_SIZE:
        raise ValueError(f"Unexpected DELAY packet size {len(packet)}")
    (magic, scope, failed, complete, mi_version, ri_mode, ri_config, ri_select,
     ri_refresh, code_words, wire, mask, expected, staged, prepared, vi_quiet) = HEADER.unpack_from(packet)
    if magic != 0x4d494432 or scope not in (3, 4) or complete > VISITS * 2:
        raise ValueError("Invalid MI DELAY packet header")
    survey = sample(SAMPLE.unpack_from(packet, SURVEY))
    before = dict(zip(QUIET, PARKED.unpack_from(packet, HEADER.size), strict=True))
    after = dict(zip(QUIET, PARKED.unpack_from(packet, HEADER.size + PARKED.size), strict=True))
    rows = []
    offset = SURVEY + SAMPLE.size
    for visit in range(VISITS):
        for _ in range(2):
            arm, errors, masked = ROW_HEADER.unpack_from(packet, offset)
            evidence = sample(SAMPLE.unpack_from(packet, offset + ROW_HEADER.size))
            if arm:
                rows.append(dict(visit=visit, arm=arm, failed=errors, masked=masked, **evidence))
            offset += ROW_SIZE
    return dict(scope=scope, failed=failed, complete=complete, mi_version=mi_version,
                ri_mode=ri_mode, ri_config=ri_config, ri_select=ri_select, ri_refresh=ri_refresh,
                code_words=code_words, wire=wire, mask=mask, expected=expected,
                staged=staged, prepared=prepared, vi_quiet=vi_quiet,
                before=before, after=after, survey=survey, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require a full passing guest verdict")
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))
    arms = (1, 2) if report["scope"] == 3 else (3, 4)
    return args.check and (report["failed"] != 0 or report["complete"] != VISITS * 2 or
                           tuple(row["arm"] for row in report["rows"]) != arms * VISITS or
                           any(row["failed"] for row in report["rows"]))


if __name__ == "__main__":
    raise SystemExit(main())
