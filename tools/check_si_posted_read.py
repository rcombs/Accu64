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
CONTROL_HEADER = struct.Struct(">8I")
CONTROL_ROW = struct.Struct(">54I")
PHASE_ROW = struct.Struct(">73I")
PHASE_GAPS = (0, 1, 2, 3, 4, 8, 16)
CONTROL_PATTERNS = ("data-tag", "data-zero", "control-zero")
CONTROL_MODES = ("same", "neighbor", "status", "mi", "write-only", "idle-same", "idle-neighbor", "spaced-neighbor")
PROBE_MODES = ("idle-no-upload", "idle-upload", "mi-first", "status-first", "mi-only",
               "status-only", "status-train")
PROBE_REGISTERS = (("pif",), ("pif",), ("mi", "status"), ("status", "mi"),
                   ("mi",), ("status",), ("status", "mi"))
MODES = ("write-only", "written", "neighbor", "status", "idle-written", "idle-neighbor", "idle-status")
EDGES = ("start", "io_busy", "dma_busy", "idle", "irq", "ack")
RETURN_DELAYS = (1536, 1792, 2048, 2304, 4096)
RETURN_MODES = ("written", "neighbor", "idle-written", "idle-neighbor")
POSTED_READ_VERSIONS = (1, 5)


def delta(end, start):
    return (end - start) & 0xffffffff


def sample(words):
    lo, hi, status, mi = words
    return dict(lo=lo, hi=hi, status=status, mi=mi)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Incomplete posted-read packet header")
    magic, version, ready, completed, failed, tv = HEADER.unpack_from(raw)
    layout = {1: ROW, 2: PROBE_ROW, 3: CONTROL_ROW, 4: PHASE_ROW, 5: ROW}.get(version)
    if (magic, ready) != (0x53495052, 1) or layout is None:
        raise ValueError("Invalid posted-read packet header")
    header = CONTROL_HEADER if version in (3, 4) else HEADER
    if len(raw) < header.size:
        raise ValueError("Incomplete posted-read packet header")
    count, extra = divmod(len(raw) - header.size, layout.size)
    if extra or not count or completed > count or count % 2:
        raise ValueError("Invalid posted-read packet length")
    decode_rows = {1: decode_original, 2: decode_probe, 3: decode_control, 4: decode_phase,
                   5: decode_return}[version]
    trials = decode_rows(raw[header.size:], count, completed)
    report = dict(version=version, sha256=sha256(raw).hexdigest(), completed=completed, planned=count,
                  failed=failed, tv=tv, trials=trials)
    if version in (3, 4):
        *_, before, restored = CONTROL_HEADER.unpack_from(raw)
        report.update(saved_control=before, restored=restored)
    return report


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


def decode_return(payload, count, completed):
    sweep = [("write-only", 0)] + [(mode, delay) for delay in RETURN_DELAYS for mode in RETURN_MODES]
    expected = sweep + sweep[::-1]
    if count != len(expected):
        raise ValueError("Unexpected PIF return matrix size")
    rows = decode_original(payload, count, completed)
    for row, key in zip(rows, expected):
        if (row["mode"], row["delay"]) != key:
            raise ValueError(f"Unexpected PIF return arm {row['index']}")
        row["return_offset"] = aperture([row["read"][1]] * 2, row["offer"]) if row["read"] else None
    return rows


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


def decode_control(payload, count, completed):
    if count != 2 * len(CONTROL_PATTERNS) * len(CONTROL_MODES):
        raise ValueError("Unexpected PIF control matrix size")
    return [control_row(index, count, w) for index, w in enumerate(CONTROL_ROW.iter_unpack(payload))
            if index < completed]


def control_row(index, count, w):
    pattern, mode, write_addr, read_addr, tag, failed = w[:6]
    if pattern >= len(CONTROL_PATTERNS) or mode >= len(CONTROL_MODES):
        raise ValueError("Unknown PIF control matrix arm")
    offer, read = list(w[6:8]), list(w[8:10])
    did_read = read_addr != 0 and any(read)
    write = dict(lo=w[23], hi=w[24],
                 edges={edge: sample(w[25 + 4*i:29 + 4*i]) for i, edge in enumerate(EDGES)})
    words = list(w[49:53])
    target, neighbor = (3, 2) if pattern == 2 else (0, 1)
    destination = None
    if write_addr and not (failed & 5):
        hits = [label for label, slot in (("offered", target), ("neighbor", neighbor)) if words[slot] == tag]
        if len(hits) == 1:
            destination = hits[0]
    return dict(index=index, visit=index // (count // 2), pattern=CONTROL_PATTERNS[pattern],
                       mode=CONTROL_MODES[mode], failed=failed, offer=offer,
                       write_addr=write_addr, read_addr=read_addr, tag=tag,
                       first=access((read[0], w[10], read[1]), CONTROL_MODES[mode], offer)
                             if did_read else None,
                       post=sample(w[11:15]), initial=sample(w[15:19]), settled=sample(w[19:23]),
                       write=write, final_words=words, destination=destination, late_irqs=w[53])


def calibrated_store_phase(anchors, offer_open, half):
    """Use quiet RDRAM returns to infer RCP residue. Keep ambiguity explicit."""
    if half is None or any(a["tag"] != 0x917ba427 or a["open_half"] not in (0, 1) or
                          a["close_half"] not in (0, 1) for a in anchors):
        return None
    first = anchors[0]
    candidates = set(range(3))
    for a in anchors:
        age = 2 * delta(a["open"], first["open"]) + a["open_half"] - first["open_half"]
        clocks = 2 * delta(a["close"], a["open"]) + a["close_half"] - a["open_half"]
        candidates = {phase for phase in candidates if clocks == 35 + ((phase + age) % 3 != 0)}
    if len(candidates) != 1:
        return None
    store = 2 * delta(offer_open, first["open"]) + half - first["open_half"] + 2
    return (candidates.pop() + store) % 3


def decode_phase(payload, count, completed):
    cohort = 2 * len(PHASE_GAPS) * 6
    if count != 2 * len(CONTROL_PATTERNS) * cohort:
        raise ValueError("Unexpected PIF phase matrix size")
    trials = []
    for index, w in enumerate(PHASE_ROW.iter_unpack(payload)):
        if index >= completed:
            break
        arm = min(index, count - 1 - index)
        gap, requested, early, read_next = w[54:58]
        if (w[0], w[1], gap, requested) != (arm // cohort, arm // (len(PHASE_GAPS) * 6) % 2,
                                            PHASE_GAPS[arm // 6 % len(PHASE_GAPS)], arm % 6):
            raise ValueError(f"Unexpected PIF phase arm at row {index}")
        row = control_row(index, count, w)
        anchors = []
        for i in range(58, 73, 5):
            a, b, c, d, tag = w[i:i + 5]
            anchors.append(dict(early=a, open=b, close=c, next=d, tag=tag,
                                open_half=3 - delta(b, a), close_half=delta(d, c)))
        half = 3 - delta(row["offer"][0], early)
        if not row["first"] or half not in (0, 1):
            half = None
        close_half = delta(read_next, w[9])
        # There are six clocks between the pre-store and pre-read Count slots
        # before the chosen NOP gap. A longer bracket leaves the read half open.
        nominal = None if half is None else half + 6 + gap
        read_half = (nominal % 2 if nominal is not None and
                     delta(w[8], w[6]) == nominal // 2 else None)
        row.update(gap=gap, requested_label=requested, early=early, read_next=read_next,
                   store_half=half, nominal_read_open_half=read_half,
                   read_close_half=close_half if close_half in (0, 1) else None,
                   store_rcp_residue=calibrated_store_phase(anchors, w[6], half), anchors=anchors)
        trials.append(row)
    return trials


def compare_control(a, b):
    def edge_difference(edge):
        x, y = completion(a, edge), completion(b, edge)
        return [x[0] - y[1], x[1] - y[0]] if x is not None and y is not None else None

    left, right = a["first"], b["first"]
    return dict(visit=a["visit"], modes=[a["mode"], b["mode"]],
                patterns=[a["pattern"], b["pattern"]],
                issue_offsets=[x["issue_offset"] if x else None for x in (left, right)],
                issue_intersection=intersection(left["issue_offset"], right["issue_offset"])
                                   if left and right else None,
                signed_read=left["latency"] - right["latency"] if left and right else None,
                signed_irq=edge_difference("irq"), signed_idle=edge_difference("idle"),
                first_values=[x["value"] if x else None for x in (left, right)],
                post=[a["post"], b["post"]], final_words=[a["final_words"], b["final_words"]],
                destinations=[a["destination"], b["destination"]],
                failed=[a["failed"], b["failed"]])


def control_comparisons(report):
    rows = {(r["visit"], r["pattern"], r["mode"]): r for r in report["trials"]}
    pairs = {key: [] for key in ("control_minus_data_same_payload", "zero_minus_tag",
                                 "active_minus_idle", "spaced_minus_immediate")}
    for (visit, pattern, mode), row in rows.items():
        if pattern in ("control-zero", "data-zero"):
            control = rows.get((visit, "data-zero" if pattern == "control-zero" else "data-tag", mode))
            if control:
                effect = "control_minus_data_same_payload" if pattern == "control-zero" else "zero_minus_tag"
                pairs[effect].append(compare_control(row, control))
        if mode in ("same", "neighbor"):
            control = rows.get((visit, pattern, "idle-" + mode))
            if control:
                pairs["active_minus_idle"].append(compare_control(row, control))
        if mode == "spaced-neighbor" and (control := rows.get((visit, pattern, "neighbor"))):
            pairs["spaced_minus_immediate"].append(compare_control(row, control))
    return pairs


def phase_comparisons(report):
    def key(row, pattern=None, mode=None):
        return (row["visit"], pattern or row["pattern"], mode or row["mode"], row["gap"],
                row["store_half"], row["store_rcp_residue"])

    rows = report["trials"]
    matched = {}
    for row in rows:
        if not row["failed"] and row["first"] and None not in key(row):
            matched.setdefault(key(row), []).append(row)
    contrasts = []
    counts, phase_counts = {}, {}
    for row in rows:
        if not row["failed"] and row["first"]:
            bucket = (row["pattern"], row["mode"], row["gap"])
            phase_bucket = bucket + (row["store_half"], row["store_rcp_residue"])
            for summary, group in ((counts, bucket), (phase_counts, phase_bucket)):
                totals = summary.setdefault(group, {"offered": 0, "neighbor": 0, "unresolved": 0})
                totals[row["destination"] or "unresolved"] += 1
        if row["failed"] or not row["first"] or None in key(row):
            continue
        other_keys = []
        if row["pattern"] in ("control-zero", "data-zero"):
            other_keys.append(key(row, pattern="data-zero" if row["pattern"] == "control-zero" else "data-tag"))
        if row["mode"] == "neighbor":
            other_keys.append(key(row, mode="same"))
        for other in other_keys:
            for peer in matched.get(other, ()):
                item = compare_control(row, peer)
                if item["issue_intersection"] is not None:
                    item.update(gap=row["gap"], store_half=row["store_half"],
                                store_rcp_residue=row["store_rcp_residue"])
                    contrasts.append(item)
    return dict(destinations=[dict(pattern=p, mode=m, gap=g, **counts[p, m, g])
                              for p, m, g in sorted(counts)],
                phase_destinations=[
                    dict(pattern=p, mode=m, gap=g, store_half=h, store_rcp_residue=r, **totals)
                    for (p, m, g, h, r), totals in phase_counts.items()
                ], contrasts=contrasts)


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
        if report["version"] == 5:
            item["issue_intersection"] = intersection(active["issue_offset"], idle["issue_offset"]) if (
                idle and idle["issue_offset"]) else None
        pairs.append(item)
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    version = report["version"]
    compare_pairs = {1: comparisons, 2: probe_comparisons, 3: control_comparisons,
                     4: phase_comparisons, 5: comparisons}[version]
    report["pairs"] = compare_pairs(report)
    report["references"] = {}
    for path in args.reference:
        other = decode(path.read_bytes())
        if other["version"] != version and not all(v in POSTED_READ_VERSIONS for v in (version, other["version"])):
            parser.error("reference packets must use the same version or version 1 and 5")
        def row_key(row):
            base = (row["visit"], row["mode"])
            if version == 4:
                return base + (row["pattern"], row["gap"], row["requested_label"])
            return base + (row["pattern"] if version == 3 else row["delay"],)

        lookup = {row_key(r): r for r in other["trials"]}
        values = []
        for r in report["trials"]:
            key = row_key(r)
            b = lookup.get(key)
            if b is None:
                continue
            if version in POSTED_READ_VERSIONS and r["latency"] is not None and b["latency"] is not None:
                item = dict(visit=key[0], mode=key[1], delay=key[2], signed_read=r["latency"] - b["latency"],
                            issue_offsets=[r["issue_offset"], b["issue_offset"]])
                if 5 in (version, other["version"]):
                    item["issue_intersection"] = intersection(r["issue_offset"], b["issue_offset"])
                values.append(item)
            if version == 2:
                for a, ref in zip(r["cuts"], b["cuts"]):
                    values.append(dict(visit=key[0], mode=key[1], delay=key[2], register=a["register"],
                                       signed_read=a["latency"] - ref["latency"],
                                       issue_intersection=intersection(a["issue_offset"], ref["issue_offset"]),
                                       read_intersection=intersection(a["aperture"], ref["aperture"]),
                                       values=[a["value"], ref["value"]],
                                       failed=[r["failed"], b["failed"]]))
            if version in (3, 4):
                item = compare_control(r, b)
                if version == 4:
                    item.update(gap=r["gap"], requested_label=r["requested_label"],
                                store_halves=[x["store_half"] for x in (r, b)],
                                store_rcp_residues=[x["store_rcp_residue"] for x in (r, b)],
                                phase_match=r["store_half"] is not None and
                                r["store_rcp_residue"] is not None and
                                (r["store_half"], r["store_rcp_residue"]) ==
                                (b["store_half"], b["store_rcp_residue"]))
                values.append(item)
        report["references"][other["sha256"]] = values
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{report['completed']}/{report['planned']} arms, failure mask {report['failed']:#x}")
    return bool(report["failed"] or report["completed"] != report["planned"])


if __name__ == "__main__":
    raise SystemExit(main())
