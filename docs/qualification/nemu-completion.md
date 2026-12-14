# Remaining nemu64 instruction coverage

[Coverage and reproduction](../instruction-semantics.md)

The temporary call-graph checker described in this historical record has
since been replaced by a [self-contained copied assembly image](graphics-wrap-image.md).

Qualification date: 2026-12-14.

## Source and setup

Source `e0b29cdd88bf2e46fde10391b9c0f6bd08f01986`, rebased onto current main
`c2661bdd9f3638fa483fb785ac62ca4b8e4eb25e`, with pinned libdragon
`e356bf3f56f7afbf7e5246329562f145965cfdfc`. The default 4 MiB build uses an
empty `ACCU64_SKIP_TESTS` list. Original NTSC hardware has an Expansion Pak,
direct SummerCart64 boot, four neutral controller responders and an isolated
4 Kbit EEPROM seed. Receiver probes verify `JY:V 1`, `JF:V 1` and
`JY:STATE 900 900 900 900` before boot.

Qualified ROM SHA-256:
`5315bb3d8a2eb93a4f26ce06553f546828d72f727a326918685ece5ba09a9cc6`.
Independent builds in the working checkout and an isolated checkout produce
identical ROM bytes.

## Coverage

The additions comprise 53 default rows and 15 on-demand stress rows. They
cover reserved CPU/coprocessor decoding, unused COP0 instruction fields,
nested and mapped control flow, reverse HI/LO hazards, self-modifying code,
non-TLB CP0 state, scalar RSP instructions, COP1 register modes and twenty
previously omitted vector functions. All advertised comparisons contribute
to the ROM verdict; the host decoder is supplemental.

Cold Default and same-boot warm `ALL` each complete 1,310 rows with
1,069 passes, zero failures and 241 expected skips. All 53 new default rows
report MATCH and perform 3,392,416 scored comparisons per batch. The extra
15 skips are the new explicitly selected stress rows.

| Batch | MATCH | TIMING_MATCH | TIMING | OBSERVED | EXPECTED | Expected skips |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cold Default | 557 | 63 | 145 | 303 | 1 | 241 |
| Warm ALL | 557 | 63 | 145 | 303 | 1 | 241 |
| Shuffled | 558 | 62 | 145 | 303 | 1 | 241 |

The full `SHUFFLE OVERLAYS 224226228` batch also passes all rows with no
unexpected skips. Existing ID 1038 uses its cached functional result when
another observation collects it first, changing TIMING_MATCH to MATCH in
this ordering; the Exact total remains 620.

Each of IDs 1970–1982 explicitly runs 524,288 multiply/MAC operand pairs;
IDs 2148–2149 each run 262,144 seeded 32-bit divider inputs. All fifteen
rows report MATCH, with 44,894,785 scored comparisons including state and
cleanup checks. All 19 USB generations are complete and retain consistent
row IDs. The clean cold/warm gate skips booting the prepared current-main
control under the runbook rule. Console power-off and neutral-controller
restoration complete successfully.

## Silicon controls and corrected expectations

* A taken jump inside an outer jump's delay slot executes the first outer
  target instruction before redirecting. A relative inner branch uses the
  outer target as its PC base. Separate markers discriminate that base from
  the original branch address, and every path captures the resulting link.
* Mapped fetch crosses two virtual pages backed by noncontiguous physical
  pages. Both cached and uncached mappings pass in 32-bit and extended
  addressing, including nested transfers and complete guard-page checks.
* A store in an indirect jump's exact delay slot can leave the prefetched
  target instruction unchanged despite updated backing RAM. Direct and
  intermediate-target controls, explicit target warming, and in-guest
  uncached readback distinguish fetch state from data publication.
* Config mask probes preserve live clock, endian and cache controls while
  varying reserved and upper bits. The initial arbitrary-control inputs
  were unsuitable; corrected mask probes match original hardware.
* Count write/read and rollover checks execute from a complete self-prefilled
  scratch image, with disjoint sample storage and no memory accesses inside
  the scored four-read sequence.

Temporary full per-arm nested-flow diagnostics are retained in the bringup
archive. Production rows use the existing SEMANTIC/SEM1 diagnostics and
controller/USB export path.

## Graphics timing preparation

The first integrated landing attempt passed all new rows but failed existing
ID 1151 by +49 Count cold and +9 Count shuffled. The matching current-main
cold and warm controls passed every row. These candidate failures are
retained as failures, rather than accepted calibration samples.

The repair keeps the hot endpoint in the fixed polling workspace and groups
the complete launch, SP poll and renderer drain into an aligned, bounded
4 KiB instruction-cache range. It prefills the range before VI alignment and
the Count epoch. Explicit snapshot stores avoid hidden library copies in
live polling. A build check audits the complete call graph, preparation order
and resident helper cache indices; oversize, conflicting-helper, new-call and
late-prefill negative controls are rejected.

The scoped repair ROM `2f78a878b207e55bacae9e9d3249e750cd4194570f393afacd7fa9ebfaa33ec5`
passes 13 tail runs (78 fresh trials), plus the original #1145 ownership row.
Same-lease current-main controls pass the same selection. Successor intervals
are +75,700…+76,608 Count for the repair and +75,884…+76,930 for main;
terminal-CURRENT-to-DP intervals are +155,046…+155,372 and
+155,003…+155,349 respectively. The original +74,000…+77,500 and
+154,000…+157,500 limits remain unchanged.

The scoped and final ROMs have identical initialized sections, entry point,
symbols, overlay bytes, bootstrap and cartridge assets, apart from the
displayed revision and corresponding cartridge CRCs. The full final cold and
warm suites also pass the repaired row and every other timing bound.

An earlier bringup comparison is explicitly disqualified: its supposed main
build stopped on a stale dependency, leaving an older ROM that displayed
`16ee8648`. Its source identity was not established. The archive preserves
that failed build log and incorrect original label with a separate rejection
notice. Subsequent current-main controls use a successfully built clean
checkout and its recorded ROM hash.

## Screenshots, builds and evidence

The summary and multicolor results screenshots are captured after warm ALL,
and the timing detail after `RUN 24`, in the same candidate boot and console
lease. Native 320×240 packets and nearest-neighbor 640×480 replacements match
the corresponding USB reports. All three scaled images were visually
inspected. The summary shows batch 2, 1,069 passes and no failures; the results
image contains pages 29–42 of 131; the timing detail shows test 24 in range.
These replace all three checked-in console images, including the README pair.

Every commit boundary builds independently and passes its host suite. The
final suite runs 162 tests, with 153 passes and nine optional skips. CPU shift,
RSP divider-table and COP1 corpus generators reproduce their checked-in data.

The archive `nemu-completion-5315bb3d8a2e` retains exact ROMs and ELFs, source
snapshots and commit bundle, EEPROM seed, pinned receiver/build metadata,
complete USB/deployer transcripts, native/scaled images and packet checks,
per-commit logs, source references, rejected bringups, matched controls and
cache-layout negative-control results. Documentation/screenshot-only commits
reuse the hardware gate after a rebuilt-artifact comparison proves that only
the displayed Git revision changes among initialized loaded bytes.
