#!/usr/bin/env python3
"""Check single-cut observations of paced LoadBlock STATUS and counters."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_load_pipe import ARMS, PAIR_PROFILES, SECOND_GAPS, sample, tag
from check_rdp_vi_fetch import subtract

HEADER = struct.Struct(">20I")
ROW = struct.Struct(">54I")
MODES = ("status", "status-first", "current-first", "counters")
FIRST_DATA_END = 768
HOLD = 32768
MI_DP = 0x20
TMEM_BUSY = 0x10
GCLK = 0x08


def decode(raw):
    if len(raw) != HEADER.size + ROW.size * 32:
        raise ValueError("Wrong two-upload status packet size")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x4c505333, 1, 1) or h[10:15] != (384, 33920, 2, 4, 4):
        raise ValueError("Invalid two-upload status header")
    plan, frame, auxiliary, seed = h[16:20]
    offset, phase, mode = plan & 0xffff, plan >> 16 & 1, plan >> 24
    if plan & 0xfe0000 or mode >= len(MODES) or not 0 < offset < (16384 if phase else 384):
        raise ValueError("Invalid status observation plan")
    trials = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        offers = [list(w[i:i + 3]) for i in range(39, 48, 3)]
        cut = dict(count=list(w[17:19]), from_end=subtract(w[17:19], offers[1 + phase][:2]))
        if mode != 3:
            cut.update(status=w[19], tmem_busy=bool(w[19] & TMEM_BUSY), gclk=bool(w[19] & GCLK))
        if mode in (1, 2):
            cut.update(current=w[20], end=w[21], mi=w[22], unread=offers[1 + phase][2] - w[20])
        if mode == 3:
            cut.update(clock=w[23], tmem=w[24], tmem_delta=(w[24] - w[52]) & 0xffffff)
        trials.append(dict(
            failed=w[0], sequence=w[1], profile=w[2], arm=w[3], loads=w[4], pipes=w[5],
            source_errors=w[6], pixel_errors=w[7], guards=w[8], cut=cut,
            sync_offer=list(w[11:13]), sync_current=list(w[13:15]), raw_dp=list(w[15:17]),
            before_sync=sample(w[25:32]), terminal=sample(w[32:39]),
            offers=offers, gap=subtract(offers[2][:2], offers[1][:2]),
            pixels=list(w[48:52]), start_tmem=w[52], ack=w[53],
        ))
    return dict(failed=h[3], tv=h[4], complete=h[5], base=h[6], data_end=h[7], sync_end=h[8],
                source=h[9], warmup=h[15], plan=plan, mode=MODES[mode], offset=offset,
                after_second=bool(phase), frame=frame, auxiliary=auxiliary, seed=seed, trials=trials)


def functional(d):
    errors = []
    if (d["failed"], d["tv"], d["complete"], d["warmup"]) != (0, 1, 32, 1):
        errors.append(f"setup {d['failed']:#x}, {d['complete']}/32 completed")
    base, data_end, sync_end = (d[n] for n in ("base", "data_end", "sync_end"))
    if (base, d["source"], d["frame"], d["auxiliary"], d["seed"]) not in (
            (0x230c0, 0x24800, 0x23300, 0x23040, 0x23780),
            (0x1a30c0, 0x1a4800, 0x1a3300, 0x1a3040, 0x1a3780)):
        errors.append("qualified list or buffer placement")
    if data_end != base + 544 or sync_end != data_end + 8:
        errors.append("range size")
    measured = 2 if d["after_second"] else 1
    for n, r in enumerate(d["trials"]):
        p, i = divmod(n, 8)
        profile, arm = divmod(i, 4)
        label = f"pass {p + 1} {PAIR_PROFILES[profile]} {ARMS[arm]}"
        if (r["sequence"], r["profile"], r["arm"], r["loads"], r["pipes"]) != (
                1 + p * 8 + (7 - i if p & 1 else i), profile, arm, 1 + (arm & 1), arm >> 1):
            errors.append(f"{label}: reciprocal order, load or pipe count")
        if (r["failed"] or r["source_errors"] or r["pixel_errors"] or r["guards"]
                or r["pixels"] != [tag(k) for k in (0, 31, 32, 63)]):
            errors.append(f"{label}: guest failure, COPY data or guards")

        final_target = FIRST_DATA_END + SECOND_GAPS[profile]
        targets = (384, FIRST_DATA_END, final_target)
        for j, ((lo, hi, end), target) in enumerate(zip(r["offers"], targets, strict=True)):
            if not target <= lo <= hi <= target + 128 or end != base + 8 * (4 + 32 * j):
                errors.append(f"{label}: data END {j}")
        lo, hi = r["cut"]["count"]
        target = targets[measured] + d["offset"]
        if not max(target, r["offers"][measured][1]) <= lo <= hi or lo > target + 128:
            errors.append(f"{label}: observer aperture")
        if not d["after_second"] and hi > r["offers"][2][0]:
            errors.append(f"{label}: observer crossed second END")
        cut = r["cut"]
        if "status" in cut and cut["status"] & 2:
            errors.append(f"{label}: FREEZE during cut")
        if "current" in cut and (cut["end"] != r["offers"][measured][2] or cut["mi"] & MI_DP
                                 or cut["current"] & 7 or not base <= cut["current"] <= cut["end"]):
            errors.append(f"{label}: cut END, CURRENT or raw MI.DP")

        before, terminal = r["before_sync"], r["terminal"]
        sync_lo, sync_hi = r["sync_offer"]
        if (before["current"] != data_end or before["end"] != data_end or before["mi"] & MI_DP
                or before["count"][0] < hi or before["count"][1] > sync_lo
                or terminal["current"] != sync_end or terminal["end"] != sync_end
                or terminal["status"] & 0x742 or not terminal["mi"] & MI_DP or r["ack"] & MI_DP
                or not final_target + HOLD <= sync_lo <= sync_hi <= final_target + HOLD + 128
                or not all(sync_lo <= r[name][0] <= r[name][1] <= terminal["count"][1]
                           for name in ("sync_current", "raw_dp"))):
            errors.append(f"{label}: drained data, delayed FullSync or ACK")
    return errors


def extent(brackets):
    return [min(x[0] for x in brackets), max(x[1] for x in brackets)]


def summary(d):
    result = {}
    for profile, name in enumerate(PAIR_PROFILES):
        result[name] = {}
        for arm, label in enumerate(ARMS):
            rows = [r for r in d["trials"] if (r["profile"], r["arm"]) == (profile, arm)]
            cuts = [r["cut"] for r in rows]
            group = dict(from_end=extent([c["from_end"] for c in cuts]),
                         write_gap=extent([r["gap"] for r in rows]))
            for field in ("status", "tmem_busy", "gclk", "unread", "mi", "clock", "tmem_delta"):
                if field in cuts[0]:
                    values = {c[field] for c in cuts}
                    group[field] = [
                        dict(value=v, visits=sum(c[field] == v for c in cuts),
                             count=extent([c["from_end"] for c in cuts if c[field] == v]))
                        for v in sorted(values)
                    ]
            result[name][label] = group
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    d = decode(args.packet.read_bytes())
    issues = functional(d)
    d["issues"] = issues
    d["summary"] = summary(d)
    if args.json:
        args.json.write_text(json.dumps(d, indent=2) + "\n")
    print(json.dumps({k: v for k, v in d.items() if k != "trials"}))
    return bool(issues)


if __name__ == "__main__":
    raise SystemExit(main())
