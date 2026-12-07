#!/usr/bin/env python3
"""Check original RSP-side cursor brackets and CPU callback timing independently."""

import argparse
from bisect import bisect_left, bisect_right
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">23I")
TRIAL = struct.Struct(">906I")
REPEATS, SAMPLES = 4, 176
ROW_BYTES, SKIP, PAGE, PARCEL = 4096, 4088, 2048, 128
STRIDE = ROW_BYTES + SKIP
LOCAL, SOURCE_PHASE = 0x1658, 0x6a8
SIZE = HEADER.size + REPEATS * 2 * TRIAL.size
MASK = 0xffffffff
FIELDS = ("busy_before", "dram_before", "local", "dram_after", "busy_after")


def count_since(end, start):
    # Use a signed subtraction so a callback inside the release bracket
    # retains its negative lower bound, including at Count rollover.
    return ((end - start + 0x80000000) & MASK) - 0x80000000


def diff(later, earlier):
    return [later[0] - earlier[1], later[1] - earlier[0]]


def envelope(bands):
    return [min(b[0] for b in bands), max(b[1] for b in bands)]


def parcel_map(source, rows):
    points = {}
    for row in range(rows):
        start = source + row * STRIDE
        end = start + ROW_BYTES
        current = start
        while True:
            offset = current - start
            points[current] = (row, offset, 0x1000 | ((LOCAL + offset) & 0xfff))
            if current == end:
                break
            # Service is 128 bytes until it clips at a 2 KiB page or row end.
            current = min(current + PARCEL, end, (current | (PAGE - 1)) + 1)
    return points


def cursors(samples, source, rows):
    points = parcel_map(source, rows)
    addresses = sorted(points)
    previous = source
    last_active = None
    ended = False
    busy = coherent = repeats = 0
    crossed_row = wrapped_local = advanced = False
    invalid = []
    end = source + (rows - 1) * STRIDE + ROW_BYTES
    for i, sample in enumerate(samples):
        b0, left, local, right, b1 = (sample[name] for name in FIELDS)
        reason = None
        if not 0 <= b1 <= b0 <= 1 or (ended and b0):
            reason = "BUSY sequence"
        elif local & 0x1007 != 0x1000 or local > 0x1fff:
            reason = "local bank or alignment"
        elif left < previous or right < left:
            reason = "DRAM cursor regressed"
        elif left not in points or right not in points:
            reason = "off-grid DRAM cursor"
        elif not b0 and (left, local, right) != (end, LOCAL, end):
            reason = "inactive cursor differs from drain"
        elif not any(points[addr][2] == local
                     for addr in addresses[bisect_left(addresses, left):bisect_right(addresses, right)]):
            reason = "local cursor outside DRAM parcel bracket"
        if reason:
            invalid.append([i, reason])
        if b0 == b1 == 1:
            busy += 1
            if reason is None:
                coherent += 1
                row, offset, _ = points[right]
                last_active = dict(sample=i, row=row, column=offset, payload=row * ROW_BYTES + offset)
                advanced |= right > source
                crossed_row |= points[left][0] > 0
                wrapped_local |= local < LOCAL
                repeats += left == right and points[left][1] not in (0, ROW_BYTES)
        previous = right
        ended |= (b0 == 1 and b1 == 0) or (b0 == 0 and right == end)
    return dict(busy=busy, coherent=coherent, repeated_progress=repeats, invalid=invalid,
                advanced=advanced, crossed_row=crossed_row, wrapped_local=wrapped_local,
                last_active=last_active)


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if (h[:3], h[5], h[7], h[9:13]) != (
            (0x52574331, 1, 1), REPEATS, TRIAL.size, (LOCAL, ROW_BYTES, SKIP, SAMPLES)):
        raise ValueError("Invalid RSP wrapped cursor header")
    data = dict(zip(("setup", "tv", "visits", "attempted", "stride", "source", "local",
                     "row_bytes", "skip", "samples", "entry", "after_break", "code_hash",
                     "idle_vi", "initial_sp", "initial_ai", "initial_len", "initial_dp",
                     "initial_pi", "initial_si"), h[3:], strict=True))
    trials, pairs = [], []
    for i, values in enumerate(TRIAL.iter_unpack(raw[HEADER.size:])):
        trial = dict(zip(("rows", "length", "sequence", "error", "release_lo", "release_hi",
                          "callback", "callbacks", "status_on_return", "mi_on_return",
                          "break_lo", "break_hi", "status", "mem", "dram", "rd_len", "wr_len",
                          "pc", "raw_mi", "rsp_mem", "rsp_dram", "rsp_done", "imem_errors",
                          "dmem_errors", "source_errors", "imem_hash"), values[:26], strict=True))
        trial["visit"] = i // 2 + 1
        trial["mode"] = mode = ("one", "wrapped")[i % 2]
        trial["samples"] = [dict(zip(FIELDS, values[j:j + 5], strict=True))
                            for j in range(26, len(values), 5)]
        trial["cursor"] = cursors(trial["samples"], data["source"], 1 if mode == "one" else 256)
        trial["callback_from_release"] = ([count_since(trial["callback"], trial[k])
                                          for k in ("release_hi", "release_lo")]
                                         if trial["callbacks"] else None)
        trial["break_from_release"] = ([count_since(trial[k], trial[release])
                                        for k, release in (("break_lo", "release_hi"),
                                                           ("break_hi", "release_lo"))]
                                       if trial["break_lo"] and trial["break_hi"] else None)
        trials.append(trial)
        if i % 2:
            one, wrapped = trials[-2:]
            a, b = one["callback_from_release"], wrapped["callback_from_release"]
            pairs.append(dict(visit=trial["visit"], wrapped_minus_one=diff(b, a) if a and b else None))
    return dict(**data, trials=trials, paired_timing=pairs)


def terminal_errors(data):
    if ((data["setup"], data["tv"], data["attempted"]) != (0, 1, REPEATS * 2)
            or data["source"] % PAGE != SOURCE_PHASE or data["stride"] != TRIAL.size
            or data["idle_vi"] or data["entry"] != 0x580 or data["after_break"] != 0x604):
        return [f"Incorrect setup or incomplete capture (setup {data['setup']}, {data['attempted']} trials)"]
    issues = []
    hashes = {}
    for r in data["trials"]:
        visit, mode = r["visit"], r["mode"]
        rows = 1 if mode == "one" else 256
        index = int(mode == "wrapped") ^ ((visit - 1) & 1)
        dram_end = data["source"] + (rows - 1) * STRIDE + ROW_BYTES
        size = (SKIP << 20) | ((rows - 1) << 12) | (ROW_BYTES - 1)
        if ((r["rows"], r["length"], r["sequence"]) != (rows, size, (visit - 1) * 2 + index + 1)
                or r["error"] or r["pc"] != data["after_break"] or r["status"] & 0xf != 3
                or (r["mem"], r["dram"], r["rsp_mem"], r["rsp_dram"], r["rsp_done"]) != (
                    LOCAL, dram_end, LOCAL, dram_end, 0x5bc9)
                or r["callbacks"] != 1 or (r["mi_on_return"] | r["raw_mi"]) & 1):
            issues.append(f"visit {visit} {mode}: descriptor, BREAK, final cursors or callback/ACK")
        if (r["imem_errors"] or r["dmem_errors"] or r["source_errors"]
                or hashes.setdefault(mode, r["imem_hash"]) != r["imem_hash"]):
            issues.append(f"visit {visit} {mode}: final row payload or guards")
    return issues


def cursor_errors(data):
    issues = []
    for r in data["trials"]:
        q = r["cursor"]
        label = f"visit {r['visit']} {r['mode']}"
        if q["invalid"]:
            issues.append(f"{label}: {len(q['invalid'])} invalid cursor brackets")
        if not q["busy"] or not q["advanced"]:
            issues.append(f"{label}: no coherent live progress")
        if r["mode"] == "wrapped" and (not q["crossed_row"] or not q["wrapped_local"]):
            issues.append(f"{label}: no coherent row advance or local wrap")
    return issues


def timings(data):
    metrics = {mode: [r["callback_from_release"] for r in data["trials"] if r["mode"] == mode]
               for mode in ("one", "wrapped")}
    metrics["wrapped_minus_one"] = [p["wrapped_minus_one"] for p in data["paired_timing"]]
    return metrics


def references(boots):
    metrics = {key: [] for key in timings(boots[0])}
    signatures = {r["mode"]: r["imem_hash"] for r in boots[0]["trials"]}
    program = boots[0]["code_hash"]
    source = boots[0]["source"]
    for data in boots:
        if errors := terminal_errors(data) + cursor_errors(data):
            raise ValueError(f"Invalid physical reference: {errors}")
        if (data["code_hash"] != program or data["source"] != source
                or any(r["imem_hash"] != signatures[r["mode"]] for r in data["trials"])):
            raise ValueError("Physical references use different code, source or final payload")
        for name, values in timings(data).items():
            metrics[name].extend(values)
    return dict(boots=len(boots), timing={k: envelope(bands) for k, bands in metrics.items()},
                imem_hashes=signatures, code_hash=program, source=source)


def compare(data, reference):
    issues, deviations = [], {}
    for name, samples in timings(data).items():
        expected = reference["timing"][name]
        deviations[name] = [diff(observed, expected) if observed is not None else None for observed in samples]
        for visit, observed in enumerate(samples, 1):
            if observed is None or max(observed[0], expected[0]) > min(observed[1], expected[1]):
                issues.append(f"visit {visit} {name}: {observed} outside {expected}")
    return issues, deviations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--report-only", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    terminal, cursor = terminal_errors(data), cursor_errors(data)
    reference, timing, deviations = None, None, None
    if args.reference:
        reference = references([decode(path.read_bytes()) for path in args.reference])
        if (data["code_hash"] != reference["code_hash"] or data["source"] != reference["source"]
                or any(r["imem_hash"] != reference["imem_hashes"][r["mode"]] for r in data["trials"])):
            terminal.append("Code, source or final row hash differs from physical reference")
        timing, deviations = compare(data, reference)
    print(json.dumps(dict(**data, reference=reference, signed_timing_deviation=deviations,
                         errors=dict(terminal=terminal, cursor=cursor, timing=timing)), indent=2))
    return bool(not args.report_only and (terminal or cursor or timing))


if __name__ == "__main__":
    raise SystemExit(main())
