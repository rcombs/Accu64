#!/usr/bin/env python3
"""Decode RSP bootstrap DMA and DPC startup Count brackets."""
import argparse
import json
from pathlib import Path
import struct

MAGIC = 0x44535431
SIZE = 13656
MODES = ("short-drained", "short-active", "long-drained", "long-active")
EVENTS = ("pre-release", "first-post-release",
          "dmem-admission", "dmem-busy", "dmem-rsp-zero", "dmem-cpu-clear",
          "imem-admission", "imem-busy", "imem-rsp-zero", "imem-cpu-clear",
          "start", "end8", "current8", "end48", "current48", "end144", "current144",
          "old-dp", "raw-sp", "new-dp")
STATE = ("previous", "lo", "hi", "sp_before", "sp_after", "mem", "dram", "rd_len",
         "start", "end", "current", "dpc_status", "mi")
MEASUREMENTS = EVENTS[2:] + ("dmem-admission-to-rsp-zero", "imem-admission-to-rsp-zero",
                             "imem-rsp-zero-to-start", "start-to-end8", "end8-to-end48",
                             "end48-to-end144")
VI_MODE = (0x13016, 0, 128, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
           0, 0x002501ff, 0x000e0204, 512, 1024)


def difference(later, earlier):
    if later is None or earlier is None:
        return None
    return [later[0] - earlier[1], later[1] - earlier[0]]


def envelope(rows):
    observed = [row for row in rows if row is not None]
    if not observed:
        return None
    return [min(row[0] for row in observed), max(row[1] for row in observed)]


def trial(raw, at):
    (mode, length, failed, beam_before, beam_after, anchor_lo, anchor_hi,
     submit_lo, submit_hi, release_lo, release_hi, old_ack, final_ack, mark, sum_,
     bad_dmem, bad_imem, bad_frame, pc, mem, dram, len_) = struct.unpack_from(">22I", raw, at)
    if not length:
        return None
    if mode >= len(MODES) or length != (0x800 if mode < 2 else 0xf80):
        raise ValueError(f"Unknown trial mode {mode}, length {length:#x}")

    release = [release_lo, release_hi]
    timings, states = {}, {}
    for i, name in enumerate(EVENTS):
        state = dict(zip(STATE, struct.unpack_from(">13I", raw, at + 88 + i * 52), strict=True))
        if state["hi"]:
            if not state["previous"] <= state["hi"] or not state["lo"] <= state["hi"]:
                raise ValueError(f"Invalid Count bracket for {name}")
            state["bracket"] = [state["previous"], state["hi"]]
        else:
            state = None
        states[name] = state
        timings[name] = difference(state["bracket"], release) if state else None

    for name, earlier, later in (
        ("dmem-admission-to-rsp-zero", "dmem-admission", "dmem-rsp-zero"),
        ("imem-admission-to-rsp-zero", "imem-admission", "imem-rsp-zero"),
        ("imem-rsp-zero-to-start", "imem-rsp-zero", "start"),
        ("start-to-end8", "start", "end8"),
        ("end8-to-end48", "end8", "end48"),
        ("end48-to-end144", "end48", "end144"),
    ):
        a, b = states[earlier], states[later]
        timings[name] = difference(b["bracket"], a["bracket"]) if a and b else None
    return dict(mode=MODES[mode], length=length, failed=failed, beam=[beam_before, beam_after],
                anchor=[anchor_lo, anchor_hi], prior_end_offer=[submit_lo, submit_hi], release=release,
                prior_end_from_release=difference([submit_lo, submit_hi], release) if submit_hi else None,
                release_from_beam=difference(release, [anchor_lo, anchor_hi]) if release_hi else None,
                old_ack=old_ack, final_ack=final_ack, mark=mark, sum=sum_,
                mismatches=dict(dmem=bad_dmem, imem=bad_imem, frame=bad_frame),
                final_rsp=dict(pc=pc, mem=mem, dram=dram, rd_len=len_), states=states, count=timings)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    (magic, version, ready, failed, completed, tv, dmem, imem, old, new,
     ai, sp, dp, mi, pi, si) = struct.unpack_from(">16I", raw)
    if magic != MAGIC or version not in (1, 2) or ready != 1 or completed > 12:
        raise ValueError("Invalid startup packet header")
    vi = struct.unpack_from(">14I", raw, 64)
    trials = [[trial(raw, 120 + (repeat * 4 + m) * 1128) for m in range(4)] for repeat in range(3)]
    return dict(failed=failed, completed=completed, tv=tv, vi=vi, has_successor=version == 1,
                addresses=dict(dmem=dmem, imem=imem, old=old, new=new),
                entry=dict(ai=ai, sp=sp, dp=dp, mi=mi, pi=pi, si=si), trials=trials)


def successor(row, base):
    s = row["states"]
    old_dp = s["old-dp"]
    if old_dp is None:
        return None
    return {
        **{f"current{offset}_before_old_dp": bool(
            s[f"current{offset}"] and s[f"current{offset}"]["current"] == base + offset
            and not s[f"current{offset}"]["mi"] & 0x20
            and s[f"current{offset}"]["lo"] < old_dp["lo"])
           for offset in (8, 48)},
        "cmd_busy_at_old_dp": bool(old_dp["mi"] & 0x20 and old_dp["dpc_status"] & 0x40),
        "old_dp_status": old_dp["dpc_status"],
    }


def check(result):
    if result["failed"] or result["completed"] != 12 or result["tv"] != 1:
        raise ValueError(f"Guest error {result['failed']:#x}; completed {result['completed']} of 12")
    vi = result["vi"]
    if vi[:4] != VI_MODE[:4] or vi[5:] != VI_MODE[5:]:
        raise ValueError(f"Unexpected VI timing or aperture: {vi}")
    addrs = result["addresses"]
    has_successor = result["has_successor"]
    if addrs["dmem"] & 0xfff or addrs["imem"] & 0xfff or addrs["dmem"] == addrs["imem"]:
        raise ValueError("Expected disjoint 4 KiB-aligned DMA sources")
    for rep in result["trials"]:
        for mode, row in enumerate(rep):
            if not row or row["mode"] != MODES[mode] or row["failed"]:
                raise ValueError(f"Missing or failed trial for {MODES[mode]}")
            s = row["states"]
            active = bool(mode & 1)
            required = (s[k] for k in ("pre-release", "first-post-release",
                        "dmem-admission", "dmem-rsp-zero", "imem-admission", "imem-rsp-zero",
                        "raw-sp"))
            if (not all(required) or bool(s["old-dp"]) != active
                    or bool(s["start"]) != has_successor or bool(s["new-dp"]) != has_successor):
                raise ValueError(f"Missing startup or interrupt event for {row['mode']}")
            prior = s["pre-release"]
            first = s["first-post-release"]
            if (any(state["start"] != addrs["old"] or state["end"] != addrs["old"] + 48
                    or bool(state["dpc_status"] & 0x740) != active or state["mi"] & 0x21
                    for state in (prior, first))
                    or row["beam"][0] & 0x3fe != 118
                    or (has_successor and s["start"]["start"] != addrs["new"])):
                raise ValueError(f"Wrong launch state for {row['mode']}")
            if active:
                handoff = successor(row, addrs["new"])
                if not has_successor and handoff["cmd_busy_at_old_dp"]:
                    raise ValueError(f"CMD_BUSY set with no successor for {row['mode']}")
                if has_successor:
                    for key in ("current8_before_old_dp", "current48_before_old_dp", "cmd_busy_at_old_dp"):
                        if not handoff[key]:
                            raise ValueError(f"Buffered successor {key} failed for {row['mode']}")
            for delta in (8, 48, 144):
                end, current = s[f"end{delta}"], s[f"current{delta}"]
                endpoint = addrs["new"] + delta
                if has_successor:
                    if not end or not current or end["end"] != endpoint or current["current"] != endpoint:
                        raise ValueError(f"Wrong END/CURRENT progression for {row['mode']}")
                elif end or current:
                    raise ValueError(f"Unexpected END/CURRENT in no-successor control for {row['mode']}")
            if (row["mark"] != 0x5a6d or row["sum"] != 0xc5651560 or any(row["mismatches"].values())
                    or (row["old_ack"] | row["final_ack"]) & 0x21):
                raise ValueError(f"Wrong payload or ACK state for {row['mode']}")


def summarize(data):
    modes = {}
    for i, mode in enumerate(MODES):
        rows = [rep[i] for rep in data["trials"] if rep[i] is not None]
        if not rows:
            continue
        modes[mode] = dict(failed=[r["failed"] for r in rows],
                           release_from_beam=envelope([r["release_from_beam"] for r in rows]),
                           prior_end_from_release=envelope([r["prior_end_from_release"] for r in rows]),
                           pre_release_status=[r["states"]["pre-release"]["dpc_status"] if
                                               r["states"]["pre-release"] else None for r in rows],
                           count={key: envelope([r["count"][key] for r in rows]) for key in MEASUREMENTS},
                           buffered_successor=[successor(r, data["addresses"]["new"]) for r in rows],
                           observed={key: sum(r["states"][key] is not None for r in rows)
                                     for key in EVENTS[2:]},
                           separate_imem_zero_start_samples=sum(
                               r["states"]["imem-rsp-zero"] is not None and
                               r["states"]["start"] is not None and
                               r["states"]["imem-rsp-zero"]["lo"] < r["states"]["start"]["lo"]
                               for r in rows))
    pairs = {}
    for a, b in ((0, 1), (2, 3), (0, 2), (1, 3)):
        pairs[f"{MODES[b]} minus {MODES[a]}"] = {
            key: envelope([difference(rep[b]["count"][key], rep[a]["count"][key])
                           for rep in data["trials"] if rep[a] and rep[b]])
            for key in MEASUREMENTS
        }
    return dict(failed=data["failed"], completed=data["completed"], has_successor=data["has_successor"],
                modes=modes, paired_count=pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true", help="require all functional and sequence witnesses")
    args = parser.parse_args()
    try:
        decoded = decode(args.packet.read_bytes())
        if args.check:
            check(decoded)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(summarize(decoded) if args.summary else decoded, indent=2))


if __name__ == "__main__":
    main()
