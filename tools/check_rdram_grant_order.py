#!/usr/bin/env python3
"""Decode Count, readiness, useful data and retirement in Accu64 PGA1."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct

HEADER_NAMES = ("magic version ready failed complete expected profile line arena remote prime cpu_offset sp_offset "
                "dp_offset blocker sp_bytes dp_bytes blocker_bytes code rsp_offer_pc rsp_tap_pc vi_control vi_origin "
                "vi_h vi_v vi_clock mask center").split()
HEADER = struct.Struct(">28I")
ROW = {1: struct.Struct(">40I"), 2: struct.Struct(">45I"), 3: struct.Struct(">46I"), 4: struct.Struct(">46I"), 5: struct.Struct(">46I"), 6: struct.Struct(">46I"), 7: struct.Struct(">46I"), 8: struct.Struct(">46I"),
       9: struct.Struct(">46I"), 10: struct.Struct(">46I"), 11: struct.Struct(">46I")}
FIRST_EXTENSION = struct.Struct(">6I")
COMMAND_EXTENSION = struct.Struct(">16I")
OBSERVERS = ("quiet", "sp_status", "sp_dram", "sp_len", "peer", "local_first", "local_last", "owner_last", "cpu_tag", "local_pair", "owner_pending", "launch_signal", "launch_sham", "port_post", "port_dry")
REQUESTS = ("both", "sp_only", "peer_only", "owner_only")
PLACEMENTS = ("same_page", "remote_sp", "remote_peer")
OLD, SP_TAG, OWNER_TAG = 0x69784219, 0x67f94100, 0x573f1000
SIG0, SIG1, SIG2 = 0x80, 0x100, 0x200


def signed(value):
    return ((value + (1 << 31)) & 0xffffffff) - (1 << 31)


def offset(bracket, origin):
    return [signed(bracket[0] - origin[1]), signed(bracket[1] - origin[0])]


def intersect(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return [lo, hi] if lo <= hi else None


def decode_row(w, version):
    (seq, failed, visit, placement, owner, request, observer, skew, tap_age, local,
     beam_before, beam_at, ri_before, ri_after, epoch, block_lo, block_hi, release_lo, release_hi,
     issue_lo, issue_hi, value, tap_lo, tap_hi, tap_value, prime_value) = w[:26]
    if version >= 2:
        cause_pre, cause_post, sp_lo, sp_hi, dp_lo, dp_hi, halt_lo, halt_hi = w[26:34]
        tail = w[34:]
        if version >= 3:
            peer_current, peer_end = tail[-3:-1]
            tail = (*tail[:-3], tail[-1])
        else:
            peer_current, peer_end = tail[-2], 0
            tail = (*tail[:-2], tail[-1])
    else:
        sp_lo, sp_hi, dp_lo, dp_hi = w[26:30]
        tail = w[30:]
        cause_pre = cause_post = halt_lo = halt_hi = peer_current = peer_end = 0
    mi, ack, status, dram, length, current, dpc_status, queue, local_value, errors = tail
    release = [release_lo, release_hi]
    cache = ("uncached", "clean_victim", "dirty_victim")[request >> 8]
    request &= 0xff
    has_tap = bool(tap_hi) and cache == "uncached"
    local_delay = local & (0xffff if version >= 7 else 0xff)
    order_before = local & (0x10000 if version >= 7 else 0x100)
    flags = {"overlap": bool(local & 0x20000)} if version == 11 else {}
    return dict(**flags, sequence=seq, failed=failed, visit=visit, placement=PLACEMENTS[placement], owner=bool(owner), blocker_bytes=owner if version >= 4 else 1024 * bool(owner),
                request=REQUESTS[request], access=cache, observer=OBSERVERS[observer], skew=signed(skew), planned_tap=tap_age,
                local_delay=local_delay, local_order="peer_first" if order_before else "local_first",
                beam=[beam_before, beam_at], ri=[ri_before, ri_after], epoch=epoch,
                block=[block_lo, block_hi], release=release, issue=[issue_lo, issue_hi],
                issue_age=offset([issue_lo, issue_lo], release), peer_duration=signed(issue_hi - issue_lo),
                peer_close=offset([issue_hi, issue_hi], release), peer_value=value, prime_value=prime_value,
                tap=[tap_lo, tap_hi] if has_tap else None, tap_age=offset([tap_lo, tap_hi], release) if has_tap else None,
                victim_tags=[tap_lo, tap_hi] if cache != "uncached" else None,
                pre_backing=tap_value if cache != "uncached" else None,
                post_backing=peer_end if cache != "uncached" else None,
                tap_value=tap_value, cause=[cause_pre, cause_post], sp_irq=[sp_lo, sp_hi], dp_irq=[dp_lo, dp_hi],
                sp_halt=[halt_lo, halt_hi], mi=mi, ack=ack, sp_status=status, sp_dram=dram, sp_len=length,
                dp_current=current, dp_status=dpc_status, queue=queue, local=local_value,
                local_peer_current=peer_current, local_peer_end=peer_end, errors=errors)


def decode(raw):
    if len(raw) < HEADER.size:
        raise ValueError("Missing PGA1 header")
    h = dict(zip(HEADER_NAMES, HEADER.unpack_from(raw), strict=True))
    layout = ROW.get(h["version"])
    if (h["magic"], h["ready"]) != (0x50474131, 1) or layout is None or h["profile"] > 1:
        raise ValueError("Invalid PGA1 header")
    short = h["version"] >= 7
    extension = COMMAND_EXTENSION if h["version"] == 9 else FIRST_EXTENSION
    row_bytes = h["expected"] * layout.size
    end = HEADER.size + row_bytes
    expected = end + (h["expected"] * extension.size if short else 0)
    if len(raw) != expected or h["complete"] > h["expected"]:
        raise ValueError("Invalid PGA1 matrix length")
    words = layout.iter_unpack(raw[HEADER.size:end])
    rows = [decode_row(w, h["version"]) for _, w in zip(range(h["complete"]), words)]
    if short:
        for r, extra in zip(rows, extension.iter_unpack(raw[end:])):
            current, accepted_end, status, mi, offer_lo, offer_hi = extra[:6]
            r["before_extension"] = dict(current=current, end=accepted_end, status=status, mi=mi)
            r["fullsync_offer"] = [offer_lo, offer_hi] if offer_hi else None
            r["ip2_age"] = offset(r["cause"], r["release"]) if r["cause"][1] else None
            local = r["observer"] in ("owner_last", "local_first", "local_pair", "owner_pending")
            if h["version"] == 9:
                r["audit"] = dict(initial=list(extra[6:8]), write_word=list(extra[8:10]),
                                  settled_backing=list(extra[10:12]), color=extra[12], reference=extra[13],
                                  guards=list(extra[14:16]))
                r["ip2_source"] = "owner_read_marker" if local else "break"
                r["rsp_wait_entry"] = h["rsp_tap_pc"] - 8 - 4 * r["local_delay"]
            elif h["version"] == 11:
                r["post_status"] = r["peer_value"] if r["observer"] == "port_post" else None
                r["post_status_bracket"] = r["fullsync_offer"]
                r["fullsync_offer"] = None
                r["ip2_source"] = "local_read_marker" if local else "break"
                r["rsp_wait_entry"] = h["rsp_tap_pc"] - 8 - 4 * r["local_delay"]
            elif h["version"] == 10:
                r["tap_from_rd_len"] = offset(r["tap"], r["block"]) if r["tap"] else None
                r["ip2_from_rd_len"] = offset(r["cause"], r["block"]) if r["ip2_age"] else None
                r["ip2_source"] = "owner_read_marker" if local else "break"
                r["rsp_read_pc"] = h["rsp_tap_pc"] + 4 * r["local_delay"] if local else None
            elif h["version"] == 8:
                r["ip2_source"] = "launch_marker" if r["observer"] == "launch_signal" else "break"
                r["rsp_entry_pc"] = h["rsp_tap_pc"]
            else:
                r["ip2_source"] = "local_read_marker" if local else "break"
                r["rsp_wait_entry"] = h["rsp_tap_pc"] - 8 - 4 * r["local_delay"]
    return dict(sha256=sha256(raw).hexdigest(), **h, rows=rows)


def functional(report):
    issues = []
    if report["failed"] or report["complete"] != report["expected"]:
        issues.append(f"Guest failed {report['failed']:#x}, completed {report['complete']}/{report['expected']}")
    h_start = 0x006c02ec if report["version"] == 6 else 0
    lengths = (8, 8) if report["version"] >= 7 else (64, 256)
    if (report["line"], report["sp_bytes"], report["dp_bytes"], report["vi_h"]) != (192, *lengths, h_start) or report["blocker_bytes"] not in (1024, 2048):
        issues.append("Unexpected clock or transfer geometry")
    for i, row in enumerate(report["rows"], 1):
        if row["sequence"] != i or row["failed"] or row["errors"]:
            issues.append(f"Visit {i}: {row['failed']:#x}, {row['errors']} data errors")
        if [x & 0x3fe for x in row["beam"]] != [190, 192] or row["ack"] & 0x21:
            issues.append(f"Visit {i}: beam or IRQ ACK")
        if report["version"] >= 7:
            if not all(x & 0x20000 for x in row["ri"]):
                issues.append(f"Visit {i}: refresh disabled")
            uses_audit = report["version"] == 9 or row["request"] in ("both", "peer_only")
            if row["observer"] == "port_post" and not row["post_status_bracket"]:
                issues.append(f"Visit {i}: post-load status bracket")
            if bool(row["fullsync_offer"]) != uses_audit or row["before_extension"]["mi"] & 0x20:
                issues.append(f"Visit {i}: FullSync extension separation")
    return issues


def cohort(row):
    return row["visit"], row["placement"], row["blocker_bytes"], row["access"]


def offer_bounds(rows):
    # A CPU STATUS read brackets visibility of each signal, not the signal
    # issue slot. Preserve the raw negative and positive evidence for both.
    def seen(mask):
        return [max((r["tap_age"][0] for r in rows if not r["tap_value"] & mask), default=None),
                min((r["tap_age"][1] for r in rows if r["tap_value"] & mask), default=None)]
    before, after = seen(SIG0), seen(SIG1)
    return dict(pre_len=before, post_len=after, outer=[before[0], after[1]])


def local_order(row, report):
    if row["observer"] != "local_first" or row["request"] != "both":
        return None
    first = row["local_order"] == "peer_first"
    if report["version"] < 2:
        return "ambiguous"
    if report["profile"] == 0:
        if not first and row["local"] == SP_TAG and row["cause"][0] & 0x400:
            return "sp_tag_before_cpu_issue"
        if first and row["local"] == OLD and not row["cause"][1] & 0x400:
            return "cpu_consumed_before_visible_sp_marker_tag_old"
        return "ambiguous"
    base = (report["remote"] if row["placement"] == "remote_peer" else report["arena"]) + report["dp_offset"]
    position = row["local_peer_current"]
    if first and row["local"] == OLD and base < position <= base + report["dp_bytes"]:
        return "dpc_progress_then_old_sp_tag"
    if not first and row["local"] == SP_TAG and position == base:
        if row["local_peer_end"] == base + report["dp_bytes"]:
            return "sp_tag_then_pending_dpc_without_progress"
        return "sp_tag_then_no_dpc_progress"
    return "ambiguous"


def summary(report):
    if report["version"] == 9:
        return command_summary(report)
    if report["version"] == 10:
        return tail_summary(report)
    if report["version"] == 11:
        return port_summary(report)
    if report["version"] >= 7:
        return first_summary(report)
    controls = defaultdict(list)
    quiet = {}
    evidence = Counter()
    pending = []
    for r in report["rows"]:
        if r["observer"] == "sp_status" and r["request"] == "sp_only" and r["skew"] == -42 and r["tap_age"]:
            controls[cohort(r)].append(r)
        if r["observer"] == "quiet":
            quiet[(cohort(r), r["skew"], r["request"])] = r
        if order := local_order(r, report):
            evidence[(r["placement"], r["blocker_bytes"], r["skew"], order)] += 1
        if r["owner"] and r["request"] == "both" and r["observer"] == "owner_last" and r["queue"] & 0xc == 0xc:
            entry = dict(visit=r["visit"], placement=r["placement"], skew=r["skew"], blocker_bytes=r["blocker_bytes"],
                         queue=r["queue"], owner_last_old=r["local"] == OLD,
                         issue=r["issue_age"], close=r["peer_close"], cause=r["cause"], local_delay=r["local_delay"],
                         current=r["local_peer_current"], end=r["local_peer_end"])
            if report["profile"] == 1 and report["version"] >= 3:
                start = (report["remote"] if r["placement"] == "remote_peer" else report["arena"]) + report["dp_offset"]
                entry["both_pending"] = (entry["owner_last_old"] and entry["current"] == start and
                                         entry["end"] == start + report["dp_bytes"])
                entry["sp_queued_while_dpc_empty"] = (entry["owner_last_old"] and entry["current"] == start and
                                                       entry["end"] == start)
            pending.append(entry)
    timing = []
    for (group, skew, request), joint in quiet.items():
        if request != "both":
            continue
        sp = quiet.get((group, skew, "sp_only"))
        peer = quiet.get((group, skew, "peer_only"))
        if not sp or not peer:
            continue
        bounds = offer_bounds(controls[group])["outer"]
        issue = joint["issue_age"]
        relation = "ambiguous"
        # If the complete CPU or DPC operation closes before the earliest
        # marker the offer order is resolved. Early issue alone is weaker.
        if bounds[0] is not None and joint["peer_close"][1] < bounds[0]:
            relation = "peer_closed_before_solo_sp_offer"
        elif bounds[1] is not None and issue[0] > bounds[1]:
            relation = "peer_opened_after_solo_sp_offer"
        sp_a = offset(joint["sp_irq"], joint["release"])
        sp_b = offset(sp["sp_irq"], sp["release"])
        dp = None
        if report["profile"]:
            dp = offset(offset(joint["dp_irq"], joint["release"]), offset(peer["dp_irq"], peer["release"]))
        timing.append(dict(visit=group[0], placement=group[1], owner=bool(group[2]), blocker_bytes=group[2], access=group[3], skew=skew,
                           solo_sp_offer=bounds, joint_issue=issue, relation=relation,
                           intersecting_issue=intersect(issue, peer["issue_age"]), queue=joint["queue"],
                           sp_irq_delta=offset(sp_a, sp_b), dp_irq_delta=dp,
                           peer_duration_delta=joint["peer_duration"] - peer["peer_duration"]))
    reverse = []
    first = defaultdict(list)
    progress = defaultdict(lambda: dict(sp_cursor=[], dp_cursor=[], sp_first=[], sp_last=[], owner_last=[]))
    for r in pending:
        key = r["visit"], r["placement"], r["blocker_bytes"], r["skew"]
        if r.get("sp_queued_while_dpc_empty"):
            first[key].append(r)
    for r in pending:
        key = r["visit"], r["placement"], r["blocker_bytes"], r["skew"]
        if not r.get("both_pending"):
            continue
        for early in first[key]:
            if early["local_delay"] < r["local_delay"] and (matched := intersect(early["issue"], r["issue"])):
                reverse.append(dict(visit=key[0], placement=key[1], blocker_bytes=key[2], skew=key[3],
                                    delays=[early["local_delay"], r["local_delay"]], matched_dpc_issue=matched,
                                    empty_end=early["end"], pending_end=r["end"], current=r["current"]))
    for r in report["rows"]:
        key = (*cohort(r), r["skew"], r["request"])
        if r["observer"] == "sp_dram" and r["tap_age"]:
            source = (report["remote"] if r["placement"] == "remote_sp" else report["arena"]) + report["sp_offset"]
            if source <= r["tap_value"] <= source + report["sp_bytes"]:
                progress[key]["sp_cursor"].append((r["tap_value"] > source, r["tap_age"]))
        elif r["observer"] == "peer" and report["profile"] == 1 and r["tap_age"]:
            start = (report["remote"] if r["placement"] == "remote_peer" else report["arena"]) + report["dp_offset"]
            if start <= r["tap_value"] <= start + report["dp_bytes"]:
                progress[key]["dp_cursor"].append((r["tap_value"] > start, r["tap_age"]))
        elif r["observer"] in ("local_first", "local_last", "owner_last"):
            name = {"local_first": "sp_first", "local_last": "sp_last", "owner_last": "owner_last"}[r["observer"]]
            progress[key][name].append((r["local"] != OLD, [r["local_delay"]] * 2))
    sparse = []
    for (v, p, o, access, skew, req), taps in progress.items():
        def limits(data):
            return [max((age[0] for seen, age in data if not seen), default=None),
                    min((age[1] for seen, age in data if seen), default=None)]
        sparse.append(dict(visit=v, placement=p, blocker_bytes=o, access=access, skew=skew, request=req,
                           **{name: limits(data) for name, data in taps.items()}))
    cache_pairs = []
    for (group, skew, request), dirty in quiet.items():
        if group[3] != "dirty_victim" or request == "sp_only":
            continue
        clean = quiet.get(((*group[:3], "clean_victim"), skew, request))
        if clean:
            cache_pairs.append(dict(visit=group[0], placement=group[1], blocker_bytes=group[2], skew=skew, request=request,
                                    issue_intersection=intersect(dirty["issue_age"], clean["issue_age"]),
                                    signed_duration=dirty["peer_duration"] - clean["peer_duration"],
                                    tags=[clean["victim_tags"], dirty["victim_tags"]],
                                    pre_backing=[clean["pre_backing"], dirty["pre_backing"]],
                                    post_backing=[clean["post_backing"], dirty["post_backing"]]))
    return dict(sha256=report["sha256"], profile=report["profile"], complete=report["complete"], cache_pairs=cache_pairs,
                issues=functional(report), quiet_pairs=timing, owner_pending=pending, reverse_ready=reverse,
                sparse_progress=sparse,
                readiness=[dict(visit=v, placement=p, owner=bool(o), blocker_bytes=o, access=access, **offer_bounds(rows))
                           for (v, p, o, access), rows in controls.items()],
                local_orders=[dict(placement=p, owner=bool(o), blocker_bytes=o, skew=s, order=e, count=n)
                              for (p, o, s, e), n in sorted(evidence.items())])


def first_list_base(report, placement):
    return report["dp_offset"] + report["remote" if placement == "remote_peer" else "arena"]


def first_sp_source(report, placement):
    return report["sp_offset"] + report["remote" if placement == "remote_sp" else "arena"]


def publication_bounds(taps):
    """Combine independent one-read visits, retaining conflicting bounds."""
    taps = tuple(taps)
    old = max((age[0] for age, new in taps if not new), default=None)
    new = min((age[1] for age, new in taps if new), default=None)
    return dict(last_negative=old, first_positive=new,
                width=new - old if old is not None and new is not None else None)


def first_count_samples(rows, observe, classify):
    taps = []
    for r in rows:
        if r["observer"] == observe and r["tap_age"]:
            new = classify(r["tap_value"])
            if new is not None:
                taps.append((r["tap_age"], new))
    return publication_bounds(taps)


def first_local_samples(rows, observe, old):
    taps = [r for r in rows if r["observer"] == observe]
    return dict(slots=publication_bounds(([r["local_delay"]] * 2, r["local"] != old) for r in taps),
                markers=[dict(slots=r["local_delay"], sampled=r["local"], ip2_age=r["ip2_age"],
                              sequence=r["sequence"]) for r in taps])


def first_summary(report):
    common = dict(sha256=report["sha256"], complete=report["complete"], issues=functional(report))
    if report["version"] == 8:
        return dict(**common, launch=[
            dict(visit=r["visit"], bytes=r["blocker_bytes"], repeat=r["local_delay"],
                 signal=r["observer"] == "launch_signal", block=r["block"], release=r["release"],
                 cause=r["cause"], ip2_age=r["ip2_age"], rsp_entry_pc=r["rsp_entry_pc"],
                 one_sided=r["cause"][0] == r["release"][0])
            for r in report["rows"]])

    groups = defaultdict(list)
    status_controls = defaultdict(list)
    ready = defaultdict(list)
    pairs = []
    for r in report["rows"]:
        key = r["visit"], r["placement"], r["skew"]
        groups[(*key, r["request"])].append(r)
        if r["observer"] == "sp_status":
            status_controls[key[:2]].append(r)
        if r["observer"] not in ("local_pair", "owner_pending"):
            continue
        list_base = first_list_base(report, r["placement"])
        current, end = r["local_peer_current"], r["local_peer_end"]
        queued_on_offer = r["queue"] & 0xc == 0xc
        if r["observer"] == "owner_pending":
            if queued_on_offer and current == list_base and r["local"] == OLD:
                ready[key].append((r, end == list_base, end == list_base + 8))
            continue
        observed = "unresolved"
        if queued_on_offer and end == list_base + 8:
            if r["local_order"] == "peer_first" and current == list_base + 8 and r["local"] == OLD:
                observed = "dpc_visible_before_sp_tag"
            elif r["local_order"] == "local_first" and current == list_base and r["local"] == SP_TAG:
                observed = "sp_tag_visible_before_dpc"
        pairs.append(dict(visit=key[0], placement=key[1], skew=key[2], slots=r["local_delay"],
                          order=r["local_order"], status=r["queue"], issue=r["issue_age"],
                          marker=r["ip2_age"], sequence=r["sequence"], current=current, end=end,
                          tag=r["local"], publication=observed, first_grant="unresolved"))

    readiness = []
    for (visit, placement, skew), visits in sorted(ready.items()):
        solo_offer = offer_bounds(status_controls[(visit, placement)])["outer"]
        for r, empty, pending in visits:
            if not pending and not empty:
                continue
            prior = [q["sequence"] for q, was_empty, _ in visits
                     if was_empty and q["local_delay"] < r["local_delay"]
                     and intersect(q["issue_age"], r["issue_age"])]
            dp_first = solo_offer[0] is not None and r["peer_close"][1] < solo_offer[0]
            order = ("sp_queued_before_dpc" if pending and prior else
                     "dpc_offer_before_solo_sp_marker" if pending and dp_first else "unresolved")
            readiness.append(dict(visit=visit, placement=placement, skew=skew, slots=r["local_delay"],
                                  sequence=r["sequence"], dpc_issue=r["issue_age"], local_marker=r["ip2_age"],
                                  solo_sp_offer=solo_offer, both_pending=pending, dpc_empty=empty,
                                  prior_empty=prior, observed_readiness=order))

    publication = []
    for (visit, placement, skew, req), rows in sorted(groups.items()):
        dp = first_list_base(report, placement)
        sp = first_sp_source(report, placement)
        owner = report["blocker"]
        dp_bounds = first_count_samples(rows, "peer", lambda x: x == dp + 8 if x in (dp, dp + 8) else None)
        sp_bounds = first_count_samples(rows, "sp_dram",
                                        lambda x: x == sp + 8 if x in (sp, sp + 8) or owner <= x <= owner + 2048 else None)
        tag_bounds = first_count_samples(rows, "cpu_tag", lambda x: x == SP_TAG if x in (OLD, SP_TAG) else None)
        sp_window = [sp_bounds["last_negative"], sp_bounds["first_positive"]]
        dp_window = [dp_bounds["last_negative"], dp_bounds["first_positive"]]
        closed = all(x["width"] is not None and x["width"] >= 0 for x in (dp_bounds, sp_bounds))
        publication.append(dict(visit=visit, placement=placement, skew=skew, request=req,
                                dp_cursor=dp_bounds, sp_cursor=sp_bounds, cpu_dmem=tag_bounds,
                                cursor_separation=offset(dp_window, sp_window) if closed else None,
                                cursor_overlap=intersect(dp_window, sp_window) if closed else None,
                                rsp_tag=first_local_samples(rows, "local_first", OLD),
                                rsp_owner_tail=first_local_samples(rows, "owner_last", OLD),
                                cpu_tag_loads=[dict(age=r["tap_age"], value=r["tap_value"],
                                                   duration=signed(r["tap"][1] - r["tap"][0]))
                                               for r in rows if r["observer"] == "cpu_tag"]))
    return dict(**common, readiness=readiness, publication=publication, local_pairs=pairs)


def command_summary(report):
    base = report["arena"] + report["dp_offset"]
    outcomes = Counter()
    rows = []
    for r in report["rows"]:
        data = r["audit"]
        read = r["request"] != "sp_only"
        initial_color = 0x07c107c1 if data["initial"][0] else 0xf801f801
        writer_color = 0x07c107c1 if data["write_word"][0] else 0xf801f801
        if not read:
            observed = "skipped"
        elif data["color"] == initial_color:
            observed = "initial"
        elif data["color"] == writer_color:
            observed = "written"
        elif data["color"] == 0x003f003f:
            observed = "mixed_opcode_and_payload"
        else:
            observed = "unrecognized"
        pending = (r["observer"] == "owner_pending" and r["request"] == "both" and
                   r["queue"] & 0xc == 0xc and r["local"] == OLD and
                   r["local_peer_current"] == base and r["local_peer_end"] == base + 8)
        initial = "fill" if data["initial"][0] else "nop"
        outcomes[(r["skew"], r["request"], initial, r["observer"], observed)] += 1
        rows.append(dict(sequence=r["sequence"], visit=r["visit"], repeat=r["planned_tap"],
                         skew=r["skew"], request=r["request"], observer=r["observer"],
                         slots=r["local_delay"], issue=r["issue_age"], release=r["release"],
                         owner_pending=pending, owner_tail=r["local"], sp_queue=r["queue"],
                         local_current=r["local_peer_current"], local_end=r["local_peer_end"],
                         local_marker=r["ip2_age"], fullsync_offer=r["fullsync_offer"],
                         dp_irq=r["dp_irq"], before_audit=r["before_extension"],
                         sampled=observed, sp_status=r["sp_status"], sp_dram=r["sp_dram"], **data))
    return dict(sha256=report["sha256"], complete=report["complete"], issues=functional(report),
                direction="SP write and DPC read", rows=rows,
                outcomes=[dict(skew=k[0], request=k[1], initial=k[2], observer=k[3], sampled=k[4], count=n)
                          for k, n in sorted(outcomes.items())])


def tail_summary(report):
    groups = defaultdict(list)
    for r in report["rows"]:
        groups[(r["visit"], r["blocker_bytes"])].append(r)
    result = []
    for (visit, bytes_), rows in sorted(groups.items()):
        status = [r for r in rows if r["observer"] == "sp_status"]
        local = [r for r in rows if r["observer"] == "owner_last"]
        dry = [r for r in rows if r["observer"] == "launch_sham"]
        result.append(dict(visit=visit, owner_bytes=bytes_,
                           busy=publication_bounds((r["tap_from_rd_len"], not r["tap_value"] & 0x4) for r in status),
                           local_slots=publication_bounds(([r["local_delay"]] * 2, r["local"] != OLD) for r in local),
                           busy_taps=[dict(sequence=r["sequence"], value=r["tap_value"], planned=r["planned_tap"],
                                           time=r["tap_from_rd_len"], block=r["block"]) for r in status],
                           local_taps=[dict(sequence=r["sequence"], value=r["local"], slots=r["local_delay"],
                                            pc=r["rsp_read_pc"], marker=r["ip2_from_rd_len"], block=r["block"])
                                       for r in local],
                           nop_break=[dict(sequence=r["sequence"], cause=r["ip2_from_rd_len"], block=r["block"],
                                           raw_irq=offset(r["sp_irq"], r["block"])) for r in dry]))
    return dict(sha256=report["sha256"], complete=report["complete"], issues=functional(report), owner_tail=result)


def port_summary(report):
    groups = defaultdict(list)
    classes = {OLD: "seed", OWNER_TAG + 510: "owner", SP_TAG: "successor"}
    for r in report["rows"]:
        actual = "local" if r["observer"] == "local_first" else "tap_value"
        data = classes.get(r[actual], "unrecognized") if r["observer"] in ("local_first", "cpu_tag", "port_post") else None
        tap = r["tap"]
        post = r["post_status_bracket"]
        groups[(r["visit"], r["overlap"])].append(
            dict(observer=r["observer"], sequence=r["sequence"], planned=r["planned_tap"],
                 slots=r["local_delay"], release=r["release"], tap=r["tap_age"], data=data,
                 value=r[actual], duration=signed(tap[1] - tap[0]) if tap else None,
                 status=r["post_status"], status_age=offset(post, r["release"]) if post else None,
                 local_marker=r["ip2_age"], queue=r["queue"]))
    return dict(sha256=report["sha256"], complete=report["complete"], issues=functional(report),
                ports=[dict(visit=v, overlap=o, rows=rows) for (v, o), rows in sorted(groups.items())])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = decode(args.packet.read_bytes())
    print(json.dumps(summary(report) if args.summary else report, indent=2))
    return bool(args.check and functional(report))


if __name__ == "__main__":
    raise SystemExit(main())
