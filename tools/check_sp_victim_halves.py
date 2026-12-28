#!/usr/bin/env python3
"""Decode DVP1's separate dirty-victim qword observations."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from check_dbus_reply import delta, signed_delta
from scope_mailbox import decode as decode_mailbox

HEAD = """magic version profile expected count flags stride origin elapsed code release operation close rsp_entry
offer break_pc live vi_control vi_h vi_v beam ri""".split()
PLAN = "op role place half delay phase tap swap".split()
ROW = PLAN + """flags victim target source before_ri after_ri open_clocks cpu_clocks status pc mem dram pending ack
tap_value qword0 qword1 backing0 backing1 backing2 backing3 guards edge_lo edge_hi bank prime0_lo prime0_hi prime0_word
prime1_lo prime1_hi prime1_word release0 release1 release2 released open0 open1 open2 close0 close1 close2 value
tag_i_before tag_before tag_i_after tag_after fence0 fence1 fence2 fenced_word irq_lo irq_hi tail_word tail_close
prep_backing reserved""".split()
OPERATIONS = ("idle", "clean-miss", "dirty-miss", "clean-writeback", "dirty-writeback", "posted",
              "dirty-annulled", "row-read")
ROLES = ("parked", "payload", "offer-donor", "local-tap", "busy-tap")
PLACEMENTS = ("independent-rows", "conflicting-rows")
HALVES = ("first", "second", "disjoint")
OLD = (0x43EC957B, 0x4BFF318F, 0x4BFF318C, 0x4BFF318D)
CONTROL, GUARD = 0x57E8C342, 0x2BEF936A


def load(path):
    raw = Path(path).read_bytes()
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    header = dict(zip(HEAD, struct.unpack_from(f">{len(HEAD)}I", raw), strict=True))
    if (header["magic"], header["version"], header["stride"]) != (0x44565031, 1, 4 * len(ROW)):
        raise ValueError("Unexpected DVP1 header")
    rows = [dict(zip(ROW, words, strict=True))
            for words in struct.iter_unpack(f">{len(ROW)}I", raw[len(HEAD) * 4:])]
    if len(rows) != header["count"] or len(rows) > header["expected"]:
        raise ValueError("Incomplete DVP1 packet")
    if mailbox and (mailbox["status"], mailbox["id"], mailbox["parameter"]) != (0, 4041, header["profile"]):
        raise ValueError("DVP1 mailbox disagrees with packet selection")
    return header, rows


def overlaps(a, b):
    return max(a[0], b[0]) <= min(a[1], b[1])


def match(a, b):
    return (a["phase"] == b["phase"] and a["bank"] == b["bank"] and
            overlaps(a["bank_release_count"], b["bank_release_count"]))


def measure(r, head):
    r["operation"], r["role_name"] = OPERATIONS[r["op"]], ROLES[r["role"]]
    r["placement"], r["qword"] = PLACEMENTS[r["place"]], HALVES[r["half"]]
    if not r["release0"] and not r["release2"]:
        return
    release_half = delta(r["release0"], r["release1"]) - 1
    from_release = lambda t: 2 * signed_delta(r["release0"], t) - release_half - 10
    r["cpu_issue_clocks"] = r["open_clocks"]
    r["dependent_return_clocks"] = r["open_clocks"] + r["cpu_clocks"] - 10
    r["marker_clocks"] = [from_release(r["irq_lo"]), from_release(r["irq_hi"]) + 1]
    r["bank_release_count"] = [delta(r["edge_hi"], r["release0"]), delta(r["edge_lo"], r["release0"])]
    # Straight-line RSP prefix, one nominal RSP slot per instruction.
    # The HALT clear is the first possible start, including any bridge
    # and RSP pipeline delays after that point.
    offer_floor = 3 * ((head["offer"] - head["rsp_entry"]) // 4) // 2
    r["offer_floor_clocks"] = offer_floor
    offset = 2 * (r["half"] == 1)
    old = CONTROL if r["half"] == 2 else OLD[offset + (r["half"] == 1)]
    if r["role"] in (1, 3, 4):
        word = r["qword1" if r["half"] == 1 else "qword0"]
        r["published_word"] = word
        r["victim_snapshot"] = "old" if word == old else "new"
    if r["role"] in (3, 4):
        # The consumer store follows the sample. At least seven issue
        # slots remain before the terminal BREAK on this short path.
        r["tap_clocks"] = [offer_floor + 3 * r["tap"] // 2, r["marker_clocks"][1] - 10]
        if r["role"] == 3:
            r["local_sample"] = "guard" if r["tap_value"] == GUARD else "old" if r["tap_value"] == old else "new"


def report(path):
    head, rows = load(path)
    for r in rows:
        measure(r, head)
    valid = [r for r in rows if "marker_clocks" in r and not r["flags"] & ~128]
    donors = {(r["place"], r["phase"], r["half"]): r for r in valid if r["role"] == 2}
    parked = {(r["place"], r["phase"], r["op"], r["delay"]): r for r in valid if r["role"] == 0 and r["op"] != 7}
    row_reads = {(r["place"], r["phase"], r["half"], r["swap"]): r for r in valid if r["op"] == 7}
    primary = {(r["place"], r["phase"], r["half"], r["op"], r["delay"]): r for r in valid if r["role"] == 1}
    for r in valid:
        d = donors.get((r["place"], r["phase"], 0 if r["half"] == 2 else r["half"]))
        if r["role"] in (1, 3, 4) and d is not None and match(d, r):
            r["offer_donor_clocks"] = [r["offer_floor_clocks"], d["marker_clocks"][1]]
            r["reply_before_offer_floor"] = r["dependent_return_clocks"] < r["offer_floor_clocks"]
        q = parked.get((r["place"], r["phase"], r["op"], r["delay"]))
        if r["role"] == 1 and q is not None and match(q, r):
            r["probe_cpu_delta_clocks"] = r["cpu_clocks"] - q["cpu_clocks"]
        q = primary.get((r["place"], r["phase"], r["half"], 1, r["delay"]))
        if r["op"] == 2 and r["role"] == 1 and q is not None and match(q, r):
            r["dirty_minus_clean_clocks"] = r["cpu_clocks"] - q["cpu_clocks"]

    geometry = []
    for (place, phase, half, swap), row in row_reads.items():
        conflict = row_reads.get((place, phase, half, 1))
        if not swap and conflict is not None and match(row, conflict):
            geometry.append({"placement": PLACEMENTS[place], "phase": phase,
                             "target": "demand-row" if half else "victim-row",
                             "victim_then_demand": row["cpu_clocks"], "demand_then_victim": conflict["cpu_clocks"]})
    probes = defaultdict(list)
    active_probes = []
    for r in valid:
        if r["role"] in (3, 4):
            if r["op"] == 0:
                probes[r["place"], r["phase"], r["half"]].append(r)
            else:
                key = (r["place"], r["phase"], r["half"], r["op"], r["delay"])
                control = primary.get(key)
                if control is not None and match(r, control):
                    active_probes.append({"placement": r["placement"], "phase": r["phase"], "qword": r["qword"],
                                          "issue_clocks": r["cpu_issue_clocks"], "slot": r["tap"],
                                          "tap_clocks": r["tap_clocks"], "value": r["local_sample"],
                                          "fill_return_clocks": r["dependent_return_clocks"],
                                          "observer_cpu_delta_clocks": r["cpu_clocks"] - control["cpu_clocks"],
                                          "payload_word_matches": r["published_word"] == control["published_word"]})
    calibrations = []
    for (place, phase, half), samples in sorted(probes.items()):
        misses = [r["tap_clocks"][0] for r in samples if r.get("local_sample") == "guard"]
        arrivals = [r["tap_clocks"][1] for r in samples if r.get("local_sample") == "old"]
        busy = [r for r in samples if r["role"] == 4 and r["tap_value"] == 1]
        idle = [r for r in samples if r["role"] == 4 and r["tap_value"] == 0 and
                any(b["tap"] < r["tap"] for b in busy)]
        calibrations.append({"placement": PLACEMENTS[place], "phase": phase, "qword": HALVES[half],
                             "first_local_return_clocks": [max(misses, default=None), min(arrivals, default=None)],
                             "accepted_by_clocks": min((r["tap_clocks"][1] for r in busy), default=None),
                             "retirement_clocks": [max((r["tap_clocks"][0] for r in busy), default=None),
                                                   min((r["tap_clocks"][1] for r in idle), default=None)]})
    split = []
    for (place, phase, half, op, delay), a in primary.items():
        if half != 0 or op not in (2, 4):
            continue
        b = primary.get((place, phase, 1, op, delay))
        if b is not None and match(a, b) and a["victim_snapshot"] != b["victim_snapshot"]:
            split.append({"placement": PLACEMENTS[place], "phase": phase, "operation": OPERATIONS[op],
                          "issue_clocks": a["cpu_issue_clocks"], "first": a["victim_snapshot"],
                          "second": b["victim_snapshot"], "return_clocks": [a["dependent_return_clocks"],
                                                                           b["dependent_return_clocks"]]})
    return {"header": head, "rows": rows, "row_controls": geometry, "solo_probe_calibrations": calibrations,
            "active_local_observations": active_probes, "split_publication_observations": split}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = report(args.packet)
    head = data["header"]
    print(json.dumps(data, indent=2))
    if args.check and (head["flags"] or not head["count"] or head["count"] != head["expected"] or
                       any(r["flags"] for r in data["rows"])):
        parser.exit(1, "DVP1 did not pass its in-ROM checks\n")


if __name__ == "__main__":
    main()
