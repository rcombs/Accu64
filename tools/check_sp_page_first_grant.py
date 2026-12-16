#!/usr/bin/env python3
"""Decode one-shot cursor, local-word and BUSY observations after a prior SP read."""

import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared
from check_sp_instruction_miss import elapsed
from check_sp_two_load_prime import ENTRY as WORK, TRANSFERS, VI, decode_row
from scope_mailbox import decode as decode_mailbox

ID = 1538
MAGIC = 0x50464731
MODES = ("cursor", "local", "busy", "uncached_lw", "sham")
PAGES = ("same", "adjacent")
HEADER = (
    "magic version expected completed flags stride per_visit cuts128 cuts320 code code_bytes live i_first i_last "
    "release tap second_pc source same_page next_page local tap_word primer_local primer_lead rsp_start rsp_offer "
    "rsp_break line age parked prime_cpu warm_data"
).split()
PRIMER = "address offer_lo offer_hi busy_lo busy_hi idle_lo idle_hi cursor".split()
HEAD = Struct(f">{len(HEADER) + len(VI)}I")
ROW = Struct(f">{WORK.size // 4 + len(PRIMER) + 2}I")


def annotate(row, packet):
    p = row["prior"]
    release = row["release_lo"], row["release_hi"]
    beam = row["edge_lo"], row["edge_hi"]
    row["release_from_beam"] = interval(*release, *beam)
    row["opening"] = interval(row["prime_lo"], row["prime_lo"], *release)
    row["access"] = interval(row["prime_lo"], row["prime_hi"], *release)
    row["access_count"] = elapsed(row["prime_hi"], row["prime_lo"])
    row["primer_offer"] = interval(p["offer_lo"], p["offer_hi"], *release)
    row["primer_idle"] = interval(p["busy_lo"] or p["offer_lo"], p["idle_hi"], *release)
    if row["cause"] & 0x400:
        row["irq"] = interval(row["negative_lo"] or row["release_lo"], row["positive_hi"], *release)
    value = row["prime_value"]
    if row["observer"] == "cursor":
        row["cursor_bytes"] = None if value == p["cursor"] else value - packet["source"]
    elif row["observer"] == "local":
        row["local_new"] = value == 0x367e194d


def matched_taps(rows):
    index = {(r["visit"], r["slots"], r["transfer"], r["mode"], r["page"]): r for r in rows
             if not r["flags"] and "opening" in r}
    for key, same in index.items():
        if same["page"]:
            continue
        other = index.get((*key[:-1], 1))
        if other is None:
            continue
        release = shared(same["release_from_beam"], other["release_from_beam"])
        sample = shared(same["opening"], other["opening"])
        yield dict(
            visit=same["visit"], phase=same["phase"], slots=same["slots"], transfer=same["transfer_name"],
            observer=same["observer"], same=same["sequence"], adjacent=other["sequence"],
            release_overlap=release, opening_overlap=sample, same_beam=same["beam"] == other["beam"],
            same_ri=same["ri_before"] == other["ri_before"],
            primer_overlap=shared(same["primer_idle"], other["primer_idle"]),
            access_count=other["access_count"] - same["access_count"],
            busy_polls=other["busy_polls"] - same["busy_polls"],
            irq=delta(other["irq"], same["irq"]) if "irq" in same and "irq" in other else None,
        )


def transitions(rows):
    groups = defaultdict(list)
    for r in rows:
        if not r["flags"] and "opening" in r:
            groups[r["visit"], r["transfer"], r["page"], r["phase"], r["observer"]].append(r)
    for (visit, transfer, page, phase, observer), visits in groups.items():
        if observer == "cursor":
            edges = (
                ("descriptor", lambda r: r["cursor_bytes"] is not None),
                ("first_advance", lambda r: r["cursor_bytes"] is not None and r["cursor_bytes"] > 0),
            )
        elif observer == "local":
            edges = (("first_word", lambda r: r["local_new"]),)
        elif observer == "busy":
            # Before offer BUSY is also clear. Keep the clear samples that
            # follow an observed BUSY issue in the same one-shot schedule.
            first = min((r["slots"] for r in visits if r["prime_value"]), default=None)
            if first is None:
                continue
            visits = [r for r in visits if r["slots"] >= first]
            edges = (("busy_clear", lambda r: r["prime_value"] == 0),)
        else:
            continue
        for edge, changed in edges:
            before = max((r for r in visits if not changed(r)), key=lambda r: r["access"][0], default=None)
            after = min((r for r in visits if changed(r)), key=lambda r: r["access"][1], default=None)
            lo = before["access"][0] if before else None
            hi = after["access"][1] if after else None
            yield dict(visit=visit, transfer=TRANSFERS[transfer], page=PAGES[page], phase=phase, edge=edge,
                       bracket=[lo, hi], consistent=lo is None or hi is None or lo <= hi,
                       before=before["sequence"] if before else None, after=after["sequence"] if after else None,
                       before_issue=before["opening"] if before else None, after_issue=after["opening"] if after else None,
                       after_return=interval(after["prime_hi"], after["prime_hi"],
                                             after["release_lo"], after["release_hi"]) if after else None,
                       equal_ri=bool(before and after and before["ri_before"] == after["ri_before"]))


def decode(raw):
    if raw.startswith(b"ASMB"):
        mail, raw = decode_mailbox(raw)
        if (mail["id"], mail["parameter"], mail["status"], mail["raw_magic"]) != (ID, 0, 0, "PFG1"):
            raise ValueError("expected a #1538 PFG1 mailbox")
    if len(raw) < HEAD.size:
        raise ValueError("short PFG1 header")
    fields = HEAD.unpack_from(raw)
    packet = dict(zip(HEADER, fields[:len(HEADER)], strict=True))
    packet["vi"] = dict(zip(VI, fields[len(HEADER):], strict=True))
    if (packet["magic"], packet["version"], packet["stride"], packet["per_visit"], packet["expected"]) != (
            MAGIC, 1, ROW.size, 4 * (packet["cuts128"] + packet["cuts320"]), 2 * packet["per_visit"]):
        raise ValueError("unexpected PFG1 packet layout")
    if packet["completed"] > packet["expected"] or len(raw) != HEAD.size + packet["completed"] * ROW.size:
        raise ValueError("PFG1 length disagrees with completed count")
    rows, schedule = [], {}
    for sequence, words in enumerate(ROW.iter_unpack(raw[HEAD.size:]), 1):
        n = WORK.size // 4
        row = decode_row(words[:n])
        row["prior"] = dict(zip(PRIMER, words[n:-2], strict=True))
        page, phase = words[-2:]
        visit, arm = divmod(sequence - 1, packet["per_visit"])
        if visit:
            arm = packet["per_visit"] - 1 - arm
        cut = arm // 4
        lane = (row["mode"], row["slots"] - phase)
        if (row["visit"], row["transfer"], page, phase, row["slots"] & 1) != (
                visit, 1 + (cut >= packet["cuts128"]), arm // 2 % 2, arm & 1, phase):
            raise ValueError(f"unexpected PFG1 reciprocal order at row {sequence}")
        if not 0 <= row["mode"] < len(MODES) or lane != schedule.setdefault(cut, lane):
            raise ValueError(f"unmatched PFG1 observer position at row {sequence}")
        row.update(sequence=sequence, page=page, page_name=PAGES[page], phase=phase,
                   transfer_name=TRANSFERS[row["transfer"]], observer=MODES[row["mode"]])
        if row["release_hi"]:
            annotate(row, packet)
        rows.append(row)
    packet.update(rows=rows, matched_taps=list(matched_taps(rows)), transitions=list(transitions(rows)),
                  sha256=sha256(raw).hexdigest())
    return packet


def check(packet):
    if packet["flags"] or packet["completed"] != packet["expected"] or any(r["flags"] for r in packet["rows"]):
        raise ValueError(f"PFG1 guest result {packet['completed']}/{packet['expected']}, flags {packet['flags']:#x}")
    fields = ("source", "same_page", "next_page", "local", "tap_word", "code", "live", "release", "tap", "second_pc",
              "rsp_start", "rsp_offer", "rsp_break", "line", "age", "prime_cpu", "warm_data")
    if tuple(packet[k] for k in fields) != (
        0x460000, 0x460700, 0x460f00, 0x400, 0x400, 0x801ea000, 0x801eb000, 0x801ea154, 0x801ea4cc,
        0x801ea4e8, 0x500, 0x5d8, 0xb0c, 192, 1152, 0x440180, 0x422800
    ):
        raise ValueError("PFG1 fixed placement differs")
    if packet["vi"]["h_start"] or not packet["vi"]["control"]:
        raise ValueError("PFG1 expected closed configured scanout")
    for r in packet["rows"]:
        prior = packet["next_page"] if r["page"] else packet["same_page"]
        if (r["prior"]["address"], r["prior"]["cursor"]) != (prior, prior + 8) or r["guards"] or r["i_missing"]:
            raise ValueError(f"PFG1 witness mismatch at row {r['sequence']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    args = parser.parse_args()
    try:
        packet = decode(args.packet.read_bytes())
        print(json.dumps(packet, indent=2))
        check(packet)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
