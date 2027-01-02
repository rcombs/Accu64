#!/usr/bin/env python3
"""Decode RIT1 application watch and attended warm-reset witnesses."""

import argparse
from fractions import Fraction
import json
from math import ceil, floor
from pathlib import Path
from struct import Struct

try:
    from .scope_mailbox import decode as decode_mailbox
except ImportError:
    from scope_mailbox import decode as decode_mailbox

VECTOR_CASES = range(0xD8, 0xEE)
DIVIDER_CASES = range(0xDC, 0xEB)
WARM_DMA_CASES = {0xEB: 0, 0xEC: 6144, 0xED: 12288}
WARM_DMA_TRACE = Struct(">53I")
WARM_DMA_TIMEOUT = 524288
WARM_DMA_GATE = (236 * 96, 240 * 96)
WARM_DMA_WATCH = (2884 - 96, 2886 + 96)
WARM_DMA_SETTLED = (134 * 96, 146 * 96)
WARM_DMA_RAM = (18 * 96, 25 * 96)
WARM_DMA_MARGIN = 4 * 96
FIRST_READ_CASES = range(0xE0, 0xE6)
FIRST_RESOURCE_CASES = {
    0xE6: (0xBFC007C0, 0), 0xE7: (0xBFC007BC, 0), 0xE8: (0xA4300004, 0),
    0xE9: (0xBFC007C0, 8768), 0xEA: (0xBFC007BC, 8768),
}
FIRST_READ_TAPS = Struct(">3I")
FIRST_RESOURCE_SUFFIX = Struct(">5I")
SERIAL_PERIOD = 96
FIRST_READ_RELEASE = 259 * SERIAL_PERIOD
FIRST_READ_EARLY_LEAD = 24 * SERIAL_PERIOD
FIRST_RESOURCE_FAST_LEAD = 8 * SERIAL_PERIOD
RAM_WATCH_RELEASE = 21978
RAM_WATCH_EARLY_ISSUE = RAM_WATCH_RELEASE - FIRST_READ_EARLY_LEAD
RAM_WATCH_PRIOR_PERIOD = RAM_WATCH_RELEASE - SERIAL_PERIOD
DIVIDER_READS = 7
DIVIDER_TRACE = Struct(">48I")
DIVIDER_MASKS = Struct(">2I")
DIVIDER_SIZE = 2 * DIVIDER_TRACE.size + DIVIDER_MASKS.size
VECTOR_HIT = Struct(">18I")
VECTOR_STATE = Struct(">15I")
VECTOR_SIZE = 3 * VECTOR_HIT.size + VECTOR_STATE.size
PACKET = Struct(">4s49I")
CALL = Struct(">10I")
SI = Struct(">8I")
REPLY = Struct(">15I")
REPLY_TAIL = (0x04000ffa, 0xa40011f8)
REPLY_STORE = (0x1fc007f9, 0xa40015ec)
REPLY_READ = (0x1fc007fa, 0xa4001600)
REPLY_NEXT_WRITE = (0x1fc007f9, 0xa400162c)
REPLY_RELAY = (0x0480001a, 0xa400161c)
RELOCATION = (0x04000001, 0xa4000048)
REPLY_RELAY_HIT = Struct(">5I")
PHASE = Struct(">28I")
ENTRY = Struct(">20I")
RETRAP_CASES = range(0xD0, 0xD8)
RETRAP_TRACE = Struct(">8I")
RETRAP_HIT = Struct(">16I")
RETRAP_SITES = Struct(">2I")
RETRAP_HITS = 10
RETRAP_SIZE = ENTRY.size + RETRAP_TRACE.size + RETRAP_HITS * RETRAP_HIT.size + RETRAP_SITES.size
CADENCE = Struct(">70I")
TAIL_GRID_SETTLED = Struct(">29I")
TAIL_GRID_EPOCH = Struct(">5I")
TAIL_GRID_CASES = {0xA8: 896, 0xA9: 920, 0xAA: 944, 0xAB: None}
TIMER_CARRY_IDLE = {0xCC: 159840, 0xCD: 146592, 0xCE: 173088, 0xCF: 159840}
TIMER_ORIGIN_IDLE = {0xC8: 0, 0xC9: 48, 0xCA: 816, 0xCB: 0, **TIMER_CARRY_IDLE}
TIMER_CASES = (0xC6, 0xC7, *TIMER_ORIGIN_IDLE)
TIMER_HEADER = Struct(">3I")
TIMER_TRAIN = Struct(">11Q8I")
TIMER_TAPS = (0, 7, 15, 31, 47, 63, 79, 95)
STORE_GRID_DWELLS = {0xAF + i: 324 + 6 * i for i in range(8)}
STORE_GRID_STATUS = {0xB7: 0, 0xB8: 342, 0xB9: 366}
STORE_GRID_EARLY_LW = 0xa40015c8
STORE_GRID_SW = 0xa40015d0
STORE_GRID_FIRST_STATUS = (0x0480001a, 0xa40015dc)
CADENCE_DWELLS = {0x98: 0, 0x99: 0, 0x9A: 360, 0x9B: 408}
LONG_CADENCE = Struct(">49I")
LONG_CASES = (0x9C, 0x9D)
SPLIT_OBSERVATION = Struct(">10I")
BANK_OBSERVATION = Struct(">24I")
BANK_ORDINALS = Struct(">2H")
BANK_TRAIN_HEADER = Struct(">3I")
BANK_TRAIN_EDGE = Struct(">H4BH")
BANK_REISSUE_CASES = range(0xC0, 0xC6)
BANK_TRAIN_CASES = (0xA6, 0xA7, 0xAC, 0xAD, 0xAE, *BANK_REISSUE_CASES)
BANK_CASES = {case: 1513 if case & 1 else 768 for case in (0xA2, 0xA3, 0xA4, 0xA5, *BANK_TRAIN_CASES)}
BANK_CASES.update(zip(BANK_REISSUE_CASES, (2472, 2478, 2484, 2490, 2534, 2542), strict=True))
BANK_INTERVALS = 128
BANK_TRAIN_SIZE = BANK_TRAIN_HEADER.size + (BANK_INTERVALS + 1) * BANK_TRAIN_EDGE.size
BANK_DRAIN = 0xA0000
SPLIT_CASES = {
    0x9E: ("head", 0x04000042, 0xA40011AC, False),
    0x9F: ("middle", 0x04000802, 0xA40011F8, False),
    0xA0: ("tail", 0x04000FFA, 0xA40011F8, False),
    0xA1: ("tail", 0x04000FFA, 0xA40011F8, True),
    0xA2: ("head", 0x04000042, 0xA40011AC, False),
    0xA3: ("head", 0x04000042, 0xA40011AC, False),
    0xA4: ("tail", 0x04000FFA, 0xA40011F8, False),
    0xA5: ("tail", 0x04000FFA, 0xA40011F8, False),
    0xA6: ("tail", 0x04000FFA, 0xA40011F8, False),
    0xA7: ("tail", 0x04000FFA, 0xA40011F8, False),
    0xAC: ("middle", 0x04000802, 0xA40011F8, False),
    0xAD: ("middle", 0x04000802, 0xA40011F8, False),
    0xAE: ("head", 0x04000042, 0xA40011AC, False),
    **{case: ("dpc-reissue", 0x0410000A, 0xA40010C0, False) for case in BANK_REISSUE_CASES},
}
ENTRY_CASES = {
    0x90: (0, 0),
    0x91: (0x04040011, 0xbfc00030),
    0x92: (0x0404001a, 0xbfc00038),
    0x93: (0x0410000a, 0xa40010c0),
}
ENTRY_APERTURES = ("no-anchor", "checkpoint", "transition", "register-only")
PHASE_TARGETS = (896, 960, 992, 1024, 1056, 1088, 1152)
PHASE_BASES = (0x40, 0x60)
TURNAROUND_BASE = 0x80
TURNAROUND_TARGETS = ((397, 0), (541, 0), (733, 0), (1261, 0),
                      (0, 349), (0, 397), (0, 493), (0, 685), (445, 0), (493, 0))
# An absent deadline means the command SW executes without a Watch.
PAIR_CASES = {0x94: (True, None), 0x95: (True, 0), 0x96: (True, 1500), 0x97: (False, None)}
REPLY_MATCHED_STORE = 0x19
REPLY_HOT_FIRST = 0x1c
REPLY_HOT_LAST = 0x34
REPLY_CASES = {
    0x12: (REPLY_TAIL, 1, None),
    0x13: (REPLY_STORE, 2, 0),
    0x14: (REPLY_READ, 3, 0),
    0x15: (REPLY_READ, 3, 4000),
    0x16: (REPLY_READ, 3, 9000),
    0x17: (REPLY_READ, 3, 16000),
    0x18: (REPLY_STORE, 2, 16000),
    REPLY_MATCHED_STORE: (REPLY_STORE, 2, None),
    0x1a: (REPLY_READ, 3, 0),
    0x1b: (REPLY_NEXT_WRITE, 4, None),
    0x35: (REPLY_RELAY, 3, None),
    **{case: (REPLY_READ, 3, 64 * (case - REPLY_HOT_FIRST))
       for case in range(REPLY_HOT_FIRST, REPLY_HOT_LAST + 1)},
}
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
    15: (*RELOCATION, False),
    16: (0x0480001a, 0xa400158c, False),
    17: (0x04000ffa, 0xa40011f8, False),
}


def elapsed(end, start):
    return (end - start) & MASK


def phase_setting(profile):
    setting = profile - TURNAROUND_BASE
    if 0 <= setting < len(TURNAROUND_TARGETS):
        return True, 2460, 1024, *TURNAROUND_TARGETS[setting]
    for base in PHASE_BASES:
        setting = profile - base
        if 0 <= setting < 4 * len(PHASE_TARGETS):
            return base == 0x40, 2460 + (setting % 4) * 12, PHASE_TARGETS[setting // 4], 0, 0
    return None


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
    vector_case = profile in VECTOR_CASES
    progress = profile in PROGRESS
    reply_case = REPLY_CASES.get(profile)
    reply_relay = reply_case is not None and reply_case[1] == 4
    phase_case = phase_setting(profile)
    pair_case = PAIR_CASES.get(profile)
    tail_grid = profile in TAIL_GRID_CASES or profile in STORE_GRID_DWELLS or profile in STORE_GRID_STATUS
    timer_case = profile in TIMER_CASES
    entry_case = profile in ENTRY_CASES
    retrap_case = profile in RETRAP_CASES
    cadence_case = profile in CADENCE_DWELLS
    long_case = profile in LONG_CASES
    split_case = SPLIT_CASES.get(profile)
    bank_age = BANK_CASES.get(profile)
    bank_ordinals = bool(bank_age and version >= 3)
    bank_train = profile in BANK_TRAIN_CASES
    early_watch = (profile in (4, 5, 6) or progress or reply_case or phase_case or pair_case or
                   entry_case or retrap_case or cadence_case or long_case or split_case or tail_grid or timer_case)
    if (magic != b"RIT1" or version not in (1, 2, 3, 4) or (version == 3 and not bank_ordinals)
            or (version == 4) != bank_train
            or not (profile in range(1, 7) or early_watch or vector_case)
            or stage >= len(STAGES)
            or len(raw) != PACKET.size + (VECTOR_SIZE + DIVIDER_SIZE * (profile in DIVIDER_CASES)
                                          + FIRST_READ_TAPS.size * (profile in FIRST_READ_CASES or profile in FIRST_RESOURCE_CASES)
                                          + FIRST_RESOURCE_SUFFIX.size * (profile in FIRST_RESOURCE_CASES)
                                          + 2 * WARM_DMA_TRACE.size * (profile in WARM_DMA_CASES)
                                          if vector_case else CALL.size if call else SI.size if staged_si else
                                          REPLY.size + REPLY_RELAY_HIT.size * reply_relay if reply_case else
                                          PHASE.size if phase_case or pair_case else ENTRY.size if entry_case else
                                          RETRAP_SIZE if retrap_case else
                                          PHASE.size + TAIL_GRID_EPOCH.size + 2 * TAIL_GRID_SETTLED.size if tail_grid else
                                          PHASE.size + TAIL_GRID_EPOCH.size + TIMER_HEADER.size + 2 * TIMER_TRAIN.size if timer_case else
                                          CADENCE.size if cadence_case else LONG_CADENCE.size if long_case else
                                          PHASE.size + SPLIT_OBSERVATION.size +
                                          (BANK_OBSERVATION.size if bank_age else 0) +
                                          (BANK_ORDINALS.size if bank_ordinals else 0) +
                                          2 * BANK_TRAIN_SIZE * bank_train if split_case else 0)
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
    reply = None
    if reply_case:
        words = REPLY.unpack_from(raw, PACKET.size)
        fields = ("entry", "cause", "epc", "status", "leave")
        hits, wait_open, wait_close, final_watchlo, initial_watchlo = words[10:]
        stages = [dict(zip(fields, words[5*i:5*i+5])) for i in range(min(2, reply_case[1] - 1))]
        if reply_relay:
            stages.append(dict(zip(fields, REPLY_RELAY_HIT.unpack_from(raw, PACKET.size + REPLY.size))))
        stages.append(dict(zip(fields, (*tail[:4], watch_end))))
        reply = dict(stages=stages, hits=hits, wait_open=wait_open, wait_close=wait_close,
                     wait=elapsed(wait_close, wait_open) if reply_case[2] is not None else None,
                     final_watchlo=final_watchlo, initial_watchlo=initial_watchlo,
                     remaining_after_body=elapsed(first, watch_end) if trap["epc"] else None)
        if profile >= REPLY_MATCHED_STORE and not failed and hits == reply_case[1]:
            store, last = stages[1], stages[-1]
            total = elapsed(first, store["leave"])
            body = elapsed(last["leave"], last["entry"]) if len(stages) > 2 else 0
            late_bodies = sum(elapsed(hit["leave"], hit["entry"]) for hit in stages[2:])
            reply.update(store_close_to_final_entry=elapsed(last["entry"], store["leave"]) if len(stages) > 2 else None,
                         store_close_to_ipl3=total, final_handler_body=body,
                         store_close_to_ipl3_less_late_bodies=elapsed(total, late_bodies))
    phase_payload = {}
    if phase_case:
        anchored, store_target, read_target, early_read_target, proxy_target = phase_case
        *records, hits, tail_watchlo, exit_ops = PHASE.unpack_from(raw, PACKET.size)
        stages = [dict(zip(("entry", "cause", "epc", "status", "leave"), records[index:index+5]))
                  for index in range(0, 25 if anchored else 15, 5)]
        phase = dict(anchored=anchored, store_target=store_target, read_target=read_target, hits=hits,
                     tail_watchlo=tail_watchlo, instructions_before_eret=exit_ops, stages=stages)
        if anchored:
            phase.update(early_read_target=early_read_target, proxy_target=proxy_target)
        if not failed:
            store, read = stages[-2:]
            phase.update(store_body=elapsed(store["leave"], store["entry"]),
                         read_body=elapsed(read["leave"], read["entry"]),
                         store_close_to_read_close=elapsed(read["leave"], store["leave"]),
                         store_close_to_ipl3=elapsed(first, store["leave"]))
            if anchored:
                prior_read, anchor = stages[1:3]
                phase.update(early_read_body=elapsed(prior_read["leave"], prior_read["entry"]),
                             proxy_body=elapsed(anchor["leave"], anchor["entry"]),
                             early_read_close_to_anchor=elapsed(anchor["entry"], prior_read["leave"]),
                             anchor_to_store_close=elapsed(store["leave"], anchor["entry"]),
                             anchor_to_read_close=elapsed(read["leave"], anchor["entry"]),
                             anchor_to_ipl3=elapsed(first, anchor["entry"]))
            phase["intervals"] = [
                dict(epc=hit["epc"], next_epc=nxt["epc"], body=elapsed(hit["leave"], hit["entry"]),
                     entry_to_entry=elapsed(nxt["entry"], hit["entry"]),
                     leave_to_entry=elapsed(nxt["entry"], hit["leave"]))
                for hit, nxt in zip(stages, stages[1:])
            ]
        phase_payload["phase"] = phase
    elif pair_case:
        phase_payload["pair"] = decode_pair(raw, pair_case, first, failed)
    elif tail_grid:
        phase_payload["tail_grid"] = decode_tail_grid(raw, profile, first, failed)
    elif timer_case:
        phase_payload["timer_train"] = decode_timer_train(raw, profile, first)
    elif cadence_case:
        phase_payload["cadence"] = decode_cadence(raw, profile)
    elif long_case:
        phase_payload["long_cadence"] = decode_long_cadence(raw, profile)
    elif split_case:
        phase_payload["split"] = decode_split(raw, split_case, first, failed)
        if bank_age:
            age = bank_age if bank_ordinals else (936 if profile & 1 else 192)
            split = phase_payload["split"]
            anchor = decode_bank(raw, split, age, bank_ordinals, failed)
            phase_payload["bank_anchor"] = anchor
            if bank_train:
                decode_bank_trains(raw, split, anchor, failed)
    if vector_case:
        vector = decode_vector(raw)
        phase_payload["vector_residency"] = vector
        if profile in DIVIDER_CASES:
            phase_payload["serial_divider"] = decode_divider(raw, vector, profile)
        if profile in FIRST_READ_CASES:
            phase_payload["first_read"] = decode_first_read(raw, vector, phase_payload["serial_divider"], profile)
        if profile in FIRST_RESOURCE_CASES:
            phase_payload["first_resource"] = decode_first_resource(raw, vector, phase_payload["serial_divider"], profile)
        if profile in WARM_DMA_CASES:
            phase_payload["warm_dma"] = decode_warm_dma(raw, vector)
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
                if not (early_watch or vector_case) else None,
                reset_watch=dict(armed=watch_start, target=watch_site & ~7, config=watch_read,
                                 vector=watch_vector, disarmed=bool(watch_restored), trap=trap,
                                 branch_delay=branch_delay, instruction_pc=trap["epc"] + (4 if branch_delay else 0),
                                 from_latest_checkpoint=elapsed(trap["first_count"], latest)
                                 if latest is not None and trap["epc"] else None,
                                 to_first_ipl3=elapsed(first, trap["first_count"]) if trap["epc"] else None)
                if early_watch or vector_case else None,
                progress=dict(watchlo=watch_site, access={1: "write", 2: "read"}.get(watch_site & 3),
                              handler_leave=watch_end, handler_body=elapsed(watch_end, trap["first_count"]),
                              to_first_ipl3_after_body=elapsed(first, watch_end) if trap["epc"] else None,
                              adjacent_checkpoint_spacing=elapsed(latest, next(c for c in checkpoints if c != latest))
                              if len(set(checkpoints)) == 2 else None)
                if progress else None,
                timed_call=timed_call,
                staged_si=si,
                reply=reply,
                retained=dict(cookie=cookie, valid_cookie=valid, nonce=nonce, entered=begin, state=state,
                              negative=negative, positive=positive, cause=cause,
                         pre_nmi_bracket=elapsed(positive, negative) if state == 2 else None,
                         callback_epc=negative if state == 3 else None,
                              checkpoint_words=[[a, inv_a], [b, inv_b]], latest_checkpoint=latest,
                              watch_lo=armed_watch, guard=guard),
                result=mailbox["result"] if mailbox else None, **phase_payload,
                **({"entry": decode_entry(raw, trap["first_count"])} if entry_case else {}),
                **({"retrap": decode_retrap(raw, trap["first_count"], first)} if retrap_case else {}))


def decode_vector(raw):
    hits = []
    for i in range(3):
        w = VECTOR_HIT.unpack_from(raw, PACKET.size + i * VECTOR_HIT.size)
        hits.append(dict(vector=w[:3], issue=w[3:6], committed=w[6], error_epc=w[7],
                         before=w[8:10], after=w[10:12], returned=w[12], saved_tag=w[13:15],
                         cause=w[15], epc=w[16], status=w[17],
                         issue_half=count_half(w[3:6]), vector_half=count_half(w[:3])))
    w = VECTOR_STATE.unpack_from(raw, PACKET.size + 3 * VECTOR_HIT.size)
    return dict(reset=hits[0], local=hits[1:], sample=w[0], clean=[w[1], w[2]], update=w[3],
                store=w[4], wait_return=w[5], local_access=w[6], region=w[7], slots=w[8],
                reset_cycles=w[9:11], local_cycles=[w[11:13], w[13:15]])


def divider_trace(words):
    cuts = []
    for i in range(6, len(words), 6):
        opening, close = words[i:i+3], words[i+3:i+6]
        issue_half, return_half = count_half(opening), count_half(close)
        clocks = None
        if issue_half is not None:
            base = 2 * elapsed(close[0], opening[2]) - issue_half - 3
            clocks = (base, base + 1) if return_half is None else (base + return_half,) * 2
        cuts.append(dict(open=opening, close=close, issue_half=issue_half, return_half=return_half,
                         load_to_dependent_close=clocks))
    return dict(pre_si=words[0], pre_mi=words[1], post_si=words[2], post_mi=words[3],
                quiet_start=words[4], done=words[5], cuts=cuts)


def divider_phase(count, half, origin):
    return (2 * elapsed(count, origin) + half) % 6


def decode_divider(raw, vector, profile):
    offset = PACKET.size + VECTOR_SIZE
    pre = divider_trace(DIVIDER_TRACE.unpack_from(raw, offset))
    early = divider_trace(DIVIDER_TRACE.unpack_from(raw, offset + DIVIDER_TRACE.size))
    masks = DIVIDER_MASKS.unpack_from(raw, offset + 2 * DIVIDER_TRACE.size)
    origin = pre["cuts"][0]["open"][0]
    reset = vector["reset"]
    issue = restart = None
    if vector["region"] == 2 and reset["issue_half"] is not None:
        issue = divider_phase(reset["issue"][2], reset["issue_half"], origin)
        restart = (issue + vector["slots"]) % 6
    halves = (0, 1) if reset["vector_half"] is None else (reset["vector_half"],)
    phases = []
    for pre_phase in range(6):
        if not masks[0] & 1 << pre_phase:
            continue
        for early_phase in range(6):
            if not masks[1] & 1 << early_phase:
                continue
            for half in halves:
                entry = divider_phase(reset["vector"][0], half, origin)
                phases.append(dict(pre_grid=pre_phase, early_grid=early_phase,
                                   grid_shift=(early_phase - pre_phase) % 6, vector_half=half,
                                   last_pre_divider_close_from_early=(pre_phase - early_phase) % 6,
                                   last_wait_sample_from_pre=None if issue is None else (issue - pre_phase) % 6,
                                   last_wait_sample_from_early=None if issue is None else (issue - early_phase) % 6,
                                   restart_from_pre=None if restart is None else (restart - pre_phase) % 6,
                                   restart_from_early=None if restart is None else (restart - early_phase) % 6,
                                   vector_from_pre=(entry - pre_phase) % 6,
                                   vector_from_early=(entry - early_phase) % 6,
                                   restart_to_vector_phase=None if restart is None else (entry - restart) % 6))
    resource = FIRST_RESOURCE_CASES.get(profile)
    first_ram = int(resource is not None and resource[0] != 0xBFC007C0)
    watch = divider_watch_ram(early["cuts"][first_ram], reset["vector"], first_ram)
    return dict(epoch=origin, masks=masks, pre=pre, early=early, joint=phases, watch_ram=watch)


def count_half(tap):
    half = elapsed(tap[1], tap[0]) - 1
    return half if half in (0, 1) and elapsed(tap[2], tap[0]) == 3 else None


def clock_choices(taps, origin):
    half = count_half(taps)
    base = 2 * elapsed(taps[0], origin)
    return (base, base + 1) if half is None else (base + half,)


def divider_watch_ram(cut, taps, index):
    origin = taps[0]
    candidates = []
    if cut["issue_half"] is not None:
        issue = 2 * elapsed(cut["open"][0], origin) + cut["issue_half"] + 9
        for watch_half in clock_choices(taps, origin):
            for close in clock_choices(cut["close"], origin):
                ram_issue, ram_close = issue - watch_half, close - watch_half
                early = ram_issue <= RAM_WATCH_EARLY_ISSUE
                candidates.append(dict(watch_half=watch_half, issue=ram_issue, close=ram_close,
                                       early=early, passes=not early or ram_close > RAM_WATCH_PRIOR_PERIOD))
    return dict(cut_index=index, early_issue_max=RAM_WATCH_EARLY_ISSUE,
                close_min=RAM_WATCH_PRIOR_PERIOD + 1, candidates=candidates)


def divider_grids(divider, start=0):
    origin = divider["epoch"]
    grids = []
    for train in (divider["pre"], divider["early"]):
        choices = set(range(SERIAL_PERIOD))
        for cut in train["cuts"][start:]:
            choices &= {t % SERIAL_PERIOD for t in clock_choices(cut["close"], origin)}
        grids.append(sorted(choices))
    return grids


def divider_restart(vector, origin):
    reset = vector["reset"]
    if vector["region"] == 2 and reset["issue_half"] is not None:
        return 2 * elapsed(reset["issue"][2], origin) + reset["issue_half"] + vector["slots"]
    return None


def divider_first(first, vector, origin, restart):
    watch = clock_choices(vector["reset"]["vector"], origin)
    issue = tuple(t + 9 for t in clock_choices(first["open"], origin))
    close = clock_choices(first["close"], origin)
    fitted_close = [] if restart is None else [t - restart for t in close if (t - restart) % SERIAL_PERIOD == 0]
    return dict(watch_to_issue=sorted({t - w for t in issue for w in watch}),
                watch_to_dependent_close=sorted({t - w for t in close for w in watch}),
                inferred_restart_to_issue=None if restart is None else [t - restart for t in issue],
                inferred_restart_to_close=None if restart is None else [t - restart for t in close],
                inferred_restart_to_grid_close=fitted_close)


def decode_first_read(raw, vector, divider, profile):
    delay = FIRST_READ_TAPS.unpack_from(raw, PACKET.size + VECTOR_SIZE + DIVIDER_SIZE)
    first = divider["early"]["cuts"][0]
    origin = divider["epoch"]
    pre, early = divider_grids(divider)
    restart = divider_restart(vector, origin)
    return dict(delay_taps=delay, extra_clocks=((profile - 0xE0) // 2) * 6 * SERIAL_PERIOD,
                runway_clocks=tap_clocks(delay, first["open"]),
                pre_grid=pre, early_grid=early, common_grid=sorted(set(pre) & set(early)),
                restart_residue=None if restart is None else restart % SERIAL_PERIOD,
                **divider_first(first, vector, origin, restart))


def decode_first_resource(raw, vector, divider, profile):
    offset = PACKET.size + VECTOR_SIZE + DIVIDER_SIZE
    early_taps = FIRST_READ_TAPS.unpack_from(raw, offset)
    *pre_taps, pre_target, early_target = FIRST_RESOURCE_SUFFIX.unpack_from(raw, offset + FIRST_READ_TAPS.size)
    target, gap = FIRST_RESOURCE_CASES[profile]
    origin = divider["epoch"]
    restart = divider_restart(vector, origin)
    pre_grid, early_grid = divider_grids(divider, int(target != 0xBFC007C0))
    trains = []
    for side, taps, address in (("pre", pre_taps, pre_target), ("early", early_taps, early_target)):
        first, following = divider[side]["cuts"][:2]
        closes = clock_choices(first["close"], origin)
        next_open = clock_choices(following["open"], origin)
        next_close = clock_choices(following["close"], origin)
        trains.append(dict(target=address, delay_taps=taps, runway_clocks=tap_clocks(taps, first["open"]),
                           close_to_ram_issue=sorted({t + 9 - c for t in next_open for c in closes}),
                           close_to_ram_close=sorted({t - c for t in next_close for c in closes})))
    return dict(target=target, early_gap_count=gap, pre_grid=pre_grid, early_grid=early_grid,
                common_grid=sorted(set(pre_grid) & set(early_grid)),
                restart_residue=None if restart is None else restart % SERIAL_PERIOD,
                pre=trains[0], early=trains[1],
                first=divider_first(divider["early"]["cuts"][0], vector, origin, restart),
                following_ram=divider_first(divider["early"]["cuts"][1], vector, origin, restart))


def dma_observation(words):
    return dict(zip(("before", "si", "between", "mi", "after"), words, strict=True))


def warm_dma_trace(raw, offset):
    w = WARM_DMA_TRACE.unpack_from(raw, offset)
    return dict(gap=w[0], dram_old=w[1], pre=dma_observation(w[2:7]),
                offer=w[7:10], offer_after=w[10], first=dma_observation(w[11:16]),
                last_pending=dma_observation(w[16:21]), edge=dma_observation(w[21:26]),
                last_partial=dma_observation(w[26:31]), complete=dma_observation(w[31:36]),
                ack_si=w[36], ack_mi=w[37], dram_restored=w[38],
                guards=w[39:41], done=w[41], ram_open=w[42:45], ram_close=w[45:48],
                ready=dma_observation(w[48:53]))


def warm_dma_apertures(trace, origin):
    first, pending, edge, partial, complete = (trace[k] for k in
                                               ("first", "last_pending", "edge", "last_partial", "complete"))
    busy_lo, busy_hi = (partial, complete) if edge["si"] & 3 else (pending, edge)
    irq_lo, irq_hi = (pending, edge) if edge["mi"] & 2 else (partial, complete)
    def bracket(lo, hi):
        return (2 * elapsed(lo, origin), 2 * elapsed(hi, origin) + 1)
    issue = [t + 9 for t in clock_choices(trace["offer"], origin)]
    return dict(offer=issue, offer_window=(issue[0], 2 * elapsed(trace["offer_after"], origin) + 1),
                busy_assertion=bracket(trace["offer"][2], first["between"]),
                busy_clear=bracket(busy_lo["before"], busy_hi["between"]),
                irq=bracket(irq_lo["between"], irq_hi["after"]),
                next_ram_issue=[t + 9 for t in clock_choices(trace["ram_open"], origin)],
                next_ram_close=clock_choices(trace["ram_close"], origin))


def interval_intersection(a, b):
    return (max(a[0], b[0]), min(a[1], b[1]))


def interval_difference(a, b):
    return (a[0] - b[-1], a[-1] - b[0])


def warm_dma_timing(report, vector):
    pre = report["settled"]
    early = report["early"]
    settled = {kind: interval_intersection(interval_difference(pre[kind], pre["offer_window"]), WARM_DMA_SETTLED)
               for kind in ("irq", "busy_clear")}
    pre_ram = interval_intersection(interval_difference(pre["next_ram_close"], pre["next_ram_issue"]), WARM_DMA_RAM)
    raw_ram = interval_difference(report["warm"]["next_ram_close"], report["warm"]["next_ram_issue"])
    ram = interval_intersection(raw_ram, WARM_DMA_RAM)
    ram_passes = (pre_ram[0] <= pre_ram[1] and ram[0] <= ram[1]
                  and ram[0] <= pre_ram[1] + WARM_DMA_MARGIN and ram[1] >= pre_ram[0] - WARM_DMA_MARGIN)

    issue_origin = vector["reset"]["issue"][2]
    restart = divider_restart(vector, issue_origin)
    clean = restart is not None
    origin = issue_origin if clean else vector["reset"]["vector"][0]
    offsets = [restart] if clean else clock_choices(vector["reset"]["vector"], origin)
    apertures = warm_dma_apertures(early, origin)
    implied = {kind: interval_difference(apertures[kind], (service[0] - WARM_DMA_MARGIN, service[1] + WARM_DMA_MARGIN))
               for kind, service in settled.items()}
    shared = interval_intersection(implied["irq"], implied["busy_clear"])
    offers = apertures["offer_window"]
    candidates = []
    for offset in offsets:
        gate = (offset + WARM_DMA_GATE[0] - (0 if clean else WARM_DMA_WATCH[1]),
                offset + WARM_DMA_GATE[1] - (0 if clean else WARM_DMA_WATCH[0]))
        eligible = (max(offers[0], gate[0]), max(offers[1], gate[1]))
        common = interval_intersection(eligible, shared)
        candidates.append(dict(anchor_offset=offset, eligible=eligible, common=common, passes=common[0] <= common[1]))
    return dict(anchor="restart" if clean else "watch", settled_service=settled, ram_service=raw_ram,
                ram_passes=ram_passes, implied_start=implied, candidates=candidates,
                ram_close_residues=None if not clean else sorted({(t - restart) % SERIAL_PERIOD
                                                                  for t in apertures["next_ram_close"]}),
                passes=all(lo <= hi for lo, hi in settled.values()) and ram_passes and any(c["passes"] for c in candidates))


def decode_warm_dma(raw, vector):
    offset = PACKET.size + VECTOR_SIZE
    pre = warm_dma_trace(raw, offset)
    early = warm_dma_trace(raw, offset + WARM_DMA_TRACE.size)
    report = dict(pre=pre, early=early)
    if pre["done"] == 1:
        report["settled"] = warm_dma_apertures(pre, pre["offer"][0])
    if early["done"] == 1:
        origin = early["offer"][0]
        report["warm"] = warm_dma_apertures(early, origin)
        watch_origin = vector["reset"]["vector"][0]
        from_watch = warm_dma_apertures(early, watch_origin)
        watch_halves = clock_choices(vector["reset"]["vector"], watch_origin)
        report["from_watch"] = {key: sorted({clock - half for clock in clocks for half in watch_halves})
                                for key, clocks in from_watch.items()}
        origin = vector["reset"]["issue"][2]
        restart = divider_restart(vector, origin)
        if restart is not None:
            absolute = warm_dma_apertures(early, origin)
            report["from_restart"] = {key: [clock - restart for clock in clocks] for key, clocks in absolute.items()}
        if "settled" in report:
            report["timing_grade"] = warm_dma_timing(report, vector)
    return report


def decode_retrap(raw, first, first_ipl3):
    entry = ENTRY.unpack_from(raw, PACKET.size)
    offset = PACKET.size + ENTRY.size
    count, error, options, epc, watch, alias, *_ = RETRAP_TRACE.unpack_from(raw, offset)
    offset += RETRAP_TRACE.size
    keys = ("entry", "cause", "epc", "status", "error_epc", "live", "committed", "watchlo",
            "leave", "backing", "pad", "phase_a", "phase_b", "phase_c", "close_pc", "reserved")
    hits = [
        dict(zip(keys, RETRAP_HIT.unpack_from(raw, offset + i * RETRAP_HIT.size), strict=True))
        for i in range(min(count, RETRAP_HITS))
    ]
    runway_end, eret = RETRAP_SITES.unpack_from(raw, offset + RETRAP_HITS * RETRAP_HIT.size)
    for i, hit in enumerate(hits):
        next_entry = hits[i+1]["entry"] if i+1 < len(hits) else first_ipl3
        hit.update(phase_half=count_half((hit["phase_a"], hit["phase_b"], hit["phase_c"])),
                   body_count=elapsed(hit["leave"], hit["entry"]),
                   leave_to_next_count=elapsed(next_entry, hit["leave"]))
    return dict(count=count, error=error, options=options, terminal_epc=epc, terminal_watchlo=watch,
                alias=alias, runway_end=runway_end, eret=eret, hits=hits, first_leave=entry[3],
                first_observation=decode_entry_observation(entry[:3] + entry[13:], first))


def tap_clocks(begin, end):
    a, b = count_half(begin), count_half(end)
    return None if a is None or b is None else 2 * elapsed(end[0], begin[0]) + b - a


def decode_cadence(raw, profile):
    words = CADENCE.unpack_from(raw, PACKET.size)
    tail = dict(zip(("entry", "cause", "epc", "status", "next_watch", "start", "leave", "stock_leave"), words[:8]))
    settled_start, first_pc, middle_pc, stride, dwell, port = words[64:]
    sham = profile == 0x99

    def train(offset, start):
        closes = [words[i:i+3] for i in range(offset, offset + 24, 3)]
        middle = words[offset+24:offset+27]
        release = words[offset+27]
        intervals = [tap_clocks(a, b) for a, b in zip(closes, closes[1:])]
        periods = [None if sham or clocks is None else (clocks + 48) // 96 for clocks in intervals]
        residual = [None if n is None else clocks - n * 96 for n, clocks in zip(periods, intervals)]
        # Keep the residual beside the nearest serial period so an
        # off-grid interval is never counted as an accepted PIF slot.
        return dict(start=start, closes=closes, halves=list(map(count_half, closes)),
                    middle=middle, middle_half=count_half(middle), release=release,
                    release_age=elapsed(release, start), intervals_cpu=intervals,
                    nearest_periods=periods, residual_cpu=residual,
                    fourth_close_to_middle_cpu=tap_clocks(closes[3], middle),
                    middle_to_fifth_close_cpu=tap_clocks(middle, closes[4]))

    return dict(tail=tail, sham=sham, port=port, dwell_count=dwell,
                load_pcs=[base + stride * i for base in (first_pc, middle_pc) for i in range(4)],
                warm=train(8, tail["start"]), settled=train(36, settled_start))


def decode_long_cadence(raw, profile):
    words = LONG_CADENCE.unpack_from(raw, PACKET.size)
    tail = dict(zip(("entry", "cause", "epc", "status", "next_watch", "start", "leave", "stock_leave"), words[:8]))
    settled_start, pc, port = words[46:]
    sham = profile == 0x9D

    def train(offset, start, floor_words):
        closes = [words[i:i+3] for i in range(offset, offset + 12, 3)]
        min_gap, max_gap, min_offer, max_offer, integrity, reads, release = words[offset+12:offset+19]
        duration = tap_clocks(closes[0], closes[-1])
        floor = 95 * floor_words * 96
        return dict(start=start, reads=reads, tap_numbers=(1, 32, 64, 96), closes=closes,
                    halves=list(map(count_half, closes)), release=release, release_age=elapsed(release, start),
                    intervals_cpu=[tap_clocks(a, b) for a, b in zip(closes, closes[1:])],
                    duration_cpu=duration, floor_cpu=None if sham else floor,
                    extra_words=None if sham or duration is None or (duration - floor) % 96 else
                    (duration - floor) // 96,
                    min_gap_cpu=min_gap, max_gap_cpu=max_gap, min_offer_count=min_offer, max_offer_count=max_offer,
                    integrity=integrity)

    return dict(tail=tail, sham=sham, port=port, lw_pc=pc,
                warm=train(8, tail["start"], 28), settled=train(27, settled_start, 31))


def check_cadence_watch(packet, case):
    tail = case["tail"]
    watch = packet["reset_watch"]
    stock = watch["trap"]
    epoch = tail["entry"]
    if (watch["vector"] != 0x80000180 or watch["target"] != 0x1fc007f8 or not watch["disarmed"]
            or (packet["flags"] & 3) == 0 or (packet["flags"] & 4) == 0
            or case["port"] != 0xbfc007c0
            or tail["epc"] != 0xa40011f8 or tail["next_watch"] != 0x1fc007fa or stock["epc"] != 0xa40015c8
            or any(hit["cause"] & 0x8000007c != 0x5c or hit["status"] & 0x00400006 != 2
                   for hit in (tail, stock))
            or not 0 < elapsed(tail["start"], epoch) < elapsed(case["warm"]["release"], epoch)
                < elapsed(tail["leave"], epoch) < elapsed(stock["first_count"], epoch)
                < elapsed(tail["stock_leave"], epoch) < elapsed(packet["ipl3"]["first"], epoch)):
        raise ValueError("RIT1 cadence Watch, restore or loader witness failed")


def check_cadence(packet):
    case = packet["cadence"]
    check_cadence_watch(packet, case)
    dwell = CADENCE_DWELLS[packet["profile"]]
    if case["dwell_count"] != dwell:
        raise ValueError("RIT1 fifth-offer control differs from the selected phase")
    for label in ("warm", "settled"):
        t = case[label]
        age = t["release_age"]
        closes = [elapsed(c[0], t["start"]) for c in t["closes"]]
        if (not 16384 <= age <= 16392 or None in t["halves"] or t["middle_half"] is None
                or not 0 < closes[0] < closes[-1] < age or closes != sorted(set(closes))
                or not closes[3] <= elapsed(t["middle"][0], t["start"]) < closes[4]
                or t["fourth_close_to_middle_cpu"] != (2 * dwell if dwell else 9)):
            raise ValueError(f"RIT1 {label} cadence aperture or timed control failed")
        if case["sham"]:
            if t["intervals_cpu"] != [10, 10, 10, 19, 10, 10, 10]:
                raise ValueError(f"RIT1 {label} annulled instruction cadence changed")
        else:
            floor = 28 if label == "warm" else 31
            if any(n is None or n < floor for n in t["nearest_periods"]) or any(t["residual_cpu"]):
                raise ValueError(f"RIT1 {label} reads missed the recovery floor or 96-clock grid")


def check_long_cadence(packet):
    case = packet["long_cadence"]
    check_cadence_watch(packet, case)
    for label in ("warm", "settled"):
        t = case[label]
        closes = [elapsed(c[0], t["start"]) for c in t["closes"]]
        if (not 196608 <= t["release_age"] <= 196616 or t["reads"] != 96 or t["integrity"]
                or None in t["halves"] or not 0 < closes[0] < closes[-1] < t["release_age"]
                or closes != sorted(set(closes))
                or not 0 < t["min_offer_count"] <= t["max_offer_count"] <= 48
                or not 0 < t["min_gap_cpu"] <= t["max_gap_cpu"] < 2 * t["release_age"]
                or any(not gaps * t["min_gap_cpu"] <= clocks <= gaps * t["max_gap_cpu"]
                       for gaps, clocks in zip((31, 32, 32), t["intervals_cpu"]))):
            raise ValueError(f"RIT1 {label} long train lost its issue or close integrity")
        if case["sham"]:
            if t["max_gap_cpu"] > 2 * t["max_offer_count"] + 16:
                raise ValueError(f"RIT1 {label} long annulled cadence exceeded the local instruction bound")
        else:
            floor = 28 if label == "warm" else 31
            if t["min_gap_cpu"] < floor * 96 or any(c % 96 for c in t["intervals_cpu"]):
                raise ValueError(f"RIT1 {label} long train missed the service floor or word grid")


def decode_entry_observation(words, first_count):
    live, committed, error_epc, sample_pc, update_pc, store_pc, update_end, anchor, age_limit, aperture = words
    delta = elapsed(first_count, anchor)
    return dict(live=live, committed=committed, error_epc=error_epc,
                sample_pc=sample_pc, update_pc=update_pc, store_pc=store_pc, update_end=update_end,
                anchor=anchor, age_limit=age_limit, aperture=ENTRY_APERTURES[aperture],
                restart_region=("checkpoint-store" if error_epc == store_pc else
                                "checkpoint-update" if update_pc <= error_epc < update_end else
                                "register-loop" if sample_pc <= error_epc < update_pc else "outside-loop"),
                sample_to_vector=delta if aperture else None,
                recognition_to_vector=[delta - age_limit, delta] if aperture and age_limit <= delta else None)


def decode_entry(raw, first_count):
    words = ENTRY.unpack_from(raw, PACKET.size)
    leave, next_watch, hits, count, cause, epc, status, next_leave, tap, tail_watch = words[3:13]
    return dict(**decode_entry_observation(words[:3] + words[13:], first_count),
                leave=leave, next_watch=next_watch, hits=hits, tap=tap, tail_watch=tail_watch,
                next=dict(first_count=count, cause=cause, epc=epc, status=status, leave=next_leave),
                leave_to_next=elapsed(count, leave) if hits == 2 else None,
                first_vector_to_next=elapsed(count, first_count) if hits == 2 else None)


def decode_pair(raw, setting, first_ipl3, failed):
    anchored, deadline = setting
    count = 2 + 2 * anchored + (deadline is not None)
    *records, hits, tail_watchlo, exit_ops = PHASE.unpack_from(raw, PACKET.size)
    stages = [dict(zip(("entry", "cause", "epc", "status", "leave"), records[offset:offset+5]))
              for offset in range(0, 5 * count, 5)]
    pair = dict(anchored=anchored, command_deadline=deadline, hits=hits, stages=stages,
                tail_watchlo=tail_watchlo, instructions_before_eret=exit_ops)
    if failed:
        return pair
    tail, relocation = stages[0], stages[-1]
    for hit in stages:
        hit["entry_mod48"] = elapsed(hit["entry"], tail["entry"]) % 48
        hit["leave_mod48"] = elapsed(hit["leave"], tail["entry"]) % 48
    pair.update(tail_leave_to_relocation=elapsed(relocation["entry"], tail["leave"]),
                relocation_leave_to_ipl3=elapsed(first_ipl3, relocation["leave"]),
                tail_leave_mod48=tail["leave"] % 48,
                intervals=[
                    dict(epc=hit["epc"], next_epc=nxt["epc"], body=elapsed(hit["leave"], hit["entry"]),
                         entry_to_entry=elapsed(nxt["entry"], hit["entry"]),
                         leave_to_entry=elapsed(nxt["entry"], hit["leave"]))
                    for hit, nxt in zip(stages, stages[1:])
                ])
    if anchored:
        proxy = stages[2]
        body = elapsed(stages[3]["leave"], stages[3]["entry"]) if deadline is not None else 0
        gap = elapsed(relocation["entry"], proxy["leave"])
        pair.update(proxy_leave_to_relocation=gap, command_body=body,
                    proxy_leave_to_relocation_less_command_body=gap - body,
                    proxy_leave_mod48=elapsed(proxy["leave"], tail["leave"]) % 48)
    return pair


def tail_grid_plan(profile):
    """Expected EPCs and selected handler deadlines for this warm visitor."""
    if profile in (0xAB, 0xC6, 0xC7):
        return [(REPLY_TAIL[1], 0), (RELOCATION[1], 0)], RELOCATION[0]
    plan = [(REPLY_TAIL[1], 0), (STORE_GRID_EARLY_LW, 0)]
    store = STORE_GRID_DWELLS.get(profile, STORE_GRID_STATUS.get(profile, 0))
    plan.append((STORE_GRID_SW, store))
    if profile in STORE_GRID_STATUS:
        return [*plan, (STORE_GRID_FIRST_STATUS[1], 0)], STORE_GRID_FIRST_STATUS[0]
    return [*plan, (REPLY_READ[1], TAIL_GRID_CASES.get(profile, 896)),
            (REPLY_NEXT_WRITE[1], 0)], REPLY_NEXT_WRITE[0]


def decode_grid_witness(raw, profile):
    plan, final = tail_grid_plan(profile)
    *records, hits, initial, exit_ops = PHASE.unpack_from(raw, PACKET.size)
    epoch_offset = PACKET.size + PHASE.size
    epoch = dict(zip(("entry", "cause", "epc", "status", "leave"), TAIL_GRID_EPOCH.unpack_from(raw, epoch_offset)))
    stages = [dict(zip(("entry", "cause", "epc", "status", "leave"), records[i:i+5]))
              for i in range(0, 5 * len(plan), 5)]
    witness = dict(hits=hits, initial_watchlo=initial, final_watchlo=final, instructions_before_eret=exit_ops,
                   stages=stages, epoch=epoch)
    return witness, epoch_offset + TAIL_GRID_EPOCH.size


def decode_tail_grid(raw, profile, first, failed):
    grid, warm_offset = decode_grid_witness(raw, profile)
    plan, _ = tail_grid_plan(profile)
    stages = grid["stages"]
    def train(offset):
        start, *words = TAIL_GRID_SETTLED.unpack_from(raw, offset)
        closes = [words[i:i+3] for i in range(0, 24, 3)]
        halves = list(map(count_half, closes))
        # Unwrap each close in the same Count epoch as this train's opening.
        residues = [None if half is None else (2 * (start + elapsed(close[0], start)) + half) % 96
                    for close, half in zip(closes, halves)]
        return dict(start=start, closes=closes, halves=halves, middle=words[24:27], release=words[27],
                    intervals_cpu=[tap_clocks(a, b) for a, b in zip(closes, closes[1:])],
                    close_residues_cpu_mod96=residues,
                    close_grid_cpu_mod96=residues[0] if len(set(residues)) == 1 else None)

    warm = train(warm_offset)
    settled = train(warm_offset + TAIL_GRID_SETTLED.size)
    dwell = dict(plan)
    grid.update(deadline=dwell.get(REPLY_READ[1]), store_deadline=dwell.get(STORE_GRID_SW),
                warm=warm, settled=settled)
    if not failed:
        residue = warm["close_grid_cpu_mod96"]
        first_close = warm["closes"][0][0]
        first_close_unwrapped = warm["start"] + elapsed(first_close, warm["start"])
        for hit, nxt in zip(stages, [*stages[1:], {"entry": first}]):
            hit["body_count"] = elapsed(hit["leave"], hit["entry"])
            hit["entry_to_next_count"] = elapsed(nxt["entry"], hit["entry"])
            hit["leave_to_next_count"] = elapsed(nxt["entry"], hit["leave"])
            hit["leave_count_residue_mod48"] = hit["leave"] % 48
            # The next natural access cannot take its precise Watch until
            # the fixed store/SYNC/ERET exit tail finishes.
            hit["eret_after_leave_bounds_count"] = [2, hit["leave_to_next_count"]]
            if residue is not None:
                for edge in ("entry", "leave"):
                    lower = 2 * (first_close_unwrapped - elapsed(first_close, hit[edge]))
                    hit[f"{edge}_vs_warm_close_cpu_mod96"] = [(lower + half - residue) % 96 for half in (0, 1)]
    return grid


def decode_timer_trace(words, floor, sham, settled_grid=False):
    packed, residues = words[:8], words[8:11]
    start, minimum, maximum, min_offer, max_offer, integrity, reads, release = words[11:]
    closes = []
    for tap in packed:
        first = tap & MASK
        closes.append((first, (first + ((tap >> 32) & 255)) & MASK, (first + ((tap >> 40) & 255)) & MASK))
    intervals = [tap_clocks(a, b) for a, b in zip(closes, closes[1:])]
    duration = tap_clocks(closes[0], closes[-1])
    halves = list(map(count_half, closes))
    phases = [None if half is None else (2 * (start + elapsed(tap[0], start)) + half) % 96
              for tap, half in zip(closes, halves)]
    gap_residues = None if sham else [(residues[i // 32] >> (2 * (i % 32))) & 3 for i in range(95)]
    gap_words = None
    rounding = 48 if settled_grid else 0
    shortest, longest = (minimum + rounding) // 96, (maximum + rounding) // 96
    errors = integrity & 0xff0000ff if settled_grid else integrity
    if not sham and reads == 96 and not errors and 0 <= longest - shortest < 4 and (settled_grid or minimum % 96 == 0):
        gap_words = [shortest + ((residue - shortest) & 3) for residue in gap_residues]
    excursion = (integrity >> 8) & 255 if settled_grid else 0
    first_excursion = dict(closing_read=excursion, gap_skew_cpu=((integrity >> 16) & 255) - 48) if excursion else None
    return dict(start=start, first_offer=(closes[0][0] - (packed[0] >> 48)) & MASK, reads=reads,
                close_indices=TIMER_TAPS, closes=closes, packed_closes=packed, halves=halves,
                release=release, release_age=elapsed(release, start), intervals_cpu=intervals,
                duration_cpu=duration, close_cpu_mod96=phases, min_gap_cpu=minimum, max_gap_cpu=maximum,
                min_offer_count=min_offer, max_offer_count=max_offer, integrity=integrity,
                floor_words=None if sham else floor, settled_grid=settled_grid, errors=errors,
                first_gap_excursion=first_excursion,
                extra_words=None if sham or duration is None or (not settled_grid and duration % 96) else
                (duration + rounding) // 96 - 95 * floor,
                gap_residues_mod4=gap_residues, gap_words=gap_words)


def decode_timer_train(raw, profile, first_ipl3):
    result, offset = decode_grid_witness(raw, profile)
    lw_pc, port, settled_encoding = TIMER_HEADER.unpack_from(raw, offset)
    offset += TIMER_HEADER.size
    sham = profile in (0xC7, 0xCB, 0xCF)
    warm = decode_timer_trace(TIMER_TRAIN.unpack_from(raw, offset), 28, sham)
    settled = decode_timer_trace(TIMER_TRAIN.unpack_from(raw, offset + TIMER_TRAIN.size), 31, sham,
                                 settled_grid=settled_encoding == 1)
    result.update(sham=sham, port=port, lw_pc=lw_pc, settled_encoding=settled_encoding, warm=warm, settled=settled)
    if profile in TIMER_ORIGIN_IDLE:
        store = result["stages"][-1]
        leave = store["leave"]
        first_close = warm["closes"][0][0]
        first_half = warm["halves"][0]
        first_offer = warm["first_offer"]
        leave_to_offer = 2 * elapsed(first_offer, leave)
        origin = dict(store=store, leave_tail=["nop", "nop", "sw $k1,-4($k0)", "sync", "eret"],
                      leave_to_sw_cpu_bounds=[6, 2 * elapsed(first_ipl3, leave)],
                      programmed_idle_count=TIMER_ORIGIN_IDLE[profile],
                      actual_start_to_offer_count=elapsed(first_offer, warm["start"]),
                      mode_entry_to_offer_count=elapsed(first_offer, result["epoch"]["entry"]),
                      leave_to_lw_cpu_bounds=[leave_to_offer + 3, leave_to_offer + 5])
        if first_half is not None:
            leave_to_close = 2 * elapsed(first_close, leave) + first_half
            lw_to_close = 2 * elapsed(first_close, first_offer) + first_half - 4
            origin.update(leave_to_first_close_cpu_bounds=[leave_to_close - 1, leave_to_close],
                          first_lw_to_close_cpu_bounds=[lw_to_close - 1, lw_to_close],
                          first_lw_vs_close_phase_cpu=[(-lw_to_close + half) % 96 for half in (0, 1)])
        result["last_store_origin"] = origin
    return result


def decode_split(raw, setting, first_ipl3, failed):
    name, final_watchlo, _, prefixed = setting
    *records, hits, initial_watchlo, exit_ops = PHASE.unpack_from(raw, PACKET.size)
    labels = ("sp", "dpc", name) if prefixed else ("dpc", name)
    stages = [
        dict(zip(("entry", "cause", "epc", "status", "leave"), records[5*i:5*i+5]), name=label)
        for i, label in enumerate(labels)
    ]
    split = dict(cut=name, cut_watchlo=final_watchlo, prefixed=prefixed, hits=hits, initial_watchlo=initial_watchlo,
                 instructions_before_eret=exit_ops, stages=stages)
    if prefixed:
        observation = SPLIT_OBSERVATION.unpack_from(raw, PACKET.size + PHASE.size)
        split["sp_count"] = decode_entry_observation(observation, stages[0]["entry"])
    if failed:
        return split
    for i, hit in enumerate(stages):
        next_entry = stages[i+1]["entry"] if i+1 < len(stages) else first_ipl3
        hit.update(body_count=elapsed(hit["leave"], hit["entry"]),
                   leave_to_next_count=elapsed(next_entry, hit["leave"]))
    return split


def decode_bank(raw, split, age, has_ordinals, failed):
    offset = PACKET.size + PHASE.size + SPLIT_OBSERVATION.size
    words = BANK_OBSERVATION.unpack_from(raw, offset)
    lines = BANK_ORDINALS.unpack_from(raw, offset + BANK_OBSERVATION.size) if has_ordinals else (0, 0)
    cuts = []
    for index, name in enumerate(("launch", "terminal")):
        vi = words[index*10:index*10+4]
        lo, hi, value, last_lo, last_hi, last_value = words[index*10+4:index*10+10]
        ri, packed = words[20+2*index:22+2*index]
        source = packed & 3
        cut = dict(name=name, source=source, ri_before=ri, vi=dict(zip(
            ("control", "h_sync", "leap", "v_sync"), vi, strict=True)),
            current=(packed >> 2) & 0x3ff, max_interval_count=packed >> 16,
            elapsed_lines=lines[index],
            first=dict(lo=lo, hi=hi, value=value), last=dict(lo=last_lo, hi=last_hi, value=last_value))
        if source in (1, 2):
            span = (elapsed(last_lo, hi), elapsed(last_hi, lo))
            cut["visible_transition_period_count"] = [str(Fraction(n, BANK_INTERVALS)) for n in span]
            if BANK_INTERVALS <= lines[index] <= 2 * BANK_INTERVALS:
                local = [Fraction(n, lines[index]) for n in span]
                cut["local_period_count"] = list(map(str, local))
                cut["cadence_resolved"] = 0 < local[0] <= local[1]
        cuts.append(cut)
    launch, tail = cuts
    ri = [c["ri_before"] for c in cuts]
    ri.extend(c[edge]["value"] for c in cuts if c["source"] == 1 for edge in ("first", "last"))
    stable = launch["vi"] == tail["vi"] and len({value & ~0x10000 for value in ri}) == 1
    dpc, terminal = split["stages"]
    anchor = dict(cuts=cuts, requested_age=age, fixed_terminal_drain=BANK_DRAIN,
                  intervals_per_cut=BANK_INTERVALS, matching_endpoint_config=stable,
                  dpc_leave_to_vector_count=elapsed(terminal["entry"], dpc["leave"]))
    if failed:
        return anchor
    if launch["source"]:
        anchor["launch_age_count"] = [elapsed(dpc["leave"], launch["last"][k]) for k in ("hi", "lo")]
    if tail["source"]:
        anchor["vector_to_terminal_edge_count"] = [elapsed(tail["first"][k], terminal["entry"]) for k in ("lo", "hi")]
    if (not stable or not launch["source"] or launch["source"] != tail["source"]
            or not all(c.get("cadence_resolved") for c in cuts)):
        return anchor
    gap_lo = elapsed(tail["first"]["lo"], launch["last"]["hi"])
    gap_hi = elapsed(tail["first"]["hi"], launch["last"]["lo"])
    if not 0 < gap_lo <= gap_hi:
        return anchor
    local_lo = min(Fraction(c["local_period_count"][0]) for c in cuts)
    local_hi = max(Fraction(c["local_period_count"][1]) for c in cuts)
    anchor["edge_to_edge_count"] = [gap_lo, gap_hi]
    candidates = []
    hsync, leap = launch["vi"]["h_sync"] & 0xfff, launch["vi"]["leap"]
    for n in range(max(1, ceil(gap_lo / local_hi)), floor(gap_hi / local_lo) + 1):
        model = dict(edges=n, mean_period_count=[str(Fraction(gap_lo, n)), str(Fraction(gap_hi, n))])
        if hsync == (leap >> 16) & 0xfff == leap & 0xfff:
            model["video_clocks_per_count"] = [str(Fraction(n * (hsync + 1), bound)) for bound in (gap_hi, gap_lo)]
        candidates.append(model)
    anchor["edge_index_candidates"] = candidates
    return anchor


def decode_bank_trains(raw, split, anchor, failed):
    offset = PACKET.size + PHASE.size + SPLIT_OBSERVATION.size + BANK_OBSERVATION.size + BANK_ORDINALS.size
    for cut in anchor["cuts"]:
        nonce, count, flags = BANK_TRAIN_HEADER.unpack_from(raw, offset)
        rows = []
        close = cut["first"]["hi"]
        for n in range(min(count, BANK_INTERVALS + 1)):
            step, old_open, old_close, new_open, lines, half = BANK_TRAIN_EDGE.unpack_from(
                raw, offset + BANK_TRAIN_HEADER.size + n * BANK_TRAIN_EDGE.size)
            close = (close + step) & MASK
            value = (half << 16) | (cut["ri_before"] & 0xffff) if cut["source"] == 1 else half
            rows.append(dict(close_step=step, lines=lines, value=value,
                             old_open=(close - old_open) & MASK, old_close=(close - old_close) & MASK,
                             new_open=(close - new_open) & MASK, new_close=close))
        cut["train"] = dict(nonce=nonce, count=count, flags=flags, edges=rows)
        if cut["source"] == 1:
            for row in rows:
                row["old_value"] = row["value"] ^ 0x10000
        offset += BANK_TRAIN_SIZE
    if failed or not anchor["matching_endpoint_config"] or not all(
            cut["source"] == 1 and cut["train"]["count"] == BANK_INTERVALS + 1
            and not cut["train"]["flags"] and cut.get("cadence_resolved") for cut in anchor["cuts"]):
        return

    launch, terminal = (cut["train"]["edges"] for cut in anchor["cuts"])
    leave = split["stages"][0]["leave"]
    launch_readings = bank_ranked_brackets(launch, -anchor["cuts"][0]["elapsed_lines"], leave)
    fits = dict(launch=fit_bank_brackets(launch_readings), cross_train=[])
    for candidate in anchor.get("edge_index_candidates", []):
        rank = candidate["edges"]
        terminal_readings = bank_ranked_brackets(terminal, rank, leave)
        fits["cross_train"].append(dict(
            first_terminal_rank=rank, terminal=fit_bank_brackets(terminal_readings),
            endpoints=fit_bank_brackets([launch_readings[0], launch_readings[-1],
                                         terminal_readings[0], terminal_readings[-1]]),
            all=fit_bank_brackets(launch_readings + terminal_readings)))
    anchor["constant_rate"] = fits


def bank_ranked_brackets(rows, first_rank, leave):
    def relative(stamp):
        return ((stamp - leave + (1 << 31)) & MASK) - (1 << 31)

    rank = first_rank
    ranked = []
    for row in rows:
        rank += row["lines"]
        ranked.append((rank, relative(row["old_open"]), relative(row["new_close"])))
    return ranked


def bank_envelope_breaks(lines):
    """Crossings on the upper envelope of (slope, intercept) lines."""
    hull = []
    for slope, intercept in sorted(lines):
        while hull:
            m, b, start = hull[-1]
            crossing = Fraction(b - intercept, slope - m)
            if start is None or crossing > start:
                break
            hull.pop()
        hull.append((slope, intercept, crossing if hull else None))
    return [start for _, _, start in hull[1:] if start > 0]


def fit_bank_brackets(readings):
    """Bound one period and launch age using the raw closed read brackets."""
    lower, upper = Fraction(0), None
    lower_pair, upper_pair = None, None
    # For a > b the two crossed phase constraints bound their period.
    for i, (a, alo, ahi) in enumerate(readings):
        for b, blo, bhi in readings[:i]:
            pmin = Fraction(alo - bhi, a - b)
            pmax = Fraction(ahi - blo, a - b)
            if pmin > lower:
                lower, lower_pair = pmin, [b, a]
            if upper is None or pmax < upper:
                upper, upper_pair = pmax, [b, a]

    def phase(period):
        return (max(rank * period - hi for rank, _, hi in readings),
                min(rank * period - lo for rank, lo, _ in readings))

    breaks = set(bank_envelope_breaks((rank, -hi) for rank, _, hi in readings))
    breaks.update(bank_envelope_breaks((-rank, lo) for rank, lo, _ in readings))
    result = dict(period_constraints_count=[str(lower), str(upper)],
                  limiting_rank_pairs=[lower_pair, upper_pair])
    if lower <= upper:
        phase_limits = [phase(p) for p in {lower, upper} | {p for p in breaks if lower < p < upper}]
        result["launch_age_count"] = [str(min(lo for lo, _ in phase_limits)),
                                      str(max(hi for _, hi in phase_limits))]
        result["min_symmetric_expansion_count"] = "0"
    else:
        # The phase gap is convex and piecewise linear in the period.
        # Expanding both endpoints of every timestamp by e removes 2e of gap.
        gap, period = min((lo - hi, p) for p in breaks | {Fraction(0)} for lo, hi in [phase(p)])
        result["min_symmetric_expansion_count"] = str(gap / 2)
        result["period_at_min_expansion_count"] = str(period)
    return result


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
    if packet["profile"] in REPLY_CASES:
        check_reply(packet)
        return
    if "phase" in packet:
        check_phase(packet)
        return
    if "pair" in packet:
        check_pair(packet)
        return
    if "tail_grid" in packet:
        check_tail_grid(packet)
        return
    if "timer_train" in packet:
        check_timer_train(packet)
        return
    if "cadence" in packet:
        check_cadence(packet)
        return
    if "long_cadence" in packet:
        check_long_cadence(packet)
        return
    if "split" in packet:
        check_split(packet)
        if "bank_anchor" in packet:
            check_bank(packet)
        return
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
        if profile in VECTOR_CASES:
            check_vector(packet)
        if profile in DIVIDER_CASES:
            check_divider(packet)
        if profile in WARM_DMA_CASES:
            check_warm_dma(packet)
        if profile in ENTRY_CASES:
            check_entry(packet)
        if profile in RETRAP_CASES:
            check_retrap(packet)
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


def check_vector(packet):
    r = packet["vector_residency"]
    reset = r["reset"]

    def tag(value, address):
        return value & 0xc0 == 0x80 and value & 0x0fffff00 == (address >> 4) & 0x0fffff00

    def setup(hit, hot):
        first, guard = hit["before"]
        return tag(guard, 0x41c0) and (tag(first, 0x180) if hot else not first & 0xc0)

    def interval(hit, slots):
        issue, vector = hit["issue_half"], hit["vector_half"]
        if issue is None:
            raise ValueError("RIT1 vector witness has no issue half")
        delta = 2 * elapsed(hit["vector"][0], hit["issue"][2]) - issue - slots
        if not 0 < delta < 2 * packet["budget"]:
            raise ValueError("RIT1 vector witness has inconsistent Count age")
        return delta + (vector == 1), delta + (vector != 0)

    first, end = r["clean"]
    pcs = [r["sample"], first, end, r["update"], r["store"], r["wait_return"], r["local_access"]]
    if (any(pc & 3 for pc in pcs) or pcs != sorted(set(pcs))
            or not packet["poll_pc"][0] <= pcs[0] < pcs[-1] < packet["poll_pc"][1]):
        raise ValueError("RIT1 vector wait region changed")
    for hot, hit in enumerate(r["local"]):
        if (not setup(hit, hot) or not tag(hit["after"][0], 0x180)
                or not tag(hit["after"][1], 0x41c0) or hit["epc"] != r["local_access"]
                or hit["cause"] & 0x8000007c != 0x5c or hit["status"] & 0x00400006 != 2
                or hit["returned"] & 13 != 1 or interval(hit, 3) != r["local_cycles"][hot]):
            raise ValueError("RIT1 local Watch failed tag, return or phase guards")
    if r["local_cycles"][0][0] <= r["local_cycles"][1][1]:
        raise ValueError("RIT1 local cold vector does not follow the primed vector")
    pc = reset["error_epc"]
    trap = packet["reset_watch"]["trap"]
    hot = packet["profile"] not in FIRST_RESOURCE_CASES and packet["profile"] not in WARM_DMA_CASES and packet["profile"] & 1
    if (not setup(reset, hot) or pc != packet["error_epc"]
            or pc & 3 or not packet["poll_pc"][0] <= pc < packet["poll_pc"][1]
            or not tag(reset["after"][0], 0x180) or not tag(reset["after"][1], 0x41c0)
            or reset["vector"][0] != trap["first_count"] or reset["cause"] != trap["cause"]
            or reset["epc"] != trap["epc"] or reset["status"] != trap["status"]):
        raise ValueError("RIT1 Reset Watch does not match the armed aperture")
    limits = pcs[:5] + [r["store"] + 4, r["wait_return"]]
    region = next((k for k, limit in enumerate(limits) if pc < limit), 0)
    if r["region"] != region:
        raise ValueError("RIT1 ErrorEPC region differs")
    if region == 2:
        slots = (pc - r["sample"]) // 4 - 6
        if (pc & 3 or slots != r["slots"] or r["reset_cycles"] != interval(reset, slots)
                or reset["committed"] != packet["retained"]["latest_checkpoint"]
                or elapsed(reset["issue"][0], reset["committed"]) >= 2 * packet["period"]):
            raise ValueError("RIT1 clean restart has no intact issue or checkpoint anchor")
    elif r["slots"] or any(r["reset_cycles"]):
        raise ValueError("RIT1 classified an ambiguous restart as timed")


def check_divider(packet):
    divider = packet["serial_divider"]
    candidates = divider["watch_ram"]["candidates"]
    if not candidates:
        raise ValueError("RIT1 first RAM read has no usable Watch-relative issue stamp")
    if not any(c["passes"] for c in candidates):
        raise ValueError("RIT1 first RAM read closes before the Watch-relative recovery bound")
    first_read = packet.get("first_read")
    resource = packet.get("first_resource")
    reverse = first_read is None and resource is None and packet["profile"] & 2
    if resource is not None and any(resource[k]["target"] != resource["target"] or resource[k]["runway_clocks"] != 13
                                    for k in ("pre", "early")):
        raise ValueError("RIT1 resource visitor misses the selected target or cached runway")
    if first_read is not None and first_read["runway_clocks"] != 13 + first_read["extra_clocks"]:
        raise ValueError("RIT1 first-read delay misses its cached runway")
    def check_recovery(witness):
        close, = witness["inferred_restart_to_grid_close"]
        issue, = witness["inferred_restart_to_issue"]
        if close < FIRST_READ_RELEASE or (issue <= FIRST_READ_RELEASE - FIRST_READ_EARLY_LEAD
                                          and close != FIRST_READ_RELEASE):
            raise ValueError("RIT1 first read misses the warm recovery edge")

    if first_read is not None and first_read["restart_residue"] is not None:
        if first_read["restart_residue"] not in first_read["common_grid"]:
            raise ValueError("RIT1 first-read trains do not share the clean restart grid")
        check_recovery(first_read)
    if resource is not None and resource["restart_residue"] is not None:
        ram_first = resource["target"] == 0xBFC007C0
        ram = resource["first"] if ram_first else resource["following_ram"]
        if max(ram["inferred_restart_to_close"]) <= FIRST_READ_RELEASE - SERIAL_PERIOD:
            raise ValueError("RIT1 PIF RAM returns on an earlier recovery period")
        if not ram_first:
            fast = resource["first"]
            issue, = fast["inferred_restart_to_issue"]
            if (issue <= FIRST_READ_RELEASE - FIRST_RESOURCE_FAST_LEAD
                    and min(fast["inferred_restart_to_close"]) >= FIRST_READ_RELEASE):
                raise ValueError("RIT1 ROM-address or MI read waits for the RAM recovery edge")
    epoch = divider["epoch"]
    for trace, mask in zip((divider["pre"], divider["early"]), divider["masks"], strict=True):
        if (trace["done"] != DIVIDER_READS or (trace["pre_si"] | trace["post_si"]) & 3
                or (trace["pre_si"] ^ trace["post_si"]) & 0x1008
                or (trace["pre_mi"] ^ trace["post_mi"]) & 2):
            raise ValueError("RIT1 divider trace has incomplete reads or changed SI state")
        anchor = trace["cuts"][0]["close"][0]
        previous = trace["quiet_start"]
        possible = set(range(6))
        for i, cut in enumerate(trace["cuts"]):
            low = divider_phase(cut["close"][0], 0, epoch)
            half = cut["return_half"]
            ram = i or resource is None or resource["target"] == 0xBFC007C0
            if ram:
                possible &= {low, (low + 1) % 6} if half is None else {(low + half) % 6}
            delay = first_read["extra_clocks"] // 2 if first_read and trace is divider["early"] and not i else 0
            quiet = 8192
            if resource is not None:
                if i == 1:
                    quiet = 4096
                if not i and trace is divider["early"]:
                    quiet = resource["early_gap_count"]
            if (cut["issue_half"] is None or not quiet <= elapsed(cut["open"][0], previous) - delay <= quiet + 256
                    or not (16 if ram else 0) <= elapsed(cut["close"][0], cut["open"][2]) <= 65536
                    or not 0 < elapsed(cut["close"][1], cut["close"][0]) < elapsed(cut["close"][2], cut["close"][0]) < 8192
                    or i and divider_phase(cut["open"][0], cut["issue_half"], anchor) != (6-i if reverse else i-1)):
                raise ValueError("RIT1 divider trace has a missing realized issue phase")
            previous = cut["close"][0]
        if (not possible and resource is None) or mask != sum(1 << v for v in possible):
            raise ValueError("RIT1 divider close phases have no matching grid")
    pre_last = divider["pre"]["cuts"][-1]["close"][2]
    early_start = divider["early"]["quiet_start"]
    early_last = divider["early"]["cuts"][-1]["close"][2]
    budget = packet["budget"]
    if (elapsed(packet["reset_watch"]["armed"], pre_last) >= budget
            or elapsed(early_start, packet["reset_watch"]["trap"]["first_count"]) >= budget
            or elapsed(packet["ipl3"]["first"], early_last) >= budget
            or elapsed(early_start, epoch) >= 2 * budget):
        raise ValueError("RIT1 divider trace lies outside the original Count epoch")


def check_warm_dma(packet):
    report = packet["warm_dma"]
    for trace, gap in ((report["pre"], 12288), (report["early"], WARM_DMA_CASES[packet["profile"]])):
        pre, first, pending, edge, partial, complete = (trace[k] for k in
            ("pre", "first", "last_pending", "edge", "last_partial", "complete"))
        if (trace["done"] != 1 or pre["si"] & 0x100b or pre["mi"] & 2 or not first["si"] & 1
                or trace["ready"]["si"] & 0x100b or trace["ready"]["mi"] & 2
                or not pending["si"] & 3 or pending["mi"] & 2
                or edge["si"] & 3 and not edge["mi"] & 2
                or complete["si"] & 0x100b != 0x1000 or not complete["mi"] & 2):
            raise ValueError("RIT1 warm RD64B did not make an independent busy/IRQ transition")
        if (trace["guards"] != (0x5d4bca71, 0xa2b4358e) or trace["dram_restored"] != trace["dram_old"]
                or trace["ack_si"] & 0x100b or trace["ack_mi"] & 2):
            raise ValueError("RIT1 warm RD64B failed its destination or restoration guard")
        offer = trace["offer"][0]
        if any(not elapsed(p["between"], p["before"]) <= elapsed(p["after"], p["before"])
                   or elapsed(p["after"], offer) >= WARM_DMA_TIMEOUT
                   for p in (first, pending, edge, partial, complete)):
            raise ValueError("RIT1 warm RD64B status reads lack valid Count brackets")
        ready = trace["ready"]
        if (trace["gap"] != gap or elapsed(ready["before"], pre["after"]) < gap
                or elapsed(offer, pre["after"]) > gap + 256
                or not elapsed(ready["between"], ready["before"]) <= elapsed(ready["after"], ready["before"])
                or elapsed(ready["after"], pre["after"]) >= WARM_DMA_TIMEOUT
                or elapsed(offer, ready["after"]) >= 256
                or count_half(trace["offer"]) is None
                or elapsed(trace["offer_after"], trace["offer"][2]) >= WARM_DMA_TIMEOUT
                or elapsed(first["before"], trace["offer_after"]) >= WARM_DMA_TIMEOUT
                or elapsed(edge["before"], pending["after"]) >= WARM_DMA_TIMEOUT
                or elapsed(complete["before"], partial["after"]) >= WARM_DMA_TIMEOUT
                or count_half(trace["ram_open"]) is None
                or not 4096 <= elapsed(trace["ram_open"][0], complete["after"]) < 5120
                or elapsed(trace["ram_close"][0], trace["ram_open"][2]) >= WARM_DMA_TIMEOUT
                or not elapsed(trace["ram_close"][1], trace["ram_close"][0])
                       <= elapsed(trace["ram_close"][2], trace["ram_close"][0]) < 4096):
            raise ValueError("RIT1 warm RD64B misses the programmed aperture or subsequent RAM cut")
    if (elapsed(packet["reset_watch"]["armed"], report["pre"]["ram_close"][2]) >= packet["budget"]
            or elapsed(report["early"]["pre"]["before"], packet["vector_residency"]["reset"]["vector"][0]) >= packet["budget"]
            or elapsed(packet["ipl3"]["first"], report["early"]["ram_close"][2]) >= packet["budget"]):
        raise ValueError("RIT1 warm RD64B leaves the original reset Count epoch")
    if not report["timing_grade"]["passes"]:
        raise ValueError("RIT1 warm RD64B cannot fit the settled service and warm release window")


def check_entry(packet):
    entry = packet["entry"]
    watch, next_epc = ENTRY_CASES[packet["profile"]]
    first = packet["reset_watch"]["trap"]["first_count"]
    following = entry["next"]
    body = elapsed(entry["leave"], first)
    next_age = elapsed(following["first_count"], first)
    to_ipl3 = elapsed(packet["ipl3"]["first"], first)
    if (entry["error_epc"] != packet["error_epc"] or entry["next_watch"] != watch
            or entry["hits"] != 1 + bool(watch) or not 0 < body < to_ipl3 < packet["budget"]
            or entry["tap"] != (following["first_count"] if watch else first)):
        raise ValueError("RIT1 entry timing layout or first handler guard")
    if watch and (entry["tail_watch"] or following["epc"] != next_epc
                  or following["cause"] & 0x8000007c != 0x5c or following["status"] & 0x00400006 != 2
                  or not body < next_age < elapsed(following["leave"], first) < to_ipl3):
        raise ValueError("RIT1 rearmed entry Watch failed a guard")
    check_entry_observation(packet, entry, first)


def check_retrap(packet):
    r = packet["retrap"]
    hits = r["hits"]
    options = packet["profile"] - RETRAP_CASES.start
    busy = options & 4
    cached = options & 2
    terminal_epc, terminal_watch = (0xbfc00038, 0x0404001a) if busy else (0xbfc00030, 0x04040011)
    if (r["count"] != RETRAP_HITS or r["error"] or r["options"] != options
            or r["terminal_epc"] != terminal_epc or r["terminal_watchlo"] != terminal_watch
            or r["alias"] != (0x801a0a80 if cached else 0xa01a0a80)
            or r["eret"] != r["runway_end"] + 20):
        raise ValueError("RIT1 retrap trace header or exit geometry differs")
    first = hits[0]
    if (tuple(first[k] for k in ("entry", "cause", "epc", "status"))
            != tuple(packet["reset_watch"]["trap"][k] for k in ("first_count", "cause", "epc", "status"))
            or r["first_leave"] != first["leave"]):
        raise ValueError("RIT1 retrap first hit does not match the original vector latch")
    span = elapsed(packet["ipl3"]["first"], first["entry"])
    for i, hit in enumerate(hits):
        pad = (7-i if options & 1 else i-1) if 1 <= i <= 7 else 0
        epc = terminal_epc if i == 9 else 0xbfc00018
        rearm = (terminal_watch if i == 8 else 0) if i >= 8 else 0x04040012
        if (hit["epc"] != epc or hit["cause"] & 0x8000007c != 0x5c
                or hit["status"] & 0x00400006 != 2 or hit["error_epc"] != packet["error_epc"]
                or hit["watchlo"] != rearm or hit["pad"] != pad
                or hit["close_pc"] != r["runway_end"] - 4 * pad or (i and hit["phase_half"] is None)
                or not (0 < elapsed(hit["phase_a"], hit["entry"]) < elapsed(hit["phase_b"], hit["entry"])
                        < elapsed(hit["phase_c"], hit["entry"]) < hit["body_count"] < span)
                or not 0 < hit["leave_to_next_count"] < span
                or i < 9 and hit["backing"] != (0x7ac52196 if i and cached else hit["leave"])
                or i <= 8 and (hit["live"], hit["committed"]) != (first["live"], first["committed"])):
            raise ValueError(f"RIT1 retrap hit {i} failed a Watch, phase or publication guard")
        if 1 <= i <= 7:
            next_entry = hits[i+1]["entry"]
            if (elapsed(next_entry, hits[1]["entry"]) % 3
                    or cached and not 358 <= hit["leave_to_next_count"] <= 361):
                raise ValueError(f"RIT1 retrap hit {i} left the measured return grid")
    check_entry_observation(packet, r["first_observation"], first["entry"])


def check_entry_observation(packet, entry, first):
    pcs = [entry[k] for k in ("sample_pc", "update_pc", "store_pc", "update_end")]
    if (pcs != sorted(set(pcs)) or any(pc & 3 for pc in pcs)
            or not packet["poll_pc"][0] <= pcs[0] < pcs[-1] <= packet["poll_pc"][1]):
        raise ValueError("RIT1 entry timing layout or restart region changed")
    retained = packet["retained"]
    latest = retained["latest_checkpoint"]
    expected = ("no-anchor", 0, 0)
    if latest is not None and elapsed(first, latest) < packet["budget"]:
        expected = ("checkpoint", latest, elapsed(first, latest))
        committed = entry["committed"]
        live = entry["live"]
        intact = any(c == committed and inv == (c ^ MASK) and elapsed(c, retained["positive"]) < packet["budget"]
                     for c, inv in retained["checkpoint_words"])
        if (intact and elapsed(live, latest) <= elapsed(first, latest)
                and elapsed(live, committed) < packet["budget"]):
            age = elapsed(first, live)
            expected = ("transition", live, age)
            if (entry["sample_pc"] + 12 <= entry["error_epc"] < entry["update_pc"]
                    and not entry["error_epc"] & 3 and 16 <= elapsed(live, committed) < packet["period"] and age >= 7):
                expected = ("register-only", live, 7)
    if (entry["aperture"], entry["anchor"], entry["age_limit"]) != expected:
        raise ValueError("RIT1 wait-loop chronology and retained Count records disagree")


def check_reply(packet):
    reply = packet["reply"]
    (watchlo, epc), hits, dwell = REPLY_CASES[packet["profile"]]
    watch = packet["reset_watch"]
    first = packet["ipl3"]["first"]
    if (reply["hits"] != hits or reply["final_watchlo"] or reply["initial_watchlo"] != REPLY_TAIL[0]
            or watch["vector"] != 0x80000180 or watch["target"] != watchlo & ~7 or not watch["disarmed"]
            or not packet["flags"] & 3 or not packet["flags"] & 4):
        raise ValueError("RIT1 PIF Watch did not confirm the expected sequence and disarm")
    expected = [REPLY_TAIL[1], REPLY_STORE[1], REPLY_RELAY[1]][:hits - 1] + [epc]
    for i, hit in enumerate(reply["stages"]):
        nxt = reply["stages"][i + 1]["entry"] if i + 1 < hits else first
        if (hit["epc"] != expected[i] or hit["cause"] & 0x8000007c != 0x5c
                or hit["status"] & 0x00400006 != 2
                or not 0 < elapsed(hit["leave"], hit["entry"]) < elapsed(nxt, hit["entry"])
                    <= elapsed(first, hit["entry"])):
            raise ValueError("RIT1 PIF Watch EPC, cause, or chronology failed")
    if dwell is not None:
        entry = reply["stages"][-1]["entry"]
        if (reply["wait"] < dwell or
                not elapsed(reply["wait_open"], entry) < elapsed(reply["wait_close"], entry)
                    < elapsed(reply["stages"][-1]["leave"], entry)):
            raise ValueError("RIT1 PIF Watch dwell failed a guard")


def check_phase(packet):
    phase = packet["phase"]
    expected = [REPLY_TAIL[1]]
    if phase["anchored"]:
        expected += [0xa40015c8, 0xa40015d0]
    expected += [REPLY_STORE[1], REPLY_READ[1]]
    check_phase_hits(packet, phase, expected, REPLY_READ[0])
    if phase["store_body"] < phase["store_target"] or phase["read_body"] < phase["read_target"]:
        raise ValueError("RIT1 phase handler deadline failed")
    if phase["anchored"] and (phase["early_read_body"] < phase["early_read_target"]
                              or phase["proxy_body"] < phase["proxy_target"]):
        raise ValueError("RIT1 turnaround handler deadline failed")


def check_pair(packet):
    pair = packet["pair"]
    expected = [REPLY_TAIL[1]]
    if pair["anchored"]:
        expected += [0xa40015c8, 0xa40015d0]
    deadline = pair["command_deadline"]
    if deadline is not None:
        expected.append(REPLY_STORE[1])
    expected.append(RELOCATION[1])
    check_phase_hits(packet, pair, expected, RELOCATION[0])
    if deadline is not None and pair["command_body"] < deadline:
        raise ValueError("RIT1 command handler deadline failed")


def check_tail_grid(packet):
    grid = packet["tail_grid"]
    plan, final_watchlo = tail_grid_plan(packet["profile"])
    expected = [epc for epc, _ in plan]
    check_phase_hits(packet, grid, expected, final_watchlo)
    for hit, (_, deadline) in zip(grid["stages"], plan):
        if hit["body_count"] < deadline:
            raise ValueError("RIT1 warm serial grid handler deadline failed")
    epoch, warm = grid["epoch"], grid["warm"]
    first = packet["ipl3"]["first"]
    before = packet["ipl3"]["before_count_reset"]
    if (not 0xa4000040 <= epoch["epc"] < 0xa4001000 or epoch["cause"] & 0x8000007c != 0x5c
            or epoch["status"] & 0x00400006 != 2
            or not elapsed(epoch["entry"], first) < elapsed(warm["start"], first)
                < elapsed(warm["release"], first) < elapsed(epoch["leave"], first)
                < elapsed(before, first) < packet["budget"]):
        raise ValueError("RIT1 serial witness did not run between first IPL3 and the Count reset")
    for train in (warm, grid["settled"]):
        ages = [elapsed(close[0], train["start"]) for close in train["closes"]]
        if not (0 < ages[0] and ages == sorted(set(ages))
                and ages[-1] < elapsed(train["release"], train["start"]) < packet["budget"]):
            raise ValueError("RIT1 serial witness did not complete in order")


def check_timer_train(packet):
    case = packet["timer_train"]
    plan, watchlo = tail_grid_plan(packet["profile"])
    check_phase_hits(packet, case, [epc for epc, _ in plan], watchlo)
    epoch, warm = case["epoch"], case["warm"]
    first = packet["ipl3"]["first"]
    before = packet["ipl3"]["before_count_reset"]
    if (case["port"] != 0xbfc007c0 or case["settled_encoding"] not in (0, int(packet["profile"] in TIMER_ORIGIN_IDLE and not case["sham"]))
            or not 0x801a1400 <= case["lw_pc"] < 0x801a2400
            or epoch["epc"] != 0xa40000f8 or epoch["cause"] & 0x8000007c != 0x5c
            or epoch["status"] & 0x00400006 != 2
            or not elapsed(epoch["entry"], first) < elapsed(warm["start"], first)
                < elapsed(warm["release"], first) < elapsed(epoch["leave"], first)
                < elapsed(before, first) < packet["budget"]):
        raise ValueError("RIT1 long MODE-clear Watch or chronology failed")
    if "last_store_origin" in case:
        origin = case["last_store_origin"]
        if not 6 <= origin["actual_start_to_offer_count"] - origin["programmed_idle_count"] <= 16:
            raise ValueError("RIT1 first offer did not realize the selected idle")
    warm_release = 327680 if packet["profile"] in TIMER_CARRY_IDLE else 196608
    for t, release in ((warm, warm_release), (case["settled"], 196608)):
        offer_limit = 96 if t["settled_grid"] else 64
        skew = 3 if t["settled_grid"] else 0
        if (t["reads"] != 96 or t["errors"] or not release <= t["release_age"] <= release + 8
                or not 0 < t["min_offer_count"] <= t["max_offer_count"] <= offer_limit
                or not 0 < elapsed(t["first_offer"], t["start"]) < elapsed(t["closes"][0][0], t["start"])
                or not 0 < t["min_gap_cpu"] <= t["max_gap_cpu"]
                or any(half is None for half in t["halves"])):
            raise ValueError("RIT1 long MODE-clear trace guards failed")
        if case["sham"]:
            if t["max_gap_cpu"] > 2 * t["max_offer_count"] + 16:
                raise ValueError("RIT1 annulled control contains an unexpected wait")
        elif (t["min_gap_cpu"] + 2 * skew < t["floor_words"] * 96 or
              any((phase - t["close_cpu_mod96"][0] + skew) % 96 > 2 * skew for phase in t["close_cpu_mod96"])):
            raise ValueError("RIT1 long MODE-clear serial floor or grid failed")
        if t["gap_words"] is not None:
            sums = [96 * sum(t["gap_words"][:j]) for j in TIMER_TAPS[1:]]
            if any(abs(model - tap_clocks(t["closes"][0], close)) > skew for model, close in zip(sums, t["closes"][1:])):
                raise ValueError("RIT1 long MODE-clear gap vector disagrees with checkpoint sums")


def check_split(packet):
    split = packet["split"]
    _, final_watchlo, final_epc, prefixed = SPLIT_CASES[packet["profile"]]
    expected = (0xbfc00018, 0xa40010c0, final_epc) if prefixed else (0xa40010c0, final_epc)
    first_watchlo = 0x04040012 if prefixed else 0x0410000a
    check_phase_hits(packet, split, expected, final_watchlo, initial_watchlo=first_watchlo)
    trap = packet["reset_watch"]["trap"]
    last = split["stages"][-1]
    if any(trap[key] != last[key] for key in ("cause", "status", "epc")) or trap["first_count"] != last["entry"]:
        raise ValueError("RIT1 final split trap disagrees with the packet header")
    if prefixed:
        count = split["sp_count"]
        if count["error_epc"] != packet["error_epc"]:
            raise ValueError("RIT1 SP prefix restart EPC changed")
        check_entry_observation(packet, count, split["stages"][0]["entry"])


def check_bank(packet):
    anchor = packet["bank_anchor"]
    for hit, cut in zip(packet["split"]["stages"], anchor["cuts"], strict=True):
        entry = hit["entry"]
        span = elapsed(hit["leave"], entry)
        if cut["name"] == "terminal" and span < BANK_DRAIN:
            raise ValueError("RIT1 terminal fixed drain ended early")
        if cut["source"] == 0:
            continue
        points = [elapsed(edge[k], entry) for edge in (cut["first"], cut["last"]) for k in ("lo", "hi")]
        lines = cut["elapsed_lines"]
        if (cut["source"] not in (1, 2) or not cut["max_interval_count"]
                or lines and not BANK_INTERVALS <= lines <= 2 * BANK_INTERVALS
                or not 0 <= points[0] < points[1] < points[2] < points[3] < span):
            raise ValueError("RIT1 BANK edges are outside their Watch")
        if "train" in cut:
            check_bank_train(cut, packet["retained"]["nonce"])
    if anchor["cuts"][0]["source"] and anchor["launch_age_count"][0] < anchor["requested_age"]:
        raise ValueError("RIT1 launched before the programmed BANK age")


def check_bank_train(cut, nonce):
    train = cut["train"]
    rows = train["edges"]
    if (train["nonce"] != nonce or train["count"] != BANK_INTERVALS + 1
            or train["flags"] & (3 if cut["source"] == 1 else 1)):
        raise ValueError("RIT1 BANK train did not retain every complete read bracket")
    for edge, row in (("first", rows[0]), ("last", rows[-1])):
        if cut[edge] != dict(lo=row["old_open"], hi=row["new_close"], value=row["value"]):
            raise ValueError("RIT1 BANK train endpoints disagree with the anchor")
    if (rows[0]["close_step"] or rows[0]["lines"]
            or max(row["close_step"] for row in rows) != cut["max_interval_count"]
            or cut["elapsed_lines"] and sum(row["lines"] for row in rows) != cut["elapsed_lines"]):
        raise ValueError("RIT1 BANK train lost a gap or line ordinal")
    old = None
    for row in rows:
        close = row["new_close"]
        if (not 0 < elapsed(close, row["new_open"]) <= elapsed(close, row["old_close"])
                        < elapsed(close, row["old_open"]) <= 255
                or old is not None and row["close_step"] <= elapsed(close, row["old_open"])
                or old is not None and cut["source"] == 1 and row["old_value"] != old):
            raise ValueError("RIT1 BANK train read chronology or raw alternation failed")
        old = row["value"]


def check_phase_hits(packet, phase, expected, final_watchlo, initial_watchlo=REPLY_TAIL[0]):
    stages = phase["stages"]
    watch = packet["reset_watch"]
    first = packet["ipl3"]["first"]
    if (phase["hits"] != len(expected) or phase.get("initial_watchlo", phase.get("tail_watchlo")) != initial_watchlo
            or phase["instructions_before_eret"] != 4 or watch["vector"] != 0x80000180
            or watch["target"] != final_watchlo & ~7 or not watch["disarmed"]
            or not packet["flags"] & 3 or not packet["flags"] & 4):
        raise ValueError("RIT1 phase Watch did not confirm the expected sequence and disarm")
    for i, (hit, epc) in enumerate(zip(stages, expected)):
        nxt = stages[i + 1]["entry"] if i + 1 < len(stages) else first
        if (hit["epc"] != epc or hit["cause"] & 0x8000007c != 0x5c
                or hit["status"] & 0x00400006 != 2
                or not 0 < elapsed(hit["leave"], hit["entry"]) < elapsed(nxt, hit["entry"])
                    <= elapsed(first, hit["entry"])):
            raise ValueError("RIT1 phase Watch EPC, cause, or chronology failed")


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
