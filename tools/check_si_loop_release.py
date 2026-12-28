#!/usr/bin/env python3
"""Decode the SLR1 direct data-word store, SI polling and reply visits."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s27I")
ROW = Struct(">38I")
KINDS = ("reply21", "reply22", "reply23", "reply64", "no-store", "fixed4", "no-poll", "first-tap")
CPU_FIELDS = (
    "edge_lo", "edge_hi", "bank", "ref_first", "ref_middle", "ref_last", "marker",
    "offer", "after_offer", "idle", "reply_open", "reply_close", "last_status",
    "poll_steps", "value", "worker", "train", "target_age", "stagger", "tag", "old",
)
GUARD_FIELDS = (
    "place", "history", "launch", "arm", "nops", "failed", "ri_before", "ri_after",
    "status_before", "mi_before", "done_status", "mi_open", "mi_close", "done_mi",
    "ack_status", "ack_mi", "bad_words",
)


def age(end, start):
    return (end - start) & 0xffffffff


def decode(packet):
    mailbox = None
    if packet.startswith(b"ASMB"):
        mailbox, packet = decode_mailbox(packet)
    (magic, version, parameter, origin, count, flags, elapsed, offer_pc, poll_pc,
     reply_pc, tag, starting_status, *saved) = HEADER.unpack_from(packet)
    if (magic != b"SLR1" or version not in (1, 2) or parameter not in (0, 1)
            or not 0 <= count <= 96 or len(packet) != HEADER.size + count * ROW.size
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4059, parameter, 0)):
        raise ValueError("Invalid SLR1 packet")
    rows = []
    for fields in ROW.iter_unpack(packet[HEADER.size:]):
        r = dict(zip(GUARD_FIELDS + CPU_FIELDS, fields))
        r["code"] = ("cached", "imem")[r["place"]]
        r["kind"] = KINDS[r["arm"]]
        r["offer_age"] = age(r["offer"], r["ref_first"])
        r["after_offer_age"] = age(r["after_offer"], r["ref_first"])
        r["idle_age"] = age(r["idle"], r["ref_first"])
        r["read_open_age"] = age(r["reply_open"], r["ref_first"])
        r["read_close_age"] = age(r["reply_close"], r["ref_first"])
        r["idle_to_reply"] = age(r["reply_close"], r["idle"])
        r["poll_tail"] = age(r["idle"], r["after_offer"])
        r["bank_to_offer"] = [age(r["offer"], r["edge_hi"]), age(r["offer"], r["edge_lo"])]
        half = age(r["ref_middle"], r["ref_first"]) - 1
        r["reference_phase"] = (2 * age(r["ref_first"], origin) + half) % 6 if half in (0, 1) else None
        r["offer_residue"] = age(r["offer"], origin) % 3
        rows.append(r)
    return dict(version=version, parameter=parameter, origin=origin, count=count, flags=flags,
                elapsed=elapsed, offer_pc=offer_pc, poll_pc=poll_pc, reply_pc=reply_pc,
                tag=tag, starting_status=starting_status, saved=saved,
                result=mailbox["result"] if mailbox else None, rows=rows)


def check(packet):
    if packet["flags"] or packet["count"] != 96:
        raise ValueError(f"SLR1 flags {packet['flags']:#x}, {packet['count']} visits")
    observed = set()
    idle = {(r["code"], r["history"], r["launch"]): r for r in packet["rows"] if r["kind"] == "no-store"}
    for r in packet["rows"]:
        key = (r["code"], r["history"], r["launch"], r["kind"])
        expected = packet["saved"][1] if r["kind"] in ("no-store", "fixed4", "first-tap") else packet["tag"]
        if (key in observed or r["failed"] or r["value"] != expected
                or r["marker"] != packet["saved"][2] or r["reference_phase"] is None
                or r["bad_words"] or r["ack_mi"] & 2 or r["ack_status"] & 0x1003):
            raise ValueError(f"SLR1 guard failed in {key}")
        observed.add(key)
        if packet["version"] == 2 and (r["arm"] <= 3 or r["kind"] == "fixed4"):
            control = idle[key[:3]]
            if any(r[k] != control[k] for k in ("reference_phase", "offer_age", "offer_residue")):
                raise ValueError(f"SLR1 opening differs from idle control in {key}")
            clocks = 141 if r["code"] == "imem" else 27
            count_delta = r["poll_tail"] - control["poll_tail"]
            expected_clocks = clocks * (r["poll_steps"] - 1)
            error = 2 * count_delta - expected_clocks
            limit = 1 if r["kind"] == "fixed4" else 4
            if abs(error) > limit:
                raise ValueError(f"SLR1 polling cadence in {key}, residual {error:+} CPU clocks")
    verdict = packet["result"]
    passing = verdict == [1, 0, 0, 0] if packet["version"] == 1 else (
        verdict and verdict[0] == 8 and verdict[2] <= verdict[1] <= verdict[3])
    if not passing:
        raise ValueError(f"SLR1 requires a passing mailbox verdict, got {verdict}")


def show(packet):
    print(f"## Selector {packet['parameter']}, ROM result {packet['result']}")
    print()
    print("| Code | Target age | Launch slots | Arm | Store bracket from marker | Poll count | Status |"
          " Last status return marker | Reply open–close | Idle to reply close | Raw MI | Reference phase | Flags |")
    print("| --- | ---: | ---: | --- | --- | ---: | --- | ---: | --- | ---: | --- | ---: | ---: |")
    for r in packet["rows"]:
        polls = 0 if r["kind"] == "no-poll" else r["poll_steps"]
        print(f"| {r['code']} | {r['history']} | {r['launch']} | {r['kind']} |"
              f" {r['offer_age']}–{r['after_offer_age']} | {polls} | {r['last_status']:#x} |"
              f" {r['idle_age']} | {r['read_open_age']}–{r['read_close_age']} |"
              f" {r['idle_to_reply']} | {r['done_mi']:#x} | {r['reference_phase']} | {r['failed']:#x} |")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--table", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    if args.table:
        show(packet)
    else:
        print(json.dumps(packet, indent=2))
    if args.check:
        check(packet)


if __name__ == "__main__":
    main()
