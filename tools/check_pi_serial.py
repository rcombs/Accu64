#!/usr/bin/env python3
"""Decode serialized domain-1 PI DMA under phase-matched VI scanout."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

from check_rdp_vi_fetch import VI_NAMES, subtract, union
from pi_serial_phase import decode_phase, phase_issues, phase_summary
from pi_serial_cause import decode_cause, cause_issues, cause_summary
from pi_serial_audio import decode_audio, audio_issues, audio_summary
from pi_serial_grant import decode_grant, grant_issues, grant_summary, grant_timing_issues

MAGIC, VERSION = 0x50495331, 1
REPEATS = 3
VIDEO = ("blank", "visible")
ALIGNMENTS = (0, 2, 256)
OBSERVERS = ("raw_then_enable", "delivery_enabled")
LENGTHS = (4096, 4096, 2528)
DOMAIN = (0x40, 0x12, 0x07, 0x03)
LINE, FIRST, STEP = 192, 24000, 120000
BLOCK_LINES = (208, 288, 368)
PI_IRQ, MI_PI, IP2 = 8, 16, 0x400
HEADER = struct.Struct(">28I")
TRIAL = struct.Struct(">105I")
CASES = tuple(product(range(REPEATS), range(len(VIDEO)), ALIGNMENTS, range(len(OBSERVERS))))
SIZE = HEADER.size + len(CASES) * TRIAL.size
BLOCK_FIELDS = """failed bytes cart beam target issue_lo issue_hi raw_lo raw_hi unmask_request
callback posted receive callbacks start_status start_mi busy_status raw_status raw_mi raw_cause
callback_status callback_mi finish_status finish_mi finish_cause terminal_dram terminal_cart
mismatches guard_errors data_hash""".split()

# The first two cold SC64 boots set these per-arm and per-block bounds.
# Allow 64 Count and round outward to 20 before the independent holdout.
# The later layout holdout extends the blank aligned first-block low edge.
RAW_BANDS = {
    "blank": {
        0: ((36450, 36700), (36420, 36640), (22460, 22700)),
        2: ((36460, 36620), (36460, 36660), (22440, 22620)),
        256: ((36460, 36720), (36460, 36660), (22520, 22760)),
    },
    "visible": {
        0: ((36540, 36840), (36540, 36760), (22560, 22740)),
        2: ((36720, 36920), (36600, 36780), (22560, 22760)),
        256: ((36600, 36860), (36600, 36800), (22620, 22800)),
    },
}


def duration(later, earlier):
    return subtract([later, later], [earlier, earlier]) if later and earlier else None


def block(words):
    b = dict(zip(BLOCK_FIELDS, words, strict=True))
    issue = [b.pop("issue_lo"), b.pop("issue_hi")]
    raw = [b.pop("raw_lo"), b.pop("raw_hi")]
    b.update(
        issue=issue, raw=raw if raw[1] else None,
        issue_to_raw=subtract(raw, issue) if raw[1] else None,
        issue_to_callback=subtract([b["callback"]] * 2, issue) if b["callback"] else None,
        raw_to_unmask=subtract([b["unmask_request"]] * 2, raw) if raw[1] else None,
        unmask_to_callback=duration(b["callback"], b["unmask_request"]) if raw[1] else None,
        callback_to_post=duration(b["posted"], b["callback"]),
        post_to_receive=duration(b["receive"], b["posted"]),
    )
    return b


def decode(raw):
    if len(raw) >= HEADER.size:
        h = HEADER.unpack_from(raw)
        if h[:3] == (MAGIC, 2, 1):
            return decode_phase(h, raw[HEADER.size:], block)
        if h[:3] == (MAGIC, 5, 1):
            return decode_grant(h, raw[HEADER.size:])
        if h[:3] == (MAGIC, 4, 1):
            return decode_cause(h, raw[HEADER.size:], block)
        if h[:3] == (MAGIC, 3, 1):
            return decode_audio(h, raw[HEADER.size:], block)
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (MAGIC, VERSION, 1) or h[11:14] != (LINE, FIRST, STEP):
        raise ValueError("Missing completed serial PI packet or unexpected schedule")
    rows = []
    for (rep, vis, align, observer), w in zip(CASES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True):
        rows.append(dict(
            repeat=rep, video=VIDEO[vis], align=align, observer=OBSERVERS[observer],
            failed=w[0], guest_video=w[1], guest_align=w[2], guest_observer=w[3],
            setup_beam=w[4], launch_beam=w[5], domain=list(w[6:10]), sp=w[10],
            ai_len=w[11], ai_status=w[12], dp=w[13], si=w[14],
            blocks=[block(w[i:i + 30]) for i in (15, 45, 75)]))
    return dict(failed=h[3], tv=h[4], complete=h[5], unexpected=h[6], source=h[7],
                source_base=h[8], dest=h[9], scanout=h[10],
                vi=dict(zip(VI_NAMES, h[14:], strict=True)), trials=rows)


def expected_hash(offset, length):
    result = 2166136261
    for i in range(offset // 2, (offset + length) // 2):
        word = (i * 0x9e37 ^ i >> 3 ^ 0x4567) & 0xffff
        result = (result ^ word) * 16777619 & 0xffffffff
    return result


def functional_issues(data):
    problems = []
    if (data["failed"], data["tv"], data["complete"], data["unexpected"]) != (0, 1, len(CASES), 0):
        problems.append(f"Guest flags {data['failed']:#x}, {data['complete']}/{len(CASES)} complete, "
                        f"unexpected IRQs {data['unexpected']}")
    vi = data["vi"]
    if (vi["control"], vi["origin"], vi["width"], vi["h_start"], vi["v_start"],
            vi["v_sync"], vi["h_sync"], vi["leap"]) != (
            0x13016, data["scanout"], 320, 0, 0x002501ff, 525, 3093, 0x0c150c15):
        problems.append("NTSC scanout setup")
    source = data["source"]
    base, dest = data["source_base"], data["dest"]
    if (not 0x10000000 <= source <= base < source + 512 or base & 511 or source & 1
            or not dest or dest & 511):
        problems.append("ROM and RDRAM alignment")

    for row in data["trials"]:
        tag = f"{row['repeat']} {row['video']} +{row['align']} {row['observer']}"
        if (row["failed"] or row["domain"] != list(DOMAIN) or
                row["guest_align"] != row["align"] or row["guest_video"] != VIDEO.index(row["video"])
                or row["guest_observer"] != OBSERVERS.index(row["observer"])
                or row["setup_beam"] & 0x3fe != 522 or row["launch_beam"] & 0x3fe != LINE
                or row["sp"] & 0xd != 1 or row["ai_len"] or row["ai_status"] & 0xc0000000
                or row["dp"] & 0x742 or row["si"] & 3):
            problems.append(f"{tag}: setup or guest flags {row['failed']:#x}")
        cart = base + row["align"]
        last_receive = 0
        for i, b in enumerate(row["blocks"]):
            target = FIRST + i * STEP
            label = f"{tag} block {i}"
            if (b["failed"] or b["cart"] != cart or b["bytes"] != LENGTHS[i] or b["target"] != target
                    or not last_receive < target <= b["issue"][0] <= b["issue"][1] <= target + 256
                    or (b["beam"] & 0x3fe) != BLOCK_LINES[i] or b["busy_status"] & 15 != 1
                    or b["start_status"] & 15 or b["start_mi"] & MI_PI):
                problems.append(f"{label}: issue or serialization")
            if (not b["issue"][1] < b["callback"] <= b["posted"] <= b["receive"] or b["callbacks"] != 1
                    or (b["callback_status"] | b["finish_status"]) & 15
                    or (b["callback_mi"] | b["finish_mi"]) & MI_PI or b["finish_cause"] & IP2):
                problems.append(f"{label}: callback, publication or ACK")
            if row["observer"] == "raw_then_enable":
                if (not b["raw"] or not b["issue"][1] <= b["raw"][0] <= b["raw"][1] <= b["unmask_request"] < b["callback"]
                        or not b["raw_mi"] & MI_PI or not b["raw_cause"] & IP2 or b["raw_status"] & 15 != PI_IRQ):
                    problems.append(f"{label}: raw MI.PI bracket or deferred delivery")
            elif b["raw"] is not None or not b["unmask_request"] < b["issue"][0]:
                problems.append(f"{label}: automatic delivery")
            if (b["terminal_cart"] != cart + LENGTHS[i] or b["terminal_dram"] != dest + LENGTHS[i]
                    or b["mismatches"] or b["guard_errors"] or
                    b["data_hash"] != expected_hash(cart - source, LENGTHS[i])):
                problems.append(f"{label}: terminal cursors, payload or guards")
            cart += LENGTHS[i]
            last_receive = b["receive"]
    return problems


def timing_issues(data):
    problems = []
    for row in data["trials"]:
        if row["observer"] != "raw_then_enable":
            continue
        for i, b in enumerate(row["blocks"]):
            lo, hi = RAW_BANDS[row["video"]][row["align"]][i]
            actual = b["issue_to_raw"]
            if actual is None or not lo <= actual[0] <= actual[1] <= hi:
                problems.append(f"{row['video']} +{row['align']} visit {row['repeat']} block {i}: "
                                f"issue to raw PI {actual}, expected [{lo}, {hi}]")
    return problems


def summary(data):
    groups, paired = {}, {}
    trials = data["trials"]
    records = {(r["repeat"], r["video"], r["align"], r["observer"]): r["blocks"] for r in trials}
    for vis, align, mode in product(VIDEO, ALIGNMENTS, OBSERVERS):
        rows = [records[r, vis, align, mode] for r in range(REPEATS)]
        group = []
        for i in range(len(LENGTHS)):
            samples = [row[i] for row in rows]
            group.append({name: union([b[name] for b in samples]) if all(b[name] is not None for b in samples) else None
                          for name in ("issue_to_raw", "issue_to_callback", "raw_to_unmask",
                                       "unmask_to_callback", "callback_to_post", "post_to_receive")})
        groups[f"{vis}/{align}/{mode}"] = group
    def contrast(baseline, compared):
        event = "issue_to_raw" if baseline[-1] == "raw_then_enable" else "issue_to_callback"
        intervals = []
        for i in range(len(LENGTHS)):
            pairs = [(records[(r, *baseline)][i][event], records[(r, *compared)][i][event])
                     for r in range(REPEATS)]
            intervals.append(union([subtract(c, b) for b, c in pairs]) if all(b and c for b, c in pairs) else None)
        return intervals

    for align, mode in product(ALIGNMENTS, OBSERVERS):
        paired[f"{align}/{mode}"] = contrast(("blank", align, mode), ("visible", align, mode))
    alignment = {f"{vis}/{align}/{mode}": contrast((vis, 0, mode), (vis, align, mode))
                 for vis, align, mode in product(VIDEO, ALIGNMENTS[1:], OBSERVERS)}
    issues = functional_issues(data)
    return dict(complete=data["complete"], functional_issues=issues, groups=groups,
                visible_minus_blank=paired, alignment_minus_aligned=alignment,
                timing_issues=timing_issues(data) if not issues else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--check-timing", action="store_true")
    parser.add_argument("--reference", type=Path, help="A same-version reference packet for phase-matched timing")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if data.get("version") == 5:
            reference = decode(args.reference.read_bytes()) if args.reference else None
            if reference and (reference.get("version") != 5 or grant_issues(reference)):
                raise ValueError("The PI grant reference must be a valid version 5 packet")
            if args.check or args.check_timing:
                issues = grant_issues(data)
                if args.check_timing and not issues:
                    issues = grant_timing_issues(data)
                if issues:
                    raise ValueError("\n".join(issues[:20]))
            print(json.dumps(grant_summary(data, reference) if args.summary else data, indent=2))
            return
        if data.get("version") == 4:
            reference = decode(args.reference.read_bytes()) if args.reference else None
            if reference:
                validate = {3: audio_issues, 4: cause_issues}.get(reference.get("version"))
                if validate is None or validate(reference, expected_hash):
                    raise ValueError("Cause references require valid version 3 or 4")
            if args.check_timing:
                raise ValueError("Cause timing uses signed intervals in --summary")
            if args.check:
                issues = cause_issues(data, expected_hash)
                if issues:
                    raise ValueError("\n".join(issues[:20]))
            print(json.dumps(cause_summary(data, expected_hash, reference) if args.summary else data, indent=2))
            return
        if data.get("version") == 3:
            reference = decode(args.reference.read_bytes()) if args.reference else None
            if reference and (reference.get("version") != 3 or audio_issues(reference, expected_hash)):
                raise ValueError("The audio reference must be a valid version 3 packet")
            if args.check_timing:
                raise ValueError("Audio timing uses signed intervals in --summary")
            if args.check:
                issues = audio_issues(data, expected_hash)
                if issues:
                    raise ValueError("\n".join(issues[:20]))
            print(json.dumps(audio_summary(data, expected_hash, reference) if args.summary else data, indent=2))
            return
        if data.get("version") == 2:
            reference = decode(args.reference.read_bytes()) if args.reference else None
            if reference and reference.get("version") != 2:
                raise ValueError("The phase reference must use packet version 2")
            if args.check_timing:
                raise ValueError("Use version 1 for published timing bands, or --summary --reference for version 2")
            if args.check:
                issues = phase_issues(data, expected_hash)
                if issues:
                    raise ValueError("\n".join(issues))
            print(json.dumps(phase_summary(data, expected_hash, reference) if args.summary else data, indent=2))
            return
        if args.reference:
            raise ValueError("--reference requires phase or audio packet")
        if args.check or args.check_timing:
            issues = functional_issues(data)
            if args.check_timing and not issues:
                issues = timing_issues(data)
            if issues:
                raise ValueError("\n".join(issues))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summary(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
