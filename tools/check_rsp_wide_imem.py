#!/usr/bin/env python3
"""Decode #1434 WIM1 offer markers, public cursor steps and BUSY retirement."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">12I")
TRIAL = struct.Struct(">256I")
PHASES = (0x330, 0x380)
OBSERVERS = ("plain", "status", "cursor", "cause")
BUSY, SIG0, SIG1, SIG2 = 4, 0x80, 0x100, 0x200
TAPS, PERIOD = 72, 32


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def observed(taps, predicate, preceding=0):
    """First positive and its last observed negative, in release-relative Count."""
    last = preceding
    for tap in taps:
        if predicate(tap["value"]):
            return dict(count=[last, tap["count"][1]], sample=tap)
        last = tap["count"][0]
    return None


def events(row, length):
    taps = row["taps"]
    if row["observer"] == "status":
        first = observed(taps, lambda value: value & BUSY)
        pre = observed(taps, lambda value: value & SIG0)
        post = observed(taps, lambda value: value & SIG1)
        tail = observed(taps, lambda value: value & SIG2)
        seen, retire, last_busy = False, None, None
        for tap in taps:
            if tap["value"] & BUSY:
                seen = True
                last_busy = tap
            elif seen and tap["value"] & SIG1:
                retire = dict(count=[last_busy["count"][0], tap["count"][1]], sample=tap)
                break
        offer = [pre["count"][0], post["count"][1]] if pre and post else None
        return dict(pre_offer=pre, post_offer=post, first_busy=first, busy_retire=retire, tail=tail,
                    offer=offer, offer_to_busy_retire=subtract(retire["count"], offer) if retire and offer else None)
    if row["observer"] == "cursor":
        start = row["source"]
        end = start + length
        next_page = 0x800 - row["phase"]

        def progress(advance):
            fresh = row["initial_dram"] != end

            def reached(value):
                nonlocal fresh
                fresh |= start <= value < end
                return fresh and start + advance <= value <= end

            return observed(taps, reached)
        milestones = {name: progress(advance) for name, advance in
                      (("first_advance", 8), ("first_128", 128), ("page_1", next_page),
                       ("page_2", next_page + 0x800), ("terminal", length))}
        first, final = milestones["first_advance"], milestones["terminal"]
        if first and final:
            milestones["first_to_terminal"] = subtract(final["count"], first["count"])
        return milestones
    if row["observer"] == "cause" and taps and taps[0]["value"] & 0x400:
        return dict(drain_ip2=dict(count=taps[0]["count"], sample=taps[0]))
    return {}


def decode_context(r):
    visit, phase, _, source, due, flags = r[:6]
    beam, release = list(r[13:15]), list(r[15:17])
    return dict(visit=visit, phase=PHASES[phase], source=source, due=due, flags=flags,
               beam_previous=r[6], beam_line=r[7], release_line=r[8], initial_dpc=r[9],
               initial_current=r[10], initial_mi=r[11], initial_dram=r[12], beam=beam, release=release,
               release_age=[delta(release[0], beam[1]), delta(release[1], beam[0])],
               late_count=list(r[17:19]),
               late=dict(zip(("before", "mem", "dram", "rd_len", "wr_len", "after", "mi", "pc"),
                             r[19:27], strict=True)),
               final=dict(zip(("sp", "pc", "dpc", "current", "mi", "work", "ack_mi"), r[27:34], strict=True)),
               hashes=dict(zip(("imem", "source", "resident"), r[34:37], strict=True)),
               errors=dict(zip(("imem", "source", "resident"), r[37:40], strict=True)))


def decode(raw):
    if len(raw) != HEADER.size + 32 * TRIAL.size:
        raise ValueError("Invalid WIM1 packet size")
    magic, stride, trials, done, failed, local, length, page, pc, line, period, taps = HEADER.unpack_from(raw)
    if (magic != 0x57494d31 or stride != TRIAL.size or trials != 32 or done > trials
            or page & 0x7ff or (local, length, line, period, taps) != (0x1080, 0xf80, 192, PERIOD, TAPS)):
        raise ValueError("Invalid WIM1 header")
    rows = []
    for i in range(done):
        r = TRIAL.unpack_from(raw, HEADER.size + i * stride)
        visit, phase, kind, source, due, flags = r[:6]
        step = i % 8
        arm = 7 - step if visit & 1 else step
        if (visit, phase, kind, due) != (i // 8, arm // 4, arm % 4, (512, 896)[i // 16]):
            raise ValueError("Unexpected WIM1 sweep order")
        if source != page + PHASES[phase]:
            raise ValueError("WIM1 source phase differs from the recorded source address")
        release = r[15:17]
        time = [dict(count=[delta(r[j], release[1]), delta(r[j + 2], release[0])],
                     absolute=list(r[j:j + 3:2]), value=r[j + 1]) for j in range(40, 43 if kind == 3 else len(r), 3)] if kind else []
        row = dict(decode_context(r), observer=OBSERVERS[kind], taps=time)
        row["events"] = events(row, length)
        rows.append(row)
    return dict(sha256=hashlib.sha256(raw).hexdigest(), count=done, failed=failed, local=local, length=length,
                page=page, terminal_pc=pc, halfline=line, rows=rows)


def windows(row):
    return {name: event if isinstance(event, list) else event["count"]
            for name, event in row["events"].items() if event is not None}


def compare(a, b):
    left, right = windows(a), windows(b)
    return dict(release_overlap=overlaps(a["release_age"], b["release_age"]),
                signed={key: subtract(left[key], right[key]) for key in left.keys() & right.keys()})


def contrasts(result, refs):
    def key(r):
        return r["visit"], r["phase"], r["observer"]

    rows = {key(row): row for row in result["rows"]}
    output = dict(aligned_minus_0330=[
        dict(visit=v, observer=obs, **compare(rows[v, phase, obs], rows[v, PHASES[0], obs]))
        for v, phase, obs in rows if phase == PHASES[1] and (v, PHASES[0], obs) in rows])
    # The offer and cursor observers are different launches with measured beam ages.
    output["cursor_after_offer"] = []
    for (v, phase, obs), row in rows.items():
        status = rows.get((v, phase, "status"))
        if obs == "cursor" and status and (offer := windows(status).get("offer")):
            output["cursor_after_offer"].append(dict(visit=v, phase=phase,
                release_overlap=overlaps(row["release_age"], status["release_age"]),
                **{name: subtract(span, offer) for name, span in windows(row).items()
                   if name != "first_to_terminal"}))
    output["capture_minus_reference"] = {}
    for ref in refs:
        if any(ref[name] != result[name] for name in ("page", "length", "halfline", "terminal_pc")):
            raise ValueError("Reference uses a different layout")
        output["capture_minus_reference"][ref["sha256"]] = [
            dict(visit=k[0], phase=k[1], observer=k[2], **compare(rows[k], r))
            for r in ref["rows"] if (k := key(r)) in rows]
    return output


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", action="append", type=Path, default=[])
    p.add_argument("--json", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    result = decode(args.packet.read_bytes())
    result.update(contrasts(result, [decode(path.read_bytes()) for path in args.reference]))
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print(f"WIM1 {result['count']}/32 visits, flags {result['failed']:#x}")
    for row in result["rows"]:
        print(f"{row['visit']} source={row['phase']:03x} {row['observer']} "
              f"release={row['release_age']} flags={row['flags']:#x} work={row['final']['work']} {windows(row)}")
    return int(args.check and (result["count"] != 32 or bool(result["failed"])))


if __name__ == "__main__":
    raise SystemExit(main())
