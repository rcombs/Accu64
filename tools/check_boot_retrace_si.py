#!/usr/bin/env python3
"""Decode cold VI startup through two Joybus reads and retrace receives."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct

if __package__:
    from .check_boot_phase import VI, diff, extent
else:
    from check_boot_phase import VI, diff, extent

HEADER = struct.Struct(">32I")
TRIAL = struct.Struct(">852s")
SCHEDULES = {"cold": (1024, 260000), "early_read": (1024, 2048),
             "late_registration": (24000, 260000)}
SIZE = HEADER.size + len(SCHEDULES) * TRIAL.size
MI_VI, MI_SI = 8, 2
READ = struct.Struct(">29I64s")


def decode_read(raw):
    *words, packet = READ.unpack(raw)

    def sample(at):
        lo, hi, beam, mi, token = words[at:at + 5]
        return dict(count=[lo, hi], beam=beam, mi=mi, token=token)

    def event(at):
        lo, hi, raw_lo, raw_hi, ack_lo, ack_hi, mi, status, after_ack = words[at:at + 9]
        return dict(issue=[lo, hi], raw=[raw_lo, raw_hi], ack=[ack_lo, ack_hi],
                    mi=mi, status=status, after_ack=after_ack)

    ports = [dict(rx=packet[i + 1], reply=packet[i + 3:i + 7].hex()) for i in range(0, 28, 7)]
    return dict(request=sample(0), complete=sample(5), wr=event(10), rd=event(19),
                connected=words[28], packet=packet.hex(), ports=ports)


def decode_trial(raw):
    at = 0

    def take(n):
        nonlocal at
        words = struct.unpack_from(f">{n}I", raw, at)
        at += n * 4
        return words

    def values(names):
        return dict(zip(names.split(), take(len(names.split())), strict=True))

    def bounds():
        return list(take(2))

    def sample():
        return dict(count=bounds(), **values("beam mi token"))

    def read():
        nonlocal at
        result = decode_read(raw[at:at + READ.size])
        at += READ.size
        return result

    t = values("failed epoch register_at request_at mask events")
    t.update(inherited=sample(), before_enable=sample(), after_enable=sample(),
             enable=bounds(), registration=bounds(),
             line_before=sample(), line_after=sample(), wrap_before=sample(), wrap_after=sample(),
             reads=[read() for _ in range(2)],
             receives=[dict(enter=sample(), exit=sample(), taken=take(1)[0]) for _ in range(2)],
             fields=[dict(raw=bounds(), ack=bounds(), post=bounds(),
                          **values("beam mi after_ack before after posted dropped registered")) for _ in range(4)])
    if at != len(raw):
        raise ValueError("Unexpected retrace packet layout")
    return t


def decode(raw):
    if len(raw) != SIZE:
        raise ValueError(f"Expected {SIZE} retrace bytes, got {len(raw)}")
    h = HEADER.unpack_from(raw)
    if h[:3] != (0x42565231, 1, 1):
        raise ValueError("No completed boot retrace report")
    names = "lo hi current control intr v_sync h_sync burst leap mi cp0_status loader".split()
    return dict(sha256=sha256(raw).hexdigest(), failed=h[3], tv=h[4], complete=h[5],
                elf=dict(zip(names, h[6:18], strict=True)), vi=dict(zip(VI, h[18:], strict=True)),
                trials={name: decode_trial(data) for name, (data,) in zip(
                    SCHEDULES, TRIAL.iter_unpack(raw[HEADER.size:]), strict=True)})


def ordered(a, b):
    return 0 < a[0] <= a[1] <= b[0] <= b[1]


def read_issues(rd):
    errors = []
    wr, inbound = rd["wr"], rd["rd"]
    if (not ordered(rd["request"]["count"], wr["issue"])
            or not ordered(wr["ack"], inbound["issue"])
            or not ordered(inbound["ack"], rd["complete"]["count"])):
        errors.append('issue/return order')
    for event in (wr, inbound):
        if (not event["mi"] & MI_SI or event["after_ack"] & MI_SI
                or event["status"] & 0x1003 != 0x1000
                or not ordered(event["raw"], event["ack"])
                or not event["issue"][0] <= event["raw"][0]
                or not event["issue"][1] <= event["raw"][1]):
            errors.append('raw SI or ACK')
    packet = bytes.fromhex(rd["packet"])
    connected = sum(1 << port for port, r in enumerate(rd["ports"]) if not r["rx"] & 0xc0)
    if (connected != rd["connected"] or packet[28] != 0xfe
            or any(packet[i] != 1 or packet[i + 1] & 0x3f != 4 or packet[i + 2] != 1
                   for i in range(0, 28, 7))):
        errors.append('PIF frame or connected mask')
    return errors


def functional(report):
    errors = []
    if report["tv"] not in (0, 1) or report["failed"] or report["complete"] != len(SCHEDULES):
        errors.append(f"Guest flags {report['failed']:#x}, {report['complete']} completed arms")
    vi = report["vi"]
    if (vi["control"], vi["v_sync"], vi["h_sync"], vi["intr"], vi["h_start"]) != (
            0x13016, 525, 3093, 2, 0x006c02ec):
        errors.append("progressive fixture geometry")
    for name, t in report["trials"].items():
        if t["failed"] or not 2 <= t["events"] <= len(t["fields"]):
            errors.append(f"{name}: guest flags {t['failed']:#x}, {t['events']} VI observations")
            continue
        register_at, request_at = SCHEDULES[name]
        before, enable, after = [t[k] for k in ("before_enable", "enable", "after_enable")]
        q0, q1 = t["reads"]
        first, second = t["receives"]
        if (t["mask"] & 0x3f != (MI_SI | MI_VI) or before["mi"] & (MI_SI | MI_VI)
                or (t["register_at"], t["request_at"]) != (register_at, request_at)
                or not ordered(before["count"], enable) or not ordered(enable, after["count"])
                or not ordered(after["count"], t["registration"])
                or not ordered(t["registration"], q0["request"]["count"])
                or not 0 <= t["registration"][0] - enable[1] - register_at <= 1024
                or not 0 <= q0["request"]["count"][0] - enable[1] - request_at <= 1024):
            errors.append(f"{name}: setup, VI enable, event registration or read deadline")
        for key in ("line", "wrap"):
            a, b = t[f"{key}_before"], t[f"{key}_after"]
            if not ordered(a["count"], b["count"]) or a["beam"] & 0x3fe == b["beam"] & 0x3fe:
                errors.append(f"{name}: {key} transition")
        if t["wrap_before"]["beam"] & 0x3fe < 516 or t["wrap_after"]["beam"] & 0x3fe > 4:
            errors.append(f"{name}: wrap beam positions")
        for i, rd in enumerate(t["reads"]):
            errors.extend(f"{name}: READ {i} {issue}" for issue in read_issues(rd))
        if (not ordered(q0["complete"]["count"], first["enter"]["count"])
                or not ordered(first["exit"]["count"], second["enter"]["count"])
                or not ordered(second["exit"]["count"], q1["request"]["count"])):
            errors.append(f"{name}: request, return and receive order")

        steps = [(r[key]["count"], f"read {i} {key}", r[key]["token"])
                 for i, r in enumerate(t["reads"]) for key in ("request", "complete")]
        for i, r in enumerate(t["receives"]):
            if not ordered(r["enter"]["count"], r["exit"]["count"]):
                errors.append(f"{name}: receive {i} order")
            steps.extend(((r["enter"]["count"], f"receive {i} entry", r["enter"]["token"]),
                          (r["exit"]["count"], "take", r["taken"])))
            if r["exit"]["token"]:
                errors.append(f"{name}: receive {i} failed to remove token")
        for i, f in enumerate(t["fields"][:t["events"]], 1):
            if (not f["mi"] & MI_VI or f["after_ack"] & MI_VI or not ordered(f["raw"], f["ack"])
                    or f["registered"] not in (0, 1)
                    or f["registered"] != (t["registration"][1] <= f["ack"][0])):
                errors.append(f"{name}: edge {i} raw VI, ACK or registration")
            if f["registered"]:
                if not ordered(f["ack"], f["post"]):
                    errors.append(f"{name}: edge {i} ACK to post order")
                steps.append((f["post"], "post", (i, f)))
            elif any(f[k] for k in ("posted", "dropped", "before", "after")) or f["post"] != [0, 0]:
                errors.append(f"{name}: unregistered edge {i} changed the mailbox")
        token = 0
        # Each software operation is sequential, even when the hardware edges overlap.
        for _, kind, value in sorted(steps, key=lambda step: step[0]):
            if kind == "post":
                i, f = value
                expected = (token, token or i, 0 if token else i, i if token else 0)
                if tuple(f[k] for k in ("before", "after", "posted", "dropped")) != expected:
                    errors.append(f"{name}: inconsistent nonblocking post {i}")
                token = expected[1]
            elif kind == "take":
                if not token or token != value:
                    errors.append(f"{name}: took {value} from mailbox holding {token}")
                token = 0
            elif value != token:
                errors.append(f"{name}: {kind} snapshot has token {value}, expected {token}")
    return errors


def measurements(t):
    q0, q1 = t["reads"]
    first, second = t["receives"]
    fields = t["fields"][:t["events"]]
    received = [r["taken"] for r in t["receives"]]
    posts = [f for f in fields if f["posted"]]
    enable = t["enable"]
    after_request = [f for f in posts if q0["request"]["count"][1] <= f["post"][0]]
    metrics = dict(
        enable_to_first_line=diff([t["line_before"]["count"][0], t["line_after"]["count"][1]], enable),
        enable_to_wrap=diff([t["wrap_before"]["count"][0], t["wrap_after"]["count"][1]], enable),
        enable_to_first_raw_vi=diff(fields[0]["raw"], enable),
        enable_to_registration=diff(t["registration"], enable),
        registration_to_first_raw_vi=diff(fields[0]["raw"], t["registration"]),
        first_raw_vi_to_ack=diff(fields[0]["ack"], fields[0]["raw"]),
        first_raw_vi_from_q0=diff(fields[0]["raw"], q0["request"]["count"]),
        q0_si_to_first_receive=diff(first["enter"]["count"], q0["rd"]["raw"]),
        q0_wr_service=diff(q0["wr"]["raw"], q0["wr"]["issue"]),
        q0_rd_service=diff(q0["rd"]["raw"], q0["rd"]["issue"]),
        first_wait=diff(first["exit"]["count"], first["enter"]["count"]),
        second_wait=diff(second["exit"]["count"], second["enter"]["count"]),
        request_span=diff(q1["request"]["count"], q0["request"]["count"]),
    )
    if posts:
        metrics["first_post_from_q0"] = diff(posts[0]["post"], q0["request"]["count"])
        metrics["raw_to_first_post"] = diff(posts[0]["post"], posts[0]["raw"])
    if after_request:
        metrics["first_post_after_q0"] = diff(after_request[0]["post"], q0["request"]["count"])
    return dict(timing=metrics, q0_beam=q0["request"]["beam"],
                q0_token=q0["request"]["token"], received=received,
                registered_at_first_edge=fields[0]["registered"],
                posts_after_q0=sum(f["post"][1] <= second["exit"]["count"][0] for f in after_request))


def summary(report):
    result = {name: measurements(t) for name, t in report["trials"].items()}
    cold = report["trials"]["cold"]
    origin = report["elf"]["lo"]
    elf = [0, (report["elf"]["hi"] - origin) & 0xffffffff]
    enable = [(cold["epoch"] + bound - origin) & 0xffffffff for bound in cold["enable"]]
    result["cold"]["timing"]["elf_to_enable"] = diff(enable, elf)
    return result


def compare(actual, references):
    result = {}
    for name, row in actual.items():
        refs = [r[name] for r in references]
        keys = ("q0_token", "received", "registered_at_first_edge", "posts_after_q0")
        ordering = {key: [r[key] for r in refs] for key in keys if not any(row[key] == r[key] for r in refs)}
        deviations = {}
        for key, bounds in row["timing"].items():
            physical = [r["timing"][key] for r in refs if key in r["timing"]]
            if physical:
                reference = [min(r[0] for r in physical), max(r[1] for r in physical)]
                deviations[key] = diff(bounds, reference)
        result[name] = dict(order_issues=ordering, signed_count=deviations,
                            signed_q0_beam=diff([row["q0_beam"]] * 2, extent([r["q0_beam"] for r in refs])))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--check-reference", action="store_true")
    args = parser.parse_args()
    if args.check_reference and not args.reference:
        parser.error("--check-reference needs measured console packets")
    try:
        report = decode(args.packet.read_bytes())
        errors = functional(report)
        result = dict(**report, functional_issues=errors)
        if not errors:
            result["summary"] = summary(report)
        refs = [decode(path.read_bytes()) for path in args.reference]
        if any(functional(r) or r["vi"] != report["vi"] for r in refs):
            raise ValueError("Reference must pass functional checks and use the same VI setup")
        if refs and not errors:
            result["comparison"] = compare(result["summary"], [summary(r) for r in refs])
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print(json.dumps(result, indent=2))
    return bool(errors or args.check_reference and any(r["order_issues"] for r in result["comparison"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
