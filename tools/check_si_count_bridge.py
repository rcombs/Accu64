"""Decode SCB1 direct PIF replies on both sides of an IMEM Count write."""

import argparse
import json
from itertools import product
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s33I")
ROW = Struct(">36I")
ROWS = {1: ROW, 2: ROW, 3: ROW, 4: Struct(">39I")}
PERIOD = 96
MODES = ("retain", "zero", "nonzero")


def half(taps):
    return (taps[1] - taps[0]) % (1 << 32) - 1


def elapsed(start, end, index=0):
    return 2 * ((end[0] - start[index]) % (1 << 32)) + half(end) - half(start)


def phase(taps):
    return (2 * taps[0] + half(taps)) % PERIOD


def schedule(profile):
    cells = tuple(product(range(6), range(len(MODES))))
    for visit in range(2):
        reverse = bool(visit) != (profile == 0x34)
        for gap, mode in reversed(cells) if reverse else cells:
            yield visit, gap, mode


def decode(data):
    mailbox = None
    if data.startswith(b"ASMB"):
        mailbox, data = decode_mailbox(data)
        if (mailbox["id"], mailbox["status"], mailbox["raw_magic"]) != (559, 0, "SCB1"):
            raise ValueError("Expected the #559 SCB1 mailbox")
    if len(data) < HEADER.size:
        raise ValueError("Truncated SCB1 header")
    fields = HEADER.unpack_from(data)
    magic, version, profile, expected, complete, flags, stride = fields[:7]
    runner, load, sp_body = fields[7:10]
    plan = tuple(schedule(profile))
    if (magic != b"SCB1" or version not in ROWS or profile not in (0x30, 0x34) or
            stride != ROWS[version].size or expected != len(plan) or complete > expected or
            len(data) != HEADER.size + complete * stride or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect SCB1 layout or selection")
    rows = []
    for i, words in enumerate(ROWS[version].iter_unpack(data[HEADER.size:])):
        visit, gap, mode, origin, launch, bad = words[:6]
        if (visit, gap, mode) != plan[i]:
            raise ValueError(f"Unexpected SCB1 row {i}")
        first_open, first_close, pre, post, second_open, second_close = (
            words[j:j + 3] for j in range(6, 24, 3))
        word = words[24:26]
        si, mi = words[26:29], words[29:32]
        wait, marker, done, seed = words[32:36]
        metrics = None
        if done and not bad:
            metrics = dict(first=elapsed(first_open, first_close, 2),
                           second=elapsed(second_open, second_close, 2),
                           lead=elapsed(first_close, pre),
                           bridge=elapsed(pre, post) if mode == 0 else None,
                           new_epoch=2 * ((post[0] - seed) % (1 << 32)) + half(post) if mode else None,
                           tail=elapsed(post, second_close),
                           first_phase=phase(first_close), second_phase=phase(second_close))
        rows.append(dict(visit=visit, gap=gap, mode=mode, origin=origin, launch=launch, flags=bad,
                         first_open=first_open, first_close=first_close, pre=pre, post=post,
                         second_open=second_open, second_close=second_close, word=word, si=si, mi=mi,
                         wait=wait, marker=marker, done=done, seed=seed, metrics=metrics))
        if version >= 4:
            rows[-1].update(bank_edge=words[36:38], bank_word=words[38])
    state = {key: fields[10 + 2 * i:12 + 2 * i] for i, key in enumerate(
        ("count", "compare", "cause", "status", "mask", "dram", "busy", "vi"))}
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                runner=runner, load=load, sp_body=sp_body, state=state, original_sp=fields[26:34],
                mailbox=mailbox, rows=rows)


def compare(p):
    controls = {(r["visit"], r["gap"]): r for r in p["rows"] if r["mode"] == 0 and r["metrics"]}
    for r in p["rows"]:
        if not r["metrics"]:
            continue
        control = controls.get((r["visit"], r["gap"]))
        if r["mode"] == 0 or not control:
            yield r, None
            continue
        m = r["metrics"]
        nop = control["metrics"]
        effective_reset = nop["lead"] + nop["bridge"] - m["new_epoch"]
        measured = (m["second_phase"] - m["first_phase"]) % PERIOD
        predicted = (2 * r["seed"] - m["first_phase"] - effective_reset) % PERIOD
        reference_modulus = 6 if p["version"] == 1 else 3
        yield r, dict(reset=effective_reset, measured=measured, predicted=predicted,
                      error=(measured - predicted) % PERIOD,
                      launch_match=control["launch"] % reference_modulus ==
                      r["launch"] % reference_modulus and nop["lead"] == m["lead"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        p = decode(args.packet.read_bytes())
        result = p["mailbox"] and p["mailbox"]["result"]
        print(f"SCB1 /{p['profile']:#x} {p['complete']}/{p['expected']} visits, "
              f"flags {p['flags']:#x}, guest {result}")
        for r, pair in compare(p):
            print("visit", r["visit"], "gap", r["gap"], MODES[r["mode"]], "phase", r["launch"],
                  "flags", r["flags"], r["metrics"], pair or "")
        if args.json:
            args.json.write_text(json.dumps(p, indent=2) + "\n")
        if args.check and (p["version"] < 3 or p["flags"] or p["complete"] != p["expected"] or
                           any(r["flags"] or not r["done"] for r in p["rows"]) or
                           not result or result[0] not in (3, 8) or not result[2] <= result[1] <= result[3]):
            raise ValueError("SCB1 qualification failed")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
