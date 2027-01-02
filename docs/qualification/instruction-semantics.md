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

## Upper address bits in 32-bit privilege modes

Implementation `c6c2e45e` on main `867d8af5` adds exact Default rows
2244–2246. The qualified default build requires 4 MiB RAM and uses RDK
`db6698d2dcf744353053bdfde152761b6e0e3275` and has SHA-256
`8830e13fa5ae0bb81290d47c62a13be32e72700868c055f22d92a289ede26b89`.
It was built before the implementation commit, so its displayed revision
is the base. The retained source file and patch identify its exact inputs;
the implementation commit contains the same code. Later documentation
changes do not alter the tests.

Each row passes its own independent cold scope on the original NTSC N64
with Expansion Pak, direct SummerCart64 boot, four neutral responders,
the standard 900-cycle identified-read receiver and an isolated 4 Kbit
EEPROM seed. Each lease verifies the receiver and boot flags and ends
with console power off and neutral-controller restoration.

| ID | Retained arms | ROM comparisons | Cold result |
| --- | ---: | ---: | --- |
| 2244 | 56 | 649 | MATCH |
| 2245 | 32 | 1,009 | MATCH |
| 2246 | 8 | 8,369 | MATCH |

All raw PVB1 packets are complete and have zero failed comparisons,
including the shared CP0/TLB cleanup readbacks. The first row confirms
canonical-low matching for user32 and reserved KSU=3, versus retained
region and implemented VPN bits in kernel/supervisor32. The second
distinguishes BadVAddr's retained upper bits from the canonical VPN
fields. The third executes both noncanonical targets through cached and
uncached mappings with KX clear and set and checks every code-page word.

A fourth independent boot runs
`2244, 2245, 2246, 2243, 1700, 2260, 2341, 2246, 2245, 2244`.
Every selected row reports MATCH. The new rows again pass all comparisons
on both visits, including after the existing privilege, TLB, reverse-endian
and code-publication fixtures. Both visits retain complete raw captures.
USB command-to-test-end times, including dispatch and overlay work, are:

| ID | First visit | Reordered visit |
| --- | ---: | ---: |
| 2244 | 28.923 ms | 30.171 ms |
| 2245 | 26.775 ms | 31.341 ms |
| 2246 | 31.652 ms | 32.552 ms |

Each independent case fits the 200 ms Default budget. These times establish
eligibility; the rows score exact functional results, not timing bands.
No statistical acceptance or retry-until-pass rule is used.

The host suite passes 198 tests with ten optional skips. The implementation
commit builds independently and the generated test index passes its check.
Archive `cpu-privilege-bits-8830e13fa5ae` retains the ROM and ELF, selected
scope ROMs, raw/mailbox packets, complete reports, firmware/setup receipts,
source and commit bundle, and build/host logs. Full-suite qualification and
merging are delegated to the shared merge queue.
## Cause.CE lifetime

[#4083 CCE1](../instruction-semantics.md#causece-lifetime) passed
all 96 visits and 3,180 checks per run on two reciprocal direct
SummerCart64 boots. Default uses the same coverage and passed its
unselected USB preflight in 47.58 ms.

Both unit numbers survive ERET, integer execution, an enabled COP1
transfer and attempts to write Cause.CE. A second coprocessor-unusable
exception replaces the previous number. BREAK and SYSCALL clear CE
in these controlled visits. The scorer rejects an ERET or integer
clear in 72 visits, a CE update on an enabled COP1 transfer in 36,
and a writable CE field in 48. It rejects failure to re-latch at
the second coprocessor-unusable exception or SYSCALL in 24 visits
each. EPC, BD, exception order and all return markers also grade
exactly. Incoming CE is recorded, and the no-fault path compares
later samples with its actual opening bits.

The a907, m910 and m926 builds match the controlled transitions.
Both console boots have incoming Cause zero. Ares has incoming
`0x80000000` (BD set, CE0), and both Mupen builds have incoming
`0x10000000` (CE1). These differences precede the first controlled
instruction. The test leaves their boot or pre-test origin open.

The scope archive is indexed by
`cause-ce-return-lifetime-3240d1573178-scoped`.

### Timer interrupt CE attribution

The same COP1 and COP2 faults seed CE1 and CE2 before the timer test.
The guest reads Cause before delivery, after vector entry, after the
Compare ACK under EXL and after ERET. Both seeds persist in the masked
controls. Once admitted, IP7 records CE0 after an integer instruction
and CE1 after an enabled MFC1. In both alternating orders, the recorded
CE follows the word immediately before EPC. The captured register marker
agrees with that retired prefix. The observation concerns straight-line
timer entry with these opcodes. It leaves other interrupt sources and
branch delay slots open.

The original #4186–4189 frames provide an independent prior comparison.
The console and ares a101 recorded CE0 on all 882 timer entries. Mupen
m101 recorded CE1 on that same set. Those scopes do not score CE. The
new in-ROM checks score CE independently of the Count aperture.

The final ROM passed all 64 timer visits in each reciprocal profile
and all 24 Default timer visits on two independent direct SC64 boots.
The Default USB dispatch completed in 47.505 ms. Each expanded profile
observed both Count halves and 19–29 CPU clocks from opening to the
vector Count tap. The C replay rejects CE from the opcode at EPC in
24 active mixed visits in each expanded profile and eight in Default.
[Raw packets and scorer replays](</Volumes/TAS-Mini External/Accu64Validation/runs/interrupt-ce-attribution-3c11e8da6963-scoped/README.md>)
