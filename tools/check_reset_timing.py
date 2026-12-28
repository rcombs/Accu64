#!/usr/bin/env python3
"""Decode RIT1 application watch and attended warm-reset witnesses."""

import argparse
import json
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

PACKET = Struct(">4s49I")
CALL = Struct(">10I")
SI = Struct(">8I")
MASK = 0xffffffff
STAGES = ("wait-timeout", "pre-nmi-only", "warm-entry", "application-watch")
IPL3_COUNT_MAGIC = 0x41434331
COUNT_FLAGS = {"forward": 8, "indeterminate-zero-alias": 16}
COUNT_MASK = COUNT_FLAGS["forward"] | COUNT_FLAGS["indeterminate-zero-alias"]
PROGRESS = {
    7: (0x0410000a, 0xa40010c0, False),
    8: (0x04000042, 0xa40011ac, False),
    9: (0x04000ffa, 0xa40011f8, False),
    10: (0x04000802, 0xa40011f8, False),
    11: (0x04000ff9, 0xa4001110, True),
    12: (0x10001042, 0xa4000000, False),
    13: (0x10001ffa, 0xa4000000, False),
    14: (0x10001822, 0xa4000000, False),
    15: (0x04000001, 0xa4000048, False),
    16: (0x0480001a, 0xa400158c, False),
    17: (0x04000ffa, 0xa40011f8, False),
}


def elapsed(end, start):
    return (end - start) & MASK


def decode(raw):
    mailbox = None
    if raw.startswith(b"ASMB"):
        mailbox, raw = decode_mailbox(raw)
    (magic, version, profile, reset, stage, failed, flags, sp, busy, vi, ri, status,
     error_epc, watch_lo, watch_hi, poll_start, poll_end, period, budget, ipl3_magic,
     first, before, after, elf, watch_start, watch_end, watch_site, watch_read,
     watch_vector, watch_restored, *tail) = PACKET.unpack_from(raw)
    call = profile in (5, 6)
    staged_si = profile in (16, 17)
    progress = profile in PROGRESS
    early_watch = profile in (4, 5, 6) or progress
    if (magic != b"RIT1" or version not in (1, 2) or not (profile in range(1, 7) or progress)
            or stage >= len(STAGES)
            or len(raw) != PACKET.size + (CALL.size if call else SI.size if staged_si else 0)
            or mailbox and (mailbox["id"], mailbox["parameter"], mailbox["status"]) != (4057, profile, 0)):
        raise ValueError("Invalid RIT1 packet or selector")
    trap = dict(zip(("first_count", "cause", "epc", "status"), tail[:4]))
    branch_delay = bool(trap["cause"] & 0x80000000)
    (cookie, nonce, inverse, record_version, armed_profile, begin, negative, positive, cause,
     a, inv_a, b, inv_b, state, guard, armed_watch) = tail[4:]
    valid = (cookie == 0x524954a5 and bool(nonce) and inverse == (nonce ^ MASK)
             and record_version == 1 and armed_profile == profile and guard == (0xa52d78a5 ^ nonce))
    checkpoints = [c for c, inv in ((a, inv_a), (b, inv_b))
                   if inv == (c ^ MASK) and elapsed(c, positive) < budget]
    latest = max(checkpoints, key=lambda c: elapsed(c, positive)) if checkpoints else None
    delta = elapsed(first, latest) if latest is not None else None
    continuity = None
    if STAGES[stage] == "warm-entry" and reset == 1 and valid:
        if latest is None:
            continuity = "no-checkpoint"
        elif ipl3_magic != IPL3_COUNT_MAGIC or not 0 < delta < budget < 1 << 31:
            continuity = "invalid"
        elif first < budget:
            continuity = "indeterminate-zero-alias"
        else:
            continuity = "forward"
    timed_call = None
    if call:
        guard_low, hi, lo, guard_high, operand_a, operand_b, opening, close, target, returned = (
            CALL.unpack_from(raw, PACKET.size))
        timed_call = dict(input_a=operand_a, input_b=operand_b, guards=[guard_low, guard_high],
                          result_words=[hi, lo], opening=opening, close=close,
                          ticks=elapsed(close, opening), target=target, returned=returned)
    si = None
    if staged_si:
        tail_count, tail_cause, tail_epc, tail_status, tail_leave, si_watchlo, hits, tail_watchlo = (
            SI.unpack_from(raw, PACKET.size))
        si = dict(tail=dict(first_count=tail_count, cause=tail_cause, epc=tail_epc, status=tail_status),
                  tail_leave=tail_leave, tail_body=elapsed(tail_leave, tail_count),
                  tail_to_first_ipl3=elapsed(first, tail_count),
                  tail_to_si=elapsed(trap["first_count"], tail_count) if profile == 16 and hits == 2 else None,
                  tail_leave_to_si=elapsed(trap["first_count"], tail_leave) if profile == 16 and hits == 2 else None,
                  si_watchlo=si_watchlo, hits=hits, tail_watchlo=tail_watchlo)
    return dict(version=version, profile=profile, reset=reset, stage=STAGES[stage], failed=failed, flags=flags,
                sp=sp, busy=busy, vi=vi, ri=ri, status=status, error_epc=error_epc,
                watch_lo=watch_lo, watch_hi=watch_hi, poll_pc=[poll_start, poll_end],
                period=period, budget=budget,
                ipl3=dict(magic=ipl3_magic, first=first, before_count_reset=before,
                          after_count_reset=after, elf_first=elf,
                          from_latest_checkpoint=delta, count_continuity=continuity),
                application_watch=dict(start=watch_start, end=watch_end, target=watch_site,
                                       read=watch_read, vector=watch_vector, restored=watch_restored,
                                       trap=trap, handler_from_open=elapsed(trap["first_count"], watch_start))
                if not early_watch else None,
                reset_watch=dict(armed=watch_start, target=watch_site & ~7, config=watch_read,
                                 vector=watch_vector, disarmed=bool(watch_restored), trap=trap,
                                 branch_delay=branch_delay, instruction_pc=trap["epc"] + (4 if branch_delay else 0),
                                 from_latest_checkpoint=elapsed(trap["first_count"], latest)
                                 if latest is not None and trap["epc"] else None,
                                 to_first_ipl3=elapsed(first, trap["first_count"]) if trap["epc"] else None)
                if early_watch else None,
                progress=dict(watchlo=watch_site, access={1: "write", 2: "read"}.get(watch_site & 3),
                              handler_leave=watch_end, handler_body=elapsed(watch_end, trap["first_count"]),
                              to_first_ipl3_after_body=elapsed(first, watch_end) if trap["epc"] else None,
                              adjacent_checkpoint_spacing=elapsed(latest, next(c for c in checkpoints if c != latest))
                              if len(set(checkpoints)) == 2 else None)
                if progress else None,
                timed_call=timed_call,
                staged_si=si,
                retained=dict(cookie=cookie, valid_cookie=valid, nonce=nonce, entered=begin, state=state,
                              negative=negative, positive=positive, cause=cause,
                         pre_nmi_bracket=elapsed(positive, negative) if state == 2 else None,
                         callback_epc=negative if state == 3 else None,
                              checkpoint_words=[[a, inv_a], [b, inv_b]], latest_checkpoint=latest,
                              watch_lo=armed_watch, guard=guard),
                result=mailbox["result"] if mailbox else None)


def check(packet, nonce):
    if packet["failed"] or packet["result"] not in (None, [1, 0, 0, 0]):
        raise ValueError(f"RIT1 guest reported {packet['failed']:#x} at {packet['stage']}")
    if packet["profile"] == 3:
        app = packet["application_watch"]
        if (packet["stage"] != "application-watch" or not app["restored"]
                or app["vector"] != 0x80000180 or app["target"] != app["trap"]["epc"]
                or app["trap"]["cause"] & 0x8000007c != 0x5c
                or app["trap"]["status"] & 0x00400006 != 2
                or app["read"] != packet["sp"]
                or app["handler_from_open"] > elapsed(app["end"], app["start"])):
            raise ValueError("RIT1 application watch failed a guard")
        return
    retained = packet["retained"]
    sdk = packet["profile"] == 2
    if (not retained["valid_cookie"] or retained["state"] != (3 if sdk else 2)
            or not retained["cause"] & 0x1000
            or not sdk and (not retained["pre_nmi_bracket"] or retained["pre_nmi_bracket"] > 32)
            or nonce is not None and retained["nonce"] != nonce):
        raise ValueError("RIT1 did not confirm the guarded PRE-NMI generation")
    if packet["profile"] != 2 and (packet["stage"] != "warm-entry" or packet["reset"] != 1):
        raise ValueError("RIT1 did not confirm a warm application entry")
    continuity = packet["ipl3"]["count_continuity"]
    if continuity == "invalid":
        raise ValueError("RIT1 first IPL3 Count is outside the forward checkpoint window")
    if packet["version"] >= 2 and (packet["flags"] & COUNT_MASK) != COUNT_FLAGS.get(continuity, 0):
        raise ValueError("RIT1 guest and packet checker disagree on Count continuity")
    if packet["profile"] >= 4:
        profile = packet["profile"]
        call = packet["timed_call"]
        watch = packet["reset_watch"]
        trap = watch["trap"]
        watchlo, epc, delay = PROGRESS.get(profile, (0x0410000a, 0xa40010c0, False) if call else
                                                    (0x04040012, 0xbfc00018, False))
        if (watch["vector"] != 0x80000180 or watch["target"] != watchlo & ~7 or not watch["disarmed"]
                or trap["cause"] & 0x7c != 0x5c or trap["status"] & 0x00400006 != 2
                or trap["epc"] != epc or watch["branch_delay"] != delay):
            raise ValueError("RIT1 early Watch failed a guard")
        if profile in PROGRESS:
            progress = packet["progress"]
            initial_watchlo = 0x04000ffa if profile == 16 else watchlo
            if (progress["watchlo"] != watchlo or not packet["flags"] & 3 or not packet["flags"] & 4
                    or not 0 < progress["handler_body"] < watch["to_first_ipl3"]):
                raise ValueError("RIT1 progress failed a Watch, checkpoint or handler guard")
            si = packet["staged_si"]
            if si is not None:
                tail = si["tail"]
                active = profile == 16
                if (si["tail_watchlo"] != initial_watchlo or si["hits"] != (2 if active else 1)
                        or si["si_watchlo"] != (0x0480001a if active else 0)
                        or tail["epc"] != 0xa40011f8 or tail["cause"] & 0x8000007c != 0x5c
                        or tail["status"] & 0x00400006 != 2
                        or not 0 < si["tail_body"] < si["tail_to_first_ipl3"]
                        or (not si["tail_body"] < si["tail_to_si"] < si["tail_to_first_ipl3"] if active else
                            tail["first_count"] != trap["first_count"] or si["tail_leave"] != progress["handler_leave"])):
                    raise ValueError("RIT1 staged SI hit or matched sham failed a guard")
        if call:
            multiply = packet["profile"] == 6
            product = 0x12345678 * 0x9abcdef0
            expected = [product >> 32, product & MASK] if multiply else [0x2ad569be] * 2
            open_age = elapsed(call["opening"], trap["first_count"])
            close_age = elapsed(call["close"], trap["first_count"])
            if (call["target"] != (0xa4001550 if multiply else 0xa4001564) or call["returned"] != 0x2413
                    or (call["input_a"], call["input_b"]) != (0x12345678, 0x9abcdef0)
                    or call["result_words"] != expected or call["guards"] != [0x416c12ab, 0xdfc32750]
                    or not open_age < close_age < watch["to_first_ipl3"]):
                raise ValueError("RIT1 timed call failed a guard")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packet", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--nonce", type=lambda value: int(value, 16))
    args = parser.parse_args()
    packet = decode(args.packet.read_bytes())
    print(json.dumps(packet, indent=2))
    if args.check:
        check(packet, args.nonce)


if __name__ == "__main__":
    main()
