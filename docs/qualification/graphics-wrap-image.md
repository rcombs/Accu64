# Copied graphics wrap measurement

[Development approaches](../development.md#standard-ways-to-contain-a-measurement) ·
[Renderer-tail fixture](../rdp.md#signed-renderer-tail)

Qualification date: 2026-12-14.

Source `4d3867f80fc826145832033a900572ee41caf9fb` is based on main
`2feaf1b2331e63778a828f96bba9b549589c9825`, with libdragon
`e356bf3f56f7afbf7e5246329562f145965cfdfc`. The default 4 MiB build has
no build-time exclusions. Qualified ROM SHA-256:
`a86ad15c96077b9d4d48000b1b9aee65f240226ae22db2c823d72d3f45d6631e`.
An isolated build produces identical ROM bytes.

## Complete path by construction

IDs 1145 and 1151 now use a self-contained 4 KiB assembly image installed
through `accu_install_code` in the named `paced_wrap_code` scratch view.
After entry, it saves the caller's registers in named scratch state, warms
its entire code image and live data, then performs VI alignment, AI launch,
the Count epoch, all five SP release/completion events, joint DPC polling,
the MI-only renderer drain, closing timestamps and DP acknowledgement.
Every return and fault/timeout path stays in the image. It has no calls
into C and no caller-stack accesses. Tiny operations expand as assembler
macros; the larger SP poll routine uses a local relative branch and link.

The image occupies `0x801A8000–0x801A8FFF`. The private snapshot and result
use the existing `paced_wrap_work` view at `0x801FC000`; the result starts
at `0x801FC020`. The named 144-byte plan at `0x801FC680` contains input
addresses, clock-derived timeouts, live polling state and ABI register saves.
Source assertions keep its data-cache indices distinct from the samples.
C only prepares the fixture, scores the retained results and performs cleanup
outside the measurement. The raw result/export layout is unchanged.

The bespoke binary call-graph checker, its build invocation, and the old
linked placement metadata/assertion are removed. Image capacity is expressed
by its assembler extent; C source assertions pair the scratch views and ABI.
The shared producer mailbox offset and AI descriptor geometry are checked
against their source definitions. Manual object inspection found no
relocations in the image. No replacement binary validation pass was added.

## Original-console results

The original NTSC N64 uses an Expansion Pak, direct SummerCart64 boot,
four neutral controller responders and an isolated 4 Kbit EEPROM seed.
Before boot, receiver probes confirm `JY:V 1`, `JF:V 1` and
`JY:STATE 900 900 900 900`.

| Batch | MATCH | TIMING_MATCH | TIMING | OBSERVED | EXPECTED | Expected skips |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cold Default | 557 | 63 | 145 | 303 | 1 | 241 |
| Warm ALL | 557 | 63 | 145 | 303 | 1 | 241 |
| Shuffled | 558 | 62 | 145 | 303 | 1 | 241 |

All three full batches complete 1,310 rows with 1,069 passes, zero failures
and no unexpected skips. The shuffle uses `SHUFFLE OVERLAYS 224226228`.
Existing ID 1038 retains its cached functional verdict when collected first
by another observation, so the shuffled Exact total remains 620 while one
TIMING_MATCH becomes MATCH.

Three additional #1151 runs and two #1145 runs pass in the same boot.
The six fresh #1151 executions, including the full-suite visits, contain
36 trials: final-SP-to-successor brackets are +75,586…+76,531 Count and
terminal-CURRENT-to-DP brackets are +155,014…+155,369. The original
+74,000…+77,500 and +154,000…+157,500 limits are unchanged. All nine USB
generations have complete, consistent row IDs and zero issues. The clean
candidate gate skips booting the prepared main ROM. The lease ends with
console power off and neutral-controller restoration confirmed.

The initial full cold/warm/shuffled gate on main `133453c7` also passed,
using source `9f92d0e2` and ROM
`65c7a08e65ac42173e81c8eabdb8d58802294fd99a18b907f71b4b092edd22ea`.
A second full gate on main `66cae67d` also passed, using source `770b5745`
and ROM `56b0b50357ffab006e734f51d5f6e9ca442691bf9efcd7147bdbcfe49f8aecb6`.
When main advanced again with coverage-restoration code, the branch was
rebased and this full gate repeated. Both earlier gates are retained with the
final archive; the first is also in `graphics-wrap-image-65c7a08e65ac`.

Earlier scoped controls pass both rows on the assembly prototype and main.
Their 24 fresh timing trials give successor ranges +75,609…+76,476 and
+75,745…+76,599 respectively, with all drain intervals in range. A local
helper's post-capture summary pathname failed after restoration; complete
transcripts were independently checked and the original diagnostic retained.
A trailing JSON formatting error in the initial full-run helper was corrected
with its original output retained. Neither changed a ROM verdict or USB log.

Both implementation/documentation commit boundaries build independently and
pass the host suite. The final host suite runs 162 tests: 153 pass and nine
optional cases skip.

## Screenshots and evidence

The summary and results images come from warm batch 2, followed by the
`RUN 24` timing detail in batch 3, in the same boot and lease. Every native
320×240 packet and scaled 640×480 replacement matches its USB generation.
All three scaled images were visually inspected and replace the checked-in
summary, multicolor results and timing images.

Archive `graphics-wrap-image-a86ad15c9607` retains the exact ROMs/ELFs, source
snapshots and commit bundle, baseline and scoped controls, complete USB logs,
setup/receiver metadata, seed, build/host logs, screenshots and verification
receipts. Documentation-only packaging reuses these console runs after the
existing packaging comparison confirms only the displayed Git revision
changes in initialized loaded bytes. Development guidance now requires
explicit human authorization before adding or extending binary-inspection
validation passes for code shape, call graphs, symbols or timing/cache layout.
