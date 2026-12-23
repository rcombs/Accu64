# VI source and state qualification

The ROM grades source pixels, coverage witnesses, VI programming, field
progress and restoration. Downstream filter appearance is an optional
local visual test. Physical screenshots are not an automated verdict or a
merge requirement.

The branch is based on main `21f1e2d9d72ce75be2e6f6a569675582d8dba2e9`,
including the landed alpha/coverage rows. The final tested unselected ROM
SHA-256 is `9f1200a1635cc4f2e5075436475ee3737ce7702d716e678f75cdc7c0ff558d62`. The frozen VI consumer and numeric decoder match the
submitted implementation byte for byte. Later changes add host capture
checks, documentation and the displayed Git revision. All commit boundaries
build with the pinned RDK/toolchain and ordinary ROM configuration.

Qualification used an original NTSC N64 with an Expansion Pak and direct
boot. Each cold scope started independently with neutral controllers.

| Default ID | Bits | AA | Cold guest ms | Default regular dispatch ms |
|---|---:|---:|---:|---|
| 2700 | 16 | 0 | 116.924 | 143.964, 151.589 |
| 2701 | 16 | 1 | 116.924 | 153.302, 152.935 |
| 2702 | 16 | 2 | 116.924 | 138.446, 151.846 |
| 2703 | 16 | 3 | 116.924 | 154.600, 152.445 |
| 2704 | 32 | 0 | 123.638 | 147.701, 159.505 |
| 2705 | 32 | 1 | 123.635 | 161.988, 158.325 |
| 2706 | 32 | 2 | 123.643 | 161.717, 158.697 |
| 2707 | 32 | 3 | 123.636 | 162.412, 144.075 |

All eight final cold scopes pass388 checks per row. Each row grades47
command submissions, three full9,632-word source comparisons, eight
coverage witnesses, VI programming/field progress and restoration. The
source comparisons aggregate exact mismatch counts; any bad word also
retains its index and values. All words and every required observation
must match. RGBA16 witnesses expose both hidden coverage bits.

The final regular sequence covers all128 short profiles: eight IDs×sixteen
flag combinations. Eight reverse Default visits make136 new-row visits.
Controls2670,2655,2668,2648,2630,2627,1100,2004 also pass, for144 successful
generations. Complete dispatch spans135.592–162.412ms across all short
profiles, safely below200ms. Every native RGB/coverage/source-state check
passes; no timing bound was changed.

Two earlier images remain in the archive. The initial160×120 chart passed
cold2704/2700 but used about202/191ms of guest execution, before dispatch
overhead. It was reduced to160×60 and full-image grading was aggregated
without dropping any pixel comparison. The compact image also adds a
visible ID/profile code. That version passed eight cold scopes and141
regular generations on the earlier main. After alpha coverage landed,
the branch was rebased and all scopes above were repeated on the final
combined main. No failing hardware observation was discarded.

Fourteen illustrative capture profiles completed 180 held fields and passed
568 in-ROM checks each. They cover every AA mode in both formats and selected
gamma, gamma-dither, divot and dither-filter settings. In each run, complete
USB framebuffer snapshots before and after scanout were byte-identical.
The paired source previews and captured video show the separation between
framebuffer contents and downstream effects. The RGBA16 mode3 output also
shows a replicate-fetch artifact despite intact source data. This is a
manual observation, not an additional automated verdict.

The example video images were corrected from 693×224 to 640×480 with
nearest-neighbor sampling. Source previews were corrected from 160×60 to
the same geometry. Captures and reproduction details are documented without
requiring any particular capture device or host topology. Refreshing these
illustrative images is optional and is not a merge gate.

The host suite passes 254 tests with fifteen optional skips. The five
Pillow capture-image tests separately pass, including all 128 identity
codes after scaling/offset, stale profiles, placeholders and invalid framing.
The capture helper checks image identity only. Fixture/index/whitespace
checks pass, and every commit boundary builds.

## Full-suite verification

Cold Default and same-boot warm ALL each completed 1,609 rows with 258
expected skips and zero failures. Every inherited outcome matched the
passing main receipt by test ID. All eight source/state rows passed both
runs. Summary/results USB screenshots matched warm generation 2; the
timing detail matched generation 3 from the same boot. These screenshots
verify reported results, not physical VI filtering.

The full-suite ROM SHA-256 was
`ffcff0f619bb5b220512b48174f7038dfab57a6d1c3a11f63d1216e1bc9f8866`,
built from `6055358e9289712b99d22e2a75f22620d2d6f03e` on the main revision
above. Subsequent changes are limited to documentation and the displayed
Git revision, so the equivalent console evidence can be reused under the
runbook. Native captures, USB packets and machine-specific setup notes remain
outside the repository; portable rescaled examples are included.

## Rebased full suite and USB screenshots

The integration ROM at `afe4e4b1901b90da616f5f21bd60085cce4f8bc4` on
`6d14d926545c5c8361389c454f28ae58a1ad6cf9` had SHA-256
`d91641479df54a6bd796a04359eaa64ea554f82ad8706aac18101f99e93c30d0`.
Cold Default and same-boot warm ALL each returned 1,624 rows
with 1,365 passes, 259 expected skips and zero failures. All eight
VI source and state tests passed. The comparison by test ID against
current main found no inherited regression.

The 320×240 framebuffer captures came from the same boot over
SummerCart64 USB. The summary and results pages 84–97
matched warm generation 2. The timing detail for #24 matched
generation 3. The published 640×480 PNGs use 2× nearest-neighbor
scaling and preserve the decoded result packets. Rebuilding the
screenshot commit with the tested display revision reproduced the
capture ROM byte for byte.

## Optional visual review

Select a capture parameter, wait for its READY marker, take a screenshot
during the hold and confirm the visible profile code. Compare AA modes,
gamma, divot and dither settings on the same output path. Inspect contrast,
edges and temporal variation; image identity checks do not grade filter
accuracy. A complete profile matrix is available for exploration but is
not required to pass the graded ROM tests or to merge them.

[Source checks, parameter contract and references](../vi-output.md) ·
[Optional visual samples paired with USB source images](../vi-output-samples.md)
