#!/usr/bin/env python3
"""Check the yielded RSP's accepted and unissued END arms at the second VI."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

if __package__:
    from .check_vi_mailbox_deadline import difference, ordered
else:
    from check_vi_mailbox_deadline import difference, ordered


HEADER = struct.Struct(">15I")
ROW = struct.Struct(">224I")
VISITS = PHASES = ARMS = 2
RELEASES = (445000, 620000)
RECEIVE = 705000
SP, VI, DP = 1, 8, 0x20
PENDING = 0x600
SURFACE = ("surface_hash", "guard_errors", "pixel_errors")
TIMES = ("release", "request", "resume", "gate", "post", "take", "first_take", "second_take")
STATES = ("pre_release", "pre_resume", "receive", "second_vi", "terminal", "settled", "pre_dp")


def named(words, names):
    return dict(zip(names.split(), words, strict=True))


def state(words):
    return dict(tick=list(words[:2]), **named(words[2:],
                "mi_before start end current status sp issued beam mi_after"))


def irq(words):
    return dict(raw=list(words[:2]), ack=list(words[2:4]),
                **named(words[4:], "mi after_ack status pc"))


def field(words):
    return dict(raw=list(words[:2]), ack=list(words[2:4]), post=list(words[4:6]),
                **named(words[6:], "mi after_ack beam before posted after waiting owner graphics_depth"))


def offer(words):
    before, issued = list(words[:2]), list(words[2:4])
    accepted = state(words[4:])
    return dict(before=before, issued_observation=issued,
                issue=[before[0], issued[1]], accepted=accepted,
                acceptance=[before[0], accepted["tick"][1]])


def timing(row):
    def relative(later, earlier):
        if later[1] and earlier[1]:
            return difference(later, earlier)
        return None

    events, ss = row["events"], row["states"]
    receive = ss["receive"]["tick"]
    second = row["fields"][1]["post"]
    dp, dp_ack = (row["irq"]["dp"][key] for key in ("raw", "ack"))
    final_sp = row["irq"]["final_sp"]["raw"]
    final_offer = row["offers"][-1]
    issued, acceptance = (final_offer[key] for key in ("issue", "acceptance"))
    fetch = [row["last_nonterminal"][0], ss["terminal"]["tick"][1]]
    if ss["pre_dp"]["current"] == ss["terminal"]["current"] and fetch[1]:
        fetch[1] = min(fetch[1], ss["pre_dp"]["tick"][1])
    return dict(release_to_yield=relative(row["irq"]["yield"]["raw"], events["release"]),
                resume_to_final_issue=relative(issued, events["resume"]),
                issue_minus_second_post=relative(issued, second),
                acceptance_minus_second_post=relative(acceptance, second),
                issue_to_acceptance=relative(acceptance, issued),
                final_sp_minus_acceptance=relative(final_sp, acceptance),
                acceptance_to_receive_entry=relative(receive, acceptance),
                acceptance_to_terminal=relative(fetch, acceptance),
                acceptance_to_raw_dp=relative(dp, acceptance),
                acceptance_to_dp_ack=relative(dp_ack, acceptance),
                acceptance_to_graphics_post=relative(events["post"], acceptance),
                acceptance_to_receive_return=relative(events["take"], acceptance),
                final_sp_minus_receive=relative(final_sp, receive),
                fetch_minus_receive=relative(fetch, receive), raw_dp_minus_receive=relative(dp, receive),
                terminal_to_dp=relative(dp, fetch), raw_to_ack=relative(dp_ack, dp),
                raw_dp_to_post=relative(events["post"], dp), dp_ack_to_post=relative(events["post"], dp_ack),
                graphics_wait=relative(events["take"], receive),
                first_take_minus_second_post=relative(events["first_take"], second))


def decode(raw):
    wanted = HEADER.size + VISITS * PHASES * ARMS * ROW.size
    if len(raw) != wanted:
        raise ValueError(f"Expected {wanted} bytes, got {len(raw)}")
    header = HEADER.unpack_from(raw)
    if header[:3] != (0x564d5231, 1, 1):
        raise ValueError("Missing completed yield/backlog report")
    data = named(header[3:], "error tv complete start first_end middle_end final_end list_hash yield_pc done_pc color scan")
    data["sha256"] = sha256(raw).hexdigest()
    data["rows"] = []
    for w in ROW.iter_unpack(raw[HEADER.size:]):
        r = named(w[:15], "visit phase deferred sequence error epoch launch_beam anchor mi_mask "
                          "first_token second_token ready_at_receive surface_hash guard_errors pixel_errors")
        r.update(events={name: list(w[15 + 2*i:17 + 2*i]) for i, name in enumerate(TIMES)},
                 last_nonterminal=list(w[31:33]),
                 states={name: state(w[33 + 11*i:44 + 11*i]) for i, name in enumerate(STATES)},
                 irq={name: irq(w[110 + 8*i:118 + 8*i]) for i, name in enumerate(("yield", "final_sp", "dp"))},
                 fields=[field(w[134 + 15*i:149 + 15*i]) for i in range(3)],
                 offers=[offer(w[179 + 15*i:194 + 15*i]) for i in range(3)])
        r["timing"] = timing(r)
        data["rows"].append(r)
    return data


def expected_surface():
    value = 2166136261
    for y in range(64):
        for x in range(320):
            pixel = 0x6be1 if y < 63 and x < 318 else 0xd20b if y == 63 and x < 2 else 0x296b
            value = ((value ^ pixel) * 16777619) & 0xffffffff
    return value


def verify(data):
    issues = {"setup": [], "sp": [], "offers": [], "dp": [], "queue": [], "render": []}
    start, first, middle, end = (data[k] for k in ("start", "first_end", "middle_end", "final_end"))
    if (data["error"], data["tv"], data["complete"]) != (0, 1, 8):
        issues["setup"].append(f"Setup {data['error']:#x}, {data['complete']}/8 complete")
        return issues
    if ([first-start, middle-start, end-start] != [56, 72, 33096] or start & 2047
            or data["scan"] & 2047 or data["scan"] == data["color"]):
        issues["setup"].append("Authored list layout or scanout buffer")
    surface = expected_surface()
    for index, r in enumerate(data["rows"]):
        visit, seq = divmod(index, PHASES * ARMS)
        slot = PHASES * ARMS - 1 - seq if visit else seq
        phase, deferred = divmod(slot, ARMS)
        label = f"visit {visit + 1}, phase {phase + 1}, {'unissued' if deferred else 'accepted'}"
        e, s, ints, f = r["events"], r["states"], r["irq"], r["fields"]
        if (r["visit"], r["phase"], r["deferred"], r["sequence"]) != (visit, phase, deferred, seq):
            issues["setup"].append(f"{label}: reciprocal visit order")
        if (r["launch_beam"] & 0x3fe != 192 or r["mi_mask"] & 0x29 != 0x29
                or e["release"][0] - r["anchor"] < RELEASES[phase]
                or s["receive"]["tick"][0] - r["anchor"] < RECEIVE
                or s["pre_release"]["status"] & 0x742):
            issues["setup"].append(f"{label}: phase, interrupt masks or idle baseline")

        for kind, flag, pc, before, after in (
            ("yield", 0x100, data["yield_pc"], e["request"], e["resume"]),
            ("final_sp", 0x200, data["done_pc"], e["gate"], e["post"]),
        ):
            event = ints[kind]
            # The previous MI-clear sample can precede the triggering store.
            if (not event["mi"] & SP or event["after_ack"] & SP or event["pc"] != pc
                    or event["status"] & 0x34f != (flag | 0x43) or event["raw"][1] < before[0]
                    or not ordered(event["raw"], event["ack"]) or not ordered(event["ack"], after)):
                issues["sp"].append(f"{label}: {kind} status, PC, ACK or order")
        if not ordered(e["release"], e["request"]) or not ordered(e["resume"], e["gate"]):
            issues["sp"].append(f"{label}: release, SIG0, resume or final gate order")

        for i, (observed, wanted) in enumerate(zip(r["offers"], (first, middle, end), strict=True)):
            accepted = observed["accepted"]
            if (not observed["issued_observation"][1] or not accepted["tick"][1]
                    or accepted["start"] != start or accepted["end"] != wanted or accepted["status"] & PENDING
                    or accepted["issued"] < 2*i+1 or observed["issue"][0] > observed["issue"][1]):
                issues["offers"].append(f"{label}: END {i+1} issue or admission")
        wanted = middle if deferred else end
        if (s["pre_resume"]["start"] != start or s["pre_resume"]["end"] != first
                or s["pre_resume"]["status"] & PENDING):
            issues["offers"].append(f"{label}: same-owner prefix END at resume")
        for checkpoint in ("receive", "second_vi"):
            cut = s[checkpoint]
            if (cut["start"] != start or cut["end"] != wanted or cut["status"] & PENDING
                    or cut["issued"] != (4 if deferred else 6)):
                issues["offers"].append(f"{label}: same-owner END at {checkpoint}")
        if (deferred and not ordered(f[1]["post"], e["gate"])
                or not deferred and not ordered(e["gate"], s["receive"]["tick"])):
            issues["offers"].append(f"{label}: final gate versus second VI")

        dp = ints["dp"]
        if (not dp["mi"] & DP or dp["after_ack"] & DP or not ordered(dp["raw"], dp["ack"])
                or not ordered(dp["ack"], e["post"]) or s["terminal"]["current"] != end
                or s["pre_dp"]["current"] != end or s["settled"]["current"] != end
                or s["settled"]["mi_after"] & (DP | SP) or s["settled"]["status"] & 0x742):
            issues["dp"].append(f"{label}: terminal fetch, FullSync or ACK")
        if (not ordered(e["post"], e["take"]) or not ordered(s["receive"]["tick"], e["take"])
                or not ordered(e["take"], e["first_take"]) or not ordered(e["first_take"], e["second_take"])):
            issues["queue"].append(f"{label}: graphics publication, receive and VI consume order")
        for number, entry in enumerate(f, 1):
            token = 0 if entry["before"] else number
            if (not entry["mi"] & VI or entry["after_ack"] & VI
                    or not ordered(entry["raw"], entry["ack"]) or not ordered(entry["ack"], entry["post"])
                    or entry["posted"] != token or entry["after"] != (entry["before"] or token)):
                issues["queue"].append(f"{label}: VI {number} ACK/post/mailbox")
        if (r["first_token"] != 1 or r["second_token"] not in (2, 3) or
                (f[1]["before"], f[1]["posted"]) != ((1, 0) if r["second_token"] == 3 else (0, 2)) or
                f[1]["waiting"] and (not f[1]["owner"] or f[1]["graphics_depth"])):
            issues["queue"].append(f"{label}: preserved first token or second receive")
        if (r["surface_hash"], r["guard_errors"], r["pixel_errors"], r["error"]) != (surface, 0, 0, 0):
            issues["render"].append(f"{label}: surface or guard mismatch")
    return issues


def contrasts(data):
    result = {}
    for a, b in zip(data["rows"][::2], data["rows"][1::2], strict=True):
        early, late = (b, a) if a["deferred"] else (a, b)
        key = f"{early['visit']}/{early['phase']}"
        result[key] = {name: difference(late["timing"][name], span)
                       for name, span in early["timing"].items() if span and late["timing"][name]}
    return result


def row_key(row):
    return f"{row['visit']}/{row['phase']}/{row['deferred']}"


def aperture_state(row, stage):
    s = row["states"][stage]
    return dict(unread=s["end"] - s["current"], pending=s["status"] & PENDING, issued=s["issued"],
                dp=[bool(s[key] & DP) for key in ("mi_before", "mi_after")])


def deadline_signature(row):
    f = row["fields"][1]
    return dict(pre_resume=aperture_state(row, "pre_resume"),
                receive=dict(aperture_state(row, "receive"), ready=row["ready_at_receive"]),
                second_vi=dict(aperture_state(row, "second_vi"), waiting=f["waiting"], owner=f["owner"],
                               graphics_depth=f["graphics_depth"], second_token=row["second_token"]))


def compare(data, references):
    """Compare intervals with reciprocal cold visits of the same command image."""
    candidates = {row_key(r): r for r in data["rows"]}
    paired = contrasts(data)
    results = {}
    for run in references:
        if (run["list_hash"], run["start"], run["final_end"]) != (
                data["list_hash"], data["start"], data["final_end"]):
            raise ValueError("Reference uses a different list or layout")
        if any(verify(run).values()):
            raise ValueError("Reference failed functional verification")
        n64_paired = contrasts(run)
        pairs = {}
        for other in run["rows"]:
            key = row_key(other)
            row = candidates[key]
            pairs[key] = dict(
                candidate_deadline=deadline_signature(row), n64_deadline=deadline_signature(other),
                signed={name: difference(span, other["timing"][name])
                        for name, span in row["timing"].items() if span and other["timing"][name]})
        results[run["sha256"]] = dict(rows=pairs, contrasts={
            key: {name: difference(span, n64_paired[key][name])
                  for name, span in values.items() if name in n64_paired[key]}
            for key, values in paired.items()})
    return results


def grade(data, references):
    """Score against the reciprocal cold envelope at each matched phase."""
    if not references:
        return []
    issues = []
    measured = ("graphics_wait", "fetch_minus_receive", "raw_dp_minus_receive",
                "first_take_minus_second_post", "terminal_to_dp")

    def in_band(candidate, physical):
        if not candidate or not physical:
            return False
        low, high = min(v[0] for v in physical), max(v[1] for v in physical)
        return candidate[0] <= high and low <= candidate[1]

    def state_signature(state):
        return dict(state, unread=bool(state["unread"]))

    for row in data["rows"]:
        key = row_key(row)
        peers = [r for ref in references for r in ref["rows"]
                 if (r["phase"], r["deferred"]) == (row["phase"], row["deferred"])]
        states = [deadline_signature(ref) for ref in peers]
        for stage, observed in deadline_signature(row).items():
            if all(state_signature(observed) != state_signature(s[stage]) for s in states):
                issues.append(f"{key}: {stage} ownership, raw IRQ or queue state")
        for name in measured:
            physical = [peer["timing"][name] for peer in peers if peer["timing"][name]]
            if not in_band(row["timing"][name], physical):
                issues.append(f"{key}: {name} outside reciprocal cold apertures")
    reference_pairs = [contrasts(ref) for ref in references]
    for key, pair in contrasts(data).items():
        phase = key.split("/")[1]
        peers = [values for boot in reference_pairs for visit, values in boot.items()
                 if visit.split("/")[1] == phase]
        for name in measured:
            if not in_band(pair.get(name), [p[name] for p in peers if name in p]):
                issues.append(f"{key}: deferred minus accepted {name} outside cold apertures")
    return issues


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packet", type=Path)
    cli.add_argument("--reference", type=Path, action="append", default=[])
    cli.add_argument("--check-reference", action="store_true")
    cli.add_argument("--json", type=Path)
    args = cli.parse_args()
    if args.check_reference and not args.reference:
        cli.error("--check-reference requires at least one --reference")
    data = decode(args.packet.read_bytes())
    data["issues"] = verify(data)
    if data["complete"] == 8:
        data["contrasts"] = contrasts(data)
        references = [decode(path.read_bytes()) for path in args.reference]
        data["reference"] = compare(data, references)
        data["reference_issues"] = grade(data, references)
    if args.json:
        args.json.write_text(json.dumps(data, indent=2) + "\n")
    for category, messages in data["issues"].items():
        for message in messages:
            print(f"{category}: {message}")
    for message in data.get("reference_issues", ()):
        print(f"reference: {message}")
    count = sum(map(len, data["issues"].values()))
    print(f"{data['complete']}/8 arms, {count} functional differences")
    return bool(count or (args.check_reference and data.get("reference_issues")))


if __name__ == "__main__":
    raise SystemExit(main())
