#!/usr/bin/env python3
"""Decode short width-one RGBA16 LoadBlock timing and TMEM witnesses."""

import argparse
import json
from pathlib import Path
import struct

from check_rdp_loadblock_4k import (
    ARMS, EDGES, PHASES, check_readback_and_phases, difference, envelope, phase, timed,
)

MAGIC, SIZE = 0x4c425331, 31952
PROFILES = ((128, 1024), (512, 512))
PLACEMENTS = (0, 0x180, 0x780)
PASSES, REPEATS = 4, 16
CUT_SLOTS = (0, 1, 3, 7, 15)
FIRST_POLL, POLL_STEP = 64, 192
HEADER, TRIAL = 80, 664
COLUMNS = (*EDGES, "terminal-to-dp")

# Cold A/B over all placements, with 256 Count slack per side rounded
# outward to 128. The short CURRENT aperture is retained as telemetry.
BANDS = {
    128: {"raw-dp": (384, 1536)},
    512: {"current-at-end": (640, 2048), "raw-dp": (2432, 3840)},
}


def sample_fields(raw, offset, origin, offer):
    target, cur_lo, cur_hi, current, mi_lo, mi_hi, mi, st_lo, st_hi, status, end = struct.unpack_from(
        ">11I", raw, offset
    )
    if not target:
        return None

    def span(lo, hi):
        return dict(offset=[lo, hi], stamps=[(lo + origin) & 0xffffffff, (hi + origin) & 0xffffffff],
                    from_end_offer=difference([lo, hi], offer))

    return dict(target=target, current=current, mi=mi, status=status, end=end,
                cursor=span(cur_lo, cur_hi), irq=span(mi_lo, mi_hi), acceptance=span(st_lo, st_hi))


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    magic, version, ready, failed, completed, tv, passes, repeats, *h = struct.unpack_from(">20I", raw)
    if (magic, version, ready, passes, repeats) != (MAGIC, 1, 1, PASSES, REPEATS) or completed > 48:
        raise ValueError("Invalid short LoadBlock header")
    addresses = dict(zip(("sources", "commands", "seed", "frame"), h[:4], strict=True))
    entry = dict(zip(("sp", "dp", "mi", "pi", "si", "ai_status", "ai_length"), h[5:], strict=True))
    trials = []
    for slot in range(48):
        offset = HEADER + slot * TRIAL
        sequence, length, dxt, source, hi, lo, stages, error, checksum, bad, guards, src_bad = struct.unpack_from(
            ">12I", raw, offset
        )
        if not sequence:
            continue
        visit, position = divmod(slot, 12)
        geom, arm = divmod(position, 2)
        profile, placement = divmod(geom, len(PLACEMENTS))
        phases = {name: phase(raw, offset + 48 + i * 104) for i, name in enumerate(PHASES)}
        origin, offer_lo, offer_hi = struct.unpack_from(">3I", raw, offset + 48 + 104)
        samples = [sample_fields(raw, offset + 392 + i * 44, origin, [offer_lo, offer_hi])
                   for i in range(len(CUT_SLOTS) + 1)]
        polls, max_late = struct.unpack_from(">2I", raw, offset + 656)
        trials.append(dict(
            pass_=visit, sequence=sequence, profile=profile, placement=PLACEMENTS[placement], arm=ARMS[arm],
            bytes=length, dxt=dxt, source=source, block=[hi, lo], stages=stages, failed=error,
            pixel_hash=checksum, bad_pixels=bad, bad_guards=guards, bad_source=src_bad,
            witness=list(struct.unpack_from(">8I", raw, offset + 360)), phases=phases,
            offer_hi=offer_hi, cuts=samples[:-1], last_nonterminal=samples[-1], polls=polls, max_late=max_late,
        ))
    if len(trials) != completed:
        raise ValueError("Trial count differs from the populated slots")
    return dict(failed=failed, completed=completed, tv=tv, addresses=addresses, entry=entry, trials=trials)


def check_sample(s, start, end, target, key):
    if not s or s["target"] != target:
        raise ValueError(f"Missing or wrong fixed Count target: {key}")
    cur_lo, cur_hi = s["cursor"]["offset"]
    mi_lo, mi_hi = s["irq"]["offset"]
    state_lo, state_hi = s["acceptance"]["offset"]
    if (not target <= cur_lo <= cur_hi <= mi_lo <= mi_hi <= state_lo <= state_hi
            or not start <= s["current"] <= end or s["current"] & 7):
        raise ValueError(f"Invalid DPC/MI aperture or CURRENT: {key}")


def check(result):
    if result["failed"] or result["completed"] != 48 or result["tv"] != 1:
        raise ValueError(f"Guest failure {result['failed']:#x}, completed {result['completed']} of 48")
    a = result["addresses"]
    if a["sources"] & 2047:
        raise ValueError("Source arena lost its 2 KiB alignment")
    for r in result["trials"]:
        offset, arm, visit = r["placement"], r["arm"], r["pass_"]
        length, dxt = PROFILES[r["profile"]]
        load = arm == "load"
        key = (length, dxt, f"{offset:#x}", arm, visit)
        group = r["profile"] * len(PLACEMENTS) + PLACEMENTS.index(offset)
        order = (5 - group if visit & 1 else group) * 2 + (load ^ (visit & 1))
        command = [0xf3000000, 0x07000000 | ((length // 2 - 1) << 12) | dxt] if load else [0, 0]
        if ((r["bytes"], r["dxt"]) != (length, dxt) or r["sequence"] != visit * 12 + order + 1
                or r["source"] != a["sources"] + 2048 + offset or r["block"] != command):
            raise ValueError(f"Wrong LoadBlock geometry or order: {key}")
        check_readback_and_phases(r, key, a["commands"])
        end = r["phases"]["timed"]["end"]
        if r["polls"] < CUT_SLOTS[-1] + 1:
            raise ValueError(f"Observer did not finish its Count schedule: {key}")
        start = r["offer_hi"] + FIRST_POLL
        for slot, cut in zip(CUT_SLOTS, r["cuts"], strict=True):
            check_sample(cut, a["commands"], end, start + slot * POLL_STEP, key)
        if (last := r["last_nonterminal"]) is not None:
            slot, remainder = divmod(last["target"] - start, POLL_STEP)
            if remainder or not 0 <= slot < r["polls"] or last["current"] >= end:
                raise ValueError(f"Invalid last nonterminal CURRENT: {key}")
            check_sample(last, a["commands"], end, start + slot * POLL_STEP, key)
        observed = [*r["cuts"], *([last] if last else [])]
        if max(s["cursor"]["offset"][0] - s["target"] for s in observed) > r["max_late"]:
            raise ValueError(f"Observer lateness omitted from packet: {key}")


def measured(r, event):
    p = r["phases"]["timed"]
    if event == "terminal-to-dp":
        return p["terminal_to_dp"] if p else None
    return timed(r, event)


def timing_issues(result):
    indexed = {(r["pass_"], r["profile"], r["placement"], r["arm"]): r for r in result["trials"]}
    problems = []
    for pair, load in indexed.items():
        if load["arm"] != "load":
            continue
        control = indexed.get(pair[:3] + ("sync",))
        for event, (lo, hi) in BANDS[load["bytes"]].items():
            actual = difference(measured(load, event), measured(control, event)) if control else None
            if actual is None or not lo <= actual[0] <= actual[1] <= hi:
                problems.append(f"{load['bytes']} bytes {load['placement']:#x} pass {load['pass_'] + 1} "
                                f"{event} LoadBlock minus NOP {actual}, expected [{lo}, {hi}]")
    return problems


def cut_ranges(rows, cut_index):
    observed = [(r["cuts"][cut_index], r["phases"]["timed"]["end"])
                for r in rows if r["cuts"][cut_index] and r["phases"]["timed"]]
    return dict(
        cursor_from_end=envelope([s["cursor"]["from_end_offer"] for s, _ in observed]),
        unread=envelope([[end - s["current"]] * 2 for s, end in observed]),
        mi_dp_seen=sum(bool(s["mi"] & 0x20) for s, _ in observed),
        terminal_current_with_dp_clear=sum(s["current"] == end and not s["mi"] & 0x20 for s, end in observed),
    )


def summarize(result):
    indexed = {(r["pass_"], r["profile"], r["placement"], r["arm"]): r for r in result["trials"]}
    groups, placements = {}, {}
    for index, (length, dxt) in enumerate(PROFILES):
        for offset in PLACEMENTS:
            key = f"{length}-dxt{dxt}-{offset:#x}"
            arms = {arm: [indexed[i, index, offset, arm] for i in range(PASSES)
                          if (i, index, offset, arm) in indexed] for arm in ARMS}
            pairs = [(indexed[i, index, offset, "load"], indexed[i, index, offset, "sync"])
                     for i in range(PASSES) if all((i, index, offset, arm) in indexed for arm in ARMS)]
            groups[key] = dict(
                arms={arm: dict(
                    absolute={e: envelope([measured(r, e) for r in rows]) for e in COLUMNS},
                    cuts=[cut_ranges(rows, i) for i in range(len(CUT_SLOTS))],
                    last_nonterminal_unread=envelope([
                        [r["phases"]["timed"]["end"] - r["last_nonterminal"]["current"]] * 2 for r in rows
                        if r["last_nonterminal"] and r["phases"]["timed"]
                    ]),
                    tmem=[(p["after"]["tmem"] - p["before"]["tmem"]) & 0xffffffff
                          for r in rows if (p := r["phases"]["timed"])],
                    pixel_hashes=sorted({r["pixel_hash"] for r in rows}),
                    max_poll_late=max((r["max_late"] for r in rows), default=None),
                ) for arm, rows in arms.items()},
                load_minus_sync={e: envelope([difference(measured(b, e), measured(a, e)) for b, a in pairs])
                                 for e in COLUMNS},
            )
            if offset:
                load_pairs = [(indexed[i, index, offset, "load"], indexed[i, index, 0, "load"])
                              for i in range(PASSES)
                              if all((i, index, p, "load") in indexed for p in (offset, 0))]
                placements[f"{key}-minus-page-zero"] = {
                    e: envelope([difference(measured(b, e), measured(a, e)) for b, a in load_pairs])
                    for e in COLUMNS
                }
    return dict(failed=result["failed"], completed=result["completed"], addresses=result["addresses"],
                cut_after_offer_hi=[FIRST_POLL + slot * POLL_STEP for slot in CUT_SLOTS],
                groups=groups, placement_contrasts=placements, timing_bands=BANDS,
                timing_issues=timing_issues(result) if not result["failed"] and result["completed"] == 48 else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require valid TMEM, guards and DPC observations")
    parser.add_argument("--check-timing", action="store_true", help="also score qualified LoadBlock-minus-NOP timing")
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        if args.check or args.check_timing:
            check(data)
        if args.check_timing and (problems := timing_issues(data)):
            raise ValueError("\n".join(problems))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(data) if args.summary else data, indent=2))


if __name__ == "__main__":
    main()
