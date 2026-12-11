#!/usr/bin/env python3
"""Decode the #1146 empty DPC range and first-data END startup profile."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">10I")
TRIAL = struct.Struct(">91I")
PENDING = 0x600


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def subtract(a, b):
    return [delta(a[0], b[1]), delta(a[1], b[0])]


def intersection(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def snapshot(words):
    return dict(sample=list(words[:2]), cursor_sample=list(words[2:4]),
                **dict(zip(("end_before", "start", "status", "current", "end_after", "mi"),
                           words[4:], strict=True)))


def decode(raw):
    if len(raw) != HEADER.size + 8 * TRIAL.size:
        raise ValueError("Invalid EST1 size")
    magic, stride, count, failed, old, start, data, final, source, halfline = HEADER.unpack_from(raw)
    if magic != 0x45535431 or stride != TRIAL.size or count > 8 or data != start + 8 or final != data + 8:
        raise ValueError("Invalid EST1 header")
    trials = []
    for i in range(count):
        r = TRIAL.unpack_from(raw, HEADER.size + i * stride)
        visit, dma, age, flags = r[:4]
        if (visit, dma, age) != (i // 2, (i ^ (i // 2)) & 1, (512, 896)[i // 4]):
            raise ValueError(f"Unexpected trial identity at slot {i}")
        beam, release = list(r[6:8]), list(r[8:10])
        cuts = {}
        for j, label in enumerate(("empty", "offer", "fetch", "raw_sp")):
            w = r[26 + j * 12:38 + j * 12]
            if w[1]:
                cuts[label] = dict(count=list(w[:2]), after_release=subtract(w[:2], release),
                                   **snapshot(w[2:]))
        if "empty" in cuts and (cuts["empty"]["end_before"], cuts["empty"]["end_after"],
                                cuts["empty"]["start"], cuts["empty"]["status"] & PENDING) != (start, start, start, 0):
            raise ValueError(f"Unstable empty acceptance at slot {i}")
        if "offer" in cuts and (cuts["offer"]["end_before"], cuts["offer"]["end_after"],
                                cuts["offer"]["status"] & PENDING) != (data, data, 0):
            raise ValueError(f"Unstable data acceptance at slot {i}")
        intervals = {}
        for name, left, right in (("empty_to_data", "empty", "offer"), ("data_to_fetch", "offer", "fetch")):
            intervals[name] = subtract(cuts[right]["count"], cuts[left]["count"]) if left in cuts and right in cuts else None
        first = snapshot(r[16:26])
        trials.append(dict(visit=visit, dma=bool(dma), age=age, flags=flags,
                           beam_before=r[4], beam_after=r[5], beam=beam, release=release,
                           release_age=subtract(release, beam), first=first,
                           first_after_release=subtract(first["sample"], release),
                           pre=dict(zip(("start", "end", "current", "status", "sp", "mi"), r[10:16], strict=True)),
                           events=cuts, **intervals,
                           terminal=dict(zip(("start", "end", "current", "status", "sp", "pc", "mem", "dram", "len"),
                                             r[74:83], strict=True)),
                           checksum=r[83], mismatches=r[84], after_sp_ack=r[85], after_dp_ack=r[86],
                           fullsync=list(r[87:89]), raw_dp=list(r[89:91])))
    return dict(sha256=sha256(raw).hexdigest(), count=count, failed=failed, old=old, start=start,
                data=data, final=final, source=source, halfline=halfline, trials=trials)


def intervals(a, b):
    result = dict(release_age_overlap=intersection(a["release_age"], b["release_age"]))
    for key in ("empty", "offer", "fetch", "raw_sp"):
        x, y = a["events"].get(key), b["events"].get(key)
        result[key] = subtract(x["after_release"], y["after_release"]) if x and y else None
    return result


def compare(raw, refs):
    trials = {(r["visit"], r["dma"]): r for r in raw["trials"]}
    pairs = {n: intervals(trials[n, True], trials[n, False]) for n, dma in trials if dma and (n, False) in trials}
    relative = {}
    for ref in refs:
        if any(ref[k] != raw[k] for k in ("old", "start", "data", "final", "source", "halfline")):
            raise ValueError("Reference has a different launch layout")
        relative[ref["sha256"]] = [
            dict(visit=k[0], dma=k[1], **intervals(trials[k], r))
            for r in ref["trials"] if (k := (r["visit"], r["dma"])) in trials]
    return dict(dma_minus_resident=pairs, capture_minus_reference=relative)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("packet", type=Path)
    p.add_argument("--reference", type=Path, action="append", default=[])
    p.add_argument("--json", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    report = decode(args.packet.read_bytes())
    report.update(compare(report, [decode(path.read_bytes()) for path in args.reference]))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"EST1 {report['count']}/8, flags {report['failed']:#x}")
    for r in report["trials"]:
        events = {name: e["after_release"] for name, e in r["events"].items()}
        print(f"visit={r['visit']} dma={int(r['dma'])} release={r['release_age']} flags={r['flags']:#x} "
              f"first-END={r['first']['end_before']:06x}/{r['first']['end_after']:06x} {events}")
    return int(args.check and (report["count"] != 8 or bool(report["failed"])))


if __name__ == "__main__":
    raise SystemExit(main())
