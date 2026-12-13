#!/usr/bin/env python3
"""Decode #1431's frozen command-word witness and matched rewrite pairs."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

from check_rdp_pending_wrap import (
    HEADER, POLL, ROW, SCORED_SIZE, SIZE, WARMUP_SIZE, diff, read_trial,
)

ARMS = ("parked", "early_sham", "early_edit", "late_sham", "late_edit")
GROUPS = 4
WORDS = struct.Struct(">18I")
PREFETCH = 0xF0
MARKERS = (0x8C, 0x18C)
FULL, SHORT, GREY, RED, BLUE, FAR = 0x400300, 0x10300, 0x2223, 0xF801, 0x003F, 0xFFFC


def decode(raw):
    if len(raw) != WARMUP_SIZE + GROUPS * len(ARMS) * WORDS.size:
        raise ValueError("Unexpected frozen word report length")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x52505731, 6, 1) or h[6:8] != (GROUPS, len(ARMS)) or h[5] > GROUPS * len(ARMS):
        raise ValueError("Unexpected frozen word report header")
    old_start, lower, old_bytes, next_bytes, frame, depth, old_hash, next_hash = h[8:16]
    report = dict(sha256=sha256(raw).hexdigest(), setup=h[3], tv=h[4], attempts=h[5],
                  old_start=old_start, lower=lower, old_bytes=old_bytes, next_bytes=next_bytes,
                  frame=frame, depth=depth, old_hash=old_hash, next_hash=next_hash,
                  device_entry=dict(zip(("sp", "dp", "mi", "ai", "ai_len", "pi", "si", "vi"),
                                        h[16:24], strict=True)), trials=[])
    warm = ROW.unpack_from(raw, SCORED_SIZE)
    report["warmup"] = read_trial(warm, old_start) if any(warm) else None
    trials = ROW.iter_unpack(raw[HEADER.size:SIZE])
    polls = POLL.iter_unpack(raw[SIZE + 4:SCORED_SIZE])
    words = WORDS.iter_unpack(raw[WARMUP_SIZE:])
    for slot, (t, poll, w) in enumerate(zip(trials, polls, words, strict=True)):
        if not any(t):
            continue
        group, arm = divmod(slot, len(ARMS))
        key = slot % (2 * len(ARMS))
        if t[0] != group % 2 or t[1] != (key + 1 if group < 2 else GROUPS * len(ARMS) - key):
            raise ValueError(f"Unexpected visit order at row {slot}")
        r = read_trial(t, old_start)
        r.update(arm=ARMS[arm], reverse=group >= 2, group=group,
                 poll=dict(zip(("first", "max_lag", "samples"), poll, strict=True)),
                 write=dict(issue=list(w[:2]), ordered=w[2], address=w[3], offered=w[4]),
                 backing_hash=w[5], expected_hash=w[6], backing=list(w[7:9]),
                 colors=list(w[9:11]), z=list(w[11:13]), held_read=list(w[13:15]),
                 held_colors=list(w[15:17]), failed=w[17])
        report["trials"].append(r)
    if len(report["trials"]) != h[5]:
        raise ValueError("Visit count disagrees with the frozen word packet")
    return report


def compare(data):
    rows = {(r["group"], r["arm"]): r for r in data["trials"]}
    pairs = []
    for group in range(GROUPS):
        for position in ("early", "late"):
            sham = rows.get((group, position + "_sham"))
            edit = rows.get((group, position + "_edit"))
            if sham is None or edit is None:
                continue
            open_sham = sham["write"]["issue"]
            open_edit = edit["write"]["issue"]
            common = [max(open_sham[0], open_edit[0]), min(sham["write"]["ordered"], edit["write"]["ordered"])]
            pair = dict(group=group, mode=edit["mode"], target=position,
                        common_ordered_write=common if common[0] <= common[1] else None,
                        issue_difference=diff(open_edit, open_sham),
                        colors=[sham["colors"], edit["colors"]])
            for event in ("terminal_current", "raw_dp"):
                a, b = (r["events"][event]["from_release"] for r in (edit, sham))
                pair[event] = diff(a, b) if a is not None and b is not None else None
            pairs.append(pair)
    return pairs


def check(data):
    errors = []
    if (data["setup"], data["tv"], data["attempts"]) != (0, 1, GROUPS * len(ARMS)):
        errors.append("Setup failure or incomplete sweep")
    for r in data["trials"]:
        arm = ARMS.index(r["arm"])
        tag = f'{r["group"] + 1}/{r["mode"]}/{r["arm"]}'
        if r["failed"]:
            errors.append(f'{tag} guest flags 0x{r["failed"]:02x}')
        if (r["old_hash"], r["next_hash"]) != (data["old_hash"], data["next_hash"]):
            errors.append(f"{tag} old/next hashes")
        for cut in ("post_end", "cut"):
            s = r["states"][cut]
            if (s["current"] != data["old_start"] + PREFETCH or not s["status"] & 2
                    or s["mi"] & 0x21 or s["end"] != r["next_end"]):
                errors.append(f"{tag} held frontier or latch")
        if not arm:
            if r["held_colors"] != [GREY, GREY] or r["write"]["address"]:
                errors.append(f"{tag} independent held colors")
        else:
            slot = arm >= 3
            w = r["write"]
            if (w["address"] != data["old_start"] + MARKERS[slot]
                    or w["offered"] != (FULL if arm & 1 else SHORT)
                    or not 3584 <= w["issue"][0] <= 3608
                    or not w["issue"][0] <= w["issue"][1] <= w["ordered"] < r["states"]["cut"]["count"][0]):
                errors.append(f"{tag} command write")
        if (r["backing"] != [SHORT if arm == 2 else FULL, SHORT if arm == 4 else FULL]
                or r["backing_hash"] != r["expected_hash"]):
            errors.append(f"{tag} backing")
        if (r["colors"] != [RED, GREY if arm == 4 else BLUE] or r["z"][0] >= FAR
                or (r["z"][1] != FAR if arm == 4 else r["z"][1] >= FAR)):
            errors.append(f"{tag} rendered markers")
        settled = r["states"]["settled"]
        if (r["completed"] != 1 or r["sp_edges"] != 2 or r["sp_ack"] or r["dp_ack"] & 0x20
                or r["guards"] or r["color_errors"] or not settled["mi"] & 0x20
                or settled["current"] != r["next_end"]):
            errors.append(f"{tag} completion, markers, guards or ACK")
    return errors


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--check", action="store_true")
    cli.add_argument("--json", action="store_true")
    args = cli.parse_args()
    data = decode(args.packet.read_bytes())
    data["pairs"] = compare(data)
    data["errors"] = check(data)
    if args.json:
        print(json.dumps(data, indent=2))
    else:
        print(f'RPW1 v6 {data["attempts"]} visits, setup {data["setup"]}')
        for row in data["pairs"]:
            print(json.dumps(row))
        for error in data["errors"]:
            print(error)
    return args.check and bool(data["errors"])


if __name__ == "__main__":
    raise SystemExit(main())
