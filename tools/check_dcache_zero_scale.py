#!/usr/bin/env python3
"""Decode fixed-aperture VI_X_SCALE, cached-store, and uncached-ring observations."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed
else:
    from check_dcache_zero_phase import HEADER, STATES, VI_WINDOW, decode_row, elapsed

GATES = {"closed": 0, "visible": 0x006c02ec}
ADVANCES = (0x100, 0x1c0)
DELAYS = (152, 192, 232, 1312, 1632, 2272)
KINDS = (*STATES, "uncached")
CASES = tuple(product(range(2), GATES, ADVANCES, KINDS, DELAYS))
RING_DELAYS = (192, 232, 1632)
RING_KINDS = (*KINDS, "ring", "sham")
RING_CASES = tuple(product(range(2), GATES, ADVANCES, RING_KINDS, RING_DELAYS))
PROFILES = {b"ZXS1": ("scale", CASES), b"ZXR1": ("ring", RING_CASES)}
ROW = struct.Struct(">61I")
OLD_FILL, CONSUME_XOR = 0x71946a1d, 0x5e37
DEVICES = "sp dpc start end current clock cmd_busy pipe_busy ai_len ai_status pi si mi".split()


def quiet(d):
    return (d["sp"] & 0xd == 1 and not d["dpc"] & 0x742 and not d["ai_len"]
            and not d["ai_status"] & 0xc0000000 and not (d["pi"] | d["si"]) & 3)


def decode_load(w, visit, mode, delay):
    _, _, _, _, _, _, _, _, _, lo, hi, prev, now, start, _, end, beam, beam_count = w[:18]
    loaded, used, head, tail, close = w[18:23]
    opening = [elapsed(start, hi), elapsed(start, lo)]
    if ((prev & 0x3fe, now & 0x3fe, beam & 0x3fe) != (382, 384, 384)
            or not delay <= opening[0] <= opening[1] <= delay + 128
            or not 0 < elapsed(end, start) < 512 or close != end
            or not 0 < elapsed(beam_count, end) < 256
            or (loaded, used, head, tail) != (OLD_FILL, OLD_FILL ^ CONSUME_XOR, OLD_FILL, OLD_FILL)):
        raise ValueError("uncached load, dependent result, or timing aperture")
    return dict(visit=visit, mode=mode, state="uncached", deadline=delay, opening=opening,
                edge=[lo, hi], beam=[prev, now, beam], count=[start, end, beam_count],
                loaded=loaded, consumed=used, backing=[head, tail],
                metrics={"dependent_load": elapsed(end, start)})


def decode_ring(w, visit, mode, state, delay, target):
    lo, hi, prev, now, start, eight, end, beam, beam_count = w[9:18]
    pointer1, pointer8, pointer64, base, first = w[18:23]
    opening = [elapsed(start, hi), elapsed(start, lo)]
    closing = [elapsed(end, hi), elapsed(end, lo)]
    metrics = dict(first=elapsed(first, start), first_eight=elapsed(eight, start), full=elapsed(end, start))
    address = 0xa0000000 | target
    if ((prev & 0x3fe, now & 0x3fe) != (382, 384) or (beam & 0x3fe) not in (384, 386, 388)
            or not delay <= opening[0] <= opening[1] <= delay + 128
            or not 0 < metrics["first"] < metrics["first_eight"] < metrics["full"] < 5000
            or not 0 < elapsed(beam_count, end) < 256
            or (base, pointer1, pointer8, pointer64) != (address, address + 16, address + 128, address)):
        raise ValueError("ring trajectory or timing aperture")
    return dict(visit=visit, mode=mode, state=state, deadline=delay, opening=opening,
                closing=closing, edge=[lo, hi], beam=[prev, now, beam], end_beam_count=[end, beam_count],
                count=[start, first, eight, end], base=base, pointers=[pointer1, pointer8, pointer64],
                metrics=metrics)


def decode(raw):
    profile, cases = PROFILES.get(raw[:4], ("", ()))
    if not cases or len(raw) != HEADER.size + len(cases) * ROW.size:
        raise ValueError(f"Invalid scanout-scale packet magic or size {len(raw)}")
    _, version, ready, failed, tv, complete, target, alias, origin, line, *vi = HEADER.unpack_from(raw)
    if ((version, ready, tv, line) != (1, 1, 1, 384)
            or not target or not alias or target == alias or (target | alias) & 8191 or origin & 63
            or (vi[0], vi[1], vi[2], vi[6], vi[7], vi[8], vi[9], vi[10], vi[12], vi[13]) !=
            (0x13016, origin, 320, 525, 3093, 0x0c150c15, 0, VI_WINDOW, 512, 1024)):
        raise ValueError(f"Invalid setup, {complete}/{len(cases)} arms, failure {failed:#x}")

    rows = {}
    errors = []
    if (failed, complete) != (0, len(cases)):
        errors.append(f"Guest guards {failed:#x}, {complete}/{len(cases)} arms")
    for index, (key, w) in enumerate(zip(cases, ROW.iter_unpack(raw[HEADER.size:]), strict=True)):
        visit, mode, advance, state, delay = key
        sequence, requested, x0, x1, o0, o1, w0, w1, v_end, prep_lo, prep_beam, prep_hi = w[23:35]
        pre, post = [dict(zip(DEVICES, w[i:i + len(DEVICES)], strict=True)) for i in (35, 48)]
        wanted_sequence = index + 1 if not visit else 3 * len(cases) // 2 - index
        try:
            if ((w[:9] != (0, GATES[mode], VI_WINDOW, 0, 0, 0, GATES[mode], 0, delay))
                    or (sequence, requested, x0, x1, o0, o1, w0, w1, v_end) !=
                    (wanted_sequence, advance, advance, advance, origin, origin, 320, 320, VI_WINDOW)):
                raise ValueError(f"setup, guards, or reciprocal order (guest {w[0]:#x})")
            if (not quiet(pre) or not quiet(post)
                    or any(pre[f] != post[f] for f in ("start", "end", "current"))):
                raise ValueError("idle device guards")
            if ((prep_beam & 0x3fe) != 380 or not 0 < elapsed(prep_hi, prep_lo) < 128
                    or not 0 < elapsed(w[9], prep_hi) < 7500):
                raise ValueError("victim preparation and edge are outside the same field")
            if state == "uncached":
                row = decode_load(w, visit, mode, delay)
            elif state in ("ring", "sham"):
                row = decode_ring(w, visit, mode, state, delay, target)
            else:
                row = decode_row(w[:22], visit, mode, state, delay, GATES[mode])
                first = elapsed(w[22], row["count"][0])
                if not 0 < first < row["first_eight"]:
                    raise ValueError("first-store timing stamp")
                row["first_stamp"] = w[22]
                row["metrics"] = dict(first_store=first, first_eight=row["first_eight"], full=row["full"])
            row.update(sequence=sequence, x_scale=advance, x_scale_after=x1,
                       prep=[prep_lo, prep_beam, prep_hi], pre_device=pre, post_device=post)
            rows[key] = row
        except ValueError as error:
            errors.append(f"{visit}/{mode}/{advance:03x}/{state}/{delay}: {error}")
    return dict(sha256=sha256(raw).hexdigest(), profile=profile, addresses=dict(target=target, alias=alias, origin=origin),
                vi=vi, rows=rows, errors=errors)


def intersection(openings):
    lo = max(a[0] for a in openings)
    hi = min(a[1] for a in openings)
    return [lo, hi] if lo <= hi else None


def difference(rows, signs, name):
    openings = [r["opening"] for r in rows]
    return dict(kind=name, openings=openings, overlap=intersection(openings),
                signed={metric: sum(r["metrics"][metric] * sign for r, sign in zip(rows, signs, strict=True))
                        for metric in rows[0]["metrics"]})


def contrasts(rows):
    ring = (0, "closed", ADVANCES[0], "ring", RING_DELAYS[0]) in rows
    kinds, delays = (RING_KINDS, RING_DELAYS) if ring else (KINDS, DELAYS)
    for visit, state, delay in product(range(2), kinds, delays):
        closed_slow, closed_fast, visible_slow, visible_fast = (
            rows[visit, gate, rate, state, delay] for gate, rate in product(GATES, ADVANCES)
        )
        for result in (
            difference((closed_fast, closed_slow), (1, -1), "x_scale_closed"),
            difference((visible_fast, visible_slow), (1, -1), "x_scale_visible"),
            difference((visible_slow, closed_slow), (1, -1), "visible_at_100"),
            difference((visible_fast, closed_fast), (1, -1), "visible_at_1c0"),
            difference((visible_fast, visible_slow, closed_fast, closed_slow), (1, -1, -1, 1), "visible_x_scale"),
        ):
            yield dict(visit=visit, state=state, deadline=delay, **result)
    for visit, gate, rate, delay in product(range(2), GATES, ADVANCES, delays):
        samples = [rows[visit, gate, rate, state, delay] for state in ("dirty", "clean")]
        yield dict(visit=visit, mode=gate, x_scale=rate, deadline=delay,
                   **difference(samples, (1, -1), "dirty_minus_clean"))
        if ring:
            samples = [rows[visit, gate, rate, state, delay] for state in ("ring", "sham")]
            yield dict(visit=visit, mode=gate, x_scale=rate, deadline=delay,
                       **difference(samples, (1, -1), "ring_minus_sham"))
    if ring:
        for visit, delay in product(range(2), delays):
            samples = [rows[visit, gate, rate, state, delay] for state, gate, rate in
                       product(("ring", "sham"), GATES, ADVANCES)]
            yield dict(visit=visit, state="ring_minus_sham", deadline=delay,
                       **difference(samples, (1, -1, -1, 1, -1, 1, 1, -1), "visible_x_scale"))


def compare(rows, contrasts_tested, other):
    reference = other["rows"]
    residuals = []
    for a, b in zip(contrasts_tested, contrasts(reference), strict=True):
        openings = a["openings"] + b["openings"]
        labels = {k: v for k, v in a.items() if k not in ("openings", "overlap", "signed")}
        residuals.append(dict(**labels, openings=openings, overlap=intersection(openings),
                              signed={key: value - b["signed"][key] for key, value in a["signed"].items()}))
    return dict(sha256=other["sha256"], residuals=[
        dict(key=key, **difference((row, reference[key]), (1, -1), "tested_minus_reference"))
        for key, row in rows.items()
    ], contrast_residuals=residuals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    try:
        report = decode(args.packet.read_bytes())
        if report["errors"]:
            raise ValueError("\n".join(report["errors"][:12]))
        rows = report.pop("rows")
        report["rows"] = list(rows.values())
        report["contrasts"] = list(contrasts(rows))
        report["references"] = []
        for path in args.reference:
            other = decode(path.read_bytes())
            if (other["errors"] or other["profile"] != report["profile"]
                    or other["addresses"] != report["addresses"]):
                raise ValueError(f"{path}: invalid reference, profile, or physical layout")
            report["references"].append(compare(rows, report["contrasts"], other))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
