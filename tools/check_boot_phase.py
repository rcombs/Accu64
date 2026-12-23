#!/usr/bin/env python3
"""Decode Accu64 VI cadence and Joybus captures."""

import argparse
import json
from pathlib import Path
import statistics
import struct

MAGIC = 0x42504831
FIELDS = 4352
SUITE_FIELDS = (0, 0, 3, 4, 5, 7, 64, 256, 1024, 2048, 4096, 4336)
SUITE_TRACES = {2: (FIELDS, SUITE_FIELDS), 3: (8, SUITE_FIELDS[:6]), 4: (FIELDS, SUITE_FIELDS)}
VI = ("control", "origin", "width", "intr", "current", "burst", "v_sync", "h_sync",
      "leap", "h_start", "v_start", "v_burst", "x_scale", "y_scale")


def diff(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def extent(values):
    return [min(values), max(values)]


def field_rate(stamps):
    # Compare 256-field spans after the startup window. Retain the whole series.
    spans = [(stamps[i + 256] - stamps[i]) / 256
             for i in range(64, len(stamps) - 256, 256)]
    if not spans:
        raise ValueError("Insufficient late field observations")
    return dict(median=statistics.median(spans), spans=spans, range=extent(spans))


def decode_suite(raw):
    if __package__:
        from .check_boot_retrace_si import READ, decode_read
    else:
        from check_boot_retrace_si import READ, decode_read

    header = struct.Struct(">56I")
    anchor_size = 4 + READ.size
    callbacks_at = header.size + len(SUITE_FIELDS) * anchor_size
    if len(raw) < callbacks_at:
        raise ValueError("Wrong size for the integrated VI phase report")
    words = header.unpack_from(raw)
    if words[0] != MAGIC or words[1] not in SUITE_TRACES or words[2] != 1:
        raise ValueError("Missing integrated VI phase report")
    samples, schedule = SUITE_TRACES[words[1]]
    if len(raw) != callbacks_at + samples * 4:
        raise ValueError("Wrong size for the integrated VI phase report")
    names = "lo hi current control intr v_sync h_sync burst leap mi cp0_status loader".split()
    points = {}
    for i, name in enumerate(("before_enable", "after_enable", "line_before", "line_after",
                              "wrap_before", "wrap_after"), 0):
        lo, hi, beam, mi, token = words[21 + i * 5:26 + i * 5]
        points[name] = dict(count=[lo, hi], beam=beam, mi=mi, token=token)
    joybus = []
    for i in range(len(schedule)):
        at = header.size + i * anchor_size
        field, = struct.unpack_from(">I", raw, at)
        joybus.append(dict(field=field, **decode_read(raw[at + 4:at + anchor_size])))
    return dict(version=words[1], failure=words[3], tv=words[4], fields=words[5], anchors=words[6], irq_line=words[7],
                elf=dict(zip(names, words[8:20], strict=True)), epoch=words[20], points=points,
                first_vi=list(words[51:53]), tail_wrap=list(words[53:55]), first_vi_mi=words[55],
                joybus=joybus, service=struct.unpack_from(f">{samples}I", raw, callbacks_at))


def check_suite(data):
    if __package__:
        from .check_boot_retrace_si import ordered, read_issues
    else:
        from check_boot_retrace_si import ordered, read_issues

    samples, schedule = SUITE_TRACES[data["version"]]
    if (data["tv"] not in (0, 1) or (data["failure"], data["fields"], data["anchors"], data["irq_line"])
            != (0, samples, len(schedule), 2)):
        return [f"Integrated VI capture incomplete, flags {data['failure']:#x}, "
                f"{data['fields']} callbacks and {data['anchors']} controller reads"]
    issues = []
    points = data["points"]
    if (not ordered(points["before_enable"]["count"], points["after_enable"]["count"])
            or not ordered(points["line_before"]["count"], points["line_after"]["count"])
            or not ordered(points["wrap_before"]["count"], points["wrap_after"]["count"])
            or points["wrap_before"]["beam"] & 0x3fe < 516
            or points["wrap_after"]["beam"] & 0x3fe > 4
            or not data["first_vi_mi"] & 8):
        issues.append("First line, wrap or raw VI observation")
    service = data["service"]
    if (not data["first_vi"][1] < service[0]
            or any(a >= b for a, b in zip(service, service[1:]))
            or not service[-1] <= data["tail_wrap"][0] <= data["tail_wrap"][1]):
        issues.append("VI callback continuity or tail wrap")
    prev = points["after_enable"]["count"]
    for i, (rd, field) in enumerate(zip(data["joybus"], schedule, strict=True)):
        if (rd["field"] != field or not ordered(prev, rd["request"]["count"])
                or (field and service[field - 1] > rd["request"]["count"][0])):
            issues.append(f"Controller read {i} order or field")
        issues.extend(f"Controller read {i} {issue}" for issue in read_issues(rd))
        prev = rd["complete"]["count"]
    return issues


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    try:
        data = decode_suite(args.packet.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    errors = check_suite(data)
    out = dict(errors=errors)
    if not errors:
        stamps = data["service"]
        if data["version"] == 3:
            gaps = [b - a for a, b in zip(stamps, stamps[1:])]
            rate = dict(median=statistics.median(gaps), range=extent(gaps))
        else:
            rate = field_rate(stamps)
        out["guest"] = dict(cpu_count_per_field=rate, first_raw_vi=data["first_vi"],
                            first_read_issue=data["joybus"][0]["wr"]["issue"])
    if not args.summary:
        out["guest_trace"] = data
    print(json.dumps(out, indent=2))
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())
