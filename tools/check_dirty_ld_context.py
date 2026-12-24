"""Decode DLR1 and compare Count at matching refresh-edge and CPU phases."""

import argparse
from itertools import product
import json
from pathlib import Path
import struct

try:
    from .check_icache_victim_prime import phase, relative, span
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from check_icache_victim_prime import phase, relative, span
    from scope_mailbox import decode as decode_mailbox


HEADER = struct.Struct(">22I")
ROW = struct.Struct(">64I")
PHYSICAL_HEADER = struct.Struct(">24I")
PHYSICAL_ROW = struct.Struct(">66I")
BLANK_ROW = struct.Struct(">82I")
AXES = ("visit", "width", "prefix", "state", "placement", "launch", "phase")
BLANK_AXES = ("visit", "width", "prefix", "state", "history", "mode", "phase", "store")
TIMES = ("body", "tail", "ordered")
WIDTHS = ("LW", "LD")
STATES = ("resident", "clean", "dirty")

BLANK_ARMS = (
    [(0, prefix, 1, history) for history in (0, 1) for prefix in (0, 4, 12)] +
    [(0, prefix, 0, 0) for prefix in (0, 4, 12)] +
    [(1, prefix, 1, history) for history in (0, 1) for prefix in (0, 4)] +
    [(1, prefix, 0, 0) for prefix in (0, 4)]
)


def decode_blank(raw, mailbox):
    if len(raw) < PHYSICAL_HEADER.size:
        raise ValueError("Truncated DLR1 blank-VI header")
    header = PHYSICAL_HEADER.unpack_from(raw)
    _, _, complete, expected, flags, stride, param, elapsed = header[:8]
    forward = [(width, prefix, state, history, mode, requested, store)
               for store, prefix, state, history in BLANK_ARMS
               for requested, mode, width in product(range(6), range(2), range(2))]
    visits = [(visit, *cell) for visit in range(2) for cell in (reversed(forward) if visit else forward)]
    if (param != 2 or (mailbox and mailbox["parameter"] != param) or stride != BLANK_ROW.size
            or expected != len(visits) or complete > expected
            or len(raw) != PHYSICAL_HEADER.size + complete * stride):
        raise ValueError("Invalid DLR1 blank-VI packet")
    rows = []
    for i, words in enumerate(BLANK_ROW.iter_unpack(raw[PHYSICAL_HEADER.size:])):
        key = (*words[:7], words[8])
        if key != visits[i]:
            raise ValueError(f"Unexpected DLR1 blank-VI visit at row {i}")
        work = words[10:]
        stamps, ri = work[5:11], work[11:17]
        actual = phase(stamps)
        if actual is not None:
            actual = 2 * (relative(stamps[2], work[54]) % 3) + (actual & 1)
        rows.append(dict(zip(BLANK_AXES, key)) | dict(
            flags=words[7], busy=words[9], stamps=stamps, ri=ri, actual_phase=actual,
            age=(relative(stamps[2], ri[1]), relative(stamps[2], ri[0])) if any(ri[:2]) else None,
            body=relative(stamps[3], stamps[2]), tail=relative(stamps[4], stamps[3]),
            ordered=relative(stamps[5], stamps[4]), beam=work[17], control=work[56], primer=work[57],
            vi_edge=work[58:60], vi_line=work[60], primed=work[61], beam_at_ri=work[66],
            first_ri=work[67:69], second_ri=work[69:71],
            vi_age=(relative(stamps[2], work[59]), relative(stamps[2], work[58])),
            pre_tags=work[18:32], post_tags=work[32:46],
            values=[work[j] << 32 | work[j + 1] for j in range(46, 52, 2)],
            source=[work[j] << 32 | work[j + 1] for j in (62, 64)]))
    return dict(mailbox=mailbox, profile=param, complete=complete, expected=expected, flags=flags,
                elapsed_count=elapsed, runner=header[8], body=header[9], frame=header[10], tail=header[11],
                victim=header[12], primers=header[13:15], gate=header[15], line=header[16],
                vi=dict(zip(("control", "width", "xscale", "hsync", "hstart", "vstart"), header[17:23])),
                origin=header[23], rows=rows)


def decode(raw):
    mailbox = None
    if raw[:4] == b"ASMB":
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (2461, 0, "DLR1"):
            raise ValueError("Expected the #2461 DLR1 mailbox")
    if len(raw) < HEADER.size:
        raise ValueError("Truncated DLR1 header")
    header = HEADER.unpack_from(raw)
    magic, version, complete, expected, flags, stride, full, elapsed = header[:8]
    if magic == 0x444c5231 and version == 3:
        return decode_blank(raw, mailbox)
    header_size = PHYSICAL_HEADER.size if version == 2 else HEADER.size
    row_format = PHYSICAL_ROW if version == 2 else ROW
    if magic != 0x444c5231 or version not in (1, 2) or stride != row_format.size or full not in (0, 1):
        raise ValueError("Unknown DLR1 packet layout")
    if mailbox is not None and mailbox["parameter"] != full:
        raise ValueError("DLR1 mailbox profile mismatch")
    cases = [(placement, 0, prefix) for placement, prefix in product(range(full + 1), (0, 2, 6, 12))]
    if full:
        cases.extend((0, launch, 12) for launch in (1, 2, 3))
    phases = range(6) if full else range(3) if version == 2 else (0, 3)
    order = [(width, prefix, state, placement, launch, requested)
             for placement, launch, prefix in cases
             for width, state, requested in product(range(2), range(3), phases)]
    visits = [(visit, *cell[:-1], cell[-1] + (3 * visit if version == 2 and not full else 0))
              for visit in range(2) for cell in (reversed(order) if visit else order)]
    if expected != len(visits) or complete > expected or len(raw) != header_size + complete * row_format.size:
        raise ValueError("Invalid DLR1 packet length")

    rows = []
    for index, words in enumerate(row_format.iter_unpack(raw[header_size:])):
        key = words[:7]
        if key != visits[index]:
            raise ValueError(f"Unexpected DLR1 visit at row {index}")
        work = words[10:]
        stamps, ri = work[5:11], work[11:17]
        age = (relative(stamps[2], ri[1]), relative(stamps[2], ri[0])) if any(ri[:2]) else None
        actual_phase = phase(stamps)
        origin = work[54] if version == 2 else 0
        if version == 2 and actual_phase is not None:
            actual_phase = 2 * (relative(stamps[2], origin) % 3) + (actual_phase & 1)
        rows.append(dict(zip(AXES, key)) | dict(
            flags=words[7], beam=(words[8], work[17]), busy=words[9], stamps=stamps,
            ri=ri, age=age, actual_phase=actual_phase, body=relative(stamps[3], stamps[2]),
            tail=relative(stamps[4], stamps[3]), ordered=relative(stamps[5], stamps[4]),
            pre_tags=work[18:32], post_tags=work[32:46],
            values=[work[i] << 32 | work[i + 1] for i in range(46, 52, 2)],
            saved_tag=work[52:54]))
    return dict(mailbox=mailbox, complete=complete, expected=expected, flags=flags, full=bool(full), elapsed_count=elapsed,
                runner=header[8], body=header[9], frame=header[10], tail=header[11], victims=header[12:14],
                vi=header[14:18], ages=header[18:22], rows=rows)


def matched(a, b):
    """Use the actual opening and keep the observed post-window bank separate."""
    if (a["flags"] or b["flags"] or a["age"] is None or b["age"] is None or
            a["actual_phase"] != b["actual_phase"] or a["ri"][2] != b["ri"][2]):
        return None
    lo, hi = max(a["age"][0], b["age"][0]), min(a["age"][1], b["age"][1])
    return (lo, hi) if lo <= hi else None


def difference(a, b, axes):
    age = matched(a, b)
    if age is None:
        return None
    return {k: b[k] for k in axes} | dict(
        open_age=age, after_bank=[(r["ri"][5] >> 16) & 1 for r in (a, b)],
        **{k: b[k] - a[k] for k in TIMES})


def signed(rows, axis, low, high, axes=AXES):
    axes = tuple(k for k in axes if k != axis)
    before = {tuple(r[k] for k in axes): r for r in rows if r[axis] == low}
    pairs = []
    for r in rows:
        if r[axis] == high and (key := tuple(r[k] for k in axes)) in before:
            delta = difference(before[key], r, axes)
            if delta is not None:
                pairs.append(delta)
    return pairs


def compare(reference, candidate, axes=AXES):
    before = {tuple(r[k] for k in axes): r for r in reference["rows"]}
    pairs = []
    for r in candidate["rows"]:
        if (key := tuple(r[k] for k in axes)) in before:
            delta = difference(before[key], r, axes)
            if delta is not None:
                pairs.append(delta)
    return pairs


def print_deltas(deltas):
    for label, pairs in deltas.items():
        counts = ", ".join(f"{k} {span([p[k] for p in pairs])}" for k in TIMES) if pairs else "no matching apertures"
        print(f"{label}: {counts} ({len(pairs)} pairs)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true", help="require complete passing packets")
    args = parser.parse_args()
    reference = blank_reference = None
    failed = False
    for path in args.packet:
        data = decode(path.read_bytes())
        rows = data["rows"]
        failed |= bool(data["complete"] != data["expected"] or data["flags"] or any(r["flags"] for r in rows))
        if mailbox := data["mailbox"]:
            kind, value, lower, upper = mailbox["result"]
            failed |= kind not in (1, 3, 8) or not lower <= value <= upper
        if data.get("profile") == 2:
            deltas = {
                "doubleword minus word": signed(rows, "width", 0, 1, BLANK_AXES),
                "blanked minus stopped": signed(rows, "mode", 0, 1, BLANK_AXES),
                "clean minus resident": signed(rows, "state", 0, 1, BLANK_AXES),
                "different-row minus same-row": signed(rows, "history", 0, 1, BLANK_AXES),
                "four lines minus first use": signed(rows, "prefix", 0, 4, BLANK_AXES),
                "twelve lines minus four": signed(rows, "prefix", 4, 12, BLANK_AXES),
            }
            if blank_reference is not None:
                deltas["minus first packet"] = compare(blank_reference, data, BLANK_AXES)
            else:
                blank_reference = data
            if args.json:
                print(json.dumps(dict(path=str(path), **data, signed=deltas)))
            else:
                print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}")
                print_deltas(deltas)
            continue
        deltas = {
            "clean minus resident": signed(rows, "state", 0, 1),
            "dirty minus clean": signed(rows, "state", 1, 2),
            "6 minus 2": signed(rows, "prefix", 2, 6),
            "12 minus 6": signed(rows, "prefix", 6, 12),
            "alternate minus near": signed(rows, "placement", 0, 1),
        }
        if reference is not None:
            deltas["minus first packet"] = compare(reference, data)
        else:
            reference = data
        if args.json:
            print(json.dumps(dict(path=str(path), **data, signed=deltas)))
            continue
        print(f"{path}: {data['complete']}/{data['expected']}, flags {data['flags']:#x}")
        print("age      width  lines  state     placement     body    tail  ordered")
        for key in sorted({tuple(r[k] for k in ("launch", "width", "prefix", "state", "placement")) for r in rows}):
            visits = [r for r in rows if tuple(r[k] for k in ("launch", "width", "prefix", "state", "placement")) == key]
            launch, width, prefix, state, placement = key
            counts = " ".join(f"{span([r[k] for r in visits]):>7}" for k in TIMES)
            print(f"{data['ages'][launch]:>4}     {WIDTHS[width]} {prefix:>6}  {STATES[state]:10} {placement:>4}    {counts}")
        print_deltas(deltas)
    return bool(args.check and failed)


if __name__ == "__main__":
    raise SystemExit(main())
