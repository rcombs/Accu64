"""Decode SCB1 direct PIF replies across a Count write in SP memory."""

import argparse
import json
from itertools import product
from pathlib import Path
from struct import Struct

from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s33I")
ROW = Struct(">36I")
ROWS = {1: ROW, 2: ROW, 3: ROW, 4: Struct(">39I"), 5: Struct(">39I")}
DMEM = Struct(">20I4i")
DMEM_OFFSET = HEADER.size + 96 * ROWS[5].size
PERIOD = 96
MODES = ("retain", "zero", "nonzero")
STORE_OLD, RESET, STORE_NEW = 1, 2, 4


def half(taps):
    return (taps[1] - taps[0]) % (1 << 32) - 1


def elapsed(start, end, index=0):
    return 2 * ((end[0] - start[index]) % (1 << 32)) + half(end) - half(start)


def phase(taps):
    return (2 * taps[0] + half(taps)) % PERIOD


def schedule(profile):
    modes = 8 if profile in (0x31, 0x35) else len(MODES)
    cells = tuple(product(range(6), range(modes)))
    for visit in range(2):
        reverse = bool(visit) != (profile in (0x34, 0x35))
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
    end = HEADER.size + complete * stride
    size = DMEM_OFFSET + 16 + complete * DMEM.size if version == 5 else end
    profiles = (0x31, 0x35) if version == 5 else (0x30, 0x34)
    if (magic != b"SCB1" or version not in ROWS or profile not in profiles or
            stride != ROWS[version].size or expected != len(plan) or complete > expected or
            len(data) != size or (mailbox and mailbox["parameter"] != profile)):
        raise ValueError("Incorrect SCB1 layout or selection")
    rows = []
    for i, words in enumerate(ROWS[version].iter_unpack(data[HEADER.size:end])):
        visit, gap, mode, origin, launch, bad = words[:6]
        if (visit, gap, mode) != plan[i]:
            raise ValueError(f"Unexpected SCB1 row {i}")
        first_open, first_close, pre, post, second_open, second_close = (
            words[j:j + 3] for j in range(6, 24, 3))
        word = words[24:26]
        si, mi = words[26:29], words[29:32]
        wait, marker, done, seed = words[32:36]
        reset = bool(mode & RESET) if version == 5 else mode != 0
        metrics = None
        if done and (not bad or (version == 5 and not bad & ~8)):
            metrics = dict(first=elapsed(first_open, first_close, 2),
                           second=elapsed(second_open, second_close, 2),
                           lead=elapsed(first_close, pre),
                           bridge=None if reset else elapsed(pre, post),
                           new_epoch=2 * ((post[0] - seed) % (1 << 32)) + half(post) if reset else None,
                           tail=elapsed(post, second_close),
                           first_phase=phase(first_close), second_phase=phase(second_close))
        rows.append(dict(visit=visit, gap=gap, mode=mode, origin=origin, launch=launch, flags=bad,
                         first_open=first_open, first_close=first_close, pre=pre, post=post,
                         second_open=second_open, second_close=second_close, word=word, si=si, mi=mi,
                         wait=wait, marker=marker, done=done, seed=seed, metrics=metrics))
        if version >= 4:
            rows[-1].update(bank_edge=words[36:38], bank_word=words[38])
        if version == 5:
            extra = DMEM.unpack_from(data, DMEM_OFFSET + 16 + i * DMEM.size)
            before, after = (dict(open=extra[j:j + 3], close=extra[j + 3:j + 6], value=extra[j + 6])
                             for j in (0, 7))
            r = rows[-1]
            r.update(old_store=bool(mode & STORE_OLD), reset=reset, new_store=bool(mode & STORE_NEW),
                     dpc_before=before, dpc_after=after, old_count=extra[14], new_count=extra[15],
                     dmem=extra[16:20], aperture=extra[20:22], eventual_to_reset=extra[22:24] if reset else None)
            if r["old_store"] and metrics:
                old_bypass = (extra[14] - extra[16]) % (1 << 32)
                r.update(forwarded_old=extra[16], forwarded_old_lead_count=old_bypass)
                if reset:
                    r["forwarded_to_reset"] = [bound + 2 * old_bypass for bound in r["eventual_to_reset"]]
            if r["new_store"] and metrics:
                r.update(forwarded_new=extra[17], forwarded_new_lead_count=(extra[15] - extra[17]) % (1 << 32))
            if metrics and not reset:
                difference = 2 * ((extra[15] - extra[14]) % (1 << 32))
                r["old_to_new"] = [difference - 1, difference + 1]
            if metrics:
                old = 2 * ((extra[14] - pre[0]) % (1 << 32)) - half(pre)
                r["eventual_to_late_close"] = [bound + metrics["tail"] - old - uncertainty
                                               for bound, uncertainty in zip(r["aperture"], (1, 0))]
                if r["old_store"]:
                    r["forwarded_to_late_close"] = [bound + 2 * old_bypass for bound in r["eventual_to_late_close"]]
    state = {key: fields[10 + 2 * i:12 + 2 * i] for i, key in enumerate(
        ("count", "compare", "cause", "status", "mask", "dram", "busy", "vi"))}
    return dict(version=version, profile=profile, expected=expected, complete=complete, flags=flags,
                runner=runner, load=load, sp_body=sp_body, state=state, original_sp=fields[26:34],
                original_dmem=Struct(">4I").unpack_from(data, DMEM_OFFSET) if version == 5 else None,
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


def compare_dmem(p):
    cells = {(r["visit"], r["gap"], r["mode"]): r for r in p["rows"] if r["metrics"]}
    for r in p["rows"]:
        if not r["metrics"]:
            continue
        visit, gap, mode = (r[k] for k in ("visit", "gap", "mode"))
        for bit, name in ((RESET, "reset_minus_nop"), (STORE_OLD, "old_store_minus_alu"),
                          (STORE_NEW, "new_store_minus_alu")):
            control = cells.get((visit, gap, mode ^ bit))
            if not (mode & bit) or control is None:
                continue
            if (r["launch"] % 3, r["metrics"]["lead"]) != (control["launch"] % 3, control["metrics"]["lead"]):
                r[name] = None
                continue
            lower, upper = r["aperture"]
            lo, hi = control["aperture"]
            r[name] = [lower - hi, upper - lo]
            if bit == RESET:
                span = (r["dpc_after"]["value"] - r["dpc_before"]["value"]) & 0xFFFFFF
                nop_span = (control["dpc_after"]["value"] - control["dpc_before"]["value"]) & 0xFFFFFF
                r["dpc_reset_minus_nop"] = span - nop_span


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
        if p["version"] == 5:
            compare_dmem(p)
            for r in p["rows"]:
                print("visit", r["visit"], "gap", r["gap"], "mode", r["mode"], "phase", r["launch"],
                      "flags", r["flags"], "aperture", r["aperture"],
                      "forwarded-to-reset", r.get("forwarded_to_reset"), "eventual-to-reset", r["eventual_to_reset"],
                      "reset-minus-NOP", r.get("reset_minus_nop"))
        else:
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
