#!/usr/bin/env python3
"""Decode the serial graphics startup short transfers and their control."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">18I")
ROW = struct.Struct(">184I")
VIDEO_ROW = struct.Struct(">196I")
RETAINED_ROW = struct.Struct(">225I")
VIDEO = ("stopped", "closed", "visible")
RETAINED = ("visible", "closed", "late_close", "late_reset")
CLOSE_PLANS = {
    "closed": (2420, 0, 0, "rewrite"),
    "visible": (2420, 0x006C02EC, 0x006C02EC, "rewrite"),
    "close_64": (64, 0x006C02EC, 0, "rewrite"),
    "close_128": (128, 0x006C02EC, 0, "rewrite"),
    "close_256": (256, 0x006C02EC, 0, "rewrite"),
    "close_320": (320, 0x006C02EC, 0, "rewrite"),
    "close_384": (384, 0x006C02EC, 0, "rewrite"),
    "close_448": (448, 0x006C02EC, 0, "rewrite"),
    "close_512": (512, 0x006C02EC, 0, "rewrite"),
    "close_800": (800, 0x006C02EC, 0, "rewrite"),
    "late_close": (2420, 0x006C02EC, 0, "rewrite"),
    "late_reset": (2420, 0x006C02EC, 0, "reset"),
    "late_no_rewrite": (2420, 0x006C02EC, 0, "sham"),
    "shifted_visible": (2420, 0x008C030C, 0x008C030C, "rewrite"),
    "shifted_320": (320, 0x008C030C, 0, "rewrite"),
    "shifted_384": (384, 0x008C030C, 0, "rewrite"),
    "shifted_448": (448, 0x008C030C, 0, "rewrite"),
    "shifted_late": (2420, 0x008C030C, 0, "rewrite"),
}
VIDEO_GEOMETRY = (0x1e0000, 320, 512, 1024)
VIDEO_STAGES = (
    ("long_dmem_offer", "long_dmem_idle"), ("long_imem_offer", "long_imem_idle"),
    ("empty_end", "first_end"), ("short_imem_slot", "short_imem_idle"),
    ("short_dmem_slot", "short_dmem_idle"), ("outgoing_offer", "outgoing_idle"),
)
OBSERVERS = ("sp_status", "end", "current", "word")
ARMS = 2 * len(OBSERVERS)
PIPE_SYNC = 0xe7000000
PLACEHOLDER = 0x1c8846b3
SP_EVENTS = (
    ("long_dmem_offer", 0x80, 0x80),
    ("long_dmem_idle", 0x100, 0x100),
    ("long_imem_offer", 0x200, 0x200),
    ("long_imem_idle", 0x400, 0x400),
    ("short_imem_slot", 0x800, 0x800),
    ("short_imem_idle", 0x1000, 0x1000),
    ("short_dmem_slot", 0x2000, 0x2000),
    ("short_dmem_idle", 0x4000, 0x4000),
    ("outgoing_offer", 0x4080, 0x4000),
    ("outgoing_idle", 0x4100, 0x4000),
    ("break", 3, 3),
)


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(span, anchor):
    return [delta(span[0], anchor[1]), delta(span[1], anchor[0])]


def intersection(*spans):
    a, b = max(s[0] for s in spans), min(s[1] for s in spans)
    return [a, b] if a <= b else None


def status(words):
    return dict(count=list(words[:2]), **dict(zip(
        ("sp_before", "sp_after", "mem", "dram", "len", "start", "end", "current", "dpc", "mi"),
        words[2:], strict=True)))


def sample(words):
    previous, lo, value, hi = words
    return dict(previous=previous, count=[lo, hi], value=value)


def extract(row, base):
    events = {}
    for record in row["changes"]:
        value = record["value"]
        if row["observer"] == "sp_status":
            names = [name for name, mask, bits in SP_EVENTS if value & mask == bits]
        elif row["observer"] == "word":
            names = ["published_word"] if value == PIPE_SYNC else []
        else:
            target = row["observer"]
            names = [f"empty_{target}"] if value == base else []
            if base < value <= base + 144:
                names.append(f"nonempty_{target}")
            if value == base + 8:
                names.append(f"first_{target}")
            if value == base + 144:
                names.append(f"final_{target}")
        for name in names:
            if name not in events:
                lower = record["previous"]
                if delta(lower, row["release"][0]) < 0:
                    lower = row["release"][0]
                bracket = [lower, record["count"][1]]
                events[name] = dict(**record, bracket=bracket, from_release=relative(bracket, row["release"]))
    return events


def decode(raw):
    if raw.startswith(b"ASMB"):
        from scope_mailbox import decode as decode_mailbox
        mail, raw = decode_mailbox(raw)
        if mail["id"] != 1434 or mail["status"]:
            raise ValueError("Invalid serial suffix scope mailbox")
    magic = raw[:4]
    sweep = magic == b"DSA1"
    retained = sweep or magic == b"DSS3"
    modes = tuple(CLOSE_PLANS) if sweep else RETAINED if retained else VIDEO if magic == b"DSS2" else ()
    layout = RETAINED_ROW if retained else VIDEO_ROW if modes else ROW
    arms = 2 * len(modes) if sweep else ARMS * len(modes) if modes else ARMS
    if magic not in (b"DSS1", b"DSS2", b"DSS3", b"DSA1") or len(raw) < HEADER.size:
        raise ValueError("Invalid serial suffix packet")
    (_, stride, total, complete, flags, dmem, imem, old, base, code,
     imem_pc, dmem_pc, write_pc, empty_pc, first_pc, delay, short_imem, short_dmem) = HEADER.unpack_from(raw)
    if ((stride, total, delay) != (layout.size, 2 * arms, 800) or complete > total or
            len(raw) != HEADER.size + (complete if sweep else total) * stride):
        raise ValueError("Invalid serial suffix layout")
    if not 0x80 <= empty_pc < imem_pc < dmem_pc < write_pc < first_pc < 0x800:
        raise ValueError("Invalid serial suffix producer PCs")
    rows = []
    for i in range(complete):
        w = layout.unpack_from(raw, HEADER.size + i * stride)
        visit, dma, observer, errors = w[:4]
        key = i if i < arms else total - i - 1
        if modes:
            key, expected_mode = divmod(key, len(modes))
            mode, origin, width, x_scale, y_scale, word_wait, ri_before, ri_after, ai_before, ai_after, status_before, status_after = w[184:196]
            if mode != expected_mode:
                raise ValueError(f"Invalid serial suffix video order at {i}")
        expected = (1, key) if sweep else (key % 2, key // 2)
        if (visit, dma, observer) != (int(i >= arms), *expected):
            raise ValueError(f"Invalid serial suffix visit order at {i}")
        deadline, address, mask, stop, release_lo, release_hi = w[43:49]
        used, hit, step = w[53:56]
        if used > 32:
            raise ValueError(f"Invalid serial suffix sample count at {i}")
        row = dict(visit=visit, dma=bool(dma), observer=OBSERVERS[observer], flags=errors,
                   edge=list(w[4:6]), line=w[6], vi_control=w[7], h_start=w[8], v_start=w[9],
                   beam_after=w[10], initial_word=list(w[11:13]), final_word=list(w[13:15]),
                   pre=status(w[15:27]), terminal=status(w[27:39]), pc=w[39], sp_ack=w[40],
                   dp_ack=w[41], mismatches=w[42], deadline=deadline, observer_address=address,
                   mask=mask, stop=stop, release=[release_lo, release_hi], initial=sample(w[49:53]),
                   hit=bool(hit), step=step, changes=[sample(w[j:j + 4]) for j in range(56, 56 + 4 * used, 4)])
        row["release_age"] = relative(row["release"], row["edge"])
        row["events"] = extract(row, base)
        if modes:
            row.update(video=modes[mode], origin=origin, width=width, x_scale=x_scale, y_scale=y_scale,
                       word_wait=word_wait, ri=[ri_before, ri_after], ai_len=[ai_before, ai_after],
                       ai_status=[status_before, status_after])
            if not errors and ((origin, width, x_scale, y_scale) != VIDEO_GEOMETRY or
                    word_wait != (1544 if observer == 3 else 0) or
                    not (ri_before & ri_after & 0x20000) or (ri_before ^ ri_after) & ~0x10000 or
                    ai_before or ai_after or (status_before | status_after) & 0xc0000000):
                raise ValueError(f"Invalid video or quiet-device witness at row {i}")
        if retained:
            history = dict(initial_h_start=w[196], close_edge=list(w[197:199]),
                           rewrite_edge=list(w[205:207]))
            for offset, name in zip((199, 207, 213, 219), ("close", "rewrite", "disable", "restore")):
                lo, hi, ordered, value, beam, h_start = w[offset:offset + 6]
                edge = history["close_edge" if name == "close" else "rewrite_edge"]
                history[name] = dict(count=[lo, hi], ordered=ordered, value=value, beam=beam,
                                     h_start=h_start, age=relative([lo, hi], edge))
            history["release_from_restore"] = relative(row["release"], history["restore"]["count"])
            row["history"] = history
        if sweep:
            age, before, after, treatment = CLOSE_PLANS[row["video"]]
            row["close_plan"] = dict(age=age, initial_h=before, release_h=after, treatment=treatment)
            history["release_from_rewrite"] = relative(row["release"], history["rewrite"]["count"])
            if not errors:
                check_close_write(row)
        if not errors:
            pre, terminal = row["pre"], row["terminal"]
            enabled = bool(modes and modes[mode] != "stopped")
            h_start = row["close_plan"]["release_h"] if sweep else 0x006c02ec if modes and modes[mode] == "visible" else 0
            vi = (118, 0x13016 if enabled else 0, h_start, 0x002501ff if enabled else 0x03ff0000)
            if (not hit or step != ((8 if modes else 64) if observer == 3 else 0) or
                    (row["line"] & 0x3fe, row["vi_control"], row["h_start"], row["v_start"]) != vi or
                    delta(deadline, row["edge"][1]) != delay or
                    row["initial_word"] != [0, PLACEHOLDER] or row["final_word"] != [PIPE_SYNC, 0] or
                    (pre["start"], pre["end"], pre["current"]) != (old, old + 48, old + 48) or
                    (terminal["start"], terminal["end"], terminal["current"]) != (base, base + 144, base + 144) or
                    terminal["mi"] & 0x21 != 0x21 or row["sp_ack"] & 0x21 != 0x20 or row["dp_ack"] & 0x21 or
                    terminal["dram"] != base + 8 or terminal["mem"] != 0x908 or row["mismatches"]):
                raise ValueError(f"Invalid serial suffix witness at row {i}")
        rows.append(row)
    return dict(magic=magic.decode(), sha256=sha256(raw).hexdigest(), total=total, complete=complete, flags=flags, rows=rows,
                dmem=dmem, imem=imem, old=old, base=base, code=code,
                short_imem=short_imem, short_dmem=short_dmem,
                pcs=dict(imem=imem_pc, dmem=dmem_pc, write=write_pc, empty=empty_pc, first=first_pc))


def check_close_write(row):
    h = row["history"]
    plan = row["close_plan"]
    after = plan["release_h"]
    if (h["initial_h_start"] != plan["initial_h"] or
            delta(h["rewrite_edge"][1], h["close_edge"][1]) not in range(740000, 820001)):
        raise ValueError("Invalid close history")
    events = (("close", h["close_edge"], plan["age"], after, 400),
              ("rewrite", h["rewrite_edge"], 512, after, 402),
              ("disable", h["rewrite_edge"], 768, 0x13014 if plan["treatment"] == "reset" else 0x13016, None),
              ("restore", h["rewrite_edge"], 6912, 0x13016, None))
    for name, edge, age, value, line in events:
        stamp = h[name]
        lo, hi = stamp["count"]
        if (not 0 <= delta(edge[1], edge[0]) <= 128 or not age <= delta(lo, edge[1]) <= age + 24 or
                not 0 <= delta(hi, lo) <= 128 or not 0 <= delta(stamp["ordered"], hi) <= 128 or
                stamp["value"] != value or stamp["h_start"] != after or
                (line is not None and stamp["beam"] & 0x3fe != line)):
            raise ValueError(f"Invalid {name} write bracket for {row['video']}")


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def comparisons(report):
    video = report["magic"] != "DSS1"
    good = {(row.get("video"), row["visit"], row["observer"], row["dma"]): row
            for row in report["rows"] if not row["flags"]}
    pairs = []
    for (mode, visit, observer, dma), active in good.items():
        if not dma:
            continue
        sham = good.get((mode, visit, observer, False))
        if sham is None:
            continue
        names = active["events"].keys() & sham["events"].keys()
        intervals = {name: difference(active["events"][name]["from_release"], sham["events"][name]["from_release"])
                     for name in sorted(names)}
        segments = {}
        for first, last in VIDEO_STAGES if video else VIDEO_STAGES[2:]:
            if first in names and last in names:
                spans = []
                for row in (active, sham):
                    a, b = row["events"][first], row["events"][last]
                    spans.append(relative(b["bracket"], a["bracket"]))
                segments[first, last] = dict(active=spans[0], sham=spans[1],
                                              signed=difference(*spans))
        pairs.append(dict(visit=visit, observer=observer,
                          release_overlap=intersection(active["release_age"], sham["release_age"]),
                          active_minus_sham=intervals,
                          segments=[dict(first=first, last=last, **entry)
                                    for (first, last), entry in segments.items()]))
        if video:
            pairs[-1]["video"] = mode
    return pairs


def cohorts(report):
    groups = {}
    for row in report["rows"]:
        groups.setdefault((row.get("video"), row["visit"], row["dma"]), {})[row["observer"]] = row
    result = []
    for (mode, visit, dma), rows in groups.items():
        if len(rows) != len(OBSERVERS):
            continue
        shared = intersection(*(row["release_age"] for row in rows.values()))
        result.append(dict(visit=visit, dma=dma, release_overlap=shared,
                           observers={kind: dict(flags=row["flags"], events=row["events"])
                                      for kind, row in rows.items()}))
        if mode is not None:
            result[-1]["video"] = mode
    return result


def video_comparisons(report):
    modes = ("closed", "visible", "late_close", "late_reset") if report["magic"] == "DSS3" else VIDEO
    rows = {(row["visit"], row["dma"], row["observer"], row["video"]): row
            for row in report["rows"] if not row["flags"]}

    def segment(row, first, last):
        events = row["events"]
        return relative(events[last]["bracket"], events[first]["bracket"])

    paired, publications = [], []
    for (visit, dma, observer, mode), row in rows.items():
        if observer == "end":
            word = rows.get((visit, dma, "word", mode))
            edge = row["events"].get("first_end")
            published = word and word["events"].get("published_word")
            if edge and published:
                publications.append(dict(
                    visit=visit, video=mode, dma=dma,
                    release_overlap=intersection(row["release_age"], word["release_age"]),
                    end=edge["from_release"], word=published["from_release"],
                    word_minus_end=difference(published["from_release"], edge["from_release"]),
                ))
        for ref in modes[:modes.index(mode)]:
            base = rows.get((visit, dma, observer, ref))
            if base is None:
                continue
            names = row["events"].keys() & base["events"].keys()
            stages = {}
            for first, last in VIDEO_STAGES:
                if first in names and last in names:
                    a, b = segment(row, first, last), segment(base, first, last)
                    stages[first] = dict(last=last, video=a, reference=b, signed=difference(a, b))
            paired.append(dict(visit=visit, dma=dma, observer=observer, video=mode, reference=ref,
                               beam=[base["line"], row["line"]],
                               release_overlap=intersection(row["release_age"], base["release_age"]),
                               signed={name: difference(row["events"][name]["from_release"],
                                                        base["events"][name]["from_release"])
                                       for name in sorted(names)}, segments=stages))
    result = dict(paired=paired, publications=publications)
    if report["magic"] == "DSS3":
        quartets = []
        for visit, dma, observer in sorted({key[:3] for key in rows}):
            group = {mode: rows.get((visit, dma, observer, mode)) for mode in modes}
            if any(row is None for row in group.values()):
                continue
            quartets.append(dict(visit=visit, dma=dma, observer=observer,
                                 release_overlap=intersection(*(r["release_age"] for r in group.values())),
                                 release_ages={mode: r["release_age"] for mode, r in group.items()}))
        result["quartets"] = quartets
    return result


def close_comparisons(report):
    """Use independent SP and END observations with intersecting releases."""
    rows = {(row["visit"], row["observer"], row["video"]): row for row in report["rows"]}
    cases = [(name, "closed") for name in CLOSE_PLANS if name != "closed"]
    cases += [(name, "shifted_visible" if name.startswith("shifted") else "visible")
              for name, (_, before, after, _) in CLOSE_PLANS.items() if before and not after]
    cases += [("late_no_rewrite", "late_close"), ("late_reset", "late_close"),
              ("shifted_visible", "visible"), ("shifted_late", "late_close")]
    cases += [(name, f"close_{age}") for name, (age, before, after, _) in CLOSE_PLANS.items()
              if before == 0x008C030C and not after and age != 2420]
    previous = "closed"
    for age in (64, 128, 256, 320, 384, 448, 512, 800):
        name = f"close_{age}"
        if previous != "closed":
            cases.append((name, previous))
        previous = name
    cases.append(("late_close", previous))

    for visit in range(2):
        for observer in OBSERVERS[:2]:
            for active, baseline in cases:
                a, b = (rows.get((visit, observer, key)) for key in (active, baseline))
                if a is None or b is None:
                    continue
                overlap = intersection(a["release_age"], b["release_age"])
                a_intervals, b_intervals = (close_intervals(row) for row in (a, b))
                yield dict(
                    visit=visit, observer=observer, active=active, baseline=baseline,
                    release_overlap=overlap, same_ri_before=a["ri"][0] == b["ri"][0],
                    close_ages=[row["history"]["close"]["age"] for row in (a, b)],
                    flags=[a["flags"], b["flags"]], active_intervals=a_intervals, baseline_intervals=b_intervals,
                    signed={name: difference(a_intervals[name], b_intervals[name]) for name in a_intervals
                            if overlap and name in b_intervals},
                )


def close_intervals(row):
    events = row["events"]
    result = {}
    for first, last in VIDEO_STAGES[:2]:
        if first in events and last in events and events[first]["bracket"] != events[last]["bracket"]:
            name = first.removesuffix("_offer")
            result[name] = relative(events[last]["bracket"], events[first]["bracket"])
    if "empty_end" in events:
        result["empty_end"] = events["empty_end"]["from_release"]
    return result

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require all visits and guest guards")
    args = parser.parse_args()
    result = decode(args.packet.read_bytes())
    if result["magic"] == "DSA1":
        result["close_comparisons"] = list(close_comparisons(result))
    else:
        result["compared"] = comparisons(result)
        result["cohorts"] = cohorts(result)
        if result["magic"] != "DSS1":
            result["video_comparisons"] = video_comparisons(result)
    print(json.dumps(result, indent=2))
    return int(args.check and (result["flags"] or result["complete"] != result["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
