#!/usr/bin/env python3
"""Decode the known-order SP/DPC row-history calibration."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER = struct.Struct(">16I")
ROW = {1: struct.Struct(">48I"), 2: struct.Struct(">54I")}
NAMES = (
    "magic version ready failed complete count vi_control vi_origin vi_h vi_v line "
    "code rsp_offer_pc demand_pc checkpoint prime"
).split()
FIELDS = (
    "sequence failed visit pair swap probe mode age sp_source list target retouch beam_before beam_at "
    "ri_before ri_after epoch sp_offer sp_done dp_offer dp_done current sp_status dp_status "
    "demand_lo demand_hi result prime_value timeout cpu_retouch cpu_retouch_value planned_age "
    "pre_dp_current pre_dp_end pre_dp_status pre_sp_status sp_dram sp_len mi ack "
    "fullsync_lo fullsync_hi dp_irq_lo dp_irq_hi tag_hi tag_lo dp_final errors"
).split()
EXTRA = ("phase", "pending_tap", "rsp_queue", "owner_tail", "pending_current", "pending_end")
MODES = ("sp_only", "dpc_only", "sp_then_dpc", "dpc_then_sp", "cpu_a", "cpu_b", "dpc_ready_early", "sp_ready_early")
PENDING = MODES[6:]
KNOWN = ("sp_then_dpc", "dpc_then_sp")


def signed(value):
    return ((value + (1 << 31)) & 0xffffffff) - (1 << 31)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing RHG1 header")
    report = dict(zip(NAMES, HEADER.unpack_from(raw), strict=True))
    if report["magic"] != 0x52484731 or report["version"] not in ROW or report["ready"] != 1:
        raise ValueError("Invalid RHG1 header")
    layout = ROW[report["version"]]
    names = (*FIELDS, *EXTRA) if report["version"] == 2 else FIELDS
    if len(raw) != HEADER.size + report["count"] * layout.size or report["complete"] > report["count"]:
        raise ValueError("Invalid RHG1 matrix length")
    rows = []
    for _, words in zip(range(report["complete"]), layout.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(names, words, strict=True))
        r["mode"] = MODES[r["mode"]]
        if report["version"] == 2:
            r["second_gate"] = r.pop("planned_age")
        if r["mode"] in PENDING:
            r["owner_offer"] = r.pop("cpu_retouch")
            r["cpu_retouch"] = 0
            r["both_pending"] = bool(r["pending_tap"] and r["rsp_queue"] & 0xc == 0xc and
                                     r["owner_tail"] == 0x69784219 and
                                     r["pending_current"] == r["list"] and r["pending_end"] == r["list"] + 8)
            r["sp_ready_dpc_empty"] = bool(r["pending_tap"] and r["rsp_queue"] & 0xc == 0xc and
                                          r["owner_tail"] == 0x69784219 and
                                          r["pending_current"] == r["list"] and r["pending_end"] == r["list"])
        relative = {k: signed(r[k] - r["epoch"]) for k in ("sp_offer", "sp_done", "dp_offer", "dp_done",
                    "demand_lo", "demand_hi", "cpu_retouch") if r[k]}
        r["relative"] = relative
        r["duration"] = signed(r["demand_hi"] - r["demand_lo"]) if r["demand_hi"] else None
        tc = [relative[k] for k in ("sp_done", "dp_done", "cpu_retouch") if k in relative]
        r["age_from_last_observed"] = relative["demand_lo"] - max(tc) if tc and "demand_lo" in relative else None
        r["last_page"] = last_page(r)
        rows.append(r)
    return dict(sha256=sha256(raw).hexdigest(), **report, rows=rows)


def last_page(r):
    if r["mode"] in ("sp_only", "dpc_then_sp"):
        return r["swap"]
    if r["mode"] in ("dpc_only", "sp_then_dpc"):
        return 1 - r["swap"]
    if r["mode"] in ("cpu_a", "cpu_b"):
        return MODES.index(r["mode"]) - 4
    return None


def functional(report):
    issues = []
    if report["failed"] or report["complete"] != report["count"]:
        issues.append(f"Guest flags {report['failed']:#x}, completed {report['complete']}/{report['count']}")
    checkpoints = (128,) if report["version"] == 1 else (220, 224, 240)
    if (report["line"], report["vi_h"], report["vi_v"]) != (192, 0, 0x03ff0000) or report["checkpoint"] not in checkpoints:
        issues.append("Unexpected beam or launch state")
    for r in report["rows"]:
        n = r["sequence"]
        if r["failed"] or r["errors"] or r["ack"] & 0x21 or r["timeout"]:
            issues.append(f"Visit {n}: fixture or guard failure")
        if [r[k] & 0x3fe for k in ("beam_before", "beam_at")] != [190, 192] or not r["ri_before"] & r["ri_after"] & 0x20000:
            issues.append(f"Visit {n}: beam or refresh")
        if r["age_from_last_observed"] is None or r["age_from_last_observed"] < 0:
            issues.append(f"Visit {n}: unscheduled or premature demand")
        if r["mode"] == "sp_then_dpc" and signed(r["dp_offer"] - r["sp_done"]) <= 0:
            issues.append(f"Visit {n}: SP-first control lacks observed settlement")
        if r["mode"] == "dpc_then_sp" and signed(r["sp_offer"] - r["dp_done"]) <= 0:
            issues.append(f"Visit {n}: DPC-first control lacks observed settlement")
    return issues


def bounds(xs):
    return [min(xs), max(xs)] if xs else None


def difference(a, b):
    return [a[0] - b[1], a[1] - b[0]] if a and b else None


def intersection(a, b):
    if a is None or b is None:
        return None
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def cell(rows):
    return dict(row_ids=[r["sequence"] for r in rows], duration=bounds([r["duration"] for r in rows]),
                epoch_age=bounds([r["relative"]["demand_lo"] for r in rows]),
                observed_age=bounds([r["age_from_last_observed"] for r in rows]),
                phase_keys=sorted({(r["relative"]["demand_lo"], r["age_from_last_observed"]) for r in rows}))


def contrasts(report, modes):
    groups = defaultdict(list)
    for r in report["rows"]:
        if r["mode"] in modes and r["duration"] is not None:
            key = r["pair"], r["swap"], r["probe"], r["age"]
            groups[key].append(r)
    output = []
    for (pair, swap, probe, age), rows in sorted(groups.items()):
        same = cell([r for r in rows if r["last_page"] == probe])
        other = cell([r for r in rows if r["last_page"] != probe])
        output.append(dict(pair=pair, swap=swap, probe=probe, age=age, same=same, other=other,
                           same_minus_other=difference(same["duration"], other["duration"]),
                           matched_epoch_age=intersection(same["epoch_age"], other["epoch_age"]),
                           matched_observed_age=intersection(same["observed_age"], other["observed_age"]),
                           matched_phase_keys=sorted(set(same["phase_keys"]) & set(other["phase_keys"]))))
    return output


def qualification(captures):
    """Require separation in every reciprocal cell and every physical boot.

    A bin is only usable when the absolute and last-observed age
    apertures intersect. The release clock is an observer, not a grant stamp.
    """
    across = defaultdict(list)
    for i, report in enumerate(captures):
        for r in contrasts(report, KNOWN):
            across[(r["pair"], r["age"])].append((i, r))
    verdicts = []
    for (pair, age), candidates in sorted(across.items()):
        signs = []
        missing = 0
        unmatched = 0
        for boot, a in candidates:
            d = a["same_minus_other"]
            if d is None:
                missing += 1
                continue
            if a["matched_epoch_age"] is None or a["matched_observed_age"] is None:
                unmatched += 1
                continue
            signs.append(-1 if d[1] < 0 else 1 if d[0] > 0 else 0)
        expected = 4 * len(captures)
        qualified = (len(captures) >= 2 and len(signs) == expected and set(signs) in ({1}, {-1}))
        verdicts.append(dict(pair=pair, age=age, expected=expected, matched=len(signs),
                             missing=missing, unmatched=unmatched, signs=signs, qualified=qualified,
                             directions=[dict(capture=i, **r) for i, r in candidates]))
    return verdicts


def summary(report):
    clean = {k: v for k, v in report.items() if k != "rows"}
    ready = [
        dict(sequence=r["sequence"], visit=r["visit"], swap=r["swap"], mode=r["mode"],
             tap=r["pending_tap"], status=r["rsp_queue"], owner=r["owner_tail"],
             current=r["pending_current"], end=r["pending_end"], both_pending=r["both_pending"],
             sp_ready_dpc_empty=r["sp_ready_dpc_empty"],
             end_from_release=signed(r["dp_offer"] - r["sp_offer"]))
        for r in report["rows"] if r.get("pending_tap")
    ]
    return dict(**clean, readiness=ready, issues=functional(report), known=contrasts(report, KNOWN),
                solo=contrasts(report, ("sp_only", "dpc_only")),
                cpu_only=contrasts(report, ("cpu_a", "cpu_b")))


def classify_pending(report, references):
    selected = {(a["pair"], a["age"]): a for a in qualification(references) if a["qualified"]}
    cells = defaultdict(list)
    for a in selected.values():
        for observation in a["directions"]:
            cells[(a["pair"], a["age"], observation["swap"], observation["probe"])].append(observation)
    pending_cohorts = {(r["visit"], r["swap"], r["mode"]) for r in report["rows"] if r.get("both_pending")}
    result = []
    for r in report["rows"]:
        if r["mode"] not in PENDING or r["pending_tap"]:
            continue
        calibrators = cells[(r["pair"], r["age"], r["swap"], r["probe"])]
        matched = []
        answer = "unresolved"
        phase = (r["relative"]["demand_lo"], r["age_from_last_observed"])
        for c in calibrators:
            for kind in ("same", "other"):
                cell = c[kind]
                # Exact integer age intersections identify tighter support.
                if cell["epoch_age"][0] <= phase[0] <= cell["epoch_age"][1] and cell["observed_age"][0] <= phase[1] <= cell["observed_age"][1]:
                    matched.append((kind, cell["duration"], phase in cell["phase_keys"]))
        hits = {s[0] for s in matched if s[1][0] <= r["duration"] <= s[1][1]}
        both = {k for k, _, _ in matched} == {"same", "other"}
        witnessed = (r["visit"], r["swap"], r["mode"]) in pending_cohorts
        if witnessed and both and len(hits) == 1:
            answer = r["probe"] if "same" in hits else 1 - r["probe"]
        result.append(dict(sequence=r["sequence"], probe=r["probe"], swap=r["swap"], last_page=answer,
                           visit=r["visit"], mode=r["mode"], age=r["age"], phase=phase,
                           pending_cohort=witnessed, duration=r["duration"], calibrated_bands=matched))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packets", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--reference", type=Path, action="append", default=[])
    args = parser.parse_args()
    captures = [decode(p.read_bytes()) for p in args.packets]
    if args.summary:
        references = [decode(p.read_bytes()) for p in args.reference]
        output = dict(captures=[summary(r) for r in captures], qualification=qualification(references or captures))
        if references:
            output["retained_page"] = [classify_pending(r, references) for r in captures]
        print(json.dumps(output, indent=2))
    else:
        print(json.dumps(captures, indent=2))
    return bool(args.check and any(functional(r) for r in captures))


if __name__ == "__main__":
    raise SystemExit(main())
