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

## On-demand capture replay

The individual [retained-band](../vi-replicate.md) and
[window](../vi-output-blanking.md) options were exercised in the normal
ROM with no build-time exclusions. Its SHA-256 was
`dc1245030d924661be900f36017ce8531bf62c071298e70c4e81f950f16f0d26`.
These were scoped console runs on an original NTSC N64 with Expansion
Pak, direct boot and neutral controllers. The full-suite results above
belong to the earlier coverage fixture.

Both boots passed the short 2700 check. All 85 on-demand runs passed
58,495 ROM checks in total. The two boots covered all photographed
patterns and a selection of sweep points. For each on-demand RUN
we matched the READY marker, result generation and RAW packet and
requested three 693×224 stills after the [OBS source crop](../vi-output-blanking.md#where-the-capture-clips). The capture comparison excludes
three requests that finished beyond the hold, leaving 252 stills. A late image has no effect on
the ROM result.

* **Coverage profiles** — All 14 [sample profiles](../vi-output-samples.md)
  reproduced both source hashes, all eight witness values and the
  640×480 source previews exactly. For the 2703 profiles, 2702 and 2707
  respectively supplied the preceding scanouts. Three requests finished
  late, one each for 2703 gamma, 2707 gamma and 2707 gamma with dither.
  Comparing each of the remaining 39 frames with its published image after
  the same nearest-neighbor resize gave mean absolute RGB channel differences
  of 0.84…1.37 on a 0…255 scale. These differences describe the capture
  path and have no pass threshold.
* **Retained pixels** — All four pictured cases matched the published
  RGB threshold codes at each of 64 positions in all three captures.
  The final 2703 sources matched the no-flags profile throughout. The
  original and changed guard cases retained the same first 16 words
  and differed in the following 16. The remaining nine RGBA16 controls
  reproduced the expected color sequences at all 64 sampled positions.
  The RGBA32 hold showed both magenta/cyan runs with a live region
  between them. The picture at S = 63 also showed horizontal distortion.
* **Horizontal window** — The three base frames showed X = 3…395,
  losing 7.012…7.018 dots from the programmed 400. At S = 320 the
  width-7 area stayed within 0.005 dot equivalents of zero. Width 8
  gave 1.132…1.135. In both cases the stopped lower bank remained
  zero and the upper payload contained 32 copies of `0xc8c8c8ff`.
* **Window controls** — All five pilot geometries and all eight base
  format/AA combinations reproduced the endpoint codes. We sampled
  increments 256, 341, 342, 511, 512, 513, 1023 and 1024. At dx = 512
  the width loss fell from about 14 dots to 13 when the offset rose
  from 511 to 512. Offset 2048 at unit scale began at X = 7. Moving S
  to 120 put the rising edge at column 4.41. At 116 it was clipped.
  The falling edge was outside the frame at E = 748 and 752. These
  observations apply to the [complete capture path](../vi-output-blanking.md#where-the-capture-clips).
* **Narrow pulses** — At dx = 511 in RGBA32, W = 15 was dark and
  W = 16 showed light. At dx = 512 the corresponding widths were 14
  and 15 in RGBA32 replicate and both RGBA16 controls (AA 1 and 2).
  W = 15 at dx = 513 also showed light in RGBA32. Identified flat
  controls surrounded each pulse.

The portable analysis reproduced the recorded measurements for the
1,478 original captures in the [plot data](../screenshots/vi/window-observations.csv).
The three PNG plots regenerated byte-for-byte with Matplotlib 3.11.2.

## Bank and timing captures

[Experiment settings, interpretation and reproduction](../vi-output-banks.md)
for the on-demand options in `a0b2e766`. These are scoped direct-boot
runs on an original NTSC Expansion Pak console. The physical captures
use the [original cropped aperture](../vi-output-blanking.md#original-cropped-plot)
of the S-Video setup. The USB result is independent of these captures.
This record covers the optional probes only.

| Stage | ROM SHA-256 | Completed holds including controls |
|---|---|---:|
| Banks | `568cf94b1107abba4eecec849a3afa0372d4af67335064dcca6d73c36e7da9d1` | 28 |
| Live commits and first pressure pairs | `ec56c6c98d613321f044016f4b63d04009376bbc780ae43cf7535ed820bed7d5` | 28 |
| Uninterrupted raster | `c59ed84f992697b9036c6be6733e0edc44e94d744a12171b702e31b43301809b` | 25 |
| Moving bar and repeated raster controls | `dc1b64dc1a98b18c6e1138b3b180868df806e32d8012911e8458bfb59a56f57b` | 8 |
| Pressure and commit sweeps, USB only | `dc1b64dc1a98b18c6e1138b3b180868df806e32d8012911e8458bfb59a56f57b` | 62 |
| Analog timing replay | `dc1b64dc1a98b18c6e1138b3b180868df806e32d8012911e8458bfb59a56f57b` | 62 |

The initial bank work was based on `69e6f012`. The later experiments
used `da1d9f3d` with the new options under development. The final
capture build identified as `da1d9f3`, CRC `1829f2ed 7f18a4fb`.
Each completed hold in the table passed the ROM checks and returned
the matching 300-field packet. Each scope began with 2700 and included
2707 parameter 200 and 2703 parameter 113. The framing controls showed
source X = 3…395 and the direct controls matched the retained bars
where video was available.

### Images and USB records

* **Banks.** All 16 combinations 800…80f ran. Of 24 one-line stills,
  two had content outside row 55. Of 24 full-height stills, seven
  completed too late and one lacked contrast on some rows. For each
  remaining line, the 309 interior samples agreed with the predicted
  light/dark classification. The 8 full-height KILL_WE stills supplied
  1,792 visible lines. The 820…827 slot controls had one missing
  active picture at 827. One trailing framing capture was late.
* **Commit.** All 20 settings a00…a13 had three in-hold pictures.
  In a0b and a0f the lane 3 issue was bracketed at 354…386 Count
  after CURRENT 162 and the CTRL fence at 390…422. All 300 maps in
  each arm contained the new payload. The three-lane control retained
  the dark payload. Each field's map was acquired in blank. The
  final one also matched the stopped readback.
* **Uninterrupted raster.** Matched b00/b03, b10/b13, b20/b21/b22/b23,
  b24/b27, b28/b2b, b2c/b2f, b30/b33, b34/b37, b38/b3b and b3c/b3f
  had identical final maps within each set. One b24 still was late.
  The b40/b41 moving holds and b20/b23 and b2c/b2f repeats completed
  on the final image. All 24 stills arrived within the holds.
  The moving bar was 20 lines tall in all six stills. Their positions
  were asynchronous, so the fixed bands provide the paired comparison.
* **Pressure.** All three pictures of each of 900, 901, 908 and 909
  carried decodable field numbers. The loaded 909 pictures correspond
  to fields 106, 148 and 185. The 300 maps per hold establish the
  storage comparison. These were the four initial analog holds. See
  the [replay](#analog-timing-replay) for the complete sweep. The one-line picture cannot test recovery on a
  later active line.

The capture application stopped responding at the start of a20 after
the moving-bar run. The interrupted generation has no paired result.
The separate USB sweep covers 900…91f, 928/929, 948/949, a20…a2f,
a34, a38, a3b, a48 and a4d. These runs test timing, storage and
restoration. Each of the 16 delays with TEST_MODE alone and the two
delays with both flags retained the new tag on all 300 visits per hold.
The latest lane 3 timestamp was bracketed at 2,595…2,627 Count and the
fence at 2,631…2,663. The three ordinary controls kept their dark seed.
Across the recorded live-commit and pressure holds the apparent
CPU/VI offsets, including endpoint brackets, lay between +5.79 and
+6.43 ppm in this first series.

### Analog timing replay

The same ROM and 62 settings in the same order produced 186 in-hold
693×224 stills after capture recovered. Every USB row passed, including
all 300 visits in each hold. All 12 framing pictures showed X = 3…395
and all three direct controls matched the expected bars. The remaining
171 stills cover 36 pressure settings and 21 live commit settings.
Endpoint clock brackets for the replay spanned +5.74 to +6.20 ppm.

* All 96 pressure stills at H start 108 had readable field codes.
  H start 76 clipped the prefixes in the other 12. Their interior
  traces and hold-level USB records are available, without a unique
  field association. An uninterrupted hold only provides a map for
  field 299 even if an earlier field number is readable.
* Across the 90 loaded/wait picture pairs at settings with zero
  map lag, fitted displacement was zero and the largest RMS error
  was below 1. For 909, 90b, 929 and 949, every setting showed both
  starts at 323 and 333. The same two starts moved to 288 and 298
  in 915 and 917. The [two-block comparison](../vi-output-banks.md#what-replaces-a-missing-block)
  also covers all 18 loaded/wait pairings at 911 and 913. The native
  examples shown there are 912 field 109 and 913 field 108.
* Final stopped maps matched the USB-only series for every parameter.
  In the 300 per-field maps of 911 and 913 all 48 regular data words
  lagged by 256 bytes. Diagnostic slots 48 and 49 changed from their
  seed on 24 and 18 visits respectively in the USB-only series, and
  on 0 and 24 visits in the replay. These two slots account for all
  map differences between corresponding fields of the two series.
  On every affected visit, the pair was `1c191ced 1c191cef` when
  field bit 6 was clear or `e4e1e4ed e4e1e4ef` when set. This is
  the marker for X = 70 and 71. The ROM checks source validity under
  active pressure and makes no assertion about the frequency of writes.
* All 63 commit stills showed the active region at the expected height.
  The [split positions](../vi-output-banks.md#where-the-live-commit-takes-effect)
  are observations on row 55 across three stills per setting. The
  2,560 Count case retained the light CPU tag on all visits even
  though the three pictures showed a dark center.

### Measurement path and calibration

The CPU paths use the scratch installer at `801b5000`, immediately
after the padded source. The workers warm their own instruction
lines. The 2717 path saves registers and reads its schedule before
warming. The first edge bracket is stored before polling for the
second edge. From the second edge through the aperture it uses
registers and the designated load only. RI samples lie outside it.
Commit and raster workers keep their operands in registers through
the ordered CTRL read. The caller verifies completion after each
action. Data, samples and saved stack state are outside the code
image. ROM checks include launch, timing witnesses, source integrity
and restoration. The precise displacement, transient data returned
by live reads and pixel values remain observations.

Two prototype failures led to fixture corrections.

* The initial ordinary RGBA32 cases each disagreed at the 32 auxiliary
  bytes, starting at slot 2 (`33` instead of `ff`). Every data word
  matched. KILL_WE preserved the original auxiliary bytes. The source
  has even green and odd alpha, so duplicating each halfword's low
  bit gives `33`. The corrected expectation checks all 32 bytes.
* The initial 909 run flagged 24 of 48 data words per field, beginning
  in field zero. The blue nibble includes the base intensity. Removing
  green minus one before extracting it recovered the source indices
  and the same 32-byte lag across all 14,400 words. The quiet 908
  arm checked its exact expected words directly. The prototype also
  stopped VI on every field and failed to maintain the normal field
  interval. Its video was discarded. The revised worker keeps sync
  through blank and checks the final map again after stopping.

## Uncropped NTSC horizontal windows

The [aperture rerun](../vi-output-blanking.md#where-the-capture-clips)
used the standard ROM, direct boot, Expansion Pak and neutral controllers.
Each session passed a short 2700 preflight. Each pictured case had a
matching READY, result generation, ROM verdict and RAW packet. The host
took three unscaled 720×240 source PNGs inside each 300-field hold.
These are scoped checks of the opt-in selectors.

| Run in the [observations](../screenshots/vi/window-full.csv) | Revision | ROM SHA-256 |
|---|---|---|
| `edges` | `5ab98a3c` | `a7156715cb856819d335e1bc28a3e873a00b4fc4c96bf22e873a39197f2e7313` |
| `fine` | `e21d75d5` | `70b20681abaeb05a939e7c3976508fcc68fe4838bc3ffac890eb472bde423e79` |

All 58 coarse holds on 2707 passed 607 ROM checks each. The source
hashes agreed before and after each hold. Of 174 full stills, 96 had
readable tags and stable contrast and line geometry, including three at
E = 772 with a displaced reference edge. Six were distorted, 69 had
low contrast (64 with mismatched IDs), and three were black controls.
Use only identified frames with a stable reference edge for the fit.
The 36 cropped controls are separate from those totals. The published
`window-108-748.png` is frame `case-008-1.png` from `edges`.

All 20 fine and combined holds on 2707 passed 607 checks each. The 60
full stills matched their visible IDs, including the three with both
crossings outside the frame. The published `window-104-760.png` is
`case-018-1.png` from `fine`.

On the same boot, 2703 options `00000110` through `00000113` passed
4,674 ROM checks in total. The 12 full and 12 cropped Rec. 601 PNGs
reproduced the original 64 threshold codes for each pattern after the
[comparison in the earlier color matrix](../vi-replicate.md#reading-and-writing-the-retained-bytes).
Without conversion, four positions changed on the original guards.
The published `original-guards-601.png` is `case-022-1.png` from `fine`.
