#!/usr/bin/env python3
"""Decode #1507 CWW1 and CWW2 command consumption and SP retirement."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdram_grant_order import HEADER, HEADER_NAMES, OLD, ROW, decode_row, intersect, offset

EXTRA = Struct(">31I")
PACKETS = {(0x43575731, 12, 1): "CWW1", (0x43575732, 13, 1): "CWW2"}
MODES = ("wide", "qword", "remote", "dry", "known-before", "same-page-disjoint", "remote-list")
KINDS = ("quiet", "pending", "head", "tail", "current", "sham", "status", "dram", "wr-len", "before-offer", "after-offer")
BASE, FILL, MIXED = 0xF801F801, 0x07C107C1, 0x003F003F
DISJOINT = ("remote", "same-page-disjoint", "remote-list")
PLACEMENT = ("wide", "same-page-disjoint", "remote-list", "dry")


def cohorts(row):
    return tuple(row[k] for k in ("visit", "split_bytes", "command_word", "swap", "mode", "planned_end"))


def colors(row):
    initial, written = (FILL, BASE) if row["swap"] else (BASE, FILL)
    return {initial: "initial", written: "written", MIXED: "mixed_opcode_and_payload"}


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing command-write header")
    h = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw), strict=True))
    packet = PACKETS.get((h["magic"], h["version"], h["ready"]))
    if packet is None:
        raise ValueError("Unexpected command-write header")
    row_size = ROW[11].size
    end = HEADER.size + h["expected"] * row_size
    if len(raw) != end + h["expected"] * EXTRA.size or h["complete"] > h["expected"]:
        raise ValueError("Unexpected command-write packet size")
    rows = []
    for seq, (words, extra) in enumerate(zip(ROW[11].iter_unpack(raw[HEADER.size:end]),
                                             EXTRA.iter_unpack(raw[end:]), strict=True), 1):
        if seq > h["complete"]:
            break
        r = decode_row(words, h["version"])
        writer, address, size, split, tail, swap, mode, kind = extra[:8]
        r.update(writer=writer, command_address=address, writer_bytes=size, split_bytes=split,
                 command_word="tail" if tail else "head", swap=swap, mode=MODES[mode], kind=KINDS[kind],
                 planned_end=r.pop("skew"))
        current, accepted_end, status, mi = extra[8:12]
        r["before_audit"] = dict(current=current, end=accepted_end, status=status, mi=mi)
        r["audit_offer"] = list(extra[12:14])
        r["initial"], r["written"], r["backing"] = (list(extra[i:i + 2]) for i in (14, 16, 18))
        r["color"], r["reference"], r["guard"], r["guard_next"] = extra[20:24]
        (tap_status, tap_dpc, retire_end, retire_current, retire_status, final_len, final_mem) = extra[24:]
        r.update(tap_status=tap_status, tap_dpc_status=tap_dpc, retire_end=retire_end, retire_current=retire_current,
                 retire_status=retire_status, final_wr_len=final_len, final_mem_addr=final_mem)
        r["audit_command"] = colors(r).get(r["color"], "unrecognized")
        r["marker_source"] = {"pending": "pending-snapshot", "before-offer": "before-offer",
                              "after-offer": "after-offer"}.get(r["kind"], "busy-clear")
        r["marker_from_release"] = offset(r["cause"], r["release"]) if r["cause"][1] else None
        r["marker_left_censored"] = r["cause"][0] == r["release"][0]
        r["retirement_before_offer"] = (retire_end == address and not retire_status & 0xc
                                         and mode != 3)
        both_at_offer = r["queue"] & 0xc == 0xc
        r["owner_pending"] = (kind == 1 and both_at_offer and r["local"] == OLD and tap_status & 0xc == 0xc
                              and (r["local_peer_current"], r["local_peer_end"]) == (address, address + 8))
        r["fetched_while_writer_busy"] = (kind == 1 and both_at_offer and r["local"] == 0x573F11FF
                                           and tap_status & 0xc == 4 and r["local_peer_current"] == address + 8)
        if packet == "CWW2":
            r["current_delta"] = None
            if r["kind"] == "current":
                r["current_delta"] = r["tap_value"] - address
            if kind == 1:
                r["current_delta"] = r["local_peer_current"] - address
                r["local_order"] = "end_status_dmem_current_sp_status"
                r["terminal_then_busy"] = r["current_delta"] == 8 and bool(tap_status & 4)
                r["writer_queued_after_current"] = r["terminal_then_busy"] and both_at_offer and tap_status & 0xc == 0xc
                r["writer_active_after_current"] = r["terminal_then_busy"] and r["fetched_while_writer_busy"]
        if kind in (2, 3):
            r["backing_value_class"] = {r["initial"][1]: "initial", r["written"][1]: "written"}.get(
                r["tap_value"], "unrecognized")
        rows.append(r)
    return dict(**h, packet=packet, sha256=sha256(raw).hexdigest(), rows=rows)


def functional(report):
    issues = []
    if report["failed"] or report["complete"] != report["expected"]:
        issues.append(["guest", report["failed"], report["complete"], report["expected"]])
    placement = report["packet"] == "CWW2"
    if placement and report["expected"] != 808:
        issues.append(["placement_matrix_size", report["expected"]])
    keys = set()
    for i, r in enumerate(report["rows"], 1):
        sequence = r["sequence"]
        key = cohorts(r) + (r["kind"], r["local_delay"], r["planned_tap"])
        if sequence != i or key in keys:
            issues.append(["sequence_or_key", sequence])
        keys.add(key)
        if r["failed"] or r["errors"] or r["ack"] & 0x21:
            issues.append(["row", sequence, r["failed"], r["errors"]])
        address = r["command_address"]
        target = 168 if r["command_word"] == "tail" else 0
        start = report["arena"] + report["dp_offset"] - r["split_bytes"]
        mode = r["mode"]
        writer = start + (target if mode == "qword" else report["remote"] - report["arena"] if mode == "remote" else 0)
        command = start + target
        if mode == "same-page-disjoint":
            command += 0x200 if target else -0x200
        elif mode == "remote-list":
            command += report["remote"] - report["arena"]
        post = r["before_audit"]
        if ((address, r["writer"]) != (command, writer) or r["split_bytes"] not in (48, 128)
                or (post["current"], post["end"], post["mi"] & 0x20) != (address + 8, address + 8, 0)
                or r["dp_current"] != address + 80 or r["reference"] != 0xffff1235
                or (r["guard"], r["guard_next"]) != (0xbdefbdef, 0xbdefbdef)):
            issues.append(["address_or_audit", sequence])
        if r["writer_bytes"] and (r["sp_dram"] != writer + r["writer_bytes"] or r["final_wr_len"] != 0xff8
                                  or r["final_mem_addr"] != 0xd00 + r["writer_bytes"] +
                                     (target if mode == "qword" else 0)):
            issues.append(["writer_terminal", sequence])
        original_backing = mode in DISJOINT or mode == "dry"
        initial_command = original_backing or mode == "known-before"
        if (r["backing"] != r["initial" if original_backing else "written"]
                or initial_command and r["audit_command"] != "initial"
                or mode == "known-before" and r["local_peer_current"] != address + 8
                or not initial_command and r["planned_end"] == 412 and r["audit_command"] != "written"):
            issues.append(["known_order_or_backing", sequence])
        if r["planned_end"] == 412 and not r["retirement_before_offer"]:
            issues.append(["late_offer_without_retirement_witness", sequence])
        if r.get("backing_value_class") == "unrecognized":
            issues.append(["unknown_backing_read", sequence])
        if placement:
            if r["writer_bytes"] != (0 if mode == "dry" else 176):
                issues.append(["placement_writer_length", sequence])
            if mode in DISJOINT and writer <= address < writer + r["writer_bytes"]:
                issues.append(["placement_overlap", sequence])
            if r["kind"] in ("current", "pending") and r["current_delta"] not in (0, 8):
                issues.append(["early_current", sequence])
            if r["kind"] == "pending" and (r["local_peer_end"] != address + 8
                    or r["tap_status"] == 0xffffffff or r["local"] not in (OLD, 0x573F11FF)):
                issues.append(["local_order_witness", sequence])
    return issues


def first_end(row):
    return offset(row["issue"], row["release"])


def placement_pairs(report):
    """Join equal writer, phase and observer treatments to the overlapping arm."""
    if report["packet"] != "CWW2":
        return []
    matrix = defaultdict(dict)
    for r in report["rows"]:
        if r["mode"] in PLACEMENT:
            key = (r["visit"], r["split_bytes"], r["command_word"], r["swap"], r["planned_end"],
                   r["kind"], r["planned_tap"], r["local_delay"])
            matrix[key][r["mode"]] = r
    pairs = []
    for key, rows in sorted(matrix.items()):
        a = rows.get("wide")
        if a is None:
            continue
        for mode in PLACEMENT[1:]:
            b = rows.get(mode)
            if b is None:
                continue
            a_obs = a["tap_age"] or a["marker_from_release"]
            b_obs = b["tap_age"] or b["marker_from_release"]
            pairs.append(dict(
                key=key, mode=mode, sequences=[a["sequence"], b["sequence"]],
                writer=a["writer"], command=[a["command_address"], b["command_address"]],
                end_openings=[first_end(a), first_end(b)],
                end_match=intersect(first_end(a), first_end(b)),
                beam_match=a["beam"] == b["beam"], ri_match=a["ri"] == b["ri"],
                release_from_incumbent_offer=[offset(r["release"], r["block"]) for r in (a, b)],
                observer_openings=[a_obs, b_obs],
                observer_match=intersect(a_obs, b_obs) if a_obs and b_obs else None,
                observer_left_censored=[bool(not r["tap"] and r["marker_left_censored"]) for r in (a, b)],
                current=[a["current_delta"], b["current_delta"]],
                local_status=[r["tap_status"] if r["kind"] == "pending" else None for r in (a, b)],
                terminal_then_busy=[r.get("terminal_then_busy") for r in (a, b)],
                writer_queued_after_current=[r.get("writer_queued_after_current") for r in (a, b)],
                writer_active_after_current=[r.get("writer_active_after_current") for r in (a, b)],
            ))
    return pairs


def summarize(report):
    matrix = defaultdict(list)
    for r in report["rows"]:
        matrix[cohorts(r)].append(r)
    cases = []
    for key, rows in sorted(matrix.items()):
        quiet = next((r for r in rows if r["kind"] == "quiet"), None)
        pending = [r["sequence"] for r in rows if r["owner_pending"]]
        active = [r["sequence"] for r in rows if r["fetched_while_writer_busy"]]
        cuts = []
        for r in rows:
            if not r["tap"]:
                continue
            cuts.append(dict(sequence=r["sequence"], kind=r["kind"], planned=r["planned_tap"], actual=r["tap_age"],
                             value=r["tap_value"], value_class=r.get("backing_value_class"),
                             end_match=bool(quiet and intersect(first_end(quiet), first_end(r))),
                             command=r["audit_command"], marker=r["marker_from_release"]))
        cases.append(dict(key=key, quiet_command=quiet["audit_command"] if quiet else None,
                          ended_during_writer=active, pending_samples=pending, cuts=cuts))
    tally = Counter((r["mode"], r["planned_end"], r["command_word"], r["kind"], r["audit_command"])
                    for r in report["rows"])
    return dict(**{k: v for k, v in report.items() if k != "rows"}, issues=functional(report), cases=cases,
                placements=placement_pairs(report),
                outcomes=[dict(key=k, count=n) for k, n in sorted(tally.items())])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(summarize(report) if args.summary else report, indent=2))
    return bool(args.check and functional(report))


if __name__ == "__main__":
    raise SystemExit(main())
