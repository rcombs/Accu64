#!/usr/bin/env python3
"""Decode outgoing SP write admission, cursor and address staging observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from scope_mailbox import decode as decode_mailbox

HEADER = """
magic version count complete flags stride per_visit first_rdram second_rdram third_rdram
first_local second_local third_local second_bytes third_bytes sample_local words
scan scan_hash dpc line release_age rsp_start first_offer save_pc break_pc cpu cpu_release cpu_irq
vi_control vi_origin vi_h vi_v vi_width vi_x vi_y
""".split()
ROW = """
visit arm width errors gap second_addresses second_offer third_stage third_offer observer cut
ri_before ri_after pending ack dpc_current dpc_status local_value guards
age address mode previous beam edge_lo edge_hi release_lo release_hi
tap_lo tap_hi tap_value tap1_lo tap1_hi tap1_value tap2_lo tap2_hi tap2_value
negative_lo negative_hi qword_hi status pc mem dram rd wr
""".split()
WORDS = 64
HEAD = Struct(f">{len(HEADER)}I")
ENTRY = Struct(f">{len(ROW) + 3 * WORDS}I")
OBSERVERS = ("quiet", "full", "busy", "local_cursor", "cpu_cursor")
ARM_FIELDS = "gap second_addresses second_offer third_stage third_offer observer cut".split()
UNWRITTEN = 0x624BD738
REGION = ("first", "second", "third")
WIDTHS = (128, 136)


def plans():
    def pair(stage, offer, observer=0, cut=0):
        return (8, 3, 1, stage, offer, observer, cut)

    yield from (pair(9, slot) for slot in range(11, 17))
    yield pair(9, 56)
    yield pair(54, 56)
    yield pair(0, 0)
    yield pair(9, 0)
    yield (8, 3, 0, 9, 0, 0, 0)
    yield (8, 3, 0, 9, 13, 0, 0)
    yield (0, 0, 0, 0, 0, 0, 0)
    yield (8, 3, 0, 0, 0, 0, 0)
    yield (16, 3, 0, 0, 0, 0, 0)
    for stage, slot in [(9, slot) for slot in range(11, 17)] + [(54, 56)]:
        for observer in (1, 3):
            yield pair(stage, slot, observer, slot + 1)
    for cut in (12, 13, 14, 17):
        for observer in (1, 3):
            yield pair(9, 0, observer, cut)
    for slot in (12, 13, 14, 0):
        yield pair(9, slot, 3, 32)
    for gap, mask in ((0, 0), (8, 3), (16, 3), (16, 1), (16, 2)):
        for cut in (17, 21, 24, 27):
            yield (gap, mask, 0, 0, 0, 2, cut)
    for slot in (12, 14, 0):
        for cut in (64, 80):
            yield pair(9, slot, 4, cut)


PLANS = tuple(plans())


def local_plans():
    def arm(second, stage, third, observer, cut):
        return (8, 3, second, stage, third, observer, cut)

    for cut in (5, 9, 13, 17, 21, 25, 29, 36, 56):
        yield arm(0, 0, 0, 3, cut)
    for cut in (5, 9, 13, 17, 24, 30, 36, 42, 49, 72):
        yield arm(1, 0, 0, 3, cut)
    for third in (0, 12):
        for cut in (11, 13, 17, 21, 25, 29, 32, 36, 40, 42, 44, 56):
            yield arm(1, 9, third, 3, cut)
    for cut in (13, 24, 32, 40, 42, 44, 48, 56):
        yield arm(1, 9, 12, 2, cut)
    for cut in (11, 13, 20, 32, 42):
        yield arm(1, 9, 12, 1, cut)
    for cut in (11, 14):
        for third in (0, 12):
            yield arm(1, 9, third, 0, cut)
            yield arm(1, 9, third, 0, cut)
    for third in (0, 12):
        yield arm(1, 9, third, 0, 0)


LOCAL_PLANS = tuple(local_plans())
SECOND_CUTS = {
    8: (9, 10, 11, 12, 13, 14, 16, 18, 20, 21, 22, 24, 26, 27, 28, 29, 30, 31, 32),
    16: (13, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 28, 29, 30, 31, 32, 34, 36, 40),
    56: (53, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 70, 76),
}
ISOLATED_CUTS = (2, 3, 4, 5, 6, 8, 12, 16)
SECOND_PLANS = tuple(
    (width, (gap, 3, 1, 0, 0, observer, tap))
    for width in WIDTHS
    for gap, cuts in SECOND_CUTS.items()
    for observer, tap in ((0, gap - 3), (0, gap - 3), (0, gap + 1), (0, gap + 1),
                          *((3, cut) for cut in cuts))
) + tuple((88, (0, 0, 0, 0, 0, 3, cut)) for cut in ISOLATED_CUTS)


ADDRESS_SHAPES = ((88, 0, 1), (128, 56, 1), (136, 56, 1), (136, 16, 8))
ADDRESS_ADVANCES = (0, 1, 2, None)
ADDRESS_MARKERS = (-6, -6, 2, 2)


def address_plans():
    for width, gap, first in ADDRESS_SHAPES:
        for advance in range(3):
            for observer, cut in (*((0, cut) for cut in ADDRESS_MARKERS),
                                  *((3, cut) for cut in range(first, first + 6))):
                yield width, (gap, 3 if gap else 0, int(bool(gap)), 0, 0, observer, (gap + cut) & 0xffffffff), advance
    for observer, cut in (*((0, cut) for cut in ADDRESS_MARKERS),
                          *((3, cut) for cut in range(2, 7))):
        yield 88, (0, 0, 0, 0, 0, observer, cut & 0xffffffff), None


ADDRESS_PLANS = tuple(address_plans())


def tag(source, word):
    return 0xE9C74D93 ^ ((word * 0x10204081) & 0xffffffff) ^ (0, 0x5937842D, 0xA67B2E59)[source]


TAGS = {tag(source, word): (REGION[source], word) for source in range(3) for word in range(44)}


def describe(ram, width):
    result = {}
    for i, (name, length) in enumerate(zip(REGION, (width, 88, 32), strict=True)):
        words = ram[i]
        expected = [tag(i, word) for word in range(length // 4)]
        complete = words == expected + [UNWRITTEN] * (WORDS - len(expected))
        runs = []
        for n, value in enumerate(words):
            if value == UNWRITTEN:
                continue
            source, index = TAGS.get(value, ("other", None))
            if runs:
                prev = runs[-1]
                first, end, stream, start_word = prev
                if index is not None and end == n and stream == source and index == start_word + end - first:
                    prev[1] += 1
                    continue
            runs.append([n, n + 1, source, index])
        result[name] = dict(tags="complete" if complete else "old" if not runs else "changed",
                            word_runs=runs)
    return result


def decode(raw):
    info = None
    if raw.startswith(b"ASMB"):
        info, raw = decode_mailbox(raw)
    if len(raw) < HEAD.size:
        raise ValueError("short SP write header")
    h = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    local = h["magic"] == 0x534c4331
    second = h["magic"] == 0x53534531
    staging = h["magic"] == 0x53504131
    if staging:
        magic, parameter, name = 0x53504131, 69, "SPA1"
        schedule = tuple((width, plan) for width, plan, _ in ADDRESS_PLANS)
    elif second:
        magic, parameter, name, schedule = 0x53534531, 64, "SSE1", SECOND_PLANS
    else:
        magic, parameter, name, arms = (0x534c4331, 60, "SLC1", LOCAL_PLANS) if local else (
            0x53575431, 54, "SWT1", PLANS)
        schedule = tuple((width, arm) for width in WIDTHS for arm in arms)
    if info and (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, parameter, 0, name):
        raise ValueError(f"expected the #1510 {name} mailbox")
    per_visit = len(schedule)
    if (h["magic"], h["version"], h["count"], h["stride"], h["per_visit"], h["words"]) != (
        magic, 1, 2 * per_visit, ENTRY.size, per_visit, WORDS
    ):
        raise ValueError(f"unexpected {name} format")
    if h["complete"] > h["count"] or len(raw) != HEAD.size + h["complete"] * ENTRY.size:
        raise ValueError(f"invalid {name} packet length")
    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW, values[:len(ROW)], strict=True))
        visit, arm = divmod(i, per_visit)
        if visit:
            arm = per_visit - 1 - arm
        width, plan = schedule[arm]
        if (row["visit"], row["arm"], row["width"], tuple(row[k] for k in ARM_FIELDS)) != (
            visit, arm, width, plan
        ):
            raise ValueError(f"wrong {name} reciprocal order at row {i + 1}")
        row["observer_name"] = OBSERVERS[row["observer"]]
        if second or staging:
            row["schedule"] = "pair" if row["second_offer"] else "isolated_88"
            cut = row["cut"] if row["cut"] < 1 << 31 else row["cut"] - (1 << 32)
            row["from_offer_slot"] = cut - row["gap"]
            row["cut_pc"] = h["first_offer"] + 4 * cut
            if staging:
                advance = ADDRESS_PLANS[arm][2]
                offer = h["first_offer"] + 4 * row["gap"]
                row["address_advance"] = advance
                row["offer_pc"] = offer
                row["mem_pc"] = offer - (12 if advance is None else 4 * (2 + advance))
                row["dram_pc"] = row["mem_pc"] + 4
            if row["observer"] == 0:
                row["observer_name"] = "irq_marker"
            if row["observer"] == 3:
                row["cursor_state"] = cursor_state(row["local_value"], row["width"], h)
        elif local:
            row["schedule"] = ("first" if not row["second_offer"] else "pair" if not row["third_stage"] else
                               "staged" if not row["third_offer"] else "third")
            if row["observer"] == 0 and row["cut"]:
                row["observer_name"] = "irq_marker"
            if row["observer"] == 3:
                row["cursor_state"] = cursor_state(row["local_value"], row["width"], h)
        row["ram"] = [list(values[offset:offset + WORDS])
                      for offset in range(len(ROW), ENTRY.size // 4, WORDS)]
        row["destinations"] = describe(row["ram"], row["width"])
        if row["release_hi"]:
            row["release"] = interval(row["release_lo"], row["release_hi"], row["edge_lo"], row["edge_hi"])
        if row["tap_hi"]:
            if row["observer"] == 4:
                row["cursor_read_from_release"] = interval(row["tap_lo"], row["tap_hi"], row["release_lo"], row["release_hi"])
            elif row["negative_hi"]:
                row["irq_from_release"] = interval(row["negative_lo"], row["tap_hi"], row["release_lo"], row["release_hi"])
        rows.append(row)
    report = dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=contrasts(rows))
    if local:
        report["marker_contrasts"] = markers(rows)
    if second:
        report["cursor_windows"] = second_windows(rows, h["second_rdram"], h["second_bytes"])
        report["second_marker_contrasts"] = second_markers(rows)
    if staging:
        windows, marks = [], []
        for advance in ADDRESS_ADVANCES:
            subset = [r for r in rows if r["address_advance"] == advance]
            windows.extend(dict(address_advance=advance, **window)
                           for window in second_windows(subset, h["second_rdram"], h["second_bytes"], staging=True))
            marks.extend(dict(address_advance=advance, **marker) for marker in second_markers(subset))
        report["cursor_windows"] = windows
        report["second_marker_contrasts"] = marks
    return report


def cursor_state(address, width, header):
    for role, base, size in zip(REGION, (header[k] for k in ("first_rdram", "second_rdram", "third_rdram")),
                                (width, header["second_bytes"], header["third_bytes"]), strict=True):
        offset = address - base
        if 0 <= offset <= size:
            return {"window": role, "offset": offset, "state": "base" if not offset else
                    "end" if offset == size else "interior"}
    return {"window": None, "offset": None, "state": "other"}


def control_key(row):
    return tuple(row[k] for k in ("visit", "width", "gap", "second_addresses", "second_offer", "third_stage", "third_offer"))


def contrasts(rows):
    quiet = {control_key(r): r for r in rows if r["observer"] == 0 and not r["cut"] and "irq_from_release" in r}
    comparisons = []
    for r in rows:
        if r["errors"] or (not r["observer"] and r["cut"]):
            continue
        key = control_key(r)
        reference = (quiet.get((*key[:-1], 0)) if r["observer"] == 0 and r["third_offer"] else
                     quiet.get(key) if r["observer"] else None)
        if reference is None or reference["errors"]:
            continue
        comparisons.append(dict(
            visit=r["visit"], width=r["width"], arms=[r["arm"], reference["arm"]],
            contrast="offer_minus_address_stage" if not r["observer"] else "tap_minus_quiet",
            release=shared(r["release"], reference["release"]),
            equal_ri_before=r["ri_before"] == reference["ri_before"],
            irq_count=delta(r["irq_from_release"], reference["irq_from_release"]) if "irq_from_release" in r else None,
            equal_payload=r["ram"] == reference["ram"],
        ))
    return comparisons


def markers(rows):
    groups = {}
    for r in rows:
        if r["observer_name"] == "irq_marker" and not r["errors"] and "irq_from_release" in r:
            key = (r["visit"], r["width"], r["ri_before"])
            groups.setdefault(key, {}).setdefault((r["third_offer"], r["cut"]), []).append(r)
    comparisons = []
    keys = ((0, 11), (12, 11), (0, 14), (12, 14))
    for (visit, width, ri), group in groups.items():
        if set(group) != set(keys):
            continue
        for pair, quartet in enumerate(zip(*(group[key] for key in keys))):
            off_before, live_before, off_after, live_after = quartet
            before = delta(live_before["irq_from_release"], off_before["irq_from_release"])
            after = delta(live_after["irq_from_release"], off_after["irq_from_release"])
            comparisons.append(dict(visit=visit, width=width, ri=ri, pair=pair,
                                    arms=[r["arm"] for r in quartet], release=shared(*(r["release"] for r in quartet)),
                                    live_minus_inert_before=before, live_minus_inert_after=after,
                                    across_offer=delta(after, before)))
    return comparisons


def second_windows(rows, base, length, *, staging=False):
    groups = {}
    for r in rows:
        if r["observer_name"] == "local_cursor" and not r["errors"] and "release" in r:
            key = (r["visit"], r["width"], r["gap"])
            groups.setdefault(key, []).append(r)
    results = []
    for (visit, width, gap), group in sorted(groups.items()):
        ordered = sorted(group, key=lambda r: r["cut"])
        entry = next((r for r in ordered if base <= r["local_value"] <= base + length), None)
        first_end = next((r for r in ordered if r["local_value"] == base + length), None)
        end = first_end
        if staging:
            # The isolated +1 tap can echo an end address before later taps see the base.
            last_nonterminal = next((i for i in reversed(range(len(ordered)))
                                     if ordered[i]["local_value"] != base + length), -1)
            end = next(iter(ordered[last_nonterminal + 1:]), None)
        window = dict(
            visit=visit, width=width, gap=gap,
            first_in_second_window=cursor_boundary(ordered, entry),
            first_second_base_slot=next((r["cut"] for r in ordered if r["local_value"] == base), None),
            second_end=cursor_boundary(ordered, end),
        )
        if staging:
            window["first_end_value"] = cursor_boundary(ordered, first_end)
        results.append(window)
    return results


def cursor_boundary(ordered, first):
    if first is None:
        return None
    earlier = next((r for r in reversed(ordered) if r["cut"] < first["cut"]), None)
    samples = [earlier, first] if earlier else [first]
    return dict(last_before_slot=earlier["cut"] if earlier else None, first_slot=first["cut"],
                from_offer=[earlier["from_offer_slot"] if earlier else None, first["from_offer_slot"]],
                arms=[r["arm"] for r in samples], ri=[r["ri_before"] for r in samples],
                common_release=shared(*(r["release"] for r in samples)))


def second_markers(rows):
    groups = {}
    for r in rows:
        if r["observer_name"] == "irq_marker" and not r["errors"] and "irq_from_release" in r:
            key = (r["visit"], r["width"], r["gap"], r["ri_before"])
            groups.setdefault(key, ([], []))[int(r["from_offer_slot"] > 0)].append(r)
    comparisons = []
    for (visit, width, gap, ri), (before, after) in sorted(groups.items()):
        for a, b in zip(before, after):
            comparisons.append(dict(visit=visit, width=width, gap=gap, ri=ri, arms=[a["arm"], b["arm"]],
                                    release=shared(a["release"], b["release"]),
                                    before=a["irq_from_release"], after=b["irq_from_release"],
                                    after_minus_before=delta(b["irq_from_release"], a["irq_from_release"])))
    return comparisons


def check(data):
    local = data["magic"] == 0x534c4331
    second = data["magic"] == 0x53534531
    staging = data["magic"] == 0x53504131
    name = "SPA1" if staging else "SSE1" if second else "SLC1" if local else "SWT1"
    if data["flags"] or data["complete"] != data["count"] or any(r["errors"] for r in data["rows"]):
        bad = [(r["visit"], r["arm"], r["errors"]) for r in data["rows"] if r["errors"]]
        raise ValueError(f"{name} {data['complete']}/{data['count']} with flags {data['flags']:#x}, errors {bad[:12]}")
    if tuple(data[k] for k in (
        "first_rdram", "second_rdram", "third_rdram", "first_local", "second_local", "third_local",
        "second_bytes", "third_bytes", "dpc", "line", "vi_h", "first_offer", "save_pc", "break_pc",
    )) != (0x470000, 0x470200, 0x470400, 0x200, 0x400, 0x600, 88, 32, 0x500000, 192, 0, 0x5f0, 0x780, 0x784):
        raise ValueError(f"{name} placement or beam differs")
    for r in data["rows"]:
        expected = None
        if not r["third_stage"] and not r["third_offer"] and (r["second_offer"] or not r["second_addresses"]):
            expected = ("complete", "complete" if r["second_offer"] else "old", "old")
        if r["third_stage"] == 54 and r["third_offer"] == 56:
            expected = ("complete", "complete", "complete")
        if local and r["schedule"] == "first":
            expected = ("complete", "old", "old")
        if (second or staging) and r["schedule"] == "isolated_88":
            expected = ("old", "complete", "old")
        observed = tuple(r["destinations"][k]["tags"] for k in REGION)
        if staging and (
            (r["dram"], r["mem"], r["rd"], r["wr"]) != (
                data["second_rdram"] + data["second_bytes"], data["second_local"] + data["second_bytes"], 0xff8, 0xff8)
            or (r["observer"] == 3 and r["local_value"] & 0xff000007)
        ):
            raise ValueError(f"{name} cursor guard mismatch in visit {r['visit']} arm {r['arm']}")
        if (r["guards"] or r["status"] & 15 != 3 or r["pc"] != data["break_pc"] + 4 or
            r["dpc_current"] != data["dpc"] or r["pending"] & 0x21 != 1 or r["ack"] & 0x21 or
            r["beam"] & 0x3fe != data["line"] or (expected is not None and observed != expected)):
            raise ValueError(f"{name} guard mismatch in visit {r['visit']} arm {r['arm']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        data = decode(args.packet.read_bytes())
        print(json.dumps(data, indent=2))
        check(data)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
