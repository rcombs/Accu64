#!/usr/bin/env python3
"""Decode VPR1 and compare fixed mixed cache work across the natural VI edge."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s56I")
ROW = Struct(">174I")
HEAD = """
magic version count completed errors stride arms phases modes sampler offer group live sink command color depth
texture scan cpu d_line d_alias i_alias command_bytes draws draw_width draw_height groups period first_age wait_step
early late v_end fine_groups fine_lead initial_sp initial_dp initial_mi initial_ai_len initial_ai_status initial_pi initial_si
vi_control vi_origin vi_width vi_intr vi_current vi_burst vi_vsync vi_hsync vi_leap vi_hstart
vi_vstart vi_vburst vi_x vi_y
""".split()
ROW_FIELDS = """
visit phase mode errors command_hash color_hash depth_hash touched guards pixel sp_before sp_after ri_before ri_after
final_start final_end final_current final_status final_mi after_ack
""".split()
TIME_FIELDS = """
start end line i0 i1 d0 d1 sink dirty saved_lo saved_hi i_pre d0_pre d1_pre d2_pre i_post d0_post d1_post d2_post
backing0 backing1 last_i last_d previous beam beam_lo beam_hi offer_lo offer_hi first_open first_close last_open
last_close completed data_errors late_groups
""".split()
EDGE_FIELDS = "last_clear first_open first_close beam".split()
CUT_FIELDS = "current_lo current current_hi mi_lo mi mi_hi beam status end close gate".split()
PHASES = ("early", "late")
MODES = ("resident", "mixed-clean", "mixed-dirty")
DELTA_REFERENCES = ((-7950, -6900), (-10510, -9450), (-10770, -9710))
INTERACTION_REFERENCES = {1: (-3350, -1510), 2: (-3350, -2030)}
IRQ_MAX_WIDTH = {4: 96, 5: 96, 6: 288, 7: 288}


def decode(raw):
    mailbox_id = None
    if raw.startswith(b"ASMB"):
        head, raw = decode_mailbox(raw)
        mailbox_id = head["id"]
        if mailbox_id not in (1555, 1575) or (head["parameter"], head["status"]) != (0, 0):
            raise ValueError("unexpected VPR1 mailbox selector")
    if len(raw) < HEADER.size:
        raise ValueError("VPR1 truncated header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    short = p["version"] in (2, 3, 5, 7)
    sample_modes = (0, 2) if p["version"] in (3, 5, 7) else (0, 1, 2)
    if (p["version"] not in (1, 2, 3, 4, 5, 6, 7) or mailbox_id not in (None, 1575 if short else 1555) or
            (p["magic"], p["stride"], p["phases"], p["modes"], p["arms"]) != (b"VPR1", ROW.size, 2, 3, 2 * len(sample_modes))):
        raise ValueError("unsupported VPR1 packet")
    if (p["count"] != (1 if short else 2) * p["arms"] or p["completed"] > p["count"] or
            len(raw) != HEADER.size + p["completed"] * ROW.size):
        raise ValueError("VPR1 unexpected packet dimensions")
    p["magic"] = "VPR1"
    rows = p["rows"] = []
    for i, values in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        row = dict(zip(ROW_FIELDS, values[:20], strict=True))
        visit, slot = divmod(i, p["arms"])
        phase, arm = divmod(p["arms"] - 1 - slot if visit else slot, len(sample_modes))
        mode = sample_modes[arm]
        if (row["visit"], row["phase"], row["mode"]) != (visit, phase, mode):
            raise ValueError(f"VPR1 reciprocal arm mismatch at visit {visit}, slot {slot}")
        row["phase_name"], row["mode_name"] = PHASES[phase], MODES[mode]
        t = row["time"] = dict(zip(TIME_FIELDS, values[20:56], strict=True))
        t["cursor_edge"] = dict(zip(EDGE_FIELDS, values[56:60], strict=True))
        t["mi_edge"] = dict(zip(EDGE_FIELDS, values[60:64], strict=True))
        t["cuts"] = [dict(zip(CUT_FIELDS, values[j:j + 11], strict=True)) for j in range(64, len(values), 11)]
        rows.append(row)
    return p


def check(p):
    if p["errors"] or p["count"] != p["completed"]:
        bad = [(r["visit"], r["phase_name"], r["mode_name"], hex(r["errors"])) for r in p["rows"] if r["errors"]]
        raise ValueError(f"VPR1 {p['completed']}/{p['count']}, errors {p['errors']:#x}, failed visits {bad}")
    for r in p["rows"]:
        t = r["time"]
        touched = 12 if p["version"] in (3, 5, 7) else p["draw_width"] * p["draw_height"]
        if (r["errors"] or r["guards"] or r["touched"] != touched or r["after_ack"] & 0x20 or not r["final_mi"] & 0x20 or
                t["completed"] != p["groups"] or t["data_errors"] or r["final_current"] != t["end"]):
            raise ValueError(f"VPR1 missing witness in {r['visit']} {r['phase_name']} {r['mode_name']}")


def phase_window(t, cut):
    return interval(cut["current_lo"], cut["current_hi"], t["offer_lo"], t["offer_hi"])


def relative_edge(t, s):
    if not s["first_close"]:
        return None
    opening = s["last_clear"] or t["offer_lo"]
    lo, hi = interval(opening, s["first_close"], t["offer_lo"], t["offer_hi"])
    return [max(0, lo), hi]


def summarize(p, row):
    t = row["time"]
    counts = t["completed"]
    out = {
        "launch": interval(t["offer_lo"], t["offer_hi"], t["beam_lo"], t["beam_hi"]),
        "burst": interval(t["first_open"], t["last_close"], t["offer_lo"], t["offer_hi"]),
        "work": {
            "completed_calls": counts, "completed_loads": 3 * counts, "stores": counts,
            "i_conflicts": counts if row["mode"] else 0,
            "d_conflicts": 3 * counts if row["mode"] else 0,
            "dirty_replacements": counts if row["mode"] == 2 else 0,
            "late_groups": t["late_groups"],
        },
        "cuts": [{
            "at": phase_window(t, s), "beam": s["beam"] & 0x3fe, "cursor_bytes": s["current"] - t["start"],
            "mi": s["mi"], "status": s["status"], "programmed": signed(s["gate"], t["offer_hi"]),
        } for s in t["cuts"]],
    }
    for kind in ("cursor_edge", "mi_edge"):
        s = t[kind]
        band = relative_edge(t, s)
        out[kind] = {"age": band, "beam": s["beam"] & 0x3fe, "left_censored": not s["last_clear"],
                     "earliest_after_burst": bool(s["last_clear"] and signed(s["last_clear"], t["last_close"]) >= 0)}
    if row["phase"]:
        # This is a beam-counter bracket at the programmed V_END, not a
        # timestamp of the last VI memory request.
        before = [s for s in t["cuts"] if p["late"] <= (s["beam"] & 0x3fe) < p["v_end"]]
        after = [s for s in t["cuts"] if (s["beam"] & 0x3fe) > p["v_end"]]
        if before and after:
            lo, hi = before[-1], after[0]
            out["programmed_vertical_edge"] = {
                "age": interval(lo["mi_hi"], hi["close"], t["offer_lo"], t["offer_hi"]),
                "beam": [lo["beam"], hi["beam"]],
                "cursor_bytes": [lo["current"] - t["start"], hi["current"] - t["start"]],
            }
    return out


def compare(a, b):
    return {key: delta(a[key]["age"], b[key]["age"]) for key in ("cursor_edge", "mi_edge")
            if a[key]["age"] and b[key]["age"]}


def analysis(p):
    visits = {}
    for row in p["rows"]:
        if not row["errors"]:
            visits.setdefault(row["visit"], {})[row["phase_name"], row["mode_name"]] = summarize(p, row)
    result = {}
    for visit, group in visits.items():
        arms = {"/".join(key): r for key, r in group.items()}
        out = result[str(visit)] = {"arms": arms, "late_minus_early": {}, "pressure": {}, "interaction": {}}
        if len(group) != p["arms"]:
            continue
        modes = [mode for mode in MODES if ("early", mode) in group]
        for mode in modes:
            early, late = group["early", mode], group["late", mode]
            opening = shared(early["launch"], late["launch"])
            out["late_minus_early"][mode] = {"shared_launch": opening,
                                            "signed": compare(late, early) if opening else {}}
        contrasts = (("mixed-clean", "resident"), ("mixed-dirty", "resident"), ("mixed-dirty", "mixed-clean"))
        for mode, control in contrasts:
            if mode not in modes or control not in modes:
                continue
            name = f"{mode}-minus-{control}"
            within_phase = {}
            for phase in PHASES:
                r, base = group[phase, mode], group[phase, control]
                opening = shared(r["launch"], base["launch"])
                within_phase[phase] = compare(r, base) if opening else {}
                out["pressure"].setdefault(phase, {})[name] = {
                    "shared_launch": opening, "signed": within_phase[phase],
                }
            openings = shared(*(group[phase, m]["launch"] for phase in PHASES for m in (mode, control)))
            early, late = within_phase["early"], within_phase["late"]
            out["interaction"][name] = {
                "shared_launch": openings,
                "signed": {key: delta(value, early[key]) for key, value in late.items()
                           if openings and key in early},
            }
    return result


def constraint(observed, reference):
    lo, hi = observed
    minimum, maximum = reference
    return {"observed": observed, "reference": reference, "intersection": shared(observed, reference),
            "representative": hi if hi < minimum else lo if lo > maximum else max(lo, minimum)}


def score_audit(p):
    """Expose raw intervals and the feasible set even when the timing grade fails."""
    width_limit = IRQ_MAX_WIDTH.get(p["version"])
    compact = p["version"] in (3, 5, 7)
    result = []
    for offset in range(0, len(p["rows"]), p["arms"]):
        rows = p["rows"][offset:offset + p["arms"]]
        if len(rows) < p["arms"] or any(r["errors"] & ~512 for r in rows):
            continue
        launch, irq, apertures, bad = [], {}, {}, []
        for r in rows:
            t = r["time"]
            s = t["mi_edge"]
            key = r["phase"], r["mode"]
            name = f"{r['phase_name']}/{r['mode_name']}"
            launch.append(interval(t["offer_lo"], t["offer_hi"], t["beam_lo"], t["beam_hi"]))
            band = interval(s["last_clear"], s["first_close"], t["offer_lo"], t["offer_hi"])
            if (not s["last_clear"] or band[0] > band[1] or width_limit is not None and (
                    band[1] - band[0] > width_limit or
                    not 0 <= signed(s["first_open"], s["last_clear"]) <= width_limit or
                    not 0 <= signed(s["first_close"], s["first_open"]) <= width_limit)):
                bad.append(name)
            irq[key] = band
            apertures[name] = {"age": band, "age_width": band[1] - band[0],
                               "offer_width": signed(t["offer_hi"], t["offer_lo"]),
                               "poll_width": signed(s["first_close"], s["last_clear"])}
        opening = shared(*launch)
        out = {"visit": rows[0]["visit"], "shared_launch": opening, "invalid_irq": bad,
               "max_irq_width": width_limit,
               "irq": apertures}
        result.append(out)
        if bad or opening is None:
            out["timing_passed"] = False
            continue
        modes = [m for m in range(len(MODES)) if (0, m) in irq]
        late = {m: constraint(delta(irq[1, m], irq[0, m]),
                              (-12050, -9710) if compact and m == 2 else DELTA_REFERENCES[m]) for m in modes}
        interactions = {m: constraint(delta(late[m]["observed"], late[0]["observed"]), INTERACTION_REFERENCES[m])
                        for m in modes if m}
        out["late_minus_early"] = {MODES[m]: c for m, c in late.items()}
        out["interactions"] = {MODES[m]: c for m, c in interactions.items()}
        independent = all(c["intersection"] is not None for c in (*late.values(), *interactions.values()))
        resident = late[0]["intersection"]
        if independent:
            projections = [resident, *(delta(late[m]["intersection"], INTERACTION_REFERENCES[m])
                                       for m in interactions)]
            joint = [max(lo for lo, _ in projections), min(hi for _, hi in projections)]
            out["joint_gap_count"] = max(0, joint[0] - joint[1])
            resident = joint if joint[0] <= joint[1] else None
        out["independent_passed"] = independent
        out["joint_resident"] = resident if independent else None
        out["timing_passed"] = independent and (width_limit is None or resident is not None)
    return result


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    p = decode(args.packet.read_bytes())
    if args.check:
        check(p)
    p["analysis"] = analysis(p)
    p["score"] = score_audit(p)
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
