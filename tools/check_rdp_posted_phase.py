#!/usr/bin/env python3
"""Decode #1514's reciprocal Count halves and measured DPC windows."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
VISITS = 6
PREFIX_VISITS = 3
BAD_PREFIX_TIMING = 64
SHAPES = ((1, None), (2, None), (4, None), (7, None), (4, 'last'), (4, 'distinct'))
SLIDES = 6
SEEDS = ("none", "early", "late")
CLOCKS = (
    "submit", "submit_next", "submitted", "current_lo", "current", "status_lo",
    "status", "status_hi", "pre", "pre_next", "early", "open", "issue",
    "issue_next", "sync", "sync_next", "post_status", "post_status_hi",
    "post_current", "post_current_hi", "restore", "restored",
)
TUPLE = ("start", "end", "current", "status")
MI = ("before_fullsync", "dp_lo", "dp_hi", "dp", "ack")


def diff(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def half(early, opening):
    return 3 - diff(opening, early)


def cycles(a, a_half, b, b_half):
    return 2 * diff(b, a) + b_half - a_half


def rcp_phase(anchors, s, lead):
    first = anchors[0]
    first_half = half(first["early"], first["open"])
    phases = set(range(3))
    for a in anchors:
        opening_half = half(a["early"], a["open"])
        closing_half = diff(a["next"], a["close"])
        if opening_half not in (0, 1) or closing_half not in (0, 1):
            return 3
        offset = cycles(first["open"], first_half, a["open"], opening_half)
        duration = cycles(a["open"], opening_half, a["close"], closing_half)
        phases = {k for k in phases if duration == 35 + ((k + offset) % 3 != 0)}
    if len(phases) != 1:
        return 3
    offset = cycles(first["open"], first_half, s["pre"], diff(s["pre_next"], s["pre"]))
    return (phases.pop() + offset + lead) % 3


def visits(prefix=False):
    shapes = len(SHAPES) if prefix else 1
    for visit in range(PREFIX_VISITS if prefix else VISITS):
        arm_order = range(2 * SLIDES * len(SEEDS) * shapes)
        for slot in reversed(arm_order) if visit & 1 else arm_order:
            arm, shape = divmod(slot, shapes)
            yield (visit, arm // (SLIDES * len(SEEDS)), arm // len(SEEDS) % SLIDES, arm % len(SEEDS),
                   SHAPES[shape] if prefix else (7, None))


def decode(raw, allow_failures=False):
    (magic, version, ready, failed, count, start, prefix, final, prime, target,
     lead, seed_pc, open_pc, pairs, odd_pairs, idle_pairs) = HEADER.unpack_from(raw)
    if (magic, ready, target, lead) != (0x50535731, 1, 0xa0520000, 13) or version not in (1, 2, 3, 4):
        raise ValueError("Invalid posted-store header")
    layout = struct.Struct(f">{(63, 65, 69, 69)[version-1]}I")
    if len(raw) != HEADER.size + count * layout.size:
        raise ValueError("Incomplete posted-store packet")
    endpoints = (prefix+8, prefix+16) if version < 3 else (prefix-0x800000+8, prefix-0x800000+8)
    if (start & 7 or prefix - start not in (0x4000, 0x14000) or (final, prime) != endpoints
            or open_pc - seed_pc != 44):
        raise ValueError("Unexpected command range or timed layout")
    expected = list(visits(version == 4))
    if count > len(expected) or (not allow_failures and (failed or count != len(expected))):
        raise ValueError(f"Guest score {failed:#x}, {count}/{len(expected)} visits")
    rows = []
    for w, visit in zip(layout.iter_unpack(raw[HEADER.size:]), expected[:count], strict=True):
        if w[:4] != visit[:4]:
            raise ValueError(f"Unexpected arm {w[:4]}")
        _, active, slide, mode, failure, phase, issue, sync = w[:8]
        words, observer = visit[4]
        anchors = [dict(zip(("early", "open", "close", "next", "value"), w[i:i+5], strict=True))
                   for i in range(8, 23, 5)]
        keys = CLOCKS + (("start_lo", "start_hi") if version >= 2 else ())
        s = dict(zip(keys, w[23:23+len(keys)], strict=True))
        pos = 23 + len(keys)
        tuple_end = pos + (16 if version >= 3 else 12)
        states = [dict(zip(TUPLE, w[i:i+4], strict=True)) for i in range(pos, tuple_end, 4)]
        before, accepted, terminal = states[0], states[1], states[-1]
        drained = states[2] if version >= 3 else None
        mi = dict(zip(MI, w[tuple_end:tuple_end+5], strict=True))
        count_half = half(s["early"], s["open"])
        closing = s["sync_next"] if observer else s["sync"]
        closing_next = s["post_status_hi"] if observer else s["sync_next"]
        post_status = accepted["status"] if observer else s["post_status"]
        if not (failure & ~(BAD_PREFIX_TIMING if version == 4 else 0)):
            t = (prefix, final) if active else (prime, prime)
            if (count_half not in (0, 1) or phase != rcp_phase(anchors, s, lead)
                    or issue != cycles(s["open"], count_half, s["issue"], diff(s["issue_next"], s["issue"]))
                    or sync != cycles(s["open"], count_half, closing, diff(closing_next, closing))
                    or (observer and s["post_status"] != (0x835c26a9 if observer == "last" else 0x917ba427))
                    or (accepted["end"], terminal["current"]) != t or terminal["end"] != t[1]
                    or terminal["status"] & 0x740 or mi["before_fullsync"] & 32 or mi["ack"] & 32
                    or bool(mi["dp"] & 32) != bool(active) or w[-1] != 0x1ff
                    or any(a["value"] != 0x917ba427 for a in anchors)):
                raise ValueError(f"Malformed completed arm {visit}")
            if active and (not start <= s["current"] <= s["post_current"] < prefix
                           or not s["status"] & 0x100 or not post_status & 0x100
                           or (drained is not None and
                               (drained["end"] != prefix or drained["current"] != prefix or drained["status"] & 0x740))):
                raise ValueError(f"Lost active RDP aperture in {visit}")
        end_to_open = cycles(s["submit"], diff(s["submit_next"], s["submit"]),
                             s["pre"], diff(s["pre_next"], s["pre"])) + lead
        windows = {
            "end_write": [s["submit_next"], s["submitted"]],
            "before_current": [s["current_lo"], s["status_lo"]],
            "before_status": [s["status_lo"], s["status_hi"]],
            "after_status": [s["sync_next"], s["post_status_hi"]],
            "after_current": [s["post_status_hi"], s["post_current_hi"]],
        }
        if version >= 2:
            windows["start_write"] = [s["start_lo"], s["start_hi"]]
        if observer:
            del windows["after_status"]
            windows["ordered_read"] = [s["issue_next"], s["sync"]]
            windows["post_sync"] = [closing, closing_next]
        rows.append(dict(sequence=len(rows)+1, visit=visit[0], active=bool(active), slide=slide,
                         seed=SEEDS[mode], failed=failure, opening_half=count_half,
                         rcp_phase=phase, anchors=anchors, samples=s, windows=windows,
                         end_to_open_clocks=end_to_open,
                         issue_count=diff(s["issue"], s["open"]), sync_count=diff(closing, s["open"]),
                         issue_cycles=issue, sync_cycles=sync, before=before, accepted=accepted,
                         drained=drained, terminal=terminal, mi=mi, readback=w[-1]))
        if version == 4:
            rows[-1].update(words=words, observer=observer, issue_to_sync_cycles=sync - issue)
            if observer:
                rows[-1].update(observed_word=s["post_status"],
                                issue_to_read_count=[diff(s["sync"], s["issue_next"]), diff(s["sync"], s["issue"])],
                                read_to_sync_count=diff(closing, s["sync"]))
    if version == 4:
        measured = prefix_pairs(rows)
        full = [p for p in measured if p["control_words"] == 1 and p["words"] == 7]
        if not allow_failures and (sum(p["active"] for p in full), sum(not p["active"] for p in full)) != (pairs, idle_pairs):
            raise ValueError("Guest prefix pair counts differ from raw comparison")
    else:
        measured = matched_pairs(rows, strict_windows=version >= 3)
        idle_matched = [p for p in measured if not p["active"]]
        if version >= 3:
            idle_matched = [p for p in idle_matched if p["issue_cycles_late_minus_early"] ==
                            p["sync_cycles_late_minus_early"] == 0]
        if [sum(p["active"] for p in measured), sum(p["odd"] for p in measured),
                len(idle_matched)] != [pairs, odd_pairs, idle_pairs]:
            if not allow_failures:
                raise ValueError("Guest matched pair counts differ from raw comparison")
    return dict(sha256=sha256(raw).hexdigest(), version=version, failed=failed,
                start=start, prefix=prefix, final_end=final, target=target,
                seed_pc=seed_pc, open_pc=open_pc, rows=rows, pairs=measured)


def prefix_opening(row):
    s = row["samples"]
    return (row["active"], row["slide"], row["rcp_phase"], row["opening_half"],
            row["end_to_open_clocks"], s["current"], s["status"])


def opening_matches(a, b):
    if a["rcp_phase"] == 3 or prefix_opening(a) != prefix_opening(b):
        return False
    x, y = a["samples"], b["samples"]
    taps = ("start_lo", "start_hi", "submitted", "current_lo", "status_lo", "status_hi")
    return all(abs(diff(x[key], x["submit"]) - diff(y[key], y["submit"])) <= 1 for key in taps)


def prefix_pairs(rows):
    primary = [r for r in rows if not (r["failed"] & ~BAD_PREFIX_TIMING) and r["observer"] is None]
    return [dict(control=short["sequence"], row=long["sequence"], active=short["active"],
                 control_words=short["words"], words=long["words"],
                 issue_cycles=long["issue_cycles"] - short["issue_cycles"],
                 additional_issue_cycles=long["issue_cycles"] - short["issue_cycles"] - (long["words"] - short["words"]),
                 sync_tail_cycles=long["issue_to_sync_cycles"] - short["issue_to_sync_cycles"])
            for short in primary for long in primary
            if short["words"] < long["words"] and opening_matches(short, long)]


def compare_prefix(report, reference):
    if reference["version"] != 4 or any(report[k] != reference[k] for k in ("start", "prefix", "target")):
        raise ValueError("Prefix reference must use the same geometry")
    return [dict(row=a["sequence"], reference=b["sequence"], reference_sha256=reference["sha256"],
                 active=a["active"], words=a["words"], observer=a["observer"],
                 issue_cycles=a["issue_cycles"] - b["issue_cycles"],
                 sync_tail_cycles=a["issue_to_sync_cycles"] - b["issue_to_sync_cycles"],
                 same_closing_current=a["samples"]["post_current"] == b["samples"]["post_current"],
                 same_closing_status=(None if a["observer"] else
                                      a["samples"]["post_status"] == b["samples"]["post_status"]))
            for a in report["rows"] for b in reference["rows"]
            if not ((a["failed"] | b["failed"]) & ~BAD_PREFIX_TIMING) and
               (a["words"], a["observer"]) == (b["words"], b["observer"]) and opening_matches(a, b)]


def pair_key(row):
    s = row["samples"]
    return (row["active"], row["slide"], row["rcp_phase"], row["end_to_open_clocks"],
            s["current"], s["status"], s["post_current"], s["post_status"])


def windows_match(a, b, strict):
    x, y = a["samples"], b["samples"]
    if not strict:
        return diff(x["submitted"], x["submit"]) == diff(y["submitted"], y["submit"])
    taps = ("start_lo", "start_hi", "submitted", "current_lo", "status_lo", "status_hi")
    return all(abs(diff(x[key], x["submit"]) - diff(y[key], y["submit"])) <= 1 for key in taps) and all(
        abs(diff(x[key], x["open"]) - diff(y[key], y["open"])) <= 1
        for key in ("post_status_hi", "post_current_hi"))


def matched_pairs(rows, strict_windows):
    pairs = []
    for early in rows:
        if early["failed"] or early["seed"] != "early" or early["rcp_phase"] == 3:
            continue
        for late in rows:
            if (late["failed"] or late["seed"] != "late" or pair_key(early) != pair_key(late)
                    or not windows_match(early, late, strict_windows)
                    or early["opening_half"] == late["opening_half"]):
                continue
            issue = late["issue_cycles"] - early["issue_cycles"]
            sync = late["sync_cycles"] - early["sync_cycles"]
            issue_count = late["issue_count"] - early["issue_count"]
            sync_count = late["sync_count"] - early["sync_count"]
            orientation = late["opening_half"] - early["opening_half"]
            pairs.append(dict(early=early["sequence"], late=late["sequence"], active=early["active"],
                              issue_cycles_late_minus_early=issue, sync_cycles_late_minus_early=sync,
                              issue_count_late_minus_early=issue_count, sync_count_late_minus_early=sync_count,
                              issue_count_half1_minus_half0=issue_count * orientation,
                              sync_count_half1_minus_half0=sync_count * orientation,
                              odd=early["active"] and issue == sync == 0 and bool(early["sync_cycles"] & 1)))
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", nargs="+", type=Path)
    parser.add_argument("--allow-failures", action="store_true", help="Keep emulator misses and scout rows")
    parser.add_argument("--reference", type=Path, action="append", default=[],
                        help="Add opening-matched signed comparisons for the prefix profile")
    args = parser.parse_args()
    references = [decode(p.read_bytes()) for p in args.reference]
    reports = []
    for path in args.packets:
        report = decode(path.read_bytes(), args.allow_failures)
        if references:
            if report["version"] != 4:
                parser.error("--reference requires the prefix profile")
            report["reference"] = [pair for ref in references for pair in compare_prefix(report, ref)]
        reports.append(dict(path=str(path), **report))
    print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
