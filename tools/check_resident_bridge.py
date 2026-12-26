#!/usr/bin/env python3
"""Decode the RBI1 resident-to-bridge load captures."""

import argparse
from itertools import product
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
else:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

TEST = 4005
PORTS = ("RI_REFRESH", "MI_VERSION", "VI_CURRENT", "open RDRAM")
ARMS = ("ALU/LW", "LW/LW", "LW/LW base", "LW/LW WAW", "LD/LW", "LW/LD", "LD/LD")
HEADER = Struct(">4s19I")
ROW = Struct(">12IQ10I7Q2I")
BRANCH_ROW = Struct(">31I")
BRANCH_PORTS = ("RI_REFRESH", "MI_VERSION", "VI_CONTROL", "open RDRAM",
                "PI_STATUS", "SI_STATUS", "SP_STATUS", "DPC_STATUS")
BRANCH_COMPACT = (0, 7, 39, 55)
BRANCH_COMPACT_RI = (1, 2, 3, 23, 16)
BRANCH_PORT_ADDRESS = (0xa4700010, 0xa4300004, 0xa4400000, 0xa01be140,
                       0xa4600010, 0xa4800018, 0xa4040010, 0xa410000c)
BRANCH_FIELDS = """port arm phase flags clocks ri_before ri_after after edge_lo edge_hi window target
                   port_address origin expected compare stale open0 open1 open2 close0 close1 close2
                   value consumed prime path tag0 tag1 tag2 tag3""".split()
HEAD_FIELDS = """magic version stride parameter count flags origin entry bridge source
                 ri_initial ri_final vi_current mi_version busy_before busy_after elapsed
                 tag_lo tag_hi reserved""".split()
ROW_FIELDS = """port arm gap independent phase flags ri_before ri_after edge_lo edge_hi window
                resident_word expected use base origin turns epoch prime d_before d_after
                i_before i_after stamp0 stamp1 stamp2 stamp3 value pointer mismatch
                consumed final_base""".split()


def visit_order(parameter):
    pairs = list(product(range(len(PORTS)), range(4)))
    if parameter:
        pairs += [(3, arm) for arm in range(4, len(ARMS))]
    variants = (0, 1) if parameter else (0,)
    turns = (1, 2, 4) if parameter else (1,)
    order = [(port, arm, gap, independent, phase, n)
             for port, arm in pairs for gap, independent, n, phase in
             product(variants, variants, turns, range(6))]
    return order[::-1] if parameter == 2 else order


def branch_order(parameter, version):
    if version == 1 or parameter in (1, 2):
        return []
    if parameter == 0:
        return [*product(range(4), BRANCH_COMPACT, range(6)), *product((0,), BRANCH_COMPACT_RI, range(6))]
    arms = range(68)
    ports = range(4, 8) if parameter in (5, 6) else range(4)
    order = list(product(ports, arms, range(6)))
    return order[::-1] if parameter in (4, 6) else order


def describe_branch(arm):
    if arm < 4:
        return dict(consumer=("SRL", "independent SRL", "SRL + NOP", "SRL + SYNC")[arm])
    bits = arm - 4
    mode = ("dependent", "spacer", "independent", "destination zero")[bits >> 4]
    return dict(consumer=mode, branch="BNE" if bits & 2 else "BEQ",
                taken=bool(bits & 1), loaded_side="rt" if bits & 4 else "rs",
                target_line="next" if bits & 8 else "same")


def return_delta(arm):
    if arm < 4:
        return (0, -1, 1, 1)[arm]
    return int(((arm - 4) & 48) < 32)


def branch_visit(raw, expected, packet):
    r = dict(zip(BRANCH_FIELDS, raw, strict=True))
    if (r["port"], r["arm"], r["phase"]) != expected or r["port_address"] != BRANCH_PORT_ADDRESS[r["port"]]:
        raise ValueError(f"invalid RBI1 branch visit for {expected}")
    r["port_name"] = BRANCH_PORTS[r["port"]]
    r.update(describe_branch(r["arm"]))
    r["open_half"] = ((r["open1"] - r["open0"]) & 0xffffffff) - 1
    r["close_half"] = ((r["close1"] - r["close0"]) & 0xffffffff) - 1
    r["issue_phase"] = (r["phase"] + 1) % 6
    phase = 2 * (((r["open2"] - r["origin"]) & 0xffffffff) % 3) + r["open_half"]
    duration = 2 * ((r["close0"] - r["open2"]) & 0xffffffff) + r["close_half"] - r["open_half"]
    r["phase_ok"] = (r["origin"] == packet["origin"] and phase == r["phase"] and
                     r["open_half"] in (0, 1) and r["close_half"] in (0, 1) and
                     ((r["open2"] - r["open0"]) & 0xffffffff) == 4 and
                     ((r["close2"] - r["close0"]) & 0xffffffff) == 3 and
                     duration == r["clocks"] and r["path"] == 1)
    bits = r["arm"] - 4 if r["arm"] >= 4 else 0
    discard = (bits & 48) == 48
    result = r["stale"] if discard else r["expected"]
    target = 0
    if r["arm"] >= 4:
        target = packet["entry"] + 0x1c0 + (32 if bits & 8 else 24)
        taken = ((0 if discard else r["expected"]) == r["compare"]) != bool(bits & 2)
        branch_ok = taken == r["taken"]
    else:
        branch_ok = True
    consumed = 0 if r["arm"] >= 4 else r["expected"] >> 16
    tag = (((packet["entry"] + 0x1c0) & 0x1ffff000) >> 4) | 0x80
    r["fixture_ok"] = (branch_ok and r["target"] == target and r["ri_before"] == r["ri_after"]
                       and not (r["ri_before"] & 0x20000) and r["value"] == result
                       and r["after"] == r["expected"] and r["consumed"] == consumed
                       and r["prime"] == 0x68abf321
                       and all(r[f"tag{i}"] & 0x0fffffc0 == tag for i in range(4)))
    return r


def unpack_turn(epoch, origin, packed):
    offsets = [(packed >> shift) & 0xffff for shift in (48, 32, 16, 0)]
    start, start_next, end, end_next = [(epoch + stamp) & 0xffffffff for stamp in offsets]
    open_half = offsets[1] - offsets[0] - 1
    close_half = offsets[3] - offsets[2] - 1
    opening = 2 * offsets[0] + open_half
    closing = 2 * offsets[2] + close_half
    phase = (2 * ((start - origin) & 0xffffffff) + open_half) % 6
    return dict(open_count=start, open_next=start_next, close_count=end, close_next=end_next,
                opening=opening, closing=closing, open_half=open_half, close_half=close_half,
                phase=phase, clocks=closing - opening)


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
        if (mailbox["status"], mailbox["id"], mailbox["raw_magic"]) != (0, TEST, "RBI1"):
            raise ValueError("expected an RBI1 mailbox")
    if len(blob) < HEADER.size:
        raise ValueError("truncated RBI1 header")
    packet = dict(zip(HEAD_FIELDS, HEADER.unpack_from(blob), strict=True))
    parameter, version = packet["parameter"], packet["version"]
    order = visit_order(parameter) if parameter <= 2 else []
    branches = branch_order(parameter, version)
    branch_count = packet["reserved"]
    old_end = HEADER.size + packet["count"] * ROW.size
    if (packet["magic"] != b"RBI1" or version not in (1, 2) or packet["stride"] != ROW.size
            or parameter > (2 if version == 1 else 6) or packet["count"] > len(order)
            or branch_count > len(branches) or len(blob) != old_end + branch_count * BRANCH_ROW.size
            or (mailbox is not None and mailbox["parameter"] != packet["parameter"])):
        raise ValueError("invalid RBI1 geometry")
    packet.update(magic="RBI1", mailbox=mailbox, expected_rows=len(order), rows=[],
                  branch_count=branch_count, expected_branches=len(branches))
    for expected, raw in zip(order[:packet["count"]], ROW.iter_unpack(blob[HEADER.size:old_end]), strict=True):
        row = dict(zip(ROW_FIELDS, raw, strict=True))
        actual = tuple(row[key] for key in ("port", "arm", "gap", "independent", "phase", "turns"))
        if actual != expected:
            raise ValueError(f"invalid RBI1 visit {len(packet['rows'])}: {actual}, expected {expected}")
        row["port_name"], row["arm_name"] = PORTS[row["port"]], ARMS[row["arm"]]
        row["samples"] = []
        prior = None
        for i in range(row["turns"]):
            turn = unpack_turn(row["epoch"], row["origin"], row[f"stamp{i}"])
            turn["prior_phase"] = prior["phase"] if prior else None
            turn["transfer"] = turn["opening"] - prior["closing"] if prior else None
            turn["prior_slot_phase"] = (turn["phase"] + 5 - row["gap"]) % 6
            turn["bridge_slot_phase"] = turn["phase"]
            row["samples"].append(turn)
            prior = turn
        row["ring_clocks"] = prior["closing"] - row["samples"][0]["opening"]
        packet["rows"].append(row)
    packet["branches"] = [branch_visit(raw, expected, packet) for expected, raw in
                          zip(branches[:branch_count], BRANCH_ROW.iter_unpack(blob[old_end:]), strict=True)]
    srl = {(r["port"], r["phase"]): r["clocks"] for r in packet["branches"] if r["arm"] == 0}
    for r in packet["branches"]:
        reference = srl.get((r["port"], r["phase"]))
        r["srl_delta"] = None if reference is None else r["clocks"] - reference
        r["timing_ok"] = r["srl_delta"] == return_delta(r["arm"])
    return packet


def summarize(packet):
    print(f"{packet['count']}/{packet['expected_rows']} visits, flags {packet['flags']:#x}, "
          f"{packet['elapsed'] / 46875:.2f} ms")
    print("Port | Preceding/bridge operation | Spacer | Consumer | CPU clocks by opening phase 0–5")
    for port, arm, gap, independent in sorted({
            (r["port"], r["arm"], r["gap"], r["independent"]) for r in packet["rows"]}):
        cells = [set() for _ in range(6)]
        for row in packet["rows"]:
            if (row["port"], row["arm"], row["gap"], row["independent"]) != (port, arm, gap, independent):
                continue
            for turn in row["samples"]:
                cells[turn["phase"]].add(turn["clocks"])
        clocks = " ".join("/".join(map(str, sorted(cell))) or "-" for cell in cells)
        print(f"{PORTS[port]} | {ARMS[arm]} | {gap} | {'ALU' if independent else 'SRL'} | {clocks}")
    if packet["expected_branches"]:
        branches = packet["branches"]
        print(f"{packet['branch_count']}/{packet['expected_branches']} return-branch visits")
        print("Port | SRL clocks by phase 0–5 | Adjacent BNE taken clocks by phase 0–5")
        for p in sorted({r["port"] for r in branches}):
            def clocks(arm):
                cells = {r["phase"]: r["clocks"] for r in branches if r["port"] == p and r["arm"] == arm}
                return " ".join(str(cells.get(phase, "-")) for phase in range(6))
            print(f"{BRANCH_PORTS[p]} | {clocks(0)} | {clocks(7)}")


def passed(packet):
    if (packet["count"] != packet["expected_rows"] or packet["flags"] or
            any(row["flags"] for row in packet["rows"]) or packet["branch_count"] != packet["expected_branches"]
            or any(row["flags"] or not row["phase_ok"] or not row["fixture_ok"] or not row["timing_ok"]
                   for row in packet["branches"])):
        return False
    if packet["mailbox"] is None:
        return True
    kind, observed, lower, upper = packet["mailbox"]["result"]
    return kind == 8 and observed == lower == upper


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    summarize(packet)
    if args.json:
        args.json.write_text(json.dumps(packet, indent=2) + "\n")
    if args.check and not passed(packet):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
