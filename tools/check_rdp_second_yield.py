#!/usr/bin/env python3
"""Decode second-yield research data and check captures from older ROMs."""

import argparse
from hashlib import sha256
from itertools import product
import json
from pathlib import Path
import struct

if __package__:
    from .check_vi_mailbox_deadline import difference
else:
    from check_vi_mailbox_deadline import difference

HEADER = struct.Struct(">18I")
ROW = struct.Struct(">826I")
PUBLICATION_ROW = struct.Struct(">860I")
ORIGIN_ROW = struct.Struct(">862I")
TEXTURED_ROW = struct.Struct(">863I")
Z_MODE_ROW = struct.Struct(">868I")
TERMINAL_ROW = struct.Struct(">891I")
EVENT_ROW = struct.Struct(">950I")
CADENCE_ROW = struct.Struct(">919I")
ROW_BY_VERSION = (ROW, ROW, PUBLICATION_ROW, ORIGIN_ROW, TEXTURED_ROW, Z_MODE_ROW,
                  TERMINAL_ROW, EVENT_ROW, CADENCE_ROW)
CUTS = ("release1", "request1", "audio1", "release2", "request2", "audio2", "release3")
DEADLINES = (640, 2200, 8500, 14000, 29000, 58000, 65000)
DRAIN_DEADLINES = (640, 2200, 8500, 74000, 89000, 118000, 125000)
PUBLICATION_DEADLINES = (640, 2200, 8500, 220000, 235000, 264000, 271000)
IRQS = ("yield1", "audio_end1", "yield2", "audio_end2", "final_sp", "dp")
MILESTONES = ("old_tail", "successor", "terminal")
ORIGINAL_ARMS = ("live_wrap", "live_linear", "short_wrap", "draw_audio", "draw_sham", "nop_audio", "nop_sham")
PUBLICATION = len(ORIGINAL_ARMS)
ARMS = ORIGINAL_ARMS + tuple(f"{video}_{mode}_color{c}_z{z}"
    for mode, video, z, c in product(("z_on", "z_off"), ("blank", "visible"), range(2), range(2)))
PUBLICATION_MODES = len(ARMS) - PUBLICATION
ORIGIN_ARMS = ARMS + tuple(f"{name}_reciprocal_scan" for name in ARMS[PUBLICATION:])
TEXTURED = len(ORIGIN_ARMS)
TEXTURED_ARMS = ORIGIN_ARMS + tuple(f"0f_{name}" for name in ORIGIN_ARMS[PUBLICATION:])
Z_MODE_WORDS = (0x00552078, 0x00552478, 0x00442478)
Z_MODE_LAYOUTS = tuple(TEXTURED + origin * PUBLICATION_MODES + layout
                      for origin, layout in product(range(2), range(8)))
Z_MODE_ARMS = tuple(f"{word:08x}_{TEXTURED_ARMS[arm]}"
                    for word, arm in product(Z_MODE_WORDS, Z_MODE_LAYOUTS))
TAIL_OBSERVERS = ("mi", "current", "color", "depth")
TERMINAL_ARMS = tuple(f"{size}_{layout}_{observer}" for size, layout, observer in
                      product(("large", "short"), ("wrap", "linear"), TAIL_OBSERVERS))
EVENT_ARMS = ("vi_draw", "vi_nop", "vi_and_dp_draw", "vi_and_dp_nop", "vi_short", "vi_and_dp_short")
CADENCE_MODES = ("register", "pixel", "same_row", "remote")
CADENCE_ARMS = tuple(f"{size}_{layout}_{period}_{mode}"
                     for size, layout, period, mode in
                     product(("large", "short"), ("wrap", "linear"), (384, 1536), CADENCE_MODES))
ARMS_BY_VERSION = (ORIGINAL_ARMS[:3], ORIGINAL_ARMS, ARMS, ORIGIN_ARMS, TEXTURED_ARMS,
                   Z_MODE_ARMS, TERMINAL_ARMS, EVENT_ARMS, CADENCE_ARMS)
ORIGIN_STRIDE = 0x200000
DEPTH_OFFSETS = (560, 800)
TEXTURED_OFFSETS = (640, 800)
DEPTH_WORDS = ("early", "original", "late")
SHAM = (4, 6)
NOP = (5, 6)
PREFIX_BYTES, LARGE_BYTES = 8640, 10368
BUSY, PENDING, PIPE, SP, DP = 0x740, 0x600, 0x20, 1, 0x20
START_GCLK = 0x08
REPORT_READY, REPORT_ROM_SCORED = 1, 2
SURFACE = (0x6a08d715, 0xf162b2b5, 0xf001, 0x067f, 0x2a00, 0x2a00)
LIST_HASHES = (0xa088ab05, 0x89a7fd8d)
DRAIN_SURFACE = (0x6a08d715, 0x6b6b46b5, 0xf001, 0x067f, 0x1500, 0x2a00)
DRAIN_HASHES = (0x924f4385, 0x5deebfe5)
DEPTH_CLEAR_HASH = 0xf2fe5bd5
TEXTURED_SURFACE = (0x5ce14b15, 0x6b6b46b5, 0xb801, 0x053f, 0x1500, 0x2a00)
TEXTURED_HASHES = (0x424f4385, 0xf3a7fd8d)
TEXTURE_HASH = 0xef692c3d
DRAIN_VALUES = ("bytes_drained", "unread_at_yield", "unread_before_resume",
                "z_at_yield", "z_before_resume", "z_delta")
DRAIN_PAIRS = ((3, 4), (5, 6), (3, 5), (4, 6))


def named(words, names):
    return dict(zip(names.split(), words, strict=True))


def state(words):
    return dict(count=list(words[:2]), **named(words[2:11],
                "start end current status sp mi_before mi_after beam old_z"),
                starts=list(words[11:13]), offered=list(words[13:17]))


def event(words):
    return dict(count=list(words[:2]), before=state(words[2:19]), seen=state(words[19:36]))


def irq(words):
    return dict(raw=list(words[:2]), ack=list(words[2:4]), seen=state(words[4:21]),
                pc=words[21], after_ack=words[22])


def timing(r):
    c, m, i = r["cut"], r["milestone"], r["irq"]
    def interval(a, b):
        return difference(a, b) if a[1] and b[1] else None
    return dict(
        yield1_minus_request1=interval(i["yield1"]["raw"], c["request1"]["count"]),
        yield2_minus_request2=interval(i["yield2"]["raw"], c["request2"]["count"]),
        final_sp_minus_request2=interval(i["final_sp"]["raw"], c["request2"]["count"]),
        audio1_minus_request1=interval(c["audio1"]["count"], c["request1"]["count"]),
        audio2_minus_request2=interval(c["audio2"]["count"], c["request2"]["count"]),
        yield1_to_resume_store=interval(c["release2"]["count"], i["yield1"]["raw"]),
        audio1_slot=interval(c["release2"]["count"], c["audio1"]["count"]),
        audio1_service=interval(i["audio_end1"]["raw"], c["audio1"]["count"]),
        third_release_to_final_sp=interval(i["final_sp"]["raw"], c["release3"]["count"]),
        lower_offer_minus_request2=interval(r["offer"][2]["count"], c["request2"]["count"]),
        lower_offer_to_successor=interval(m["successor"]["count"], r["offer"][2]["count"]),
        final_sp_to_successor=interval(m["successor"]["count"], i["final_sp"]["raw"]),
        final_sp_to_terminal=interval(m["terminal"]["count"], i["final_sp"]["raw"]),
        final_sp_to_dp=interval(i["dp"]["raw"], i["final_sp"]["raw"]),
        terminal_to_dp=interval(i["dp"]["raw"], m["terminal"]["count"]),
        dp_to_ack=interval(i["dp"]["ack"], i["dp"]["raw"]))


def depth_sample(words, upper, first_yield):
    lo, hi, *rest = words
    result = dict(count=[lo, hi], **named(rest, "target previous_current previous_count current_before "
                             "current_after end status mi_before mi_after early original late guard"))
    result["target_offset"] = result["target"] - upper
    result["advance_from_yield"] = result["target"] - first_yield["current"]
    result["eligible"] = bool(hi and result["current_before"] == result["target"] == result["current_after"]
                              and not (result["mi_before"] | result["mi_after"]) & DP)
    return result


def terminal_tail(words):
    result = named(words[:8], "observer long_list linear unread pre_color pre_depth final_color final_depth")
    for name, offset in (("negative", 8), ("positive", 13), ("promotion", 18)):
        result[name] = dict(count=list(words[offset:offset + 2]),
                            **named(words[offset + 2:offset + 5], "value mi_before mi_after"))
    result["promotion_status"] = words[23]
    result["pre_ack"] = list(words[24:26])
    result.update(named(words[26:], "pre_ack_mi ai_before ai_after vi_control vi_origin"))
    return result


def terminal_timing(row):
    tail, irq = row["tail"], row["irq"]
    final_sp, raw_dp = irq["final_sp"]["raw"], irq["dp"]["raw"]
    seen = tail["positive"]["count"]
    # Each load happens somewhere within its Count aperture. Use the
    # start of the negative bracket and end of the positive bracket.
    edge = [tail["negative"]["count"][0], seen[1]] if tail["negative"]["count"][1] and seen[1] else None
    times = {}
    if edge and final_sp[1] and 0 < tail["observer"] < len(TAIL_OBSERVERS):
        name = ("unused", "terminal", "color", "depth")[tail["observer"]]
        times[f"final_sp_to_{name}"] = difference(edge, final_sp)
        if raw_dp[1]:
            times[f"{name}_to_dp"] = difference(raw_dp, edge)
    if raw_dp[1] and tail["pre_ack"][1]:
        times["raw_dp_to_pre_ack"] = difference(tail["pre_ack"], raw_dp)
        times["pre_ack_to_ack"] = difference(irq["dp"]["ack"], tail["pre_ack"])
    if final_sp[1] and tail["promotion"]["count"][1]:
        times["final_sp_to_first_successor_read"] = difference(tail["promotion"]["count"], final_sp)
    return times


def event_schedule(words):
    return dict(vi_slot=[irq(words[:23]), irq(words[23:46])],
                prefix_dp=irq(words[46:69]), eligible=state(words[69:86]),
                prefix_restart=list(words[86:88]), restart_current=words[88], restarted_end=words[89])


def event_timing(row):
    schedule = row["scheduler"]
    first, second = [v["raw"] for v in schedule["vi_slot"]]
    cut, edge = row["cut"], row["irq"]
    prefix = schedule["prefix_dp"]["raw"]
    ready = schedule["eligible"]["count"]
    release = cut["release1"]["count"]

    def signed(later, earlier):
        return difference(later, earlier) if later[1] and earlier[1] else None

    return dict(first_vi_from_release=signed(first, release),
                second_vi_from_release=signed(second, release),
                request1_from_vi=signed(cut["request1"]["count"], first),
                request2_from_vi=signed(cut["request2"]["count"], second),
                eligible_from_second_vi=signed(ready, second),
                prefix_dp_from_second_vi=signed(prefix, second),
                yield2_from_second_vi=signed(edge["yield2"]["raw"], second),
                final_sp_from_second_vi=signed(edge["final_sp"]["raw"], second),
                final_sp_from_eligibility=signed(edge["final_sp"]["raw"], ready),
                audio2_from_second_vi=signed(cut["audio2"]["count"], second),
                audio2_service=signed(edge["audio_end2"]["raw"], cut["audio2"]["count"]),
                resume2_from_audio_break=signed(cut["release3"]["count"], edge["audio_end2"]["raw"]),
                final_dp_from_second_vi=signed(edge["dp"]["raw"], second))


def event_contrasts(data):
    rows = {(row["visit"], row["arm"]): row for row in data["rows"] if row["epoch"]}
    contrasts = []
    for visit in range(2):
        for control, arm in ((0, 2), (1, 3), (4, 5), (0, 1), (2, 3)):
            if (visit, arm) not in rows or (visit, control) not in rows:
                continue
            a, b = rows[visit, arm], rows[visit, control]
            contrasts.append(dict(visit=visit, arm=EVENT_ARMS[arm], control=EVENT_ARMS[control],
                                  same_upper_hash=a["upper_hash"] == b["upper_hash"],
                                  same_surface_hashes=all(a[k] == b[k] for k in ("color_hash", "depth_hash")),
                                  signed={key: difference(value, b["timing"][key])
                                          for key, value in a["timing"].items()
                                          if value is not None and b["timing"][key] is not None}))
    return contrasts


def event_references(data, refs):
    comparisons = []
    for ref in refs:
        geometry = ("upper", "lower", "old_bytes", "next_bytes", "color", "depth", "scan")
        if ref["version"] != 8 or any(data[k] != ref[k] for k in geometry):
            raise ValueError("Expected event-scheduled reference with matching geometry")
        for row, control in zip(data["rows"], ref["rows"], strict=True):
            if not row["epoch"] or not control["epoch"]:
                continue
            if (row["arm"], row["visit"]) != (control["arm"], control["visit"]):
                raise ValueError("Wrong event-scheduled arm or visit order")
            comparisons.append(dict(reference=ref["packet_sha256"], arm=EVENT_ARMS[row["arm"]],
                                    visit=row["visit"],
                                    second_request=[bool(r["cut"]["request2"]["count"][1])
                                                    for r in (row, control)],
                                    second_yield=[bool(r["irq"]["yield2"]["raw"][1]) for r in (row, control)],
                                    signed={key: difference(value, control["timing"][key])
                                            for key, value in row["timing"].items()
                                            if value is not None and control["timing"][key] is not None}))
    return comparisons


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError(f"Incorrect report size {len(raw)}")
    h = HEADER.unpack_from(raw)
    if (h[0] != 0x47593231 or not 1 <= h[1] <= len(ROW_BY_VERSION)
            or h[2] not in (REPORT_READY, REPORT_READY | REPORT_ROM_SCORED)):
        raise ValueError("Missing completed conditional-yield report")
    # The original publication prototype used version 6 before the
    # textured Z-mode packet took that version on main.
    legacy_terminal = h[1] == 7 or (h[1] == 6 and h[6] == TERMINAL_ROW.size)
    cadence = h[1] == 9
    terminal = legacy_terminal or cadence
    event_profile = h[1] == 8
    profile = 7 if legacy_terminal else h[1]
    arm_count = len(ARMS_BY_VERSION[profile - 1])
    row_struct = ROW_BY_VERSION[profile - 1]
    if len(raw) != HEADER.size + 2 * arm_count * row_struct.size:
        raise ValueError(f"Incorrect report size {len(raw)}")
    out = named(h[3:], "setup tv completed stride upper lower old_bytes next_bytes color depth scan "
                      "yield_pc1 yield_pc2 final_pc audio_pc")
    out["packet_sha256"] = sha256(raw).hexdigest()
    out.update(version=h[1], arm_count=arm_count, rom_scored=terminal or bool(h[2] & REPORT_ROM_SCORED))
    if out["rom_scored"] and out["stride"] != row_struct.size:
        raise ValueError("Incorrect ROM-scored row size")
    if terminal:
        out["terminal"] = True
    out["rows"] = []
    for w in row_struct.iter_unpack(raw[HEADER.size:]):
        r = named(w[:8], "visit arm sequence errors epoch previous_line new_line successor")
        r.update(want=list(w[8:12]), **named(w[12:21],
                 "color_hash depth_hash guard_errors old_pixel next_pixel old_z next_z upper_hash lower_hash"),
                 beam=list(w[21:23]))
        events = [event(w[offset:offset+36]) for offset in range(23, 671, 36)]
        r["cut"] = dict(zip(CUTS, events[:7], strict=True))
        r["offer"], r["accepted"] = events[7:11], events[11:15]
        r["milestone"] = dict(zip(MILESTONES, events[15:], strict=True))
        r["irq"] = {name: irq(w[671+23*i:694+23*i]) for i, name in enumerate(IRQS)}
        r["final"] = state(w[809:826])
        if h[1] >= 3:
            r["layout"] = named(w[826:830], "color depth h_start z_write")
            r["publication"] = [depth_sample(w[i:i+15], out["upper"], r["irq"]["yield1"]["seen"])
                                for i in (830, 845)]
        if not terminal and not event_profile and h[1] >= 4:
            r["scan_origin"] = list(w[860:862])
        if not terminal and not event_profile and h[1] >= 5:
            r["opcode"] = 0x0f if r["arm"] >= TEXTURED else 0x0d
            r["texture_hash"] = w[862]
        if not terminal and h[1] == 6:
            r["modes_lo"] = w[863]
            r["first_lobe_color"] = named(w[864:868], "early original late guard")
        r["timing"] = timing(r)
        if event_profile:
            r["scheduler"] = event_schedule(w[860:])
            r["timing"].update(event_timing(r))
        if terminal:
            r["tail"] = terminal_tail(w[860:891])
            r["timing"].update(terminal_timing(r))
        if cadence:
            r["cadence"] = cadence_sample(w[891:])
            r["timing"].update(cadence_timing(r))
        r["upper"] = out["upper"]
        r["first_yield_drain"] = first_yield_drain(r)
        r["offer_to_accept"] = [
            difference(accepted["count"], offered["count"]) if accepted["count"][1] else None
            for offered, accepted in zip(r["offer"], r["accepted"], strict=True)]
        out["rows"].append(r)
    return out


def well_bracketed(pair):
    return 0 < pair[0] <= pair[1]


def first_yield_drain(r):
    first = r["irq"]["yield1"]["seen"]
    resume = r["cut"]["release2"]["before"]
    start = r["upper"]
    end = r["want"][0]
    if not resume["count"][1] or not first["count"][1]:
        return None
    if not all(s["start"] == start and s["end"] == end and start <= s["current"] <= end
               and not (s["current"] & 7 or s["status"] & (PENDING | 2))
               for s in (first, resume)):
        return None
    return dict(first_yield=first, pre_resume=resume,
                snapshot_interval=difference(resume["count"], first["count"]),
                bytes_drained=resume["current"] - first["current"],
                unread_at_yield=end - first["current"], unread_before_resume=end - resume["current"],
                z_at_yield=first["old_z"], z_before_resume=resume["old_z"],
                z_delta=resume["old_z"] - first["old_z"])


def verify(data):
    issues = {"setup": [], "sp": [], "offers": [], "dp": [], "render": []}
    arm_count = data["arm_count"]
    origin = data["version"] >= 4
    row_size = ROW_BY_VERSION[data["version"] - 1].size
    names = ARMS_BY_VERSION[data["version"] - 1]
    if (data["setup"], data["tv"], data["completed"], data["stride"]) != (0, 1, 2 * arm_count, row_size):
        issues["setup"].append(f"Setup {data['setup']:#x}, {data['completed']}/{2 * arm_count} complete")
        return issues
    upper, lower, width, next_bytes = (data[k] for k in ("upper", "lower", "old_bytes", "next_bytes"))
    if (width, next_bytes) != (3456, 3464) or lower >= upper or (lower | upper | data["scan"]) & 2047:
        issues["setup"].append("Unexpected linear/wrapped layout")
    if origin and (lower, upper, data["scan"]) not in (
            (0x48000, 0x49000, 0x6d800), (0x448000, 0x449000, 0x46d800)):
        issues["setup"].append("Original RDRAM command or scanout address moved")
    for index, r in enumerate(data["rows"]):
        visit, seq = divmod(index, arm_count)
        arm = arm_count - 1 - seq if visit else seq
        label = f"visit {visit + 1}, {names[arm]}"
        if data["version"] == 6:
            mode, layout = divmod(arm, len(Z_MODE_LAYOUTS))
            if r["modes_lo"] != Z_MODE_WORDS[mode]:
                issues["setup"].append(f"{label}: other modes")
            arm = Z_MODE_LAYOUTS[layout]
        linear = arm == 1
        successor = upper + width if linear else lower
        first_bytes, old_bytes = (PREFIX_BYTES, LARGE_BYTES) if arm >= 3 else (width // 2, width)
        want = [upper + first_bytes, upper + old_bytes, successor + width // 2, successor + next_bytes]
        c, i, final = r["cut"], r["irq"], r["final"]
        two_yields = bool(i["yield2"]["raw"][1])
        if ((r["visit"], r["sequence"], r["arm"]) != (visit, seq, arm) or
                (r["previous_line"] & 0x3fe, r["new_line"] & 0x3fe) != (190, 192) or r["errors"]):
            issues["setup"].append(f"{label}: beam, errors or reciprocal order")
        deadlines = PUBLICATION_DEADLINES if arm >= PUBLICATION else DRAIN_DEADLINES if arm >= 3 else DEADLINES
        for cut, due in zip(c.values(), deadlines, strict=True):
            if cut is c["release3"] and not two_yields:
                if cut["count"] != [0, 0] or cut["seen"]["count"][0] < due:
                    issues["sp"].append(f"{label}: skipped third release or its sample")
            elif not due <= cut["count"][0] <= cut["count"][1] <= due + 5000:
                issues["sp"].append(f"{label}: invalid scheduled store bracket at {due}")
        if two_yields and i["yield2"]["raw"][1] < c["request2"]["count"][0]:
            issues["sp"].append(f"{label}: second yield before request")
        for name, pc, signals, triggered_by in (
            ("yield1", data["yield_pc1"], 0x100, "request1"),
            ("audio_end1", data["audio_pc"], 0, "audio1"),
            ("yield2", data["yield_pc2"], 0x100, "request2"),
            ("audio_end2", data["audio_pc"], 0, "audio2"),
            ("final_sp", data["final_pc"], 0x200, "release3" if two_yields else "release2"),
        ):
            if (name == "yield2" and not two_yields) or (name == "audio_end1" and arm in SHAM):
                continue
            edge = i[name]
            if (not well_bracketed(edge["raw"]) or edge["raw"][1] < c[triggered_by]["count"][0]
                    or edge["pc"] != pc or edge["seen"]["sp"] & 0x34f != (signals | 0x43)
                    or not edge["seen"]["mi_after"] & SP or edge["after_ack"] & SP
                    or not well_bracketed(edge["ack"])
                    or edge["ack"][0] < edge["seen"]["count"][1]):
                issues["sp"].append(f"{label}: {name} raw edge, PC, signals or ACK")
        for name, until in (("yield1", "audio1"), ("audio_end1", "release2"),
                            ("yield2" if two_yields else "final_sp", "audio2"),
                            ("audio_end2", "release3")):
            edge = c[until]["count"] if c[until]["count"][1] else c[until]["seen"]["count"]
            if i[name]["ack"][1] > edge[0]:
                issues["sp"].append(f"{label}: {name} ACK overlaps {until}")
        if arm in SHAM and (i["audio_end1"]["raw"] != [0, 0] or
                            c["audio1"]["seen"]["sp"] & 0xd != 1):
            issues["sp"].append(f"{label}: sham audio slot released SP")
        if arm >= 3:
            drain = r["first_yield_drain"]
            if not drain:
                issues["offers"].append(f"{label}: first END is not held and accepted")
            else:
                first, resume = drain["first_yield"], drain["pre_resume"]
                if (drain["snapshot_interval"][0] <= 0 or drain["bytes_drained"] < 0 or
                        any(s["offered"] != [want[0], 0, 0, 0] or
                            (s["mi_before"] | s["mi_after"]) & DP for s in (first, resume))):
                    issues["offers"].append(f"{label}: progress, END ledger or raw DP during fixed END")
                if (resume["sp"] & 0xd != 1 or (resume["mi_before"] | resume["mi_after"]) & SP):
                    issues["sp"].append(f"{label}: SP not halted and acknowledged before resume")
                if arm in NOP and (drain["z_at_yield"], drain["z_before_resume"]) != (0xfffc, 0xfffc):
                    issues["render"].append(f"{label}: NOP prefix changed the old depth witness")

        if (r["successor"], r["want"], final["offered"], final["starts"]) != (
                successor, want, want, [upper, 0 if linear else lower]):
            issues["offers"].append(f"{label}: RSP START/END log")
        for n, (offered, accepted) in enumerate(zip(r["offer"], r["accepted"], strict=True)):
            if not well_bracketed(offered["count"]) or offered["seen"]["offered"][n] != want[n]:
                issues["offers"].append(f"{label}: END {n + 1} issue not bracketed")
            if accepted["count"][1] and (
                    accepted["seen"]["end"] != want[n] or accepted["seen"]["status"] & PENDING):
                issues["offers"].append(f"{label}: END {n + 1} acceptance state")
        dp = i["dp"]
        if (not well_bracketed(dp["raw"]) or not dp["seen"]["mi_after"] & DP or dp["after_ack"] & DP
                or not well_bracketed(dp["ack"])):
            issues["dp"].append(f"{label}: FullSync edge or independent ACK")
        if ((final["start"], final["end"], final["current"]) != (upper if linear else lower, want[-1], want[-1])
                or final["status"] & (BUSY | 3) or final["mi_after"] & (DP | SP)
                or not r["milestone"]["successor"]["count"][1] or not r["milestone"]["terminal"]["count"][1]):
            issues["dp"].append(f"{label}: successor, terminal fetch or idle endpoint")
        surface = DRAIN_SURFACE if arm >= 3 else SURFACE
        if origin:
            if r["beam"][1] != r["epoch"] or not 0 < (r["beam"][1] - r["beam"][0]) & 0xffffffff < 1024:
                issues["setup"].append(f"{label}: unbracketed VI launch edge")
            scan_high = arm >= PUBLICATION and ((arm - PUBLICATION) // PUBLICATION_MODES) & 1
            expected_origin = data["scan"] + ORIGIN_STRIDE * scan_high
            if r["scan_origin"] != [expected_origin, expected_origin]:
                issues["setup"].append(f"{label}: VI_ORIGIN changed or failed readback")
        if arm >= PUBLICATION:
            mode = (arm - PUBLICATION) % PUBLICATION_MODES
            z_write = int(not mode & 8)
            bank = {0x448000: 0x580000, 0x1d9000: 0x1b8000}.get(lower, 0x180000)
            desired = dict(color=bank + 0x20 + (mode & 1) * 0x200000,
                           depth=bank + 0x10820 + ((mode >> 1) & 1) * 0x200000,
                           h_start=0x006c02ec if mode & 4 else 0, z_write=z_write)
            if r["layout"] != desired:
                issues["setup"].append(f"{label}: color/depth placement, VI or Z mode")
            offsets = TEXTURED_OFFSETS if arm >= TEXTURED else DEPTH_OFFSETS
            for offset, sample in zip(offsets, r["publication"], strict=True):
                if (not well_bracketed(sample["count"]) or sample["target_offset"] != offset
                        or sample["end"] != want[0] or sample["current_before"] < sample["target"]
                        or sample["current_after"] < sample["current_before"]
                        or (sample["mi_before"] | sample["mi_after"]) & DP
                        or sample["guard"] != 0x38e7):
                    issues["dp"].append(f"{label}: invalid publication aperture at START+{offset}")
                if not z_write and any(sample[k] != 0xfffc for k in DEPTH_WORDS):
                    issues["render"].append(f"{label}: Z-write-off changed a transient depth word")
            surface = TEXTURED_SURFACE if arm >= TEXTURED else DRAIN_SURFACE
            if not z_write:
                surface = (surface[0], DEPTH_CLEAR_HASH, *surface[2:4], 0xfffc, 0xfffc)
        upper_hash = DRAIN_HASHES[arm in NOP] if arm >= 3 else LIST_HASHES[0]
        upper_hash, lower_hash = TEXTURED_HASHES if arm >= TEXTURED else (upper_hash, LIST_HASHES[1])
        if data["version"] == 6:
            third = c["release3"]["before"]
            promoted = r["milestone"]["successor"]["seen"]
            if (not two_yields or not upper <= third["current"] < want[1]
                    or (third["start"], third["end"]) != (lower, want[2])
                    or third["status"] & PENDING != PENDING or promoted["status"] & PENDING
                    or (third["mi_before"] | third["mi_after"] | promoted["mi_before"] | promoted["mi_after"]) & DP):
                issues["offers"].append(f"{label}: lower range pending over an unread upper range before promotion")
            if r["first_lobe_color"]["guard"] != 0x38e7:
                issues["render"].append(f"{label}: first-lobe color guard")
        if data["version"] >= 5 and r["texture_hash"] != TEXTURE_HASH:
            issues["render"].append(f"{label}: texture source contents changed")
        if (tuple(r[k] for k in ("color_hash", "depth_hash", "old_pixel", "next_pixel", "old_z", "next_z"))
                != surface or r["guard_errors"] or (r["upper_hash"], r["lower_hash"]) != (upper_hash, lower_hash)):
            issues["render"].append(f"{label}: complete color/depth, guard or list witness")
    return issues


def checkpoints(r):
    """Retain cursor region, pending latches and an independent old-depth observation."""
    states = {"request2": r["cut"]["request2"]["before"], "yield2": r["irq"]["yield2"]["seen"],
              "third_slot": r["cut"]["release3"]["before"],
              "successor": r["milestone"]["successor"]["seen"], "old_tail": r["milestone"]["old_tail"]["seen"]}
    result = {}
    start, end = r["upper"], r["want"][1]
    for name, s in states.items():
        if not s["count"][1]:
            result[name] = None
            continue
        in_old = start <= s["current"] <= end
        result[name] = dict(current=s["current"], end=s["end"], old_unread=end - s["current"] if in_old else None,
                            old_at_end=s["current"] == end, pending=s["status"] & PENDING,
                            pipe_busy=bool(s["status"] & PIPE), old_z=s["old_z"],
                            old_z_matches_final=s["old_z"] == r["old_z"],
                            mi_dp=[bool(s[k] & DP) for k in ("mi_before", "mi_after")])
    return result


def contrasts(data):
    pairs = {(row["visit"], row["arm"]): row for row in data["rows"]}
    arms = ((0, 1), (2, 0), *DRAIN_PAIRS) if data["version"] >= 2 else ((0, 1), (2, 0))
    return {str(visit): {
        f"{ARMS[arm]}_minus_{ARMS[control]}": {
            k: difference(span, pairs[visit, control]["timing"][k])
            for k, span in pairs[visit, arm]["timing"].items() if span and pairs[visit, control]["timing"][k]}
        for arm, control in arms}
        for visit in range(2)}


def signed_drain(sample, control):
    if not sample or not control:
        return None
    return dict(snapshot_interval=difference(sample["snapshot_interval"], control["snapshot_interval"]),
                **{key: sample[key] - control[key] for key in DRAIN_VALUES})


def drain_contrasts(data):
    rows = {(r["visit"], r["arm"]): r["first_yield_drain"] for r in data["rows"]}
    return {f"{ARMS[a]}_minus_{ARMS[b]}": [signed_drain(rows[v, a], rows[v, b]) for v in range(2)]
            for a, b in DRAIN_PAIRS}


def overlaps(window, peers):
    return bool(window and peers and window[0] <= max(p[1] for p in peers)
                and window[1] >= min(p[0] for p in peers))


def publication_differences(row, reference):
    result = []
    for candidate, physical in zip(row.get("publication", ()), reference.get("publication", ()), strict=True):
        matched = candidate["eligible"] and physical["eligible"]
        result.append(dict(offset=candidate["target_offset"], matched_current=matched,
                           count=difference(candidate["count"], physical["count"]) if matched else None,
                           depth={k: candidate[k] - physical[k] for k in DEPTH_WORDS} if matched else None))
    return result


def gclk_observations(data):
    observations = {}
    for row in data["rows"]:
        if row["arm"] < PUBLICATION:
            continue
        layout = dict(row["layout"], scan_origin=row.get("scan_origin", [data["scan"]])[0])
        if "opcode" in row:
            layout["opcode"] = row["opcode"]
        first = row["irq"]["yield1"]["seen"]
        resume = row["cut"]["release2"]["before"]
        beam = dict(launch_count=row["beam"], epoch=row["epoch"],
                    launch_lines=[row["previous_line"], row["new_line"]],
                    first_yield=dict(count=first["count"], line=first["beam"]),
                    before_resume=dict(count=resume["count"], line=resume["beam"]))
        if "modes_lo" in row:
            layout["modes_lo"] = row["modes_lo"]
        for sample in row["publication"]:
            key = row["visit"], row.get("modes_lo", 0), row["arm"], sample["target_offset"]
            observations[key] = dict(layout=layout, eligible=sample["eligible"], beam=beam,
                                     count=sample["count"], previous_count=sample["previous_count"],
                                     previous_current=sample["previous_current"],
                                     current=[sample["current_before"], sample["current_after"]],
                                     mi=[sample["mi_before"], sample["mi_after"]], status=sample["status"],
                                     start_gclk=bool(sample["status"] & START_GCLK))
    return observations


def compare_start_gclk(data, refs):
    """Score the bit against eligible console states from the same visit and layout."""
    peers = [(ref["packet_sha256"], gclk_observations(ref)) for ref in refs]
    samples = []
    for (visit, mode, arm, offset), candidate in gclk_observations(data).items():
        references = []
        physical_states = set()
        for packet, observations in peers:
            ref = observations.get((visit, mode, arm, offset))
            if ref is None:
                continue
            comparable = ref["eligible"] and candidate["layout"] == ref["layout"]
            matched = candidate["eligible"] and comparable
            delta = difference(candidate["count"], ref["count"]) if matched else None
            if comparable:
                physical_states.add(ref["start_gclk"])
            references.append(dict(ref, packet_sha256=packet, matched_current=matched, signed_count=delta,
                                   count_overlaps=delta[0] <= 0 <= delta[1] if delta else None))
        agrees = candidate["start_gclk"] in physical_states if candidate["eligible"] and physical_states else None
        samples.append(dict(visit=visit, arm=arm, target_offset=offset, candidate=candidate, references=references,
                            console_states=sorted(physical_states), agrees=agrees))
        if mode:
            samples[-1]["modes_lo"] = mode
    return dict(eligible=sum(s["candidate"]["eligible"] for s in samples),
                set=sum(s["candidate"]["eligible"] and s["candidate"]["start_gclk"] for s in samples),
                matched=sum(s["agrees"] is not None for s in samples),
                differences=sum(s["agrees"] is False for s in samples), samples=samples)


def origin_observations(row):
    cuts = {str(s["target_offset"]): s["count"] if s["eligible"] else None for s in row["publication"]}
    a, b = cuts.values()
    cuts["between"] = difference(b, a) if a and b else None
    return cuts


def subtract_cuts(treatment, control):
    return {k: difference(a, control[k]) if a and control[k] else None for k, a in treatment.items()}


def origin_contrasts(data):
    """Compare visibility within each origin and subtract the two penalties."""
    if data["version"] < 4:
        return []
    rows = {(r["visit"], r["arm"]): r for r in data["rows"]}
    result = []
    opcodes = (0x0d, 0x0f) if data["version"] == 5 else (0x0d,)
    for visit, opcode, z_write, color, depth in product(range(2), opcodes, (1, 0), range(2), range(2)):
        base = (TEXTURED if opcode == 0x0f else PUBLICATION) + (1 - z_write) * 8 + color + depth * 2
        arms = (base, base + 4, base + PUBLICATION_MODES, base + PUBLICATION_MODES + 4)
        low_blank, low_visible, high_blank, high_visible = [origin_observations(rows[visit, a]) for a in arms]

        low_penalty = subtract_cuts(low_visible, low_blank)
        high_penalty = subtract_cuts(high_visible, high_blank)
        result.append(dict(visit=visit, z_write=z_write, color_region=color, depth_region=depth,
                           scan_origins=[data["scan"], data["scan"] + ORIGIN_STRIDE],
                           low_blank=low_blank, low_visible=low_visible, high_blank=high_blank, high_visible=high_visible,
                           visible_minus_blank_low=low_penalty, visible_minus_blank_high=high_penalty,
                           high_minus_low_blank=subtract_cuts(high_blank, low_blank),
                           high_minus_low_visible=subtract_cuts(high_visible, low_visible),
                           origin_by_visibility=subtract_cuts(high_penalty, low_penalty)))
        if data["version"] == 5:
            result[-1]["opcode"] = opcode
    return result


def placement_contrasts(data):
    """Move depth alone, comparing shared versus split at each visibility."""
    if data["version"] != 5:
        return []
    rows = {(r["visit"], r["arm"]): r for r in data["rows"]}
    result = []
    for visit, opcode, origin, z_write, color in product(range(2), (0x0d, 0x0f), range(2), (1, 0), range(2)):
        base = (TEXTURED if opcode == 0x0f else PUBLICATION) + origin * PUBLICATION_MODES + (1 - z_write) * 8 + color
        shared, split = base + color * 2, base + (1 - color) * 2
        shared_blank, split_blank, shared_visible, split_visible = [
            origin_observations(rows[visit, arm]) for arm in (shared, split, shared + 4, split + 4)]
        blank = subtract_cuts(shared_blank, split_blank)
        visible = subtract_cuts(shared_visible, split_visible)
        result.append(dict(visit=visit, opcode=opcode, scan_origin=data["scan"] + origin * ORIGIN_STRIDE,
                           z_write=z_write, color_region=color, shared_minus_split_blank=blank,
                           shared_minus_split_visible=visible,
                           placement_by_visibility=subtract_cuts(visible, blank)))
    return result


def z_mode_timing(r):
    """Anchor cursor samples to the observed first END offer from the same run."""
    start = r["offer"][0]["count"]
    durations = dict(r["timing"])
    cuts = []
    for offset, sample in zip(TEXTURED_OFFSETS, r["publication"], strict=True):
        cut = sample["count"] if sample["eligible"] and sample["target_offset"] == offset else None
        cuts.append(cut)
        durations[f"beam_edge_to_current_{offset}"] = cut
        durations[f"first_offer_to_current_{offset}"] = difference(cut, start) if cut and start[1] else None
    early, late = cuts
    durations["current_640_to_current_800"] = difference(late, early) if early and late else None
    return durations


def z_mode_contrasts(data):
    rows = {(r["visit"], r["modes_lo"], r["arm"]): r for r in data["rows"]}
    result = []
    for (visit, mode, arm), row in rows.items():
        layout = (arm - TEXTURED) % PUBLICATION_MODES
        color, depth = layout & 1, (layout >> 1) & 1
        controls = {}
        if mode != Z_MODE_WORDS[0]:
            controls["mode_minus_opaque"] = (Z_MODE_WORDS[0], arm)
        if mode == Z_MODE_WORDS[2]:
            controls["full_minus_z_mode_only"] = (Z_MODE_WORDS[1], arm)
        if layout & 4:
            controls["visible_minus_blank"] = (mode, arm - 4)
        if arm >= TEXTURED + PUBLICATION_MODES:
            controls["high_minus_low_origin"] = (mode, arm - PUBLICATION_MODES)
        if color == depth:
            controls["shared_minus_split"] = (mode, arm + (2 if depth == 0 else -2))
        for name, (b_mode, b_arm) in controls.items():
            control = rows[visit, b_mode, b_arm]
            result.append(dict(visit=visit, modes_lo=mode, arm=arm, contrast=name,
                               control_mode=b_mode, control_arm=b_arm,
                               signed=subtract_cuts(z_mode_timing(row), z_mode_timing(control))))
    return result


def z_mode_comparisons(data, refs):
    comparisons, issues = {}, []
    for other in refs:
        if other["version"] != 6 or not valid_reference(other):
            raise ValueError("Reference failed the Z-mode functional checker")
        comparisons[other["packet_sha256"]] = pairs = []
        for r, ref in zip(data["rows"], other["rows"], strict=True):
            identity = ("visit", "arm", "modes_lo", "layout", "scan_origin", "want")
            if any(r[k] != ref[k] for k in identity):
                raise ValueError("Reference and candidate use different Z-mode cohort layouts")
            publication = publication_differences(r, ref)
            matched = publication[0]["matched_current"]
            color = {k: r["first_lobe_color"][k] - ref["first_lobe_color"][k] for k in DEPTH_WORDS}
            pairs.append(dict(visit=r["visit"], arm=r["arm"], modes_lo=r["modes_lo"],
                              signed=subtract_cuts(z_mode_timing(r), z_mode_timing(ref)),
                              publication=publication, first_lobe_color_signed=color if matched else None))
    for index, r in enumerate(data["rows"]):
        peers = [ref["rows"][index] for ref in refs]
        for slot, sample in enumerate(r["publication"]):
            observed = [p for p in peers if p["publication"][slot]["eligible"]]
            if not observed:
                continue
            label = f"visit {r['visit'] + 1}, mode {r['modes_lo']:08x}, arm {r['arm']}, START+{sample['target_offset']}"
            words = tuple(sample[k] for k in DEPTH_WORDS)
            if not sample["eligible"]:
                issues.append(f"{label}: no matching MI-clear CURRENT aperture")
            elif not any(words == tuple(p["publication"][slot][k] for k in DEPTH_WORDS)
                         and (slot != 0 or r["first_lobe_color"] == p["first_lobe_color"]) for p in observed):
                issues.append(f"{label}: surface witness outside console observations")
    return comparisons, issues


def valid_reference(report):
    if report["rom_scored"]:
        return not report["setup"] and report["completed"] == 2 * report["arm_count"]
    return not any(verify(report).values())


def comparisons(data, refs):
    """Keep exact paired signed observations, with separate aperture and event grades."""
    if not refs:
        return {}, []
    result = {}
    issues = []
    for other in refs:
        if other["version"] != data["version"] or not valid_reference(other):
            raise ValueError("Reference failed the functional checker")
        pairs = []
        for r, ref in zip(data["rows"], other["rows"], strict=True):
            if r["want"] != ref["want"]:
                raise ValueError("Reference and candidate use different command addresses")
            pairs.append(dict(visit=r["visit"], arm=r["arm"], candidate=checkpoints(r), physical=checkpoints(ref),
                              first_yield_drain_signed=signed_drain(r["first_yield_drain"], ref["first_yield_drain"]),
                              publication_signed=publication_differences(r, ref) if r["arm"] >= PUBLICATION else [],
                              signed={k: difference(span, ref["timing"][k])
                                      for k, span in r["timing"].items() if span and ref["timing"][k]}))
        result[other["packet_sha256"]] = pairs

    names = ARMS_BY_VERSION[data["version"] - 1]
    for r in data["rows"]:
        label = f"{r['visit'] + 1}/{names[r['arm']]}"
        peers = [p for other in refs for p in other["rows"] if p["arm"] == r["arm"]]
        if r["arm"] >= PUBLICATION:
            for index, sample in enumerate(r["publication"]):
                physical = [p["publication"][index] for p in peers if p["publication"][index]["eligible"]]
                if not physical:
                    continue
                if not sample["eligible"]:
                    issues.append(f"{label}: no matching CURRENT at START+{sample['target_offset']}")
                elif any(sample[field] not in {p[field] for p in physical} for field in DEPTH_WORDS):
                    issues.append(f"{label}: transient Z at START+{sample['target_offset']} outside console observations")
            continue
        expected_yields = r["arm"] != 2
        if bool(r["irq"]["yield2"]["raw"][1]) != expected_yields:
            issues.append(f"{label}: second SIG0 deadline disposition")
        if r["arm"] != 1:
            cut = checkpoints(r)["third_slot"]
            if any(checkpoints(p)["third_slot"]["pending"] == PENDING for p in peers) and (
                    cut is None or not cut["old_unread"] or cut["pending"] != PENDING):
                issues.append(f"{label}: pending lower range at the third slot")
        keys = ("final_sp_minus_request2", "lower_offer_to_successor", "final_sp_to_terminal",
                "final_sp_to_dp", "terminal_to_dp")
        if r["arm"] >= 3:
            keys += ("yield1_to_resume_store", "audio1_slot")
            if r["arm"] not in SHAM:
                keys += ("audio1_service",)
            sample = r["first_yield_drain"]
            physical = [p["first_yield_drain"] for p in peers]
            if not sample or not overlaps(sample["snapshot_interval"], [p["snapshot_interval"] for p in physical]):
                issues.append(f"{label}: fixed-END observation interval outside console envelope")
            if sample:
                for key in DRAIN_VALUES:
                    values = [p[key] for p in physical]
                    if not min(values) <= sample[key] <= max(values):
                        issues.append(f"{label}: {key} outside fixed-END console envelope")
        for key in keys:
            physical = [p["timing"][key] for p in peers if p["timing"][key]]
            if not overlaps(r["timing"][key], physical):
                issues.append(f"{label}: {key} outside reciprocal console envelope")
    if data["version"] >= 2:
        physical = [drain_contrasts(ref) for ref in refs]
        for pair, visits in drain_contrasts(data).items():
            peers = [visit for ref in physical for visit in ref[pair]]
            for index, row in enumerate(visits, 1):
                if not row:
                    issues.append(f"{index}/{pair}: missing signed fixed-END contrast")
                    continue
                for key in DRAIN_VALUES:
                    values = [p[key] for p in peers]
                    if not min(values) <= row[key] <= max(values):
                        issues.append(f"{index}/{pair}: signed {key} outside console envelope")
    return result, issues


def cadence_sample(words):
    result = named(words[:8], "mode pixel same_row remote first period near_after remote_after")
    result["reads"] = named(words[8:23], "first polls lo hi value mi_before mi_after current cursor_hi "
                            "mi_clear cursor_negative cursor_positive data_negative data_positive changes")
    result.update(named(words[23:], "stack near_before late_lo late_hi late_value"))
    return result


def cadence_timing(row):
    irq, c = row["irq"], row["cadence"]["reads"]
    sp, dp = irq["final_sp"]["raw"], irq["dp"]["raw"]
    out = {}
    if c["first"] and sp[1]:
        out["final_sp_to_first_tap"] = difference([c["first"], c["first"]], sp)
    cursor = [c["cursor_negative"], c["cursor_positive"]]
    pixel = [c["data_negative"], c["data_positive"]]
    if row["cadence"]["late_hi"] and row["cadence"]["late_value"] != row["tail"]["pre_color"]:
        out["raw_dp_to_post_ack_pixel"] = difference([row["cadence"]["late_lo"],
                                                     row["cadence"]["late_hi"]], dp)
    for name, edge in (("terminal", cursor), ("pixel", pixel)):
        if well_bracketed(edge) and sp[1]:
            out[f"final_sp_to_{name}"] = difference(edge, sp)
            if dp[1]:
                out[f"{name}_to_dp"] = difference(dp, edge)
    return out


def cadence_key(row):
    tail, c = row["tail"], row["cadence"]
    return row["visit"], bool(tail["long_list"]), bool(tail["linear"]), c["period"], c["mode"]


def cadence_difference(row, control):
    r, c = row["timing"], control["timing"]
    phase = r.get("final_sp_to_first_tap")
    other = c.get("final_sp_to_first_tap")
    common = None
    if (phase and other and row["irq"]["final_sp"]["seen"]["beam"] == control["irq"]["final_sp"]["seen"]["beam"]
            and max(phase[0], other[0]) <= min(phase[1], other[1])):
        common = [max(phase[0], other[0]), min(phase[1], other[1])]
    signed = {kind: difference(span, c[kind]) for kind, span in r.items() if span and c.get(kind)}
    return dict(matched_first_tap=common, signed=signed)


def cadence_contrasts(data):
    rows = {cadence_key(row): row for row in data["rows"] if row["cadence"]["reads"]["polls"]}
    groups = []
    for visit, large, linear, period in product(range(2), (False, True), (False, True), (384, 1536)):
        k = visit, large, linear, period
        peers = [rows.get((*k, mode)) for mode in range(len(CADENCE_MODES))]
        if None in peers:
            continue
        controls = {CADENCE_MODES[m]: cadence_difference(peers[m], peers[0]) for m in range(1, len(peers))}
        groups.append(dict(visit=visit, long_list=large, linear=linear, period=period,
                           versus_register=controls,
                           pixel_minus_same_row=cadence_difference(peers[1], peers[2]),
                           same_row_minus_remote=cadence_difference(peers[2], peers[3])))
    rate = []
    for visit, large, linear, mode in product(range(2), (False, True), (False, True), range(len(CADENCE_MODES))):
        fast, slow = (rows.get((visit, large, linear, p, mode)) for p in (384, 1536))
        if fast and slow:
            rate.append(dict(visit=visit, long_list=large, linear=linear, observer=CADENCE_MODES[mode],
                             fast_minus_slow=cadence_difference(fast, slow)))
    return dict(placement=groups, cadence=rate)


def cadence_references(data, refs):
    result = {}
    for ref in refs:
        if ref["version"] != 9:
            raise ValueError("Reference is not a cadence packet")
        peers = {cadence_key(row): row for row in ref["rows"] if row["cadence"]["reads"]["polls"]}
        comparisons = []
        for row in data["rows"]:
            key = cadence_key(row)
            if row["cadence"]["reads"]["polls"] and key in peers and row["want"] == peers[key]["want"]:
                comparisons.append(dict(key=key, **cadence_difference(row, peers[key])))
        result[ref["packet_sha256"]] = comparisons
    return result


def terminal_contrasts(data):
    rows = {(r["visit"], r["tail"]["long_list"], r["tail"]["linear"], r["tail"]["observer"]): r
            for r in data["rows"]}
    groups, layout = [], []
    for visit, long_list, linear in product(range(2), (False, True), (False, True)):
        mi_only = rows[visit, long_list, linear, 0]["timing"]["final_sp_to_dp"]
        observations = {}
        for observer, kind in enumerate(TAIL_OBSERVERS):
            row = rows[visit, long_list, linear, observer]
            span = row["timing"]["final_sp_to_dp"]
            observations[kind] = dict(
                timing=row["timing"], unread=row["tail"]["unread"],
                dp_minus_mi_only=difference(span, mi_only) if span and mi_only else None,
                publication=row["tail"]["positive"])
        cursor = observations["current"]["timing"].get("final_sp_to_terminal")
        publication_minus_current = {}
        for kind in ("color", "depth"):
            seen = observations[kind]["timing"].get(f"final_sp_to_{kind}")
            publication_minus_current[kind] = difference(seen, cursor) if seen and cursor else None
        groups.append(dict(visit=visit, long_list=long_list, linear=linear, observers=observations,
                           publication_minus_current=publication_minus_current))
    for visit, long_list, observer in product(range(2), (False, True), range(4)):
        wrap = rows[visit, long_list, False, observer]["timing"]
        linear = rows[visit, long_list, True, observer]["timing"]
        layout.append(dict(visit=visit, long_list=long_list, observer=TAIL_OBSERVERS[observer],
                           wrap_minus_linear={k: difference(span, linear[k]) for k, span in wrap.items()
                                              if span and linear.get(k)}))
    extent = []
    for visit, linear, observer in product(range(2), (False, True), range(4)):
        long_list = rows[visit, True, linear, observer]["timing"]
        short = rows[visit, False, linear, observer]["timing"]
        extent.append(dict(visit=visit, linear=linear, observer=TAIL_OBSERVERS[observer],
                           large_minus_short={k: difference(span, short[k]) for k, span in long_list.items()
                                              if span and short.get(k)}))
    return dict(observers=groups, layout=layout, extent=extent)

def terminal_references(data, refs):
    result = {}
    for ref in refs:
        if not ref.get("terminal"):
            raise ValueError("Reference is not a terminal publication packet")
        pairs = []
        for row, peer in zip(data["rows"], ref["rows"], strict=True):
            if row["want"] != peer["want"] or row["errors"] or peer["errors"]:
                continue
            pairs.append(dict(visit=row["visit"], arm=row["arm"],
                              signed={k: difference(span, peer["timing"][k]) for k, span in row["timing"].items()
                                      if span and peer["timing"].get(k)}))
        result[ref["packet_sha256"]] = pairs
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--json", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-reference", action="store_true")
    cli.add_argument("--check-start-gclk", action="store_true",
                     help="require the observed START_GCLK states at matched CURRENT cuts")
    args = cli.parse_args()
    if (args.check_reference or args.check_start_gclk) and not args.reference:
        cli.error("--check-reference and --check-start-gclk require a cold --reference")
    report = decode(args.packet.read_bytes())
    if report["version"] == 8:
        if args.check_reference or args.check_start_gclk:
            cli.error("Read the event scheduler verdict from RUN 1515")
        report["contrasts"] = event_contrasts(report)
        report["reference"] = event_references(report, [decode(path.read_bytes()) for path in args.reference])
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{report['completed']}/{2 * report['arm_count']} arms, ROM failure mask {report['setup']:#x}")
        return bool(report["setup"])
    if report["version"] == 9:
        if args.check_reference or args.check_start_gclk:
            cli.error("Read the cadence verdict from RUN 1510 00000001")
        report["contrasts"] = cadence_contrasts(report)
        report["reference"] = cadence_references(report, [decode(path.read_bytes()) for path in args.reference])
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{report['completed']}/{2 * report['arm_count']} arms, ROM failure mask {report['setup']:#x}")
        return bool(report["setup"] or report["completed"] != 2 * report["arm_count"])
    if report.get("terminal"):
        if args.check_reference or args.check_start_gclk:
            cli.error("Read the terminal publication verdict from RUN 1510")
        if report["completed"] == 2 * report["arm_count"]:
            report["contrasts"] = terminal_contrasts(report)
            report["reference"] = terminal_references(report, [decode(path.read_bytes()) for path in args.reference])
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"{report['completed']}/{2 * report['arm_count']} arms, ROM failure mask {report['setup']:#x}")
        return
    if not report["rom_scored"]:
        report["issues"] = verify(report)
    if report["completed"] == 2 * report["arm_count"] and (not report["rom_scored"] or not report["setup"]):
        report["checkpoints"] = [checkpoints(r) for r in report["rows"]]
        refs = [decode(path.read_bytes()) for path in args.reference]
        if report["version"] == 6:
            for row in report["rows"]:
                row["z_mode_timing"] = z_mode_timing(row)
            report["z_mode_contrasts"] = z_mode_contrasts(report)
            report["reference"], report["reference_issues"] = z_mode_comparisons(report, refs)
        else:
            report["contrasts"] = contrasts(report)
            if report["version"] >= 4:
                report["origin_contrasts"] = origin_contrasts(report)
            if report["version"] == 5:
                report["placement_contrasts"] = placement_contrasts(report)
            if report["version"] >= 2:
                report["first_yield_contrasts"] = drain_contrasts(report)
            report["reference"], report["reference_issues"] = comparisons(report, refs)
        if report["version"] >= 3:
            report["start_gclk"] = compare_start_gclk(report, refs)
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    for key, issues in report.get("issues", {}).items():
        for issue in issues:
            print(f"{key}: {issue}")
    for issue in report.get("reference_issues", []):
        print(f"reference: {issue}")
    count = sum(map(len, report.get("issues", {}).values()))
    summary = f"ROM failure mask {report['setup']:#x}" if report["rom_scored"] else f"{count} functional differences"
    print(f"{report['completed']}/{2 * report['arm_count']} arms, {summary}")
    gclk = report.get("start_gclk")
    if gclk:
        print(f"START_GCLK set at {gclk['set']}/{gclk['eligible']} eligible cuts, "
              f"{gclk['differences']}/{gclk['matched']} different from matched console states")
    if args.check_start_gclk:
        if not gclk or not gclk["matched"]:
            print("START_GCLK: no eligible matching console cuts")
            return True
        if gclk["differences"]:
            return True
    return bool(count or (args.check_reference and report.get("reference_issues")))


if __name__ == "__main__":
    raise SystemExit(main())
