#!/usr/bin/env python3
"""Decode RTI1 independent donor, operand, intake and output observations."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from struct import Struct

from check_rdram_post_grant_row import difference, intersection, signed
from scope_mailbox import decode as mailbox

HEADER_FIELDS = """
magic version profile count flags stride origin elapsed code open_pc dp_pc sp_pc tap_pc h v control
""".split()
KEY = "write_age tap_age mode actor parcel page phase tap".split()
BODY = """
color depth texture destination input output end
open_a open_b open_c dp_lo dp_hi sp_lo sp_hi tap_lo tap_hi tap_value prime ri_lo ri_hi ri
beam ri_after current status mi_before sync_lo sync_hi irq_hi sync_mi ack
sp_status sp_cursor final_color final_depth final_input final_donor_a final_donor_b flags mismatch
""".split()
HEADER = Struct(f">{len(HEADER_FIELDS)}I")
ROW = Struct(f">hh6B2x{len(BODY)}I")
MODES = ("masked-texture", "loadblock", "blend", "z-compare")
ACTORS = ("off", "tagged", "disjoint")
TAPS = ("none", "current", "status", "donor", "output", "sp-status", "sp-cursor", "input")
BLUE, RED, GREEN, BUDDY = 0x003F, 0xF801, 0x07C1, 0xF83F
SHADE, BLEND_BLUE, BLEND_RED, FAR, NEAR, Z_BUDDY = 0x06C0, 0x035E, 0x7B40, 0xFFFC, 0, 0x1C
PARKED = 0x2BCA35DC


def aperture(row, lo, hi):
    return [signed(row[lo] - row["dp_hi"]), signed(row[hi] - row["dp_lo"])]


def halves(word, labels, mask=0xFFFE):
    return [labels.get((word >> shift) & mask, "other") for shift in (16, 0)]


def output_class(mode, word):
    if mode == "blend":
        return halves(word, {BLUE & ~1: "initial-color", BLEND_BLUE: "old-input",
                             BLEND_RED: "new-input", RED & ~1: "raw-donor"})
    if mode == "z-compare":
        return halves(word, {BLUE & ~1: "clear-or-rejected", SHADE: "old-input"})
    if mode == "masked-texture":
        return halves(word, {GREEN & ~1: "resident", BLUE & ~1: "initial-color"})
    return halves(word, {BLUE & ~1: "old-input", RED & ~1: "new-input"})


def operand_class(r):
    mode = r["client"]
    if mode == "z-compare":
        return ["new-input" if name == "clear-or-rejected" else name
                for name in output_class(mode, r["final_color"])]
    return ["unresolved-raw-donor" if kind == "raw-donor" else kind
            for kind in output_class(mode, r["final_color"])]


def donor_class(r):
    mode, word = r["client"], r["tap_value"]
    tagged = r["writer"] == "tagged"
    old = FAR if mode == "z-compare" else BLUE
    mark = BUDDY if mode == "blend" else Z_BUDDY if mode == "z-compare" else RED
    if r["observer"] == "input":
        mark = NEAR if mode == "z-compare" else RED
    if tagged and mode == "blend":
        return halves(word, {old & ~1: "old", mark & ~1: "new",
                             BLEND_BLUE: "published-old-blend", BLEND_RED: "published-new-blend"})
    return halves(word, {old if tagged else PARKED & 0xFFFF: "old", mark: "new",
                         **({PARKED >> 16: "old"} if not tagged else {})}, 0xFFFF)


def decode(raw):
    scope = None
    if raw.startswith(b"ASMB"):
        scope, raw = mailbox(raw)
        if (scope["id"], scope["raw_magic"]) != (4042, "RTI1"):
            raise ValueError("Expected the #4042 RTI1 scope")
    head = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if head["magic"] != 0x52544931 or head["version"] not in (1, 2, 3) or head["stride"] != ROW.size:
        raise ValueError("Invalid RTI1 header or stride")
    if len(raw) != HEADER.size + head["count"] * ROW.size:
        raise ValueError("Incomplete RTI1 packet")
    rows = []
    for index, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(KEY + BODY, values, strict=True))
        r["index"] = index
        r["client"] = MODES[r["mode"]]
        r["writer"] = ACTORS[r["actor"]]
        r["observer"] = TAPS[r["tap"]]
        r["operand"] = operand_class(r)
        r["offer_ri"] = [signed(r["dp_lo"] - r["ri_hi"]), signed(r["dp_hi"] - r["ri_lo"])]
        r["write"] = aperture(r, "sp_lo", "sp_hi")
        r["fullsync"] = aperture(r, "sync_lo", "sync_hi")
        r["dp_irq_upper"] = signed(r["irq_hi"] - r["dp_lo"])
        if r["tap"]:
            r["cut"] = aperture(r, "tap_lo", "tap_hi")
            r["cut_after_writer"] = [signed(r["tap_lo"] - r["sp_hi"]), signed(r["tap_hi"] - r["sp_lo"])]
        if r["observer"] in ("donor", "input"):
            r["value_class"] = donor_class(r)
        if r["observer"] == "output":
            r["value_class"] = output_class(r["client"], r["tap_value"])
        if r["observer"] == "current":
            r["intake_complete"] = r["tap_value"] == r["end"]
        if r["observer"] == "status":
            r["pipe_busy"] = bool(r["tap_value"] & 0x20)
        if r["observer"] == "sp-status":
            r["sp_busy"] = bool(r["tap_value"] & 4)
        rows.append(r)
    return head, rows, scope


def cohort(r):
    return r["mode"], r["parcel"], r["page"], r["phase"]


def paired_phase(a, b):
    return (a["ri"] == b["ri"] and intersection(a["offer_ri"], b["offer_ri"]) is not None)


def output_bounds(phases):
    observations = defaultdict(list)
    for taps in phases.values():
        control = taps.get("off")
        if control is None:
            continue
        for writer in ("off", "disjoint"):
            r = taps.get(writer)
            if (r and paired_phase(r, control) and r["operand"] == ["old-input"] * 2 and
                    intersection(r["cut"], control["cut"]) is not None):
                observations[writer].append(r)
    result = {}
    for writer, visits in observations.items():
        old = max((r["cut"][0] for r in visits if all(
                  s in ("initial-color", "clear-or-rejected") for s in r["value_class"])), default=None)
        new = min((r["cut"][1] for r in visits if r["value_class"] == ["old-input"] * 2), default=None)
        result[writer] = [old, new]
    return result


def classify(rows):
    cells = defaultdict(list)
    for r in rows:
        if not r["flags"]:
            cells[cohort(r)].append(r)
    reports = []
    for key, visits in cells.items():
        intake = [r for r in visits if r["writer"] == "off" and r["observer"] == "current"]
        report = dict(key=key, write_edges=[], operand_sweep=[], output_pairs=[],
                      intake_control=[
                          max((r["cut"][0] for r in intake if not r["intake_complete"]), default=None),
                          min((r["cut"][1] for r in intake if r["intake_complete"]), default=None),
                      ])
        writers = defaultdict(list)
        phases = defaultdict(dict)
        for r in visits:
            writers[r["writer"], r["write_age"]].append(r)
            if r["observer"] == "output":
                phases[r["write_age"], r["tap_age"]][r["writer"]] = r
        for (writer, age), arms in writers.items():
            unprobed = next((r for r in arms if r["observer"] == "none"), None)
            for sample in ("donor", "input"):
                observed = [r for r in arms if r["observer"] == sample]
                if not observed:
                    continue
                reference = unprobed or observed[0]
                matched = [r for r in observed if paired_phase(r, reference) and
                           intersection(r["write"], reference["write"]) is not None]
                latest_old = max((r["cut"][0] for r in matched if r["value_class"] == ["old"] * 2), default=None)
                first_new = min((r["cut"][1] for r in matched if r["value_class"] == ["new"] * 2), default=None)
                report["write_edges"].append(dict(writer=writer, age=age, witness=sample, cut=[latest_old, first_new],
                                                 inverted=latest_old is not None and first_new is not None and
                                                 latest_old > first_new,
                                                 reference=reference["index"], rows=[r["index"] for r in matched],
                                                 unmatched=[r["index"] for r in observed if r not in matched]))
            if writer != "tagged":
                continue
            if unprobed is None:
                continue
            complete = sorted(r["index"] for r in arms if r.get("intake_complete") and paired_phase(r, unprobed)
                              and r["cut"][1] <= unprobed["write"][0] and intersection(r["write"], unprobed["write"]))
            independent = sorted(r["index"] for r in intake if r["intake_complete"] and paired_phase(r, unprobed)
                                 and r["cut"][1] <= unprobed["write"][0])
            report["operand_sweep"].append(dict(index=unprobed["index"], age=age, writer_offer=unprobed["write"],
                                               classification=unprobed["operand"], intake_before_writer=complete,
                                               quiet_intake_before_writer=independent,
                                               changed_with_observer=[
                                                   r["index"] for r in arms if r["operand"] != unprobed["operand"]
                                                   and paired_phase(r, unprobed)
                                                   and intersection(r["write"], unprobed["write"])]))
        for taps in phases.values():
            control = taps.get("off")
            if control is None:
                continue
            for writer in ("tagged", "disjoint"):
                r = taps.get(writer)
                if r is None:
                    continue
                report["output_pairs"].append(dict(
                    index=r["index"], control=control["index"], writer=writer,
                    same_phase=paired_phase(r, control),
                    shared_cut=intersection(r["cut"], control["cut"]),
                    opening_delta=difference(r["cut"], control["cut"]),
                    operand=r["operand"], operand_control=control["operand"],
                    sample=r["value_class"], sample_control=control["value_class"]))
        decisive = report["operand_sweep"]
        new = [r for r in decisive if r["classification"] == ["new-input"] * 2]
        old = [r for r in decisive if r["classification"] == ["old-input"] * 2]
        report["last_new_offer"] = max(new, key=lambda r: r["writer_offer"][0], default=None)
        report["first_old_offer"] = min(old, key=lambda r: r["writer_offer"][0], default=None)
        report["matched_old_operand_publication"] = output_bounds(phases)
        reports.append(report)
    return reports


def main():
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument("packet", type=Path)
    arg.add_argument("--check", action="store_true")
    options = arg.parse_args()
    head, rows, scope = decode(options.packet.read_bytes())
    print(json.dumps(dict(header=head, rows=rows, comparisons=classify(rows)), indent=2))
    expected = {2: 1336, 3: 1444}.get(head["version"])
    if expected is not None and head["profile"] in (0, 3):
        expected = 64
    if options.check and (head["flags"] or not rows or (expected and len(rows) != expected) or
                          any(r["flags"] for r in rows) or
                          (scope and scope["result"] != [1, 0, 0, 0])):
        arg.exit(1, "RTI1 guest checks did not all pass\n")


if __name__ == "__main__":
    main()
