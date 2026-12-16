#!/usr/bin/env python3
"""Decode SWT1 third WR_LEN, destination tags and separate SP register taps."""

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
    if info and (info["id"], info["parameter"], info["status"], info["raw_magic"]) != (1510, 54, 0, "SWT1"):
        raise ValueError("expected the #1510 SWT1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short SWT1 header")
    h = dict(zip(HEADER, HEAD.unpack_from(raw), strict=True))
    per_visit = len(WIDTHS) * len(PLANS)
    if (h["magic"], h["version"], h["count"], h["stride"], h["per_visit"], h["words"]) != (
        0x53575431, 1, 2 * per_visit, ENTRY.size, per_visit, WORDS
    ):
        raise ValueError("unexpected SWT1 format")
    if h["complete"] > h["count"] or len(raw) != HEAD.size + h["complete"] * ENTRY.size:
        raise ValueError("invalid SWT1 packet length")
    rows = []
    for i, values in enumerate(ENTRY.iter_unpack(raw[HEAD.size:])):
        row = dict(zip(ROW, values[:len(ROW)], strict=True))
        visit, arm = divmod(i, per_visit)
        if visit:
            arm = per_visit - 1 - arm
        width_index, plan = divmod(arm, len(PLANS))
        if (row["visit"], row["arm"], row["width"], tuple(row[k] for k in ARM_FIELDS)) != (
            visit, arm, WIDTHS[width_index], PLANS[plan]
        ):
            raise ValueError(f"wrong SWT1 reciprocal order at row {i + 1}")
        row["observer_name"] = OBSERVERS[row["observer"]]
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
    return dict(h, rows=rows, sha256=sha256(raw).hexdigest(), contrasts=contrasts(rows))


def control_key(row):
    return tuple(row[k] for k in ("visit", "width", "gap", "second_addresses", "second_offer", "third_stage", "third_offer"))


def contrasts(rows):
    quiet = {control_key(r): r for r in rows if r["observer"] == 0 and "irq_from_release" in r}
    comparisons = []
    for r in rows:
        if r["errors"]:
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


def check(data):
    if data["flags"] or data["complete"] != data["count"] or any(r["errors"] for r in data["rows"]):
        bad = [(r["visit"], r["arm"], r["errors"]) for r in data["rows"] if r["errors"]]
        raise ValueError(f"SWT1 {data['complete']}/{data['count']} with flags {data['flags']:#x}, errors {bad[:12]}")
    if tuple(data[k] for k in (
        "first_rdram", "second_rdram", "third_rdram", "first_local", "second_local", "third_local",
        "second_bytes", "third_bytes", "dpc", "line", "vi_h", "first_offer", "save_pc", "break_pc",
    )) != (0x470000, 0x470200, 0x470400, 0x200, 0x400, 0x600, 88, 32, 0x500000, 192, 0, 0x5f0, 0x780, 0x784):
        raise ValueError("SWT1 placement or beam differs")
    for r in data["rows"]:
        expected = None
        if not r["third_stage"] and not r["third_offer"] and (r["second_offer"] or not r["second_addresses"]):
            expected = ("complete", "complete" if r["second_offer"] else "old", "old")
        if r["third_stage"] == 54 and r["third_offer"] == 56:
            expected = ("complete", "complete", "complete")
        observed = tuple(r["destinations"][k]["tags"] for k in REGION)
        if (r["guards"] or r["status"] & 15 != 3 or r["pc"] != data["break_pc"] + 4 or
            r["dpc_current"] != data["dpc"] or r["pending"] & 0x21 != 1 or r["ack"] & 0x21 or
            r["beam"] & 0x3fe != data["line"] or (expected is not None and observed != expected)):
            raise ValueError(f"SWT1 guard mismatch in visit {r['visit']} arm {r['arm']}")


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
