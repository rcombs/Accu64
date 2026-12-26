#!/usr/bin/env python3
"""Compare isolated BANK witnesses and the RVB1 repeated observer."""

import argparse
from collections import Counter
from fractions import Fraction
from itertools import combinations
import json
from pathlib import Path
from struct import Struct

if __package__:
    from .scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox
else:
    from scope_mailbox import MAILBOX_MAGIC, decode as decode_mailbox

HEADER = Struct(">4s17I")
ROW = Struct(">75I")
PERIOD = 2979
ARMS = ("sham", "VI only", "RI only", "VI then RI",
        "RI then VI", "RI then VI then RI", "pair then RAM", "series then RAM")
CUTS = (-160, -12, -5, -2, 0, 2, 5, 12, 160)
DENSE_RAM = tuple(range(-16, 17))
BANK = 0x10000


def ticks(a, b):
    return ((a - b + (1 << 31)) & 0xffffffff) - (1 << 31)


def read(words):
    return dict(lo=words[0], value=words[1], hi=words[2])


def fit(*epochs):
    lo, hi = Fraction(PERIOD - 2), Fraction(PERIOD + 2)
    for epoch in epochs:
        if any(left > right for _, left, right in epoch):
            return None
        for (a, l0, h0), (b, l1, h1) in combinations(epoch, 2):
            if a >= b:
                return None
            lo = max(lo, Fraction(l1 - h0, b - a))
            hi = min(hi, Fraction(h1 - l0, b - a))
    return (lo, hi) if lo <= hi else None


def aperture(epoch, slot, period):
    # Intercepts at the ends and at each active-bound crossover.
    # Evaluate the common feasible period, then project to the requested slot.
    if period is None:
        return None
    values = set(period)
    for (a, l0, h0), (b, l1, h1) in combinations(epoch, 2):
        for x, y in ((l0, l1), (h0, h1)):
            value = Fraction(y - x, b - a)
            if period[0] <= value <= period[1]:
                values.add(value)
    return [float(min(max(lo + (slot - j) * q for j, lo, _ in epoch) for q in values)),
            float(max(min(hi + (slot - j) * q for j, _, hi in epoch) for q in values))]


def fit_row(r):
    base = r["target"]

    def obs(e, slot):
        return slot, ticks(e["lo"], base), ticks(e["hi"], base)

    pre = [obs(e, i - 3) for i, e in enumerate(r["pre"])]
    post = [obs(e, i + 1) for i, e in enumerate(r["post"])]
    quiet = (0, ticks(r["before"]["lo"], base), ticks(r["after"]["hi"], base))
    toggle = (r["before"]["value"] ^ r["after"]["value"]) == BANK
    inhibit = (not r["restart"] and r["arm"] in (2, 3, 5, 7)
               and r["value"] == r["before"]["value"]
               and r["clocks"] == (29, 28, 28)[r["phase"] % 3])
    if inhibit:
        quiet = (0, max(quiet[1], ticks(r["stamps"][2], base)), min(quiet[2], ticks(r["stamps"][3], base)))
    if r["restart"]:
        # The reference is the measured store, plus the original
        # restart aperture. RI reads under test never train the fit.
        lo, hi = r["enable"]
        origin = [(0, ticks(lo, base), ticks(hi, base) + 128)]
        gate = (0, max(origin[0][1], quiet[1]), min(origin[0][2], quiet[2]))
        anchors = (pre, origin)
        candidate = fit(pre, [gate, *post])
        inferred_epoch = [gate, *post]
    else:
        vb, va = r["vi"]
        beam = [obs(e, (e["value"] & 0x3fe) // 2) for e in (vb, va)]
        anchors = (pre, beam)
        candidate = fit([*pre, quiet, *post], beam)
        inferred_epoch = [*pre, quiet, *post]

    marker_epoch = anchors[-1] if r["restart"] else pre
    independent = fit(*anchors)
    predicted = aperture(marker_epoch, 0, independent)
    inferred = aperture(inferred_epoch, 0, candidate)
    later_valid = (r["old"][3] == r["mid"]["value"] and r["old"][4] == r["post"][0]["value"]
                   and all((e["value"] ^ old) == BANK for e, old in zip(r["post"], r["old"][3:], strict=True)))
    if candidate is not None and toggle != inhibit and later_valid:
        state = "inhibited" if inhibit else "on train"
    elif not toggle and any(value != r["before"]["value"] for value in (r["mid"]["value"], r["old"][3])):
        state = "late toggle before next slot"
    else:
        steady = fit(*anchors, marker_epoch + post if r["restart"] else [*pre, *post])
        if not toggle and steady and later_valid:
            state = "missing target toggle"
        elif not toggle and later_valid and independent and aperture(marker_epoch, 1, independent)[0] > post[0][2]:
            state = "late toggle before next slot"
        elif later_valid and independent and fit(post) is not None:
            state = "two-edge train off phase"
        else:
            state = "off train"
    return dict(state=state, toggle=toggle, inhibit=inhibit, predicted=predicted, inferred=inferred,
                period=None if candidate is None else list(map(float, candidate)))


def decode(blob):
    mailbox = None
    if blob.startswith(MAILBOX_MAGIC):
        mailbox, blob = decode_mailbox(blob)
    if len(blob) < HEADER.size:
        raise ValueError("truncated RBO1 header")
    (magic, version, stride, profile, count, errors, elapsed, origin, initial, final,
     control, h_start, h, v_start, v, leap, code, shot) = HEADER.unpack_from(blob)
    if (magic != b"RBO1" or version != 1 or stride != ROW.size or profile > 7
            or len(blob) != HEADER.size + count * stride
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4007, profile, 0)):
        raise ValueError("invalid RBO1 header or length")
    plan_arms = range(6, 8) if profile >= 6 else range(len(ARMS))
    cuts = DENSE_RAM if profile >= 6 else CUTS if profile >= 2 else (0,)
    expected = len(plan_arms) * 12 * len(cuts) * (1 if profile >= 2 else 2)
    if count > expected:
        raise ValueError("invalid RBO1 row count")
    rows = []
    for i, w in enumerate(ROW.iter_unpack(blob[HEADER.size:])):
        arm, flags, clocks = w[:3]
        t = w[3:]
        cut = ticks(t[53], 0)
        r = dict(index=i, arm=arm, errors=flags, clocks=clocks,
                 pre=[read(t[j:j + 3]) for j in (0, 3, 6)],
                 post=[read(t[j:j + 3]) for j in (9, 12)],
                 before=read(t[15:18]), after=read(t[18:21]),
                 vi=[read(t[21:24]), read(t[24:27])], blanked=read(t[27:30]),
                 prefix=[read(t[30:33]), read(t[33:36])],
                 stamps=t[36:42], value=t[42], blank=t[43:45], enable=t[45:47],
                 target=t[47], gate=t[48], complete=t[49], phase=t[50], origin=t[51],
                 direction=bool(t[52]), cut=cut, restart=bool(t[54]), adjacent=bool(t[55]), ram_enabled=bool(t[56]), old=t[57:62], mid=read(t[62:65]),
                 ram_stamps=t[65:71], ram_value=t[71])
        visit = expected - 1 - i if profile & 1 else i
        n_arms = len(plan_arms)
        plan = (visit % 6, plan_arms[visit // 6 % n_arms], bool(visit // (6 * n_arms) % 2),
                profile in (4, 5) if profile >= 2 else bool(visit // (12 * n_arms)),
                cuts[visit // (12 * n_arms)] if profile >= 2 else 0)
        if (r["phase"], arm, r["direction"], r["restart"], cut) != plan or r["origin"] != origin:
            raise ValueError(f"invalid RBO1 schedule at row {i}")
        if r["complete"]:
            r.update(fit_row(r))
            triplet = r["stamps"]
            opening_half = ticks(triplet[1], triplet[0]) - 1
            r["actual_phase"] = (2 * (((triplet[2] - origin) & 0xffffffff) % 3) + opening_half) % 6
            r["requested_residual"] = ticks(triplet[2], r["gate"])
            if r["ram_enabled"]:
                a = r["ram_stamps"]
                half = ticks(a[1], a[0]) - 1
                r["ram_phase"] = (2 * (((a[2] - origin) & 0xffffffff) % 3) + half) % 6
                r["ram_clocks"] = 2 * ticks(a[3], a[2]) + ticks(a[4], a[3]) - 1 - half
                r["ram_issue_count"] = ticks(a[2], r["target"]) + (half + 1) / 2
            if r["inferred"] is not None:
                first = ticks(triplet[2], r["target"]) + (opening_half + 1) / 2
                r["issue_vs_bank_count"] = [first - r["inferred"][1], first - r["inferred"][0]]
        rows.append(r)
    return dict(profile=profile, count=count, expected=expected, errors=errors, elapsed=elapsed,
                origin=origin, initial=initial, final=final, geometry=[control, h_start, h, v_start, v, leap],
                code=code, shot=shot, mailbox=mailbox, rows=rows)


def passed(p):
    return (p["count"] == p["expected"] and not p["errors"]
            and all(r["complete"] and r["state"] in ("on train", "inhibited") and r["actual_phase"] == r["phase"]
                    for r in p["rows"])
            and (not p["mailbox"] or p["mailbox"]["result"][0] in (1, 8)
                 and p["mailbox"]["result"][1] == p["mailbox"]["result"][2] == p["mailbox"]["result"][3]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    p = decode(args.capture.read_bytes())
    print(f"RBO1 /{p['profile']} {p['count']}/{p['expected']} flags={p['errors']:#x} {p['elapsed'] / 46875:.2f} ms")
    for mode in (False, True):
        for arm, name in enumerate(ARMS):
            rows = [r for r in p["rows"] if r["complete"] and r["restart"] == mode and r["arm"] == arm]
            if rows:
                print("restart" if mode else "running", name, dict(Counter(r["state"] for r in rows)),
                      "clocks", sorted({r["clocks"] for r in rows}))
    if args.json:
        args.json.write_text(json.dumps(p, indent=2) + "\n")
    return int(args.check and not passed(p))


if __name__ == "__main__":
    raise SystemExit(main())
