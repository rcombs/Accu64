#!/usr/bin/env python3
"""Decode the H_START write and dependent RDRAM witness scopes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">24I")
ROW = struct.Struct(">75I")
FIELD_ROW = struct.Struct(">98I")
CLEAR_ROW = struct.Struct(">118I")
VISITS = 2
LINES = (384, 400)
WRITES = (64, 800, 2420)
TAPS = ((32, 0), (112, 0), (224, 0), (384, 0), (608, 0), (896, 0), (1280, 0),
        (1952, 0), (2688, 0), (3200, 0), (6144, 0), (896, 1), (640, 2), (1632, 3))
MODES = ("hold_open", "close", "hold_closed", "reopen")
NAMES = ("first", "eight", "full")
ARMS = len(LINES) * len(WRITES) * len(TAPS) * len(MODES)
HORIZONS = (1, 2, 4)
FIELD_ARMS = len(LINES) * len(WRITES) * len(HORIZONS) * 2 * len(MODES)
CLEAR_MODES = ("close", "hold_closed")
CLEAR_ARMS = len(LINES) * len(WRITES) * 2 * 2 * len(CLEAR_MODES)
CLEAR_AGE = 768
CLEAR_HOLD = 6144
CLEAR_RESTART_WAIT = 500000
VI_CONTROL = 0x13016
H_VISIBLE = 0x006c02ec


def delta(a, b):
    return ((a - b + 0x80000000) & 0xffffffff) - 0x80000000


def relative(span, anchor):
    return [delta(span[0], anchor[1]), delta(span[1], anchor[0])]


def bracket(values):
    return dict(count=[values[0], values[2]], value=values[1])


def beam_edge(values):
    return dict(count=list(values[:2]), previous=values[2], current=values[3])


def intersection(*spans):
    lo = max(span[0] for span in spans)
    hi = min(span[1] for span in spans)
    return [lo, hi] if lo <= hi else None


def sample(words):
    start, first, eighth, end = words[20:24]
    return dict(
        launch=beam_edge(words[6:10]), next_field=beam_edge(words[10:14]),
        write_beam=bracket(words[14:17]), write_issue=list(words[17:19]),
        write_ordered=words[19],
        witness=dict(start=start, first=first, eighth=eighth, end=end, pointers=list(words[24:27]),
                     kind=words[4]),
        after_beam=bracket(words[27:30]), echo=bracket(words[30:33]),
    )


def decode(raw):
    magic = raw[:4]
    if magic not in (b"VHS1", b"VHS2", b"VHS3"):
        raise ValueError("Unrecognized H_START packet magic")
    clear = magic == b"VHS3"
    fields = magic != b"VHS1"
    row, arms = (CLEAR_ROW, CLEAR_ARMS) if clear else (FIELD_ROW, FIELD_ARMS) if fields else (ROW, ARMS)
    if len(raw) != HEADER.size + VISITS * arms * row.size:
        raise ValueError("Invalid H_START packet size")
    (_, stride, total, complete, failed, ring, origin, code, write_pc, load_pc,
     *vi) = HEADER.unpack_from(raw)
    if (stride != row.size or total != VISITS * arms or complete > total or
            (ring, origin, code) != (0x1a2000, 0x1a4400, 0x801a2c00) or
            not code <= write_pc < load_pc < code + 1024):
        raise ValueError("Unexpected H_START layout")
    if complete and (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10], vi[12], vi[13]) != (
            0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, 0x002501ff, 0x1c0, 0x400):
        raise ValueError("Unexpected H_START video setup")
    rows = []
    for i in range(complete):
        w = row.unpack_from(raw, HEADER.size + i * stride)
        visit, phase, tap, mode, flags, initial, last, ri_before, ri_after = w[:9]
        ordinal = i if i < arms else total - 1 - i
        if clear:
            ordinal, expected_mode = divmod(ordinal, len(CLEAR_MODES))
            expected_mode += 1
            ordinal, expected_toggle = divmod(ordinal, 2)
            ordinal, expected_tap = divmod(ordinal, 2)
            expected_tap += 1
            expected_rewrite = 1
        else:
            ordinal, expected_mode = divmod(ordinal, len(MODES))
            if fields:
                ordinal, expected_rewrite = divmod(ordinal, 2)
            ordinal, expected_tap = divmod(ordinal, len(HORIZONS) if fields else len(TAPS))
        line_idx, expected_phase = divmod(ordinal, len(WRITES))
        if (visit, phase, tap, mode) != (i // arms, expected_phase, expected_tap, expected_mode):
            raise ValueError(f"Unexpected H_START visit order at {i}")
        s, preparation = w[9:42], w[42:75]
        line, write, write_age, probe_age, kind, ptr = s[:6]
        target_tap = TAPS[-1] if fields else TAPS[tap]
        r = dict(visit=visit, line=LINES[line_idx], phase=phase, tap=tap, mode=MODES[mode], flags=flags,
                 intended_write_age=WRITES[phase], intended_tap=target_tap, initial=initial, written=write,
                 final_h_start=last, refresh=[ri_before, ri_after], **sample(s),
                 preparation=sample(preparation))
        if fields:
            restarted = clear and bool(expected_toggle) and (w[112] & 0x3fe) < r["line"]
            decode_fields(r, w[75:98], HORIZONS[tap], expected_rewrite, restarted)
        if clear:
            r["beam_restarted"] = restarted
            decode_clear(r, w[98:], expected_toggle)
        if not flags:
            field = kind & 2
            anchor = r["next_field"] if field else r["launch"]
            expected_start = H_VISIBLE if mode < 2 else 0
            expected_end = H_VISIBLE if mode in (0, 3) else 0
            expected_age, expected_kind = target_tap
            expected_age += 0 if field else WRITES[phase]
            base = 0xa0000000 | ring
            if ((line, write_age, probe_age, kind, ptr) !=
                    (LINES[line_idx], WRITES[phase], expected_age, expected_kind, base) or
                    initial != expected_start or (write, last, r["echo"]["value"]) != (expected_end,) * 3 or
                    not ri_before & 0x20000 or (ri_before ^ ri_after) & ~0x10000 or
                    r["witness"]["pointers"] != [base + 16, base + 128, base if kind & 1 else base + 128] or
                    preparation[:6] != (line, expected_start, WRITES[0], WRITES[0] + TAPS[2][0], 0, base) or
                    preparation[31] != expected_start or preparation[24:27] != (base + 16, base + 128, base + 128)):
                raise ValueError(f"Invalid H_START witnesses at row {i}")
            t = r["witness"]
            opening = [t["start"]] * 2
            r["write_phase"] = relative(r["write_issue"], r["launch"]["count"])
            r["witness_phase"] = relative(opening, anchor["count"])
            r["write_to_witness"] = relative(opening, [r["write_issue"][0], r["write_ordered"]])
            r["beam_after_age"] = relative(r["after_beam"]["count"], anchor["count"])
            r["duration"] = {name: delta(t[stamp], t["start"])
                             for name, stamp in zip(NAMES, ("first", "eighth", "end"), strict=True)}
        rows.append(r)
    return dict(profile=magic.decode(), sha256=sha256(raw).hexdigest(), total=total, complete=complete, failed=failed, ring=ring,
                origin=origin, code=code, write_pc=write_pc, load_pc=load_pc, vi=vi, rows=rows)



def decode_fields(row, words, field_count, expected_rewrite, restarted):
    fields, rewrite = words[:2]
    if (fields, rewrite) != (field_count, expected_rewrite):
        raise ValueError("Unexpected VHS2 horizon or rewrite order")
    edges = [beam_edge(words[2 + 4*i:6 + 4*i]) for i in range(fields)]
    lo, hi, ordered, beam, beam_hi = words[18:23]
    early = dict(count=[lo, hi], ordered=ordered, beam=beam, beam_hi=beam_hi,
                 phase=relative([lo, hi], edges[0]["count"]))
    row.update(fields=fields, rewrite=bool(rewrite), field_edges=edges, later_write=early)
    previous = row["launch"]
    for i, edge in enumerate(edges):
        minimum = CLEAR_RESTART_WAIT if restarted and i == 1 else 740000
        edge["period"] = relative(edge["count"], previous["count"])
        if not row["flags"] and ((edge["previous"] & 0x3fe, edge["current"] & 0x3fe) !=
                (row["line"] - 2, row["line"]) or
                not 0 <= delta(*reversed(edge["count"])) <= 128 or
                not minimum <= delta(edge["count"][1], previous["count"][1]) <= 820000):
            raise ValueError("Invalid VHS2 field edge")
        previous = edge
    if not row["flags"] and (any(row["next_field"][name] != edges[-1][name] for name in row["next_field"])
            or any(words[2 + 4*fields:18]) or not 64 <= delta(lo, edges[0]["count"][1]) <= 80
            or not 0 <= delta(hi, lo) <= 128 or not 0 <= delta(ordered, hi) <= 128
            or beam & 0x3fe != row["line"] or not 0 <= delta(beam_hi, ordered) <= 128):
        raise ValueError("Invalid VHS2 rewrite or final field bracket")


def decode_clear(row, words, expected_toggle):
    toggle, original = words[:2]
    if toggle != expected_toggle:
        raise ValueError("Unexpected VHS3 treatment order")
    anchor = row["field_edges"][0]["count"]
    disabled = VI_CONTROL & ~3 if toggle else VI_CONTROL
    events = {}
    for name, offset, age, expected in (
        ("disable", 2, CLEAR_AGE, disabled),
        ("restore", 10, CLEAR_AGE + CLEAR_HOLD, VI_CONTROL),
    ):
        lo, hi, ordered, control, beam, h_start, read_hi, before = words[offset:offset + 8]
        events[name] = dict(count=[lo, hi], phase=relative([lo, hi], anchor),
                            ordered=ordered, read_hi=read_hi, control=control,
                            beam=beam, h_start=h_start, before_control=before)
        if not row["flags"] and (not age <= delta(lo, anchor[1]) <= age + 16
                or not 0 <= delta(hi, lo) <= 128 or not 0 <= delta(ordered, hi) <= 128
                or not 0 <= delta(read_hi, ordered) <= 256 or h_start or control != expected):
            raise ValueError("Invalid VHS3 CONTROL event")
    hold = relative([events["restore"]["count"][0], events["restore"]["ordered"]],
                    [events["disable"]["count"][0], events["disable"]["ordered"]])
    if not row["flags"] and (original != VI_CONTROL or events["restore"]["before_control"] != disabled
                             or hold[0] < 6000):
        raise ValueError("Invalid VHS3 disabled interval")
    row.update(toggle=bool(toggle), original_control=original, original_beam=words[18],
               before_restore_beam=words[19], hold=hold, **events)


def clear_comparisons(report):
    grouped = {}
    for row in report["rows"]:
        if not row["flags"]:
            key = tuple(row[k] for k in ("visit", "line", "phase", "fields"))
            grouped.setdefault(key, {})[(row["mode"], row["toggle"])] = row

    results = []
    for key, group in grouped.items():
        if len(group) != 4:
            continue
        overlap = dict(
            write=intersection(*(r["write_phase"] for r in group.values())),
            rewrite=intersection(*(r["later_write"]["phase"] for r in group.values())),
            disable=intersection(*(r["disable"]["phase"] for r in group.values())),
            restore=intersection(*(r["restore"]["phase"] for r in group.values())),
            witness=intersection(*(r["witness_phase"] for r in group.values())),
        )
        beams = {(r["original_beam"] & 0x3fe, r["after_beam"]["value"] & 0x3fe)
                 for r in group.values()}
        signed = {}
        for cut in NAMES:
            close_sham = group["close", False]["duration"][cut]
            close_toggle = group["close", True]["duration"][cut]
            closed_sham = group["hold_closed", False]["duration"][cut]
            closed_toggle = group["hold_closed", True]["duration"][cut]
            sham = close_sham - closed_sham
            toggle = close_toggle - closed_toggle
            signed[cut] = dict(sham_close_minus_closed=sham, toggle_close_minus_closed=toggle,
                               close_toggle_minus_sham=close_toggle - close_sham,
                               closed_toggle_minus_sham=closed_toggle - closed_sham,
                               interaction=toggle - sham)
        results.append(dict(cohort=key, phase_match=all(span is not None for span in overlap.values()),
                            overlap=overlap, beams=sorted(beams), signed=signed))
    return results


def cohort_key(row):
    original = tuple(row[key] for key in ("visit", "line", "phase", "tap"))
    return original + (row["fields"], row["rewrite"]) if "fields" in row else original


def cohorts(report):
    grouped = {}
    for r in report["rows"]:
        if not r["flags"]:
            key = cohort_key(r)
            grouped.setdefault(key, {})[r["mode"]] = r

    results = []
    for key, group in grouped.items():
        if len(group) != len(MODES):
            continue
        write = intersection(*(r["write_phase"] for r in group.values()))
        witness = intersection(*(r["witness_phase"] for r in group.values()))
        since_write = intersection(*(r["write_to_witness"] for r in group.values()))
        beams = {(r["write_beam"]["value"] & 0x3fe, r["after_beam"]["value"] & 0x3fe)
                 for r in group.values()}
        signed = {}
        for event in NAMES:
            opened, close, closed, reopen = (group[mode]["duration"][event] for mode in MODES)
            signed[event] = dict(open_minus_closed=opened - closed, close_minus_open=close - opened,
                                 close_minus_closed=close - closed, reopen_minus_closed=reopen - closed,
                                 reopen_minus_open=reopen - opened)
        fields = len(key) == 6
        next_field = fields or bool(TAPS[key[3]][1] & 2)
        early = intersection(*(r["later_write"]["phase"] for r in group.values())) if fields else None
        # Following-field visits align to a fresh edge, so their elapsed time from the store may differ.
        phase_match = (write is not None and witness is not None and
                       (next_field or since_write is not None) and (not fields or early is not None)
                       and len({beam[0] for beam in beams}) == 1)
        results.append(dict(cohort=key, phase_match=phase_match,
                            write_overlap=write, witness_overlap=witness, relative_overlap=since_write,
                            beams=sorted(beams), signed=signed))
        if fields:
            results[-1].update(rewrite_overlap=early, refresh={
                mode: group[mode]["refresh"] for mode in MODES})
    return results



def rewrite_comparisons(groups):
    by_aperture = {}
    for group in groups:
        key = group["cohort"]
        if len(key) == 6 and group["phase_match"]:
            by_aperture.setdefault(key[:-1], {})[key[-1]] = group
    results = []
    for key, pair in by_aperture.items():
        if len(pair) != 2:
            continue
        sham, rewrite = pair[False], pair[True]
        overlap = {name: intersection(sham[name], rewrite[name])
                   for name in ("write_overlap", "witness_overlap", "rewrite_overlap")}
        if not all(overlap.values()):
            continue
        signed = {cut: {name: value - sham["signed"][cut][name]
                        for name, value in rewrite["signed"][cut].items()}
                  for cut in NAMES}
        results.append(dict(cohort=key, **overlap, signed=signed))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true", help="require all guest visits and guards")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if data["profile"] == "VHS3":
        data["clear_comparisons"] = clear_comparisons(data)
    else:
        data["cohorts"] = cohorts(data)
        if data["profile"] == "VHS2":
            data["rewrite_comparisons"] = rewrite_comparisons(data["cohorts"])
    print(json.dumps(data, indent=2))
    return int(args.check and (data["failed"] != 0 or data["complete"] != data["total"]))


if __name__ == "__main__":
    raise SystemExit(main())
