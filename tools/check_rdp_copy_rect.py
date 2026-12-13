#!/usr/bin/env python3
"""Decode the #308 COPY rectangle footprint and fresh START witnesses."""

import argparse
import hashlib
import json
from pathlib import Path
import struct

HEADER_FIELDS = ("magic version stride total count flags format width "
                 "vi_control vi_h_start vi_v_start ai sp pi si mi").split()
TRIAL_FIELDS = "pattern pixels source color base prime_end end fresh fresh_end x flags".split()
EDGE_FIELDS = ("count", "start", "end", "current", "status", "mi")
HEADER = struct.Struct(">16I")
TRIAL = struct.Struct(">125I")
ARMS = [(x, pixels, pattern) for x in range(4) for pixels in (1, 2, 4, 8)
        for pattern in range(2)]
PREFILL = 0x18181818
PRIME, TAIL, FRESH = 0x82138213, 0x384BD183, 0x64976497
MI_DP, DPC_BUSY, START_VALID = 0x20, 0x740, 0x400
COPY32_MASKS = ((0x01, 0x03, 0x03, 0x03), (0x02, 0x00, 0x06, 0x0E),
                (0x04, 0x0C, 0x0C, 0x3C), (0x08, 0x18, 0x18, 0x38))
PATTERN = (0xF801, 0x07C1, 0x003F, 0xFFFF, 0x4211, 0xC631, 0xA529, 0x5AD7)


def edge(words):
    return dict(zip(EDGE_FIELDS, words, strict=True))


def decode(data):
    if len(data) != HEADER.size + 2 * len(ARMS) * TRIAL.size:
        raise ValueError("Incorrect CRF1 packet size")
    report = dict(zip(HEADER_FIELDS, HEADER.unpack_from(data), strict=True))
    if (report.pop("magic"), report["version"], report["stride"], report["total"]) != (
            0x43524631, 1, TRIAL.size, 2 * len(ARMS)):
        raise ValueError("Incorrect CRF1 header")
    if report["count"] > report["total"] or report["format"] not in (16, 32) or report["width"] != 1024:
        raise ValueError("Incorrect CRF1 count or geometry")
    report["sha256"] = hashlib.sha256(data).hexdigest()
    report["rows"] = rows = []
    for i in range(report["count"]):
        words = TRIAL.unpack_from(data, HEADER.size + i * TRIAL.size)
        row = dict(zip(TRIAL_FIELDS, words[:11], strict=True))
        row.update(visit=i // len(ARMS), fresh_start=edge(words[53:59]), phases=[])
        if key(row) != ARMS[min(i, report["total"] - 1 - i)]:
            raise ValueError(f"Unexpected visit order at row {i}")
        for phase in range(3):
            lo, hi = words[11 + phase], words[14 + phase]
            first = 17 + 6 * phase
            before, after = edge(words[first:first + 6]), edge(words[first + 18:first + 24])
            mark = 59 + 4 * phase
            pixel = 71 + 18 * phase
            row["phases"].append(dict(irq=[lo, hi], before_ack=before, after_ack=after,
                                      markers=list(words[mark:mark + 4]), words=list(words[pixel:pixel + 18])))
        rows.append(row)
    return report


def key(row):
    return row["x"], row["pixels"], row["pattern"]


def footprint(words):
    return sum(1 << i for i, word in enumerate(words) if word != PREFILL)


def verify(report):
    issues = []
    if report["count"] != report["total"]:
        issues.append("Guest did not complete all rectangle and fresh ranges")
    if report["flags"]:
        issues.append(f"Guest reported flags {report['flags']:#x}")
    if (report["vi_control"] & 3 or report["vi_h_start"] or report["vi_v_start"] != 0x03FF0000
            or report["sp"] & 0xD != 1 or report["ai"] & 0xC0000000
            or (report["pi"] | report["si"]) & 3 or report["mi"] & MI_DP):
        issues.append("Unexpected peer state")
    layout = None
    by_key = {}
    for row in report["rows"]:
        label = f"visit {row['visit']}, x/length/pattern {key(row)}"
        addresses = tuple(row[name] for name in ("base", "prime_end", "end", "fresh", "fresh_end",
                                               "source", "color"))
        base, prime_end, end, fresh, fresh_end, source, color = addresses
        if layout is None:
            layout = addresses
        if (addresses != layout or (base | source | color) & 63
                or (prime_end - base, end - prime_end, fresh - base, fresh_end - fresh) != (160, 72, 256, 56)):
            issues.append(f"{label}: layout changed")
        expected_marks = [(PRIME, PREFILL, PREFILL, PREFILL), (PRIME, TAIL, PREFILL, PREFILL),
                          (PRIME, TAIL, FRESH, PREFILL)]
        for i, limit in enumerate((prime_end, end, fresh_end)):
            phase = row["phases"][i]
            lo, hi = phase["irq"]
            before, after = phase["before_ack"], phase["after_ack"]
            if not (0 <= lo <= hi <= before["count"] <= after["count"] and hi
                    and before["mi"] & MI_DP and not after["mi"] & MI_DP
                    and before["current"] == before["end"] == limit and not after["status"] & DPC_BUSY):
                issues.append(f"{label}: incomplete phase {i}")
            if tuple(phase["markers"]) != expected_marks[i]:
                issues.append(f"{label}: phase {i} markers differ")
        start = row["fresh_start"]
        if not (start["start"] == fresh and start["current"] == end
                and start["status"] & START_VALID and not start["mi"] & MI_DP):
            issues.append(f"{label}: fresh START did not latch independently")
        prior, copy, following = (phase["words"] for phase in row["phases"])
        if prior != [PREFILL] * 18 or copy != following or copy[-2:] != [PREFILL] * 2:
            issues.append(f"{label}: pixel guards changed")
        x, pixels, patterned = key(row)
        if report["format"] == 32:
            expected = COPY32_MASKS[x][pixels.bit_length() - 1]
            if footprint(copy) != expected:
                issues.append(f"{label}: expected COPY32 write mask {expected:#x}")
        else:
            halfwords = [part for word in copy[:-2] for part in (word >> 16, word & 0xFFFF)]
            expected = [PREFILL & 0xFFFF] * len(halfwords)
            expected[x:x + pixels] = PATTERN[:pixels] if patterned else [0xB5B5] * pixels
            if halfwords != expected:
                issues.append(f"{label}: COPY16 texels or halfword guards differ")
        by_key.setdefault(key(row), copy)
        if footprint(by_key[key(row)]) != footprint(copy):
            issues.append(f"{label}: reciprocal visit changed the write mask")
    if report["format"] == 32:
        patterned = by_key.get((2, 8, 1))
        uniform = by_key.get((0, 8, 0))
        if not patterned or footprint(patterned) != 0x3C or patterned[3] != 0x42C6A55A:
            issues.append("Missing patterned COPY32 word and mask")
        if not uniform or footprint(uniform) != 3:
            issues.append("Missing aligned COPY32 mask")
    return issues


def compare(report, reference):
    if report["format"] != reference["format"]:
        raise ValueError("References must use the same destination format")
    original = {(*key(row), row["visit"]): row["phases"][1]["words"] for row in reference["rows"]}
    differences = []
    for row in report["rows"]:
        old = original.get((*key(row), row["visit"]))
        copy = row["phases"][1]["words"]
        if old != copy:
            differences.append(dict(key=key(row), visit=row["visit"], mask_changed=old is None
                                    or footprint(old) != footprint(copy), actual=copy, reference=old))
    return differences


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    report["issues"] = verify(report)
    report["comparisons"] = []
    for path in args.reference:
        reference = decode(path.read_bytes())
        report["comparisons"].append(dict(sha256=reference["sha256"], differences=compare(report, reference)))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"CRF1 COPY{report['format']} {report['count']}/{report['total']} visits, flags {report['flags']:#x}")
    for issue in report["issues"]:
        print(issue)
    for comparison in report["comparisons"]:
        print(f"{len(comparison['differences'])} word differences against {comparison['sha256']}")
    return int(args.check and bool(report["issues"] or any(
        d["mask_changed"] for c in report["comparisons"] for d in c["differences"])))


if __name__ == "__main__":
    raise SystemExit(main())
