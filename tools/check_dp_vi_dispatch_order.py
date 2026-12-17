#!/usr/bin/env python3
"""Decode reciprocal DP FullSync and VI dispatch timing packets."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s48I")
ARM = Struct(">80I")
HEAD = """
magic version count completed flags stride profiles modes vector handler dispatch runner offer
resume post post_end frame live i_alias i_sham d_alias d_sham post_data anchor line list pixels
vector_before0 vector_before1 vector_after0 vector_after1 mask_before mask_after status_before status_after
vi_control vi_origin vi_width vi_intr vi_current vi_burst vi_vsync vi_hsync vi_leap vi_hstart vi_vstart
vi_vburst vi_x_scale vi_y_scale
""".split()
ARM_NAMES = "visit profile mode flags ri_before ri_after start end current dpc_status final_mi after_ack errors".split()
LIVE_NAMES = """
age end allowed expected raw hold old_beam beam anchor_lo anchor_hi offer_lo offer_hi enable held_lo held_hi
held_mi serviced entries post_open post_close post_sum stop raw_seen i_tag d_tag post_pc
""".split()
EDGE_NAMES = "last_clear_lo positive_lo positive_hi mi".split()
IRQ_NAMES = "entry saved dispatch epc cause status mi mi_lo mi_hi source ack_lo ack_hi ack_mi eret resume beam".split()
PROFILES = ("vi-only", "early", "early-masked", "held", "near-a", "near-b", "near-c", "late")
MODES = ("warm", "displaced", "raw")
MI_VI, MI_DP, MI_BOTH = 8, 32, 40


def decode(raw):
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
        if (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (1553, 0, 0):
            raise ValueError("unexpected DVO1 mailbox selector")
    if len(raw) < HEADER.size:
        raise ValueError("DVO1 truncated header")
    p = dict(zip(HEAD, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"], p["profiles"], p["modes"]) != (
        b"DVO1", 1, ARM.size, len(PROFILES), len(MODES)
    ):
        raise ValueError("unsupported DVO1 packet")
    arms = p["profiles"] * p["modes"]
    if (p["count"] != 2 * arms or p["completed"] > p["count"] or
            len(raw) != HEADER.size + p["completed"] * ARM.size):
        raise ValueError("DVO1 packet dimensions differ")

    p["magic"] = "DVO1"
    rows = p["rows"] = []
    for i, words in enumerate(ARM.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ARM_NAMES, words[:13], strict=True))
        order, slot = divmod(i, arms)
        profile, mode = divmod(arms - 1 - slot if order else slot, len(MODES))
        if (r["visit"], r["profile"], r["mode"]) != (order, profile, mode):
            raise ValueError("DVO1 reciprocal arm mismatch")
        r["profile_name"], r["mode_name"] = PROFILES[profile], MODES[mode]
        t = r["time"] = dict(zip(LIVE_NAMES, words[13:39], strict=True))
        t["raw_dp"] = dict(zip(EDGE_NAMES, words[39:43], strict=True))
        t["raw_vi"] = dict(zip(EDGE_NAMES, words[43:47], strict=True))
        t["irq"] = [dict(zip(IRQ_NAMES, words[j:j + 16], strict=True)) for j in (47, 63)]
        t["exit_pc"] = words[79]
        rows.append(r)
    return p


def check(p):
    if p["flags"] or p["completed"] != p["count"]:
        rows = [(r["visit"], r["profile_name"], r["mode_name"], hex(r["flags"]), r["time"]["stop"])
                for r in p["rows"] if r["flags"]]
        raise ValueError(f"DVO1 {p['completed']}/{p['count']}, flags {p['flags']:#x}, failed visits {rows}")
    for register in ("vector", "mask", "status"):
        fields = ("0", "1") if register == "vector" else ("",)
        if any(p[f"{register}_before{f}"] != p[f"{register}_after{f}"] for f in fields):
            raise ValueError(f"DVO1 changed {register} across the run")
    for r in p["rows"]:
        t = r["time"]
        bits = [s["source"] for s in t["irq"][:t["entries"]]]
        expected = [bit for bit in (MI_VI, MI_DP) if bit & t["expected"]]
        if (r["flags"] or r["errors"] or t["stop"] or r["after_ack"] & MI_BOTH or
                (t["raw"] and (bits or t["raw_seen"] != t["expected"])) or
                (not t["raw"] and sorted(bits) != expected)):
            raise ValueError(f"DVO1 wrong witness in {r['visit']} {r['profile_name']} {r['mode_name']}")


def relative(t, lo, hi=None):
    return interval(lo, lo if hi is None else hi, t["anchor_lo"], t["anchor_hi"])


def spans(t, irq):
    return {
        "entry_to_ack": interval(irq["ack_lo"], irq["ack_hi"], irq["entry"], irq["entry"]),
        "entry_to_saved": signed(irq["saved"], irq["entry"]),
        "saved_to_dispatch": signed(irq["dispatch"], irq["saved"]),
        "entry_to_first_return": signed(irq["resume"], irq["entry"]),
        "return_to_post_open": signed(t["post_open"], irq["resume"]),
        "post_open_to_close": signed(t["post_close"], t["post_open"]),
        "entry_to_post_close": signed(t["post_close"], irq["entry"]),
    }


def classify(p, t, vi, dp):
    if dp is None:
        return "dp-not-delivered"
    if dp["mi"] & MI_BOTH == MI_BOTH or vi["mi"] & MI_BOTH == MI_BOTH:
        return "both-observed-pending"
    if signed(vi["entry"], dp["resume"]) >= 0:
        return "dp-return-before-vi-entry"
    if p["post"] <= dp["epc"] < p["post_end"]:
        return "dp-interrupts-post-vi"
    if signed(dp["entry"], t["post_close"]) > 0:
        return "dp-after-post-vi"
    return "boundary"


def analyze(p):
    visits = {}
    for r in p["rows"]:
        if not r["flags"]:
            visits.setdefault(r["visit"], {}).setdefault(r["profile_name"], {})[r["mode_name"]] = r["time"]
    cohorts = {}
    for visit, profiles in visits.items():
        rows = cohorts[str(visit)] = {}
        for profile, modes in profiles.items():
            raw = modes.get("raw")
            raw_edges = {}
            if raw:
                for name in ("vi", "dp"):
                    s = raw[f"raw_{name}"]
                    if s["mi"]:
                        raw_edges[name] = relative(raw, s["last_clear_lo"], s["positive_hi"])
            for mode, t in modes.items():
                if mode == "raw":
                    continue
                by_source = {x["source"]: x for x in t["irq"][:t["entries"]]}
                vi, dp = by_source[MI_VI], by_source.get(MI_DP)
                lengths = spans(t, vi)
                controls = {}
                for control in ("vi-only", "early-masked"):
                    b = profiles.get(control, {}).get(mode)
                    if b:
                        bvi = next(x for x in b["irq"] if x["source"] == MI_VI)
                        base = spans(b, bvi)
                        controls[control] = {
                            k: delta(n, base[k]) if k == "entry_to_ack" else n - base[k]
                            for k, n in lengths.items()
                        }
                opening = relative(t, t["offer_lo"], t["offer_hi"])
                raw_opening = relative(raw, raw["offer_lo"], raw["offer_hi"]) if raw else None
                entry = relative(t, vi["entry"])
                rows[f"{profile}/{mode}"] = {
                    "order": classify(p, t, vi, dp),
                    "dp_entry_minus_vi": signed(dp["entry"], vi["entry"]) if dp else None,
                    "offer": opening, "raw_offer": raw_opening,
                    "shared_offer": shared(opening, raw_opening) if raw_opening else None,
                    "raw_edges": raw_edges,
                    "raw_dp_from_offer": interval(raw["raw_dp"]["last_clear_lo"], raw["raw_dp"]["positive_hi"],
                                                  raw["offer_lo"], raw["offer_hi"]) if "dp" in raw_edges else None,
                    "held_sample": relative(t, t["held_lo"], t["held_hi"]) if t["hold"] else None,
                    "held_mi": t["held_mi"] if t["hold"] else None,
                    "vi_entry_from_anchor": entry,
                    "vi_entry_minus_raw_vi": delta(entry, raw_edges["vi"]) if "vi" in raw_edges else None,
                    "spans": lengths, "signed_spans_vs_controls": controls,
                }
    return cohorts


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rows", action="store_true")
    args = parser.parse_args()
    data = decode(args.packet.read_bytes())
    if args.check:
        check(data)
    data["contrasts"] = analyze(data)
    if not args.rows:
        del data["rows"]
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
