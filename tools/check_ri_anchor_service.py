#!/usr/bin/env python3
"""Decode #4003's tapped RRE1 poll and directed RI_REFRESH visits."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
from struct import Struct

from check_ri_collision import BANK, difference
from check_ri_own_strobe import project
from scope_mailbox import decode as decode_mailbox

TAP_HEADER = Struct(">4s31I")
TAP_ROW = Struct(">44I")
DIRECTED_HEADER = Struct(">4s37I")
DIRECTED_ROW = Struct(">49I")
PERIOD = 2979
QUIET, LATE = -384, 256
OFFSETS = (QUIET, *range(-24, 23, 2), LATE)
ARMS = ("adjacent-sham", "adjacent-prior", "separated-sham", "separated-prior")


def tap(data):
    magic, version, count, complete, flags, stride, _, code, _, poll_pc, snapshot_pc, *_ = (
        TAP_HEADER.unpack_from(data))
    if (magic, version, count, stride) != (b"RAH1", 1, 120, TAP_ROW.size):
        raise ValueError("Unexpected tap header")
    if complete > count or len(data) != TAP_HEADER.size + complete * stride:
        raise ValueError("Unexpected tap length")
    rows = []
    for w in TAP_ROW.iter_unpack(data[TAP_HEADER.size:]):
        low, high = w[36:39], w[39:42]
        low_service, high_service = difference(low[2], low[0]), difference(high[2], high[0])
        gap = difference(high[0], low[0])
        normalized = high[2] if high_service != 12 else w[43]
        rows.append(dict(pass_index=w[0], source=w[1], adjacent=bool(w[2]), half=w[3], phase=w[4],
                         flags=w[6], anchored=bool(w[23]), old_edge=w[21:23],
                         low=low, high=high, low_service=low_service, high_service=high_service,
                         gap=gap, low_later=w[42], high_later=w[43],
                         compensated=low_service != 13,
                         normalized_aperture=difference(normalized, low[0])))
    counts = Counter((r["low_service"], r["high_service"], r["gap"]) for r in rows)
    return dict(kind="RAH1", count=count, complete=complete, flags=flags, code=code,
                poll_pc=poll_pc, snapshot_pc=snapshot_pc, rows=rows,
                anchored=sum(r["anchored"] for r in rows),
                service_histogram=[dict(low=a, high=b, gap=c, visits=n)
                                   for (a, b, c), n in sorted(counts.items())])


def bracket(words):
    before, after = words[:3], words[3:]
    return before[0], after[1], after[2]


def directed(data):
    (magic, version, profile, count, complete, flags, stride, _, origin, code, pc, *metadata
     ) = DIRECTED_HEADER.unpack_from(data)
    schedule = list(product(OFFSETS, range(2), range(6), ARMS))
    if (magic, version, count, stride) != (b"RAD1", 1, len(schedule), DIRECTED_ROW.size):
        raise ValueError("Unexpected directed header")
    if profile not in (1, 2) or complete > count or len(data) != DIRECTED_HEADER.size + complete * stride:
        raise ValueError("Unexpected directed selection or length")
    if profile == 2:
        schedule.reverse()
    rows = []
    for index, w in enumerate(DIRECTED_ROW.iter_unpack(data[DIRECTED_HEADER.size:])):
        offset, bank, phase, arm = schedule[index]
        pre = [bracket(w[17:23]), bracket(w[23:29])]
        post = [bracket(w[32:38]), bracket(w[38:44])]
        forecast = (pre[1][0] + difference(pre[1][2], pre[1][0]) // 2 + PERIOD) & 0xffffffff
        target_half = (difference(w[5], w[4]) - 1 + 7 + w[44]) % 2
        prior_half = difference(w[2], w[1]) - 1
        rows.append(dict(index=index, offset=offset, bank=bank, phase=phase, arm=arm, stage=w[0],
                         gate_open=w[1:4], predecessor_end=w[4:7], target_open=w[7], target_end=w[8:11],
                         prior_word=w[11], prior_used=w[12], value=w[13], target_used=w[14],
                         prime_word=w[16], pre_words=w[17:29], confirm=w[29:32], post_words=w[32:44],
                         pad=w[44], errors=w[45], prior_clocks=w[46], clocks=w[47], target_phase=w[48],
                         gap=w[46] + 7 + w[44], prior_half=prior_half, target_half=target_half,
                         pre=pre, post=post, forecast=forecast,
                         stamp=[w[7]], halves=[target_half],
                         shot_bank=int(bool(w[13] & BANK)), expected_old=bank))
    valid = [r for r in rows if r["stage"] == 2 and not r["errors"]]
    fit = project(valid, PERIOD, issue_clocks=1)
    for row in valid:
        if "folded_age" not in row:
            continue
        # The same fit and line apply to both issues. Count's exact half
        # and the independently decoded separation relate the two ages.
        row["prior_folded_age"] = [a - row["gap"] for a in row["folded_age"]]
    controls = defaultdict(Counter)
    near = defaultdict(Counter)
    for r in valid:
        if r["offset"] in (QUIET, LATE):
            controls[r["offset"], r["arm"], r["bank"], r["phase"]][
                (r["prior_clocks"], r["clocks"], r["gap"], r["target_phase"])] += 1
        else:
            near[r["arm"], r["bank"], r["target_phase"], r["shot_bank"] == r["bank"]][r["clocks"]] += 1
    return dict(kind="RAD1", profile=profile, count=count, complete=complete, flags=flags, origin=origin,
                code=code, pc=pc, programmed_vi=dict(saved=metadata[7:14], active=metadata[14:21],
                                                    restored=metadata[21:28]),
                fit=fit, rows=rows,
                controls=[dict(offset=o, arm=a, bank=b, phase=p, values=list(c))
                          for (o, a, b, p), c in sorted(controls.items())],
                near=[dict(arm=a, bank=b, phase=p, old=old, counts=dict(c))
                      for (a, b, p, old), c in sorted(near.items())])


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if mailbox["id"] != 4003:
            raise ValueError("Expected #4003 mailbox")
    if data.startswith(b"RAH1"):
        packet = tap(data)
    elif data.startswith(b"RAD1"):
        packet = directed(data)
    else:
        raise ValueError("Expected RAH1 or RAD1")
    if mailbox and mailbox["parameter"] != packet.get("profile", 0):
        raise ValueError("Mailbox and raw selection disagree")
    packet["mailbox"] = mailbox
    return packet


def passing_result(mailbox):
    kind, value, lower, upper = mailbox["result"]
    return not mailbox["status"] and (kind == 1 or kind == 8 and lower <= value <= upper)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    cli.add_argument("--json", type=Path, help="save decoded rows and BANK-opportunity projections")
    cli.add_argument("--check", action="store_true", help="require complete, passing console evidence")
    args = cli.parse_args()
    packet = decode(args.capture.read_bytes())
    print(f'{packet["kind"]} rows {packet["complete"]}/{packet["count"]} flags {packet["flags"]:#x}')
    if packet["kind"] == "RAH1":
        print(f'Anchored {packet["anchored"]}/{packet["complete"]}')
        print(json.dumps(packet["service_histogram"]))
    else:
        print(f'BANK fit {json.dumps(packet["fit"])}')
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check:
        mailbox = packet["mailbox"]
        fit = packet.get("fit")
        if (packet["complete"] != packet["count"] or packet["flags"] or
                (mailbox and not passing_result(mailbox)) or
                (packet["kind"] == "RAH1" and packet["anchored"] != packet["count"]) or
                (packet["kind"] == "RAD1" and (not fit or fit["holdout_mismatches"]))):
            raise SystemExit(1)


if __name__ == "__main__":
    main()
