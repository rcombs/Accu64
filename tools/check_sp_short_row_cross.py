#!/usr/bin/env python3
"""Decode SRC1 fixed-device CPU/SP row controls and independent solo contrasts."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct

from check_sp_short_packet import (
    BANK, CLOCK_KEYS, DEVICE_KEYS, HEADER, HEADER_KEYS, SP_KEYS, cpu_open,
    delta, difference, duration, fields, intersect, retirement,
)
from scope_mailbox import decode as mailbox

ROW = Struct(">69I")
HISTORIES = ("warm", "sp-displaced", "cpu-displaced")
ROLES = ("cpu-only", "sp-only", "joint", "marker")
PHASES = (40, 88, 92, 94, 98, 140)
MARKS = (64, 72, 76, 84)
TAPS = (16, 22)
VISITS = len(PHASES) * len(HISTORIES) * 3 + len(MARKS) + 2 * len(HISTORIES) * len(TAPS) * 2
SIG0 = 0x80


def expected_row(index):
    visit, ordinal = divmod(index, VISITS)
    if visit:
        ordinal = VISITS - 1 - ordinal
    primary = len(PHASES) * len(HISTORIES) * 3
    if ordinal < primary:
        group, role = divmod(ordinal, 3)
        phase, history = divmod(group, len(HISTORIES))
        return visit, PHASES[phase], history, role, 0
    if ordinal < primary + len(MARKS):
        return visit, MARKS[ordinal - primary], 0, 3, 0
    group, role = divmod(ordinal - primary - len(MARKS), 2)
    cut, position = divmod(group, len(TAPS) * len(HISTORIES))
    tap, history = divmod(position, len(HISTORIES))
    return visit, 92 + 2 * cut, history, 1 + role, TAPS[tap]


def decode(data):
    if data[:4] == b"ASMB":
        receipt, data = mailbox(data)
        if (receipt["status"], receipt["id"], receipt["parameter"]) != (0, 1596, 2):
            raise ValueError("Expected the #1596 parameter 2 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SRC1 header")
    magic, *head = HEADER.unpack_from(data)
    result = fields(HEADER_KEYS, head[:27])
    if ((magic, result["version"], result["stride"], result["expected"]) != (b"SRC1", 1, ROW.size, VISITS * 2)
            or result["complete"] > result["expected"] or len(data) != HEADER.size + result["complete"] * ROW.size):
        raise ValueError("Invalid SRC1 packet shape")
    result["sha256"] = sha256(data).hexdigest()
    result["devices"] = [fields(DEVICE_KEYS, head[27:34]), fields(DEVICE_KEYS, head[34:41])]
    result["source"] = 0x722840
    rows = []
    for index, raw in enumerate(ROW.iter_unpack(data[HEADER.size:])):
        visit, place, _, slots, mode, cache_state, flags, ri_before, ri_after = raw[:9]
        history, role, tap, word, lo, hi, ri_lo, ri_hi, sp_prime_hi, sp_prime_lo, cpu_prime_lo = raw[58:]
        if (visit, slots, history, role, tap) != expected_row(index) or (place, cache_state) != (1, 1):
            raise ValueError(f"Unexpected SRC1 row selectors at {index}")
        row = dict(visit=visit, slots=slots, history=HISTORIES[history], role=ROLES[role],
                         mode=mode, tap=tap, word=word, flags=flags,
                         ri_before=ri_before, ri_after=ri_after,
                         before=fields(SP_KEYS, raw[9:15]), after=fields(SP_KEYS, raw[15:21]),
                         pending=raw[21], ack=raw[22], mi=raw[23:25], polls=raw[25], dpc=raw[26:30],
                         clock=fields(CLOCK_KEYS, raw[30:54]),
                         prime=fields(("lo", "hi", "source", "demand"), raw[54:58]),
                         bank_edge=[lo, hi], bank_words=[ri_lo, ri_hi], sp_prime_hi=sp_prime_hi, sp_prime_lo=sp_prime_lo, cpu_prime_lo=cpu_prime_lo)
        if not flags:
            # SGI RSP Programmer's Guide chapter 2. The worker can issue
            # one scalar per RCP cycle, at three CPU clocks per two RCP
            # cycles. Local sample bounds leave external service open.
            offer = (result["offer"] - result["sp_start"]) // 4
            if tap:
                tail = (result["sp_break"] - result["offer"]) // 4 - tap
                row["local_word_age"] = [(offer + tap) * 3 // 4,
                                         retirement(row)[1] - tail * 3 // 4 + 1]
            elif row["polls"]:
                row["last_busy_earliest"] = (offer + 1 + 5 * (row["polls"] - 1)) * 3 // 4
        rows.append(row)
    result["rows"] = rows
    return result


def release_after_edge(row):
    c = row["clock"]
    return [delta(c["release_lo"], row["bank_edge"][1]), delta(c["release_hi"], row["bank_edge"][0])]


def relative_ages(row):
    c = row["clock"]
    return dict(cpu_open=cpu_open(row),
                cpu_close=[delta(c["load_hi"], c["release_hi"]), delta(c["load_hi"], c["release_lo"])],
                release=release_after_edge(row), irq=retirement(row),
                prime_to_release=[delta(c["release_lo"], row["prime"]["hi"]),
                                  delta(c["release_hi"], row["prime"]["hi"])],
                sp_prime_open_to_release=[delta(c["release_lo"], row["sp_prime_lo"]),
                                          delta(c["release_hi"], row["sp_prime_lo"])],
                cpu_prime_open_to_release=[delta(c["release_lo"], row["cpu_prime_lo"]),
                                           delta(c["release_hi"], row["cpu_prime_lo"])],
                sp_prime_to_release=[delta(c["release_lo"], row["sp_prime_hi"]),
                                     delta(c["release_hi"], row["sp_prime_hi"])],
                local_word=row.get("local_word_age"), last_busy_earliest=row.get("last_busy_earliest"))


def pair(a, b):
    aa, bb = relative_ages(a), relative_ages(b)
    # Setup and finish samples bound refresh history. The IRQ observation is
    # censored by the CPU load and carries its own interval.
    return dict(a=aa, b=bb, cpu=duration(a) - duration(b), polls=a["polls"] - b["polls"],
                irq=difference(aa["irq"], bb["irq"]), refresh_match=a["bank_words"] == b["bank_words"],
                final_bank_match=(a["ri_after"] ^ b["ri_after"]) & BANK == 0,
                opening_overlap=intersect(aa["cpu_open"], bb["cpu_open"]),
                release_overlap=intersect(aa["release"], bb["release"]),
                prime_opening_overlap=intersect(aa["sp_prime_open_to_release"], bb["sp_prime_open_to_release"]) and
                                      intersect(aa["cpu_prime_open_to_release"], bb["cpu_prime_open_to_release"]),
                prime_spacing_overlap=intersect(aa["prime_to_release"], bb["prime_to_release"]) and
                                      intersect(aa["sp_prime_to_release"], bb["sp_prime_to_release"]),
                word=[a["word"], b["word"]])


def qualified(pairing):
    return all(pairing[key] for key in ("refresh_match", "final_bank_match", "opening_overlap",
                                       "release_overlap", "prime_opening_overlap", "prime_spacing_overlap"))


def follower_contrast(history, group):
    """Subtract the warm overlap cost from the displaced overlap cost."""
    follower = "cpu-only" if history == "sp-displaced" else "sp-only"
    cold = pair(group[history, "joint"], group[history, follower])
    warm = pair(group["warm", "joint"], group["warm", follower])
    same = pair(group[history, "joint"], group["warm", "joint"])
    result = dict(follower=follower, matched=all(map(qualified, (cold, warm, same))))
    if follower == "cpu-only":
        result["additional_cpu_count"] = cold["cpu"] - warm["cpu"]
    else:
        result["additional_busy_polls"] = cold["polls"] - warm["polls"]
        result["additional_irq_count"] = difference(cold["irq"], warm["irq"])
    return result


def differences(packet):
    groups = defaultdict(dict)
    markers = []
    for r in packet["rows"]:
        if r["flags"]:
            continue
        if r["role"] == "marker":
            markers.append(dict(visit=r["visit"], slots=r["slots"], signal=bool(r["clock"]["value"] & SIG0),
                                **relative_ages(r)))
        else:
            groups[r["visit"], r["slots"], r["tap"]][r["history"], r["role"]] = r
    results = []
    for (visit, slots, tap), group in sorted(groups.items()):
        for history in HISTORIES:
            joint = group.get((history, "joint"))
            solo_cpu = group.get((history, "cpu-only"))
            solo_sp = group.get((history, "sp-only"))
            if not joint or not solo_sp:
                continue
            cell = dict(visit=visit, slots=slots, tap=tap, history=history,
                        sp_joint_minus_solo=pair(joint, solo_sp))
            if solo_cpu:
                cell["cpu_joint_minus_solo"] = pair(joint, solo_cpu)
            if history != "warm":
                penalty_role = "sp-only" if history == "sp-displaced" else "cpu-only"
                active = group.get((history, penalty_role))
                warm = group.get(("warm", penalty_role))
                if active and warm:
                    cell["displaced_solo_minus_warm_solo"] = pair(active, warm)
                warm_joint = group.get(("warm", "joint"))
                if warm_joint:
                    cell["joint_minus_warm_joint"] = pair(joint, warm_joint)
                follower = "cpu-only" if history == "sp-displaced" else "sp-only"
                if solo_cpu and warm_joint and ("warm", follower) in group:
                    cell["follower_minus_warm_overlap"] = follower_contrast(history, group)
            results.append(cell)
    return results, markers


def band(values):
    values = list(values)
    return [min(values), max(values)] if values else None


def summarize(packet):
    diffs, markers = differences(packet)
    bands = []
    for history in HISTORIES:
        for role in ROLES[:3]:
            rows = [r for r in packet["rows"] if r["history"] == history and r["role"] == role
                    and not r["tap"] and not r["flags"]]
            bands.append(dict(history=history, role=role, count=len(rows), cpu=band(map(duration, rows)),
                              polls=band(r["polls"] for r in rows)))
    solo = {}
    for history, metric in (("sp-displaced", "polls"), ("cpu-displaced", "cpu")):
        pairs = [r["displaced_solo_minus_warm_solo"] for r in diffs
                 if r["history"] == history and not r["tap"] and "displaced_solo_minus_warm_solo" in r]
        matched = [p for p in pairs if qualified(p)]
        solo[history] = dict(comparisons=len(pairs), matched=len(matched), signed=band(p[metric] for p in matched),
                             all=band(p[metric] for p in pairs))
    word_controls = [
        dict(visit=r["visit"], slots=r["slots"], tap=r["tap"], values=r["displaced_solo_minus_warm_solo"]["word"],
             matched=qualified(r["displaced_solo_minus_warm_solo"]))
        for r in diffs if r["tap"] and r["history"] == "sp-displaced" and "displaced_solo_minus_warm_solo" in r
    ]
    return dict(sha256=packet["sha256"], complete=packet["complete"], flags=packet["flags"],
                raw_bands=bands, solo=solo, sp_solo_word_controls=word_controls, markers=markers, comparisons=diffs,
                flagged_rows=[r for r in packet["rows"] if r["flags"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path, nargs="+")
    parser.add_argument("--rows", action="store_true", help="include raw Count and data records")
    parser.add_argument("--check", action="store_true", help="require complete and passing captures")
    args = parser.parse_args()
    output, failing = [], []
    for file in args.packet:
        packet = decode(file.read_bytes())
        result = summarize(packet)
        if args.rows:
            result["packet"] = packet
        output.append(result)
        if args.check and (packet["complete"] != packet["expected"] or packet["flags"]):
            failing.append(str(file))
    print(json.dumps(output[0] if len(output) == 1 else output, indent=2))
    if failing:
        parser.exit(1, "Incomplete or failing SRC1 capture: " + ", ".join(failing) + "\n")


if __name__ == "__main__":
    main()
