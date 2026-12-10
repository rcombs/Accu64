#!/usr/bin/env python3
"""Decode #559 direct PIF read and completion scopes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">6I")
ROW = struct.Struct(">53I")
PROBE_ROW = struct.Struct(">56I")
PROBE_MODES = ("idle-no-upload", "idle-upload", "mi-first", "status-first", "mi-only",
               "status-only", "status-train")
PROBE_REGISTERS = (("pif",), ("pif",), ("mi", "status"), ("status", "mi"),
                   ("mi",), ("status",), ("status", "mi"))
MODES = ("write-only", "written", "neighbor", "status", "idle-written", "idle-neighbor", "idle-status")
EDGES = ("start", "io_busy", "dma_busy", "idle", "irq", "ack")


def delta(end, start):
    return (end - start) & 0xffffffff


def sample(words):
    lo, hi, status, mi = words
    return dict(lo=lo, hi=hi, status=status, mi=mi)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Incomplete posted-read packet header")
    magic, version, ready, completed, failed, tv = HEADER.unpack_from(raw)
    layout = {1: ROW, 2: PROBE_ROW}.get(version)
    if (magic, ready) != (0x53495052, 1) or layout is None:
        raise ValueError("Invalid posted-read packet header")
    count, extra = divmod(len(raw) - HEADER.size, layout.size)
    if extra or not count or completed > count or count % 2:
        raise ValueError("Invalid posted-read packet length")
    trials = decode_original(raw[HEADER.size:], count, completed) if version == 1 else (
        decode_probe(raw[HEADER.size:], count, completed))
    return dict(version=version, sha256=sha256(raw).hexdigest(), completed=completed, planned=count,
                failed=failed, tv=tv, trials=trials)


def decode_original(payload, count, completed):
    trials = []
    for index, w in enumerate(ROW.iter_unpack(payload)):
        if index >= completed:
            break
        mode, delay, errors = w[:3]
        if mode >= len(MODES):
            raise ValueError(f"Unknown mode {mode}")
        (offer_lo, offer_hi, accept_status, accept_hi, pre_lo, pre_status, pre_mi,
         read_lo, value, read_hi, post_status, post_mi, post_hi) = w[3:16]
        write = dict(lo=w[24], hi=w[25],
                     edges={edge: sample(w[26 + 4*i:30 + 4*i]) for i, edge in enumerate(EDGES)})
        did_read = mode != 0 and bool(post_hi or read_lo)
        trials.append(dict(
            index=index, visit=index // (count // 2), mode=MODES[mode], delay=delay, failed=errors,
            offer=[offer_lo, offer_hi], accept=dict(lo=offer_hi, hi=accept_hi, status=accept_status),
            before=sample((pre_lo, read_lo, pre_status, pre_mi)) if did_read else None,
            after=sample((read_hi, post_hi, post_status, post_mi)) if did_read else None,
            read=[read_lo, read_hi] if did_read else None, value=value if did_read else None,
            issue_offset=[delta(read_lo, offer_hi), delta(read_lo, offer_lo)] if did_read else None,
            latency=delta(read_hi, read_lo) if did_read else None,
            initial=sample(w[16:20]), tail=sample(w[20:24]), write=write,
            final_words=list(w[50:52]), late_irqs=w[52],
        ))
    return trials


def aperture(bracket, origin):
    return [delta(bracket[0], origin[1]), delta(bracket[1], origin[0])]


def access(words, name, origin):
    lo, value, hi = words
    return dict(register=name, value=value, count=[lo, hi], latency=delta(hi, lo),
                issue_offset=aperture([lo, lo], origin), aperture=aperture([lo, hi], origin))


def decode_probe(payload, count, completed):
    trials = []
    for index, w in enumerate(PROBE_ROW.iter_unpack(payload)):
        if index >= completed:
            break
        mode, delay, failed = w[:3]
        if mode >= len(PROBE_MODES):
            raise ValueError(f"Unknown PIF probe mode {mode}")
        upload, offer, ack = list(w[3:5]), list(w[5:7]), list(w[7:9])
        cuts = []
        for cut_index, name in enumerate(PROBE_REGISTERS[mode]):
            words = w[13 + cut_index * 3:16 + cut_index * 3]
            if any(words):
                cuts.append(access(words, name, ack if mode < 2 else offer))
        drain = dict(lo=w[27], hi=w[28],
                     edges={edge: sample(w[29 + 4*i:33 + 4*i]) for i, edge in enumerate(EDGES)})
        upload_timing = {}
        if cuts and mode < 2:
            lo, hi = cuts[0]["count"]
            upload_timing = dict(issue=aperture([lo, lo], upload), returned=aperture([hi, hi], upload))
        trials.append(dict(index=index, visit=index // (count // 2), mode=PROBE_MODES[mode],
                           delay=delay, failed=failed, last_upload=upload, offer=offer, ack=ack,
                           before=sample(w[9:13]), initial=sample(w[19:23]), settled=sample(w[23:27]),
                           cuts=cuts, drain=drain, final_words=list(w[53:55]), late_irqs=w[55],
                           upload_to_read=upload_timing))
    return trials


def intersection(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def probe_comparisons(report):
    rows = {(r["visit"], r["mode"], r["delay"]): r for r in report["trials"] if r["cuts"]}
    idle = []
    edges = []
    for (visit, mode, delay), row in rows.items():
        if mode == "idle-upload":
            control = rows.get((visit, "idle-no-upload", delay))
            if control is not None:
                a, b = row["cuts"][0], control["cuts"][0]
                idle.append(dict(visit=visit, delay=delay,
                                 issue_intersection=intersection(a["issue_offset"], b["issue_offset"]),
                                 read_intersection=intersection(a["aperture"], b["aperture"]),
                                 upload_to_read=[r["upload_to_read"] for r in (row, control)],
                                 upload_minus_idle=a["latency"] - b["latency"],
                                 failed=[row["failed"], control["failed"]]))
        if mode == "status-first":
            for other in ("status-only", "mi-first", "status-train"):
                control = rows.get((visit, other, delay))
                if control is None:
                    continue
                # Compare the same register only when its actual sample brackets intersect.
                for a in row["cuts"]:
                    b = next((c for c in control["cuts"] if c["register"] == a["register"]), None)
                    if b is not None:
                        edges.append(dict(visit=visit, delay=delay, register=a["register"],
                                          modes=[mode, other], values=[a["value"], b["value"]],
                                          intersection=intersection(a["aperture"], b["aperture"])))
        if mode == "mi-first":
            control = rows.get((visit, "mi-only", delay))
            if control is not None:
                a, b = row["cuts"][0], control["cuts"][0]
                edges.append(dict(visit=visit, delay=delay, register="mi", modes=[mode, "mi-only"],
                                  values=[a["value"], b["value"]],
                                  intersection=intersection(a["aperture"], b["aperture"])))

    events = {}
    for mode in PROBE_MODES[2:]:
        events[mode] = []
        for visit in (0, 1):
            cuts = [c for (v, m, _), r in rows.items() if (v, m) == (visit, mode) and not r["failed"]
                    for c in r["cuts"]]
            for event, register, mask, high in (("mi_irq", "mi", 2, True),
                                                 ("status_irq", "status", 0x1000, True),
                                                 ("idle", "status", 3, False)):
                before, after = [], []
                for c in cuts:
                    if c["register"] == register:
                        if bool(c["value"] & mask) == high:
                            after.append(c["aperture"][1])
                        else:
                            before.append(c["aperture"][0])
                bounds = [max(before, default=None), min(after, default=None)]
                if any(bound is not None for bound in bounds):
                    events[mode].append(dict(visit=visit, event=event, bounds=bounds,
                                             consistent=not all(x is not None for x in bounds) or
                                                 bounds[0] <= bounds[1]))
    return dict(upload_history=idle, register_pairs=edges, single_cut_bounds=events)


def completion(row, edge):
    cut = row["write"]["edges"][edge]
    return [cut["lo"] - row["write"]["hi"], cut["hi"] - row["write"]["lo"]] if cut["hi"] else None


def comparisons(report):
    rows = {(r["visit"], r["mode"], r["delay"]): r for r in report["trials"]}
    pairs = []
    for (visit, mode, delay), active in rows.items():
        if mode not in MODES[1:4] or active["latency"] is None:
            continue
        idle = rows.get((visit, "idle-" + mode, delay))
        control = rows.get((visit, "write-only", 0))
        finish = completion(control, "idle") if control else None
        irq = completion(control, "irq") if control else None
        item = dict(visit=visit, mode=mode, delay=delay,
                    write_only_idle=finish, write_only_irq=irq,
                    write_idle_after_read_issue=(
                        [finish[0] - active["issue_offset"][1], finish[1] - active["issue_offset"][0]]
                        if finish else None),
                    active_minus_idle=(
                        active["latency"] - idle["latency"]
                        if idle and idle["latency"] is not None else None),
                    active_issue_offset=active["issue_offset"],
                    idle_issue_offset=idle["issue_offset"] if idle else None,
                    failed=[active["failed"], idle["failed"] if idle else None])
        pairs.append(item)
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["pairs"] = comparisons(report) if report["version"] == 1 else probe_comparisons(report)
    report["references"] = {}
    for path in args.reference:
        other = decode(path.read_bytes())
        if other["version"] != report["version"]:
            parser.error("reference packets must use the same version")
        lookup = {(r["visit"], r["mode"], r["delay"]): r for r in other["trials"]}
        values = []
        for r in report["trials"]:
            key = (r["visit"], r["mode"], r["delay"])
            b = lookup.get(key)
            if b is None:
                continue
            if report["version"] == 1 and r["latency"] is not None and b["latency"] is not None:
                values.append(dict(visit=key[0], mode=key[1], delay=key[2],
                                   signed_read=r["latency"] - b["latency"],
                                   issue_offsets=[r["issue_offset"], b["issue_offset"]]))
            if report["version"] == 2:
                for a, ref in zip(r["cuts"], b["cuts"]):
                    values.append(dict(visit=key[0], mode=key[1], delay=key[2], register=a["register"],
                                       signed_read=a["latency"] - ref["latency"],
                                       issue_intersection=intersection(a["issue_offset"], ref["issue_offset"]),
                                       read_intersection=intersection(a["aperture"], ref["aperture"]),
                                       values=[a["value"], ref["value"]],
                                       failed=[r["failed"], b["failed"]]))
        report["references"][other["sha256"]] = values
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{report['planned']} arms, failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != report["planned"])


if __name__ == "__main__":
    raise SystemExit(main())
