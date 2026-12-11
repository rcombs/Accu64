#!/usr/bin/env python3
"""Read #1477 RWP1 row publication, exact CURRENT, and observer brackets."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">17I")
ROW = struct.Struct(">44I")
SAMPLE = struct.Struct(">25I")
KEEP = 64
STRIDE = ROW.size + KEEP * SAMPLE.size
ARMS = tuple((stream, visible, observer) for stream in range(3)
             for visible in range(2) for observer in range(3))
MI_DP = 0x20
PIPE_BUSY = 0x20


def subtract(a, b):
    return [a[0] - b[1], a[1] - b[0]]


def state(words):
    return dict(count=list(words[:2]), current=words[2], status=words[3], mi=words[4],
                pipe_busy=bool(words[3] & PIPE_BUSY))


def read_cut(last_old, current, read):
    return dict(count=[last_old, read[1]], sample=read, current=[s["current"] for s in current],
                status=[s["status"] for s in current], mi=[s["mi"] for s in current],
                pipe_busy=[s["pipe_busy"] for s in current])


def row_events(samples, target, issue):
    """Separate the two read instructions and their last-old/first-new bounds."""
    color_changes, depth_changes = [], []
    prior_color, prior_depth = 0x296b, 0xfffc
    color_old = depth_old = issue[0]
    for sample in samples:
        read = sample["rows"][target]
        if read is None:
            break
        start, depth_end, color_end, depth, color = read
        before_after = [sample["before"], sample["after"]]
        if depth != prior_depth:
            depth_changes.append(dict(old=prior_depth, new=depth,
                                      **read_cut(depth_old, before_after, [start, depth_end])))
            prior_depth = depth
        depth_old = start
        if color != prior_color:
            color_changes.append(dict(old=prior_color, new=color,
                                      **read_cut(color_old, before_after, [depth_end, color_end])))
            prior_color = color
        color_old = depth_end
    return dict(color=color_changes, depth=depth_changes)


def cursor_crossing(samples, cursor, issue):
    lo = issue[0]
    for sample in samples:
        if sample["before"]["current"] >= cursor:
            return [lo, sample["before"]["count"][1]]
        if sample["after"]["current"] >= cursor:
            return [sample["before"]["count"][0], sample["after"]["count"][1]]
        lo = sample["after"]["count"][0]
    return None


def exact_cuts(samples, start, stream, observer):
    cuts = {}
    for offset in (640, 800):
        exact = [s for s in samples if s["before"]["current"] == s["after"]["current"] == start + offset
                 and not (s["before"]["mi"] | s["after"]["mi"]) & MI_DP]
        if exact:
            expected = 0x3800 if offset == 640 else 0x3700
            partial = []
            if observer and stream in (0, 1 if offset == 640 else 2):
                for sample in exact:
                    early, middle, late = sample["rows"]
                    if (sample["before"]["pipe_busy"] and sample["after"]["pipe_busy"]
                            and early[3] == expected and middle[3] > expected and late[3] > expected
                            and (not stream or (early[4], middle[4], late[4]) == (0xb801, 0x296b, 0x296b))):
                        partial.append(sample)
            cuts[str(offset)] = dict(first=exact[0], last=exact[-1], retained=len(exact),
                                     first_partial=partial[0] if partial else None)
    return cuts


def decode(raw):
    if len(raw) != HEADER.size + 2 * len(ARMS) * STRIDE:
        raise ValueError("Invalid RWP1 size")
    w = HEADER.unpack_from(raw)
    if w[:2] != (0x52575031, 1) or w[4:6] != (STRIDE, 2 * len(ARMS)) or w[2] > w[5]:
        raise ValueError("Invalid RWP1 header")
    completed, failed = w[2:4]
    start, end, mode, scan = w[6:10]
    command_ends, rows, column = list(w[10:13]), list(w[13:16]), w[16]
    trials = []
    for i in range(completed):
        offset = HEADER.size + i * STRIDE
        x = ROW.unpack_from(raw, offset)
        visit, stream, visible, observer, errors, observed, kept = x[:7]
        if ((stream, visible, observer) != ARMS[min(i, len(ARMS) * 2 - 1 - i)]
                or visit != i // len(ARMS) or not kept <= min(observed, KEEP)):
            raise ValueError(f"Invalid RWP1 visit {i}")
        samples = []
        for n in range(kept):
            y = SAMPLE.unpack_from(raw, offset + ROW.size + n * SAMPLE.size)
            samples.append(dict(before=state(y[:5]), after=state(y[5:10]),
                                rows=[list(y[a:a + 5]) if observer else None for a in (10, 15, 20)]))
        issue = list(x[18:20])
        events = {str(row): row_events(samples, j, issue) for j, row in enumerate(rows)}
        trials.append(dict(visit=visit, stream=stream, visible=bool(visible), observer=observer,
                           errors=errors, observed=observed, epoch=x[7], beam=list(x[16:18]),
                           previous_line=x[8], new_line=x[9],
                           color=x[10], depth=x[11], origin=list(x[12:14]), h_start=list(x[14:16]),
                           issue=issue, raw_mi_dp=list(x[20:22]), terminal=list(x[22:24]), ack=list(x[24:26]),
                           final=dict(zip(("start", "end", "current", "status", "mi", "sp", "ack_mi"),
                                          x[26:33], strict=True)),
                           list_hash=x[33], texture_hash=x[34], color_hash=x[35], depth_hash=x[36],
                           guard_errors=x[37], final_color=list(x[38:41]), final_depth=list(x[41:44]),
                           command_fetch=[cursor_crossing(samples, k, issue) for k in command_ends],
                           exact=exact_cuts(samples, start, stream, observer), rows=events, samples=samples))
    return dict(sha256=hashlib.sha256(raw).hexdigest(), completed=completed, planned=w[5],
                failed=failed, start=start, end=end, mode=mode, scan=scan,
                command_ends=command_ends, rows=rows, column=column, trials=trials)


def observation_pair(row, control):
    signed = {name: subtract(row[name], control[name]) for name in ("issue", "terminal", "raw_mi_dp")
              if row[name][1] and control[name][1]}
    for cut in set(row["exact"]) & set(control["exact"]):
        intervals = [r["exact"][cut]["first"] for r in (row, control)]
        signed[f"current_{cut}"] = subtract(*[[s["before"]["count"][0], s["after"]["count"][1]]
                                              for s in intervals])
    return signed


def compare(report, reference=None):
    rows = {(r["visit"], r["stream"], r["visible"], r["observer"]): r for r in report["trials"]}
    result = dict(observed_minus_no_reads=[
        dict(visit=visit, stream=stream, visible=visible, observer=observer,
             signed=observation_pair(row, rows[visit, stream, visible, 0]))
        for (visit, stream, visible, observer), row in rows.items() if observer and (visit, stream, visible, 0) in rows])
    result["reverse_minus_forward"] = [
        dict(visit=visit, stream=stream, visible=visible,
             signed=observation_pair(row, rows[visit, stream, visible, 1]))
        for (visit, stream, visible, observer), row in rows.items() if observer == 2 and (visit, stream, visible, 1) in rows]
    if reference:
        result["capture_minus_reference"] = [
            dict(visit=key[0], stream=key[1], visible=key[2], observer=key[3],
                 signed=observation_pair(rows[key], row),
                 row_depth_signed={
                     name: {str(cut["new"]): subtract(cut["count"], peer["count"])
                            for cut in rows[key]["rows"][name]["depth"] for peer in rr["depth"]
                            if cut["new"] == peer["new"]}
                     for name, rr in row["rows"].items()})
            for row in reference["trials"]
            if (key := (row["visit"], row["stream"], row["visible"], row["observer"])) in rows]
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("raw", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--reference", type=Path)
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    report = decode(args.raw.read_bytes())
    report.update(compare(report, decode(args.reference.read_bytes()) if args.reference else None))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"RWP1 {report['completed']}/{report['planned']} visits, flags 0x{report['failed']:x}")
    for r in report["trials"]:
        first = {line: [(hex(z["new"]), z["count"]) for z in row["depth"]]
                 for line, row in r["rows"].items()}
        print(f"{r['visit']} stream={r['stream']} visible={int(r['visible'])} observer={r['observer']} "
              f"flags={r['errors']:02x} samples={r['observed']}/{len(r['samples'])} "
              f"cuts={','.join(r['exact'])} DP={r['raw_mi_dp']} Z={first}")
    return int(args.check and (report["failed"] or report["completed"] != report["planned"]))


if __name__ == "__main__":
    raise SystemExit(main())
