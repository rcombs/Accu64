#!/usr/bin/env python3
"""Decode the VI→SIG0→ERET crossover and the pending-IP2 Status controls."""

from argparse import ArgumentParser
import json
from pathlib import Path
from struct import Struct

from check_rdp_triangle_pipeline import delta, interval, shared, signed
from scope_mailbox import decode as decode_mailbox

HEADER = Struct(">4s57I")
ROW = Struct(">57I")
HEADER_FIELDS = """
magic version count completed flags stride arms live_slots vector handler runner release signal eret vi_return
vi_markers vi_markers_end mtc0 ie_markers ie_markers_end runner_end live anchor compare release_age
worker worker_poll worker_break source local dma_bytes slots0 slots1 slots2 slots3 slots4
vector_before0 vector_before1 vector_after0 vector_after1 mask_before mask_after status_before status_after
vi_control vi_origin vi_width vi_intr vi_current vi_burst vi_vsync vi_hsync vi_leap vi_hstart vi_vstart
vi_vburst vi_x_scale vi_y_scale
""".split()
ROW_FIELDS = """
visit flags ri_before ri_after status pc mem dram len raw_mi after_ack result work guard payload_hash payload_errors
""".split()
TIME_FIELDS = """
mode slots dma prior_beam beam beam_lo beam_hi release_lo release_hi vi_entry vi_epc vi_mi vi_ack
dma_lo dma_hi sp_at_sig sig_lo sig_hi exit_count sp_entry sp_epc sp_cause sp_sr sp_mi sp_markers
sp_ack_lo sp_ack_hi sp_ack_mi sp_eret first_return marker_close markers raw_clear raw_lo raw_hi raw_word
ie_sr ie_mi ie_open stop done
""".split()
MODES = ("live", "raw-mi", "raw-halt", "vi-only", "ie-pending", "ie-early", "ie-dry")


def expected(index, slots):
    cases = len(slots) + 3
    if index >= 2 * cases:
        return 4 + index - 2 * cases, 0, 0
    dma, arm = divmod(index, cases)
    return (0, slots[arm], dma) if arm < len(slots) else (1 + arm - len(slots), 0, dma)


def decode(raw):
    if raw.startswith(b"ASMB"):
        head, raw = decode_mailbox(raw)
        if (head["id"], head["parameter"], head["status"]) != (1554, 0, 0):
            raise ValueError("unexpected SYE1 mailbox selector")
    if len(raw) < HEADER.size:
        raise ValueError("SYE1 truncated header")
    p = dict(zip(HEADER_FIELDS, HEADER.unpack_from(raw), strict=True))
    if (p["magic"], p["version"], p["stride"], p["live_slots"], p["arms"]) != (b"SYE1", 1, ROW.size, 5, 19):
        raise ValueError("unsupported SYE1 packet")
    if (p["count"] != 2 * p["arms"] or p["completed"] > p["count"] or
            len(raw) != HEADER.size + p["completed"] * ROW.size):
        raise ValueError("SYE1 packet dimensions differ")
    slots = [p[f"slots{i}"] for i in range(p["live_slots"])]
    p["magic"] = "SYE1"
    rows = p["rows"] = []
    for i, words in enumerate(ROW.iter_unpack(raw[HEADER.size:])):
        r = dict(zip(ROW_FIELDS, words[:16], strict=True))
        t = r["time"] = dict(zip(TIME_FIELDS, words[16:], strict=True))
        visit, slot = divmod(i, p["arms"])
        index = p["arms"] - 1 - slot if visit else slot
        if r["visit"] != visit or (t["mode"], t["slots"], t["dma"]) != expected(index, slots):
            raise ValueError(f"SYE1 reciprocal arm mismatch at visit {visit}, slot {slot}")
        r["mode"] = MODES[t["mode"]]
        rows.append(r)
    return p


def check(p):
    if p["flags"] or p["count"] != p["completed"]:
        rows = [(r["visit"], r["mode"], r["time"]["dma"], r["time"]["slots"],
                 hex(r["flags"]), r["time"]["stop"]) for r in p["rows"] if r["flags"]]
        raise ValueError(f"SYE1 {p['completed']}/{p['count']}, flags {p['flags']:#x}, failed visits {rows}")
    for reg in ("mask", "status", "vector"):
        keys = ("0", "1") if reg == "vector" else ("",)
        if any(p[f"{reg}_before{x}"] != p[f"{reg}_after{x}"] for x in keys):
            raise ValueError(f"SYE1 changed saved {reg}")
    for r in p["rows"]:
        t = r["time"]
        if (r["flags"] or r["after_ack"] & 9 or r["payload_errors"] or t["stop"] or not t["done"] or
                (r["mode"] in ("live", "ie-pending", "ie-early") and not t["sp_entry"])):
            raise ValueError(f"SYE1 missing witness in {r['visit']}, {r['mode']}")


def at_beam(t, lo, hi=None):
    return interval(lo, lo if hi is None else hi, t["beam_lo"], t["beam_hi"])


def analysis(p):
    visits = {}
    for row in p["rows"]:
        if row["flags"]:
            continue
        t = row["time"]
        visits.setdefault(row["visit"], {}).setdefault(t["dma"], {})[row["mode"], t["slots"]] = row
    result = {}
    for visit, groups in visits.items():
        cohort = result[str(visit)] = {}
        for dma, rows in groups.items():
            raw = {mode: rows.get((mode, 0)) for mode in ("raw-mi", "raw-halt")}
            for (mode, slots), r in rows.items():
                t = r["time"]
                key = f"{'dma' if dma else 'dry'}/{mode}/{slots}"
                out = cohort[key] = {"release": at_beam(t, t["release_lo"], t["release_hi"]),
                                     "sp_at_sig": t["sp_at_sig"], "work": r["work"]}
                if t["vi_entry"]:
                    out["offer"] = at_beam(t, t["sig_lo"], t["sig_hi"])
                    out["vi_to_offer"] = interval(t["sig_lo"], t["sig_hi"], t["vi_entry"], t["vi_entry"])
                    out["offer_to_eret_stamp"] = interval(t["exit_count"], t["exit_count"], t["sig_lo"], t["sig_hi"])
                if mode in raw:
                    out["edge_from_offer"] = interval(t["raw_clear"], t["raw_hi"], t["sig_lo"], t["sig_hi"])
                if t["sp_entry"]:
                    out["entry_epc"] = hex(t["sp_epc"])
                    out["entry_bd"] = bool(t["sp_cause"] >> 31)
                    out["retired_markers"] = t["sp_markers"].bit_count()
                    out["entry_minus_return_mark"] = signed(t["sp_entry"], t["first_return"])
                if mode.startswith("ie-"):
                    out["mi_before_mtc0"] = t["ie_mi"]
                    if t["sp_entry"]:
                        out["epc_words_after_mtc0"] = signed(t["sp_epc"], p["mtc0"]) // 4
                        out["entry_from_mtc0_bracket_open"] = signed(t["sp_entry"], t["ie_open"])
                if mode != "live":
                    continue
                out["delivery"] = ("before-first-return-instruction" if t["sp_epc"] == p["vi_return"]
                                   else "after-return-instruction")
                out["raw_pairs"] = pairs = {}
                for kind, observer in raw.items():
                    if observer is None:
                        continue
                    s = observer["time"]
                    edge = interval(s["raw_clear"], s["raw_hi"], s["sig_lo"], s["sig_hi"])
                    opening = shared(out["offer"], at_beam(s, s["sig_lo"], s["sig_hi"]))
                    release = shared(out["release"], at_beam(s, s["release_lo"], s["release_hi"]))
                    same_work = r["result"] == observer["result"] and r["work"] == observer["work"]
                    compared = delta(edge, out["offer_to_eret_stamp"]) if opening and release and same_work else None
                    pairs[kind] = {
                        "shared_offer": opening, "shared_release": release, "same_work": same_work,
                        "edge_from_offer": edge, "edge_minus_eret_stamp": compared,
                    }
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
    if not args.rows:
        del p["rows"]
    print(json.dumps(p, indent=2))


if __name__ == "__main__":
    main()
