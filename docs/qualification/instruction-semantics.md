# Instruction and short-DMA matrices

[Qualification overview](../qualification.md) · [Coverage and reproduction](../instruction-semantics.md)

## Consecutive conditional stores

[1644](../instruction-semantics.md#consecutive-conditional-stores)
passed 767 comparisons in a cold scope on original NTSC hardware.
All 20 arms succeeded on the first SC or SCD. The second succeeded
at both destinations in the adjacent, intervening SW and BREAK/JR
cases. It failed after ERET with or without BREAK. LLAddr continued
to identify the original line even when the second store succeeded
64 bytes away.

Separate cold scopes of [1533 and 1590](../cpu.md#mi-sp-transition-around-jr-with-sc-in-its-delay-slot)
passed the transition checks over 892 and 680 visits respectively.
Every seed SC returned 1. The mapped SC after ERET returned 0 and
preserved `778899AA` without a fresh LL, or returned 1 and stored
`00005A21` with a fresh LL.

Candidate `5c1af2d4` on main `7b2ff6aa` passed cold Default and same-boot
warm ALL on an NTSC N64 with an Expansion Pak, direct SummerCart64 boot,
four neutral controllers and an isolated 4 Kbit EEPROM seed. Each batch
had 1,508 rows with 258 expected skips, zero failures and zero unexpected
skips. All 1,507 inherited verdicts matched the corresponding main receipt.
In the cold report, 2482 and 2486 selected 27 clocks instead of 28 from
their observed STATUS phase. Both matched their exact phase predictions.
All 198 host tests passed.

The tested ROM SHA-256 is
`55309cb9ebd6a8bf292705e402c511967d834fc4828594d1d6806bfd2031482a`.
The archive under `Accu64Validation/runs/` keyed by that hash retains the
ROM, scope packets, console reports and per-generation comparison.
The 1644 SEM1 packet SHA-256 is
`e4c54ca23593eade8e66fe6d8d500b383a860312c47777bc9d717971c705d67a`.

## Integrated candidate

The candidate is based on `b5de9966` with libdragon `e356bf3f56f7`, the
default 4 MiB RAM configuration, and an empty `ACCU64_SKIP_TESTS` list. Its ROM
SHA-256 is
`c033d8655865b3b2a9b6d6be649f78132aaa2c94298b7446085fc08b1a2c94ae`.
The source snapshot and diff are retained with the binary.
The committed implementation is `584b881a`. Its packaging is checked against
the qualified ELF across all 81 loaded and overlay sections: only the seven
displayed revision characters differ. Boot code, cartridge layout, symbols,
assets, overlays and scope record remain identical. The recorded cold/warm
runs are reused under the runbook's displayed-revision-only exception.

Original NTSC hardware used an Expansion Pak, direct SummerCart64 boot,
four neutral controller responders, and an isolated 4 Kbit EEPROM seed.
Cold Default and same-boot warm `ALL` each completed 1,205 rows with
979 passes, zero failures and 226 expected skips. Each has 530 Exact matches,
208 in-range timings (including 63 overlapping Exact/Timing rows),
303 observations and one expected fault. All 115 new rows report `MATCH`
in both batches. The clean final gate skipped booting the prepared main
control under the runbook rule.

The host suite ran 131 tests successfully with seven optional skips. Both
integer fixture generators reproduce their checked-in data. The default
build, linked prefill-capacity check, and whitespace checks pass.

## Silicon controls

All advertised functional checks are scored by the ROM. Each new row also
retains a comparison count and the first full-width failure witness in its
`SEMANTIC` record and `SEM1` packet. Cleanup readbacks contribute to the same
verdict.

* Context and XContext share PTE-base storage. Writes to either supply the
  same 41 base bits; XContext readback exposes the upper 31. Both write orders
  and mixed high/low bit patterns are checked. Restoring XContext before
  Context preserves the extra low Context base bits. Read-only VPN fields
  retain the last fault address.
* SHV takes zero for the source byte beyond element 15. The original wrapping
  model produced 146 mismatches in scoped, cold and warm runs. The final matrix
  toggles every vector's byte-0 high bit and retains a non-wrapping carry
  control. All 1,024 arms pass, including complete vector and DMEM readback.
* CTC2 selectors congruent to 3 preserve the canonical flags. CFC2 at those
  selectors returns the previous 16-bit control-bus transfer, sign extended.
  Immediate and three-instruction-gap controls pass. Reads of each canonical
  register followed by selector 3 distinguish the bus latch from a VCE alias.
* Both divider sweeps check every 16-bit input, independently of the 32-bit
  lookup-bin, exponent, sign and hidden-latch matrices.

## Complete pacing preparation

The first integration exposed a cache-preparation dependency in existing
ID 1465. Current main passed cold and warm on the same console and EEPROM
seed; the candidate failed its unchanged CPU schedule guard. A raw candidate
packet stopped after five of 32 visits. Its gap-1024 single-load visit sampled
the +384 checkpoint at Count 2359, beyond the original deadline of 2304.
An 8 KiB stack-index control retained the failure and was discarded.

ID 1465 now prefills its complete compiled trial after the final setup call
and before starting its measurement clock, on every visit. Its 3,408-byte
body fits in the 4,096-byte prefill span. The overlay generator rejects an
oversized body, split trial, separate pacing function, or invalid span; an
oversized-object negative control confirmed rejection. The scoped control
passes all functional and timing checks with the original limits. No bound
was widened.

## Retained evidence

The archive `instruction-semantics-c033d8655865` retains the final ROM and ELF,
matching main control, EEPROM seed, source snapshot and diff, build and host
logs, complete cold/warm USB reports, and the diagnostic integration binaries
and packets. Earlier failing records remain identified by their own ROMs.
The prepared main ROM has SHA-256
`5f19725306decf0992354e64af49c970cca634ab0681ddc83b849e627e1512eb`.
Its earlier matched cold and warm controls both passed all 1,090 rows.

Scoped emulator observations use ROM
`98a1beff616ecd571c70adbffc10cfb4ec45eac77209bb817fd05e424ae86189`
and the pinned local research Mupen interpreter with paraLLEl RSP. DIV-zero,
VMACF and exhaustive 16-bit VRCP pass; overflow frames, shared PTE-base writes,
SHV routing and selector-3 bus behavior differ. These observations do not
supply the ROM's expected results. The archive retains the emulator output.
