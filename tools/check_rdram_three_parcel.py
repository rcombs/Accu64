#!/usr/bin/env python3
"""Decode RTC1 parcel content, cursor and finite SP deferral witnesses."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_three import RECORD, ROW, delta, intersect, readiness
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">20I")
KEY = Struct(">8B2H")
WORD_V1 = Struct(">52I")
WORD_CURRENT = Struct(">53I")
CONTROLS = 8
ROWS = {1: 640, 2: 848, 3: 1124, 4: 1124}
OLD = 0x69784219
SP_NEW = 0xb921af64
EMPTY_COLOR = 0xbdefbdef
COLORS = (0xf801f801, 0x003f003f)
PARCEL = 128
BUSY = 4
SP_DATA, DPC_CURSOR = 1, 2
KEY_NAMES = {
    1: "geometry window swap tagged sp observer slots probe age read".split(),
    2: "geometry window swap tagged sp observer probe read slots age".split(),
    3: "geometry window swap tagged sp observer probe read slots age".split(),
    4: "geometry window swap tagged sp observer probe read slots age".split(),
}


def decode_row(key, w, offer, version):
    flags, boundary, end, source = w[:4]
    epoch = w[12]

    def span(index):
        return [delta(c, epoch) for c in w[index:index + 2]]

    row = dict(zip(KEY_NAMES[version], key, strict=True))
    row.update(flags=flags, boundary=boundary, end=end, source=source, epoch=epoch, open=w[10:13],
               beam=span(4), sp_retire=span(6) if row["sp"] and w[7] else None,
               dp_retire=span(8) if w[9] else None, initial=span(13), release=span(15),
               first_end=span(17), second_end=span(19), tap=span(21), marker=span(23), word=w[25],
               prime=w[26], marker_valid=w[27], ri_before=w[28], ri_after=w[29], pre_end=w[30],
               pre_status=w[31], offer_status=w[32], post_status=w[33], value=w[34], peer=w[35],
               tap_status=w[36], tap_end=w[37], sp_cursor=w[38], sp_status=w[39],
               dp_cursor=w[40], dp_status=w[41], pending=w[42], ack=w[43], colors=w[44:52],
               pre_current=w[52] if version >= 4 else None)
    if not row["marker_valid"] & 1:
        row["marker"] = row["sample"] = row["sp_offer"] = None
    else:
        if not row["marker_valid"] & 2:
            row["marker"][0] = None
        delay = (24, 76, 84)[row["window"]]
        # The scalar runway issues at most one RSP instruction per
        # RSP clock. A local stall can only widen the upper endpoint.
        first = offer // 4 + 3 * (delay - 1)
        start, end = row["release"][0], row["marker"][1]
        row["sp_offer"] = [start + first * 3 // 4, end] if row["sp"] else None
        row["sample"] = [start + (first + 7 + row["slots"]) * 3 // 4, end]
    word = row["value"] if row["observer"] == SP_DATA else row["peer"]
    row["sp_word"] = word
    row["current"] = row["peer"] if row["observer"] == SP_DATA else row["value"]
    row["old_busy"] = bool(row["sp"] and word == OLD and row["tap_status"] & BUSY and row["sample"])
    row["new"] = bool(row["sp"] and word == SP_NEW ^ row["swap"] and row["sample"])
    return row


def matched(a, b):
    return (a["ri_before"] == b["ri_before"]
            and all(intersect(a[name], b[name])
                    for name in ("beam", "initial", "release", "first_end", "second_end")))


def extensions(rows, version):
    names = [name for name in KEY_NAMES[version] if name != "geometry"]

    def key(row):
        return tuple(row[name] for name in names)

    once = {key(r): r for r in rows if r["geometry"] == 2 and not r["flags"]}
    comparisons = []
    for r in rows:
        if r["geometry"] != 3 or r["flags"]:
            continue
        single = once.get(key(r))
        if single:
            comparisons.append(dict(visit=dict(zip(names, key(r), strict=True)), matched=matched(r, single),
                                    once_wait=single["old_busy"], twice_wait=r["old_busy"],
                                    once_word=single["sp_word"], twice_word=r["sp_word"],
                                    once_current=single["current"], twice_current=r["current"],
                                    once_sample=single["sample"], twice_sample=r["sample"]))
    return comparisons


def measure(rows):
    groups = defaultdict(list)
    for r in rows:
        if not r["flags"]:
            groups[r["geometry"], r["window"], r["swap"], r["tagged"]].append(r)
    result = []
    for (geometry, window, swap, tagged), group in sorted(groups.items()):
        dry = [r for r in group if r["probe"] == 0]
        waiting = [r for r in dry if r["old_busy"]]
        published = [r for r in dry if r["new"]]
        waiting_before = [r for r in waiting if r["observer"] == SP_DATA and r["current"] < r["boundary"]]
        published_before = [dict(slots=r["slots"], current=r["current"], sample=r["sample"])
                            for r in published if r["observer"] == SP_DATA and r["current"] < r["boundary"]]
        same_visit_bounds = [
            dict(slots=r["slots"], before_offer=r["pre_current"], after_publication=r["current"],
                 advance_upper_bytes=r["current"] - r["pre_current"],
                 milestone_upper=r["current"] // PARCEL - r["pre_current"] // PARCEL,
                 offer=r["sp_offer"], publication_upper=r["sample"][1])
            for r in published if r["observer"] == SP_DATA and r["pre_current"] is not None
        ]
        old_after = [r for r in waiting if r["observer"] == DPC_CURSOR]
        movement = []
        for late in old_after:
            for early in waiting_before:
                if (not matched(early, late) or late["slots"] <= early["slots"]
                        or late["current"] <= early["current"]):
                    continue
                crossed = (late["current"] // PARCEL - early["current"] // PARCEL)
                full = max(0, (late["current"] - late["boundary"]) // PARCEL)
                movement.append(dict(before=early["current"], after=late["current"],
                                     advanced_bytes=late["current"] - early["current"],
                                     slots=[early["slots"], late["slots"]], milestone_crossings=crossed,
                                     full_parcels_after_first_boundary=full,
                                     earlier_wait=early["sample"], later_wait=late["sample"]))
        windows = []
        for old in waiting:
            close = [r["sample"][1] for r in published if r["slots"] > old["slots"] and matched(r, old)]
            windows.append(dict(slots=old["slots"], old=old["sample"], offer=old["sp_offer"],
                                new_by=min(close, default=None)))
        color = {index: [] for index in (1, 2)}
        witnessed = []
        perturbation = []
        for r in group:
            if r["probe"] not in color or not r["read"]:
                continue
            visible = r["word"] == COLORS[r["probe"] - 1]
            if not r["sp"]:
                if visible or r["word"] == EMPTY_COLOR:
                    color[r["probe"]].append(dict(age=r["age"], visible=visible, tap=r["tap"], current=r["current"]))
                continue
            shadows = [s for s in group if s["sp"] and not s["read"] and s["probe"] == r["probe"] and
                       s["age"] == r["age"] and s["slots"] == r["slots"]]
            qualified = next((s for s in shadows if matched(s, r)), None)
            shadow = qualified or next(iter(shadows), None)
            if shadow:
                perturbation.append(dict(probe=r["probe"], age=r["age"], old_changed=r["old_busy"] != shadow["old_busy"],
                                         matched=qualified is not None,
                                         cursor_delta=r["current"] - shadow["current"],
                                         marker_shift=[a - b if a is not None and b is not None else None
                                                       for a, b in zip(r["marker"], shadow["marker"], strict=True)]))
            if (visible and r["old_busy"] and qualified and qualified["old_busy"]
                    and r["tap"][1] < r["sample"][0]):
                first_seen = any(matched(r, early) and early["slots"] < r["slots"] for early in waiting_before)
                witnessed.append(dict(probe=r["probe"], color_by=r["tap"][1], old_since=r["sample"][0],
                                      cursor=r["current"], slots=r["slots"], matched_before_first=first_seen,
                                      cursor_past_second=r["current"] >= r["boundary"] + PARCEL + 8))
        solo_confirmed = all(any(r["visible"] for r in color[index]) for index in (1, 2))
        full = [x for x in movement if x["full_parcels_after_first_boundary"]]
        whole = [r for r in witnessed if r["probe"] == 2 and r["matched_before_first"] and r["cursor_past_second"]]
        result.append(dict(geometry=geometry, window=window, swap=swap, tagged=tagged, waiting=windows,
                           earliest_old=min((r["sample"][0] for r in waiting), default=None),
                           latest_old=max((r["sample"][0] for r in waiting), default=None),
                           earliest_publication_upper=min((r["sample"][1] for r in published), default=None),
                           waiting_before_first_boundary=len(waiting_before), published_before_first=published_before,
                           same_visit_cursor_bounds=same_visit_bounds,
                           cursor_movements=movement,
                           cursor_crossings=[x for x in movement if x["milestone_crossings"]],
                           full_cursor_parcels=full, solo_markers=color, solo_confirmed=solo_confirmed,
                           full_content_parcels=whole if solo_confirmed else [],
                           ordered_color_samples=witnessed, observer_perturbation=perturbation))
    return result


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    if len(raw) < HEADER.size + CONTROLS * RECORD.size:
        raise ValueError("Truncated RTP1 packet")
    names = ("magic version profile count flags stride origin phase line code opening owner_pc release_pc "
             "first_pc second_pc probe_pc rsp_offer rsp_tap controls elapsed").split()
    p = dict(zip(names, HEADER.unpack_from(raw), strict=True))
    offset = HEADER.size + CONTROLS * RECORD.size
    if p["magic"] != 0x52545031 or p["version"] not in ROWS or p["profile"] not in (4, 5):
        raise ValueError("Invalid RTP1 packet")
    words = WORD_CURRENT if p["version"] >= 4 else WORD_V1
    stride = KEY.size + words.size
    if (p["controls"] > CONTROLS or p["count"] > ROWS[p["version"]] or stride != p["stride"]
            or len(raw) != offset + p["count"] * stride):
        raise ValueError("Invalid RTP1 packet size")
    if mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4036, p["profile"], 0):
        raise ValueError("Incorrect RTP1 mailbox selection")
    fields = ROW[:ROW.index("sp_cursor")] + ["peer"] + ROW[ROW.index("sp_cursor"):]
    controls = [dict(zip(fields, w, strict=True)) for w in
                RECORD.iter_unpack(raw[HEADER.size:HEADER.size + p["controls"] * RECORD.size])]
    for control in controls:
        control["ready"] = readiness(control)
    rows = [decode_row(KEY.unpack_from(raw, i), words.unpack_from(raw, i + KEY.size),
                       p["rsp_offer"], p["version"])
            for i in range(offset, len(raw), stride)]
    return dict(header=p, controls=controls, rows=rows, apertures=measure(rows),
                extensions=extensions(rows, p["version"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true", help="require a complete passing guest packet")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    header = p["header"]
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    expected = ROWS[header["version"]]
    print(f"RTP1 {header['count']}/{expected} visits, {header['controls']}/{CONTROLS} RTC1 controls, "
          f"guest flags {header['flags']:#x}")
    return int(args.check and (header["count"] != expected or header["controls"] != CONTROLS or header["flags"]))


if __name__ == "__main__":
    raise SystemExit(main())
