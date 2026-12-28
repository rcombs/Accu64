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

The initial 160×120 chart passed
cold2704/2700 but used about202/191ms of guest execution, before dispatch
overhead. It was reduced to160×60 and full-image grading was aggregated
without dropping any pixel comparison. The compact image also adds a
visible ID/profile code. That version passed eight cold scopes and141
regular generations on the earlier main. After alpha coverage landed,
the branch was rebased and all scopes above were repeated on the final
combined main. No failing hardware observation was discarded.

The [illustrative profiles](../vi-output-samples.md) pair physical video
with exported framebuffers. The [capture record](#on-demand-capture-replay)
covers those optional holds separately from the Default suite.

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
runbook. USB packets and machine-specific setup notes remain outside
the repository.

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

The [sample profiles](../vi-output-samples.md), [horizontal windows](../vi-output-blanking.md)
and [live scanout examples](../vi-output-banks.md) ran on an original
NTSC N64 with Expansion Pak, direct boot and neutral controllers. The
standard ROM at `07032373` had SHA-256
`0ac15e663fafdca11e33b18812bd4d9888c8b6b5f1b9dbab7ccc007c3b3d9f79`.
Each boot passed its 2700 preflight. Each hold had a matching READY,
passing USB generation and complete RAW packet.

| Run | Holds | ROM checks | 720×240 stills within hold | Late requests excluded |
|---|---:|---:|---:|---:|
| `pictures` | 39 | 463,856 | 121 | 12 |
| `controls` | 53 | 1,167,309 | 121 | 1 |

We required completion within the requested field count divided by
60 seconds measured from READY. Even a timely request can catch the
preceding picture. The sample and live scanout pages show the last
in-hold still for each illustrated setting in `pictures`. Stills can
repeat a field. Counts describe samples, without implying independence.

* The 14 illustrated profiles each passed 568 checks over 180 fields.
  Both source snapshots, the two source hashes, all eight coverage
  witnesses and the nearest-neighbor source previews matched the
  [manifest](../screenshots/vi/samples.json). Twelve charts passed the
  optical identity and ramp checks. The two 2703 profiles obscure ID
  bits. The unfiltered chart matched the 64 color codes from Original
  guards. Gamma followed it with the same stripes and a brighter ramp.
* The [window measurements](../screenshots/vi/window-full.csv) include
  62 in-hold stills from these runs. Three failed the tag check
  (`206`, `40d`, `444`). Every setting with a tag also had a matching
  frame. The eight narrow pulse samples fall between identified flat
  controls. The measured widths and endpoint codes use identified
  charts only. See [the edge sweeps](#ntsc-horizontal-windows) for
  the remaining 234 stills.

## Bank and timing captures

The [bank and timing probes](../vi-output-banks.md) record storage and
CPU timing independently of video. The following scoped runs cover
the full parameter matrix, including settings beyond the illustrated
examples. All completed holds returned passing 300-field packets.

| Stage | ROM SHA-256 | Completed holds including controls |
|---|---|---:|
| Banks | `568cf94b1107abba4eecec849a3afa0372d4af67335064dcca6d73c36e7da9d1` | 28 |
| Live commits and first pressure pairs | `ec56c6c98d613321f044016f4b63d04009376bbc780ae43cf7535ed820bed7d5` | 28 |
| Uninterrupted raster | `c59ed84f992697b9036c6be6733e0edc44e94d744a12171b702e31b43301809b` | 25 |
| Moving bar and repeated raster controls | `dc1b64dc1a98b18c6e1138b3b180868df806e32d8012911e8458bfb59a56f57b` | 8 |
| Pressure and commit sweeps, USB only | `dc1b64dc1a98b18c6e1138b3b180868df806e32d8012911e8458bfb59a56f57b` | 62 |
| Analog timing replay | `dc1b64dc1a98b18c6e1138b3b180868df806e32d8012911e8458bfb59a56f57b` | 62 |

The initial bank work was based on `69e6f012`. The later experiments
used `da1d9f3d` with the new options under development. Each scope
began with 2700 and included 2707 parameter 200 and 2703 parameter 113.

* All 16 combinations 800…80f ran. The stopped maps distinguish the
  fetched and frozen banks. The three full-height examples in
  `pictures` each supplied 237 active lines for the
  [phase comparison](../vi-output-banks.md#reading-frozen-banks).
* All 20 settings a00…a13 ran. In a0b and a0f lane 3 was bracketed
  at 354…386 Count after CURRENT 162 and the CTRL fence at 390…422.
  All 300 maps in each arm contained the new payload. The three-lane
  control retained the dark payload. Each final map matched stopped
  readback.
* The b20…b23 arms finished with identical maps. In `controls` the
  two idle stills were paired with three address-only, two data-only
  and two combined-read stills. In `pictures` there were three each
  for idle and combined reads. The 20-line moving bar was visible in
  all three b40 stills.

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

The final 62-setting sequence reproduced the USB-only stopped maps.
In the 300 per-field maps of 911 and 913 all 48 regular data words
lagged by 256 bytes. Diagnostic slots 48 and 49 changed from their seed
on 24 and 18 visits respectively in the USB-only series and on 0 and
24 visits in the second series. On each affected visit the pair was
`1c191ced 1c191cef` with field bit 6 clear or `e4e1e4ed e4e1e4ef`
with it set. These are the markers for X = 70 and 71.

The `pictures` and `controls` runs above gave endpoint clock brackets
between +5.94 and +6.38 ppm across pressure and commit holds.

* At H start 108 the pressure markers identified fields, including
  repeated samples of field 140 in 909. At H start 76 the marker was
  clipped, so we can compare interiors only at the hold level.
  The [short pair](../vi-output-banks.md#a-shift-partway-through-a-line)
  shows 908 field 233 and 909 field 256. The long pair shows 912
  field 226 and 913 field 194.
* The [two-block comparison](../vi-output-banks.md#what-replaces-a-missing-block)
  includes 3 × 4 loaded/wait pairs for 911 and 4 × 7 for 913.
  Slots 48 and 49 changed together on 21 and 24 visits respectively.
  The ROM checks source validity without scoring the frequency of writes.
* The [commit sweep](../vi-output-banks.md#where-the-live-commit-takes-effect)
  uses row 63. At 2,560 Count all 300 visits retained the bright CPU
  tag while the visible center stayed dark. These images lack a field
  marker, so the CPU times describe the whole hold.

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
  interval. The revised worker keeps sync
  through blank and checks the final map again after stopping.

## NTSC horizontal windows

The [aperture sweep](../vi-output-blanking.md#where-the-capture-clips)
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
The published `window-108-748.png` is frame `case-008-1.png` from `edges`.
The 400-dot example uses `case-002-1.png` from the same run. The
one-dot pulse uses `case-021-1.png` from `pictures`.

All 20 fine and combined holds on 2707 passed 607 checks each. The 60
full stills matched their visible IDs, including the three with both
crossings outside the frame. The published `window-104-760.png` is
`case-018-1.png` from `fine`.

On the same boot, 2703 options `00000110` through `00000113` passed
4,674 ROM checks in total. In all three stills of each pattern,
the [64 threshold codes](../vi-replicate.md#reading-and-writing-the-retained-bytes)
matched the published examples. Those examples use the middle still
of each hold, generations 22…25 in `fine`. The direct-write case also
matched in `controls`.

## Live write deadlines and retained bands

The [format comparison](../vi-output-banks.md#comparing-the-two-pixel-formats)
and [replicate controls](../vi-replicate.md#rgba32-boundary-comparisons)
used one original NTSC console with Expansion Pak, direct boot, neutral
controllers and the standard 4 MiB ROM configuration. These were scoped
USB runs of the menu options. Each boot passed 2700, then opened and
closed the sequence with 2707 option `200`. All holds had a matching
READY, generation, passing row and complete RAW packet for 300 fields.
The final ROM is the build of `e2714e83` with the displayed revision
`53cd343`. Rebuilding with that display string reproduced it byte for byte.

| Run | Holds | ROM checks | In-hold stills | Late |
|---|---:|---:|---:|---:|
| original | 34 | 1,316,510 | 166 | 2 |
| matched | 58 | 2,142,550 | 255 | 2 |
| history | 76 | 2,320,928 | 442 | 2 |
| replay | 38 | 840,106 | 248 | 6 |

| Run | SHA-256 of ROM |
|---|---|
| original | `14aed270f32505c3a4ac20b55a361de405f3fa9785d0f476fea2f9f51ee64512` |
| matched | `438723988a0bada5635ff022da46081811c223bb388af56b5f559521948eda2f` |
| history and replay | `f7fbb8ebc943a3c62f1c1c30756359095bbbc161fa91c4b8de2d217f48de4a7b` |

### Timing comparison

* `original` ran both formats for every delay at H start 127. The
  worker used the fixed lower address. `matched` added the bank
  selector and dx 64, repeating the four late interior pairs with
  the updated worker. `history` added dx 32 and the upper-bank dx 256
  control, repeated selected pairs in reverse order and checked the
  three-lane and full controls (`a0a`, `a0b`).
* The [copied worker](../../src/vi/vi_output_write.S) warms its own
  fixed image before polling. It uses the former delay-loop nop to
  mask bit 6 from the argument once the poll timeout is dead. Both
  banks execute the same four address and data stores. From the
  CURRENT poll through the stop in blank the only data accesses are
  VI registers. The stack and SDK state stay out of that interval.
  The worker exports timestamps after the stop and returns for the
  blank-time map, checks and reseed. Every full TEST_MODE offer
  replaced exactly the two data slots. All other slots matched the
  seed. The three-lane control retained the entire seed.
* The [CSV](../screenshots/vi/commit-splits.csv) lists the 138 sweep
  holds in those three runs. `arg` is hexadecimal. `lastMin…lastMax`
  and `fenceMin…fenceMax` bracket the lane 3 timestamp and the CTRL
  fence in Count relative to CURRENT 162 across all visits. The clock
  estimates with endpoint uncertainty span +5.74…+6.26 ppm. `new` lists
  half-open column intervals newly bright on row 63. A blank column
  estimate means no measurable interior split or an excluded image.
  The three timing picture pairs are generations 3–4, 21–22 and 41–42
  in the respective runs.
* Use the last native 720×240 request completed within five seconds
  of READY. Exclude an image identical to a previous hold's frame,
  a wrong bank pattern or a wrong payload color. Nine sweep holds
  repeated an image from the immediately preceding hold. The other
  129 gave 99 interior splits including 40 complete pairs. No RAW
  verdict depends on the timing or optical classification.

### Reproducing the retained bands

All 16 options (`120…126` on 2707 and `130…138` on 2703) matched the
programmed VI registers and both 9,632-word source snapshots of the
corresponding experimental controls. The [line-buffer predictor](../vi-line-buffer.md)
agreed with the stopped data for every group. For `136…138`, the
reconstructed lower-bank seeds and the immediate and post-display
maps matched all 64 lower slots at each stage, including the auxiliary
bytes in partially written groups.

The published boundary images use `matched` generations 3–6 for
`120…123` and `history` generations 4–8, 10–11 and 13–14 for
`131…135`, `137…138` and `125…126`. The last timely stills for `130`,
`136` and `124` in `history` showed the preceding picture. A separate
capture stopped on a render error during `124` before collecting the
result. We excluded that interrupted run. The replay acquired each
pattern twice, with the lane comparisons also in reverse order.
Generations 4, 6 and 8 supply the three remaining images.

Both guard cases and all three lane cases matched the 64 coarse colors
from the stopped words using the centers and channel thresholds in
[measure_vi_band.py](../../tools/measure_vi_band.py). In `130` all 64
codes also matched using the nearest native sample to each predicted
pixel center. In `132` that method missed 14 codes per copy. The two
copies themselves matched closely. Over native rows 33…172, average
RGB by column and compare columns [149,288) with the same interval
shifted by 284. The Pearson correlation across RGB samples was 0.9999,
falling below 0.80 one sample either side. These image measurements
are descriptive. The ROM checks the full data words.

The independent timing replay ran each setting twice in succession,
using the second hold of each format. First changed columns in RGBA16
and RGBA32 were 511 / 511 at `a7a`, 139 / 139 at `a91`, 422 / 423 at
`a83` and 600 / 600 at `a8b`. These four pairs agree in estimated X.
At `a82` we excluded generation 28 because its last frame was identical
to a frame from the preceding hold. These replay measurements are
separate from the 40 pairs in the table.

## Unit scale and tagged deadlines

We used the standard ROM from `5651c444` on an original NTSC
console with an Expansion Pak and direct boot. Rebuilding with the
tested display revision `d624220` reproduced SHA-256
`8de87f5edad7a62587c525bede08b5cfc1c92cafa6740460f55d3606744690b8`
byte for byte. This is a scoped qualification of the optional
[deadline and live write settings](../vi-output-banks.md#measuring-the-fixed-delay).

All 155 holds passed, totaling 10,499,767 ROM checks. Each run
started with neutral controllers and a 2700 preflight. Each included
the 2707 `200` window chart at both ends.

| Run | Holds | Other settings |
|---|---:|---|
| `tag` | 66 | All 32 end schedules in both formats |
| `confirm` | 49 | Five schedules per format, 32 unit-scale writes, paired `a2b` and `a5b`, 2703 `113` |
| `complement` | 34 | The other 32 unit-scale writes |
| `optical` | 6 | `aeb` and `afb` in both formats to recover missing optical evidence |

All holds ran 300 fields. We checked the generation, test, parameter,
completed packet and matched verdict for each hold. For each VOD1
and VOC1 sweep the 128 slots of every per-field map and the final
stopped map matched the prepared map with the target group replaced
by `f7bdf7bd f7bdf7bd 000000ff 00000000`. Both original banks were
restored. Each VOD1 hold made 98,703 checks.

The VOD1 worker warms the entire aligned instruction image in the
shared VI slot before looking for CURRENT 42. It takes all gate
parameters in registers. There are no calls or stack references
through the return. The only scheduling inputs after the initial
poll are the previous gate and Count. The five-instruction poll
timestamps the store 5…9 CPU clocks after Count reaches the target.
The worker reads CTRL after the store, then CURRENT and H_VIDEO.
It saves the samples after the reads and prepares the next window
between offers. The outer loop checks the committed data in blank
and reseeds before another field. No diagnostic read competes with
any offer.

Across 397,800 timed stores the pre-store stamp was 2…4 Count
ticks after the gate. The interval to the stamp after the ordered
read was 14…15 ticks for both destinations. This does not establish
when a write took effect. CURRENT brackets spanned 29…32 ticks.
Over the 78 tagged holds, estimated CPU/VI offsets ran from
+6.31 to +6.98 ppm. Using the outer poll endpoints gives +6.18 to
+7.12 ppm rounded outward. One ppm of error in the conversion
would shift the most distant reference by about 0.074 dot.

We requested uncropped 720×240 stills on the
[documented path](../vi-output-blanking.md) between 2.25 and 4.45
seconds after READY. Only requests completed within five seconds
were candidates. OBS sometimes returned the preceding hold for
that entire interval. In `tag` generation 24, for example, all
eight images were byte-identical to the last RGBA16 frame of
generation 23 even though the ROM ran RGBA32. No host timestamp
was used to select a RAW field or measure the lead.

Of 624 tagged-sweep requests, 94 lacked a matching tag and 255
repeated an already identified field in the same hold. The other
275 gave a unique split and a monotone end transition. They cover
all 64 settings across 77 holds. The separate `optical` run supplied
three distinct fields for the missing 2707 `aeb` setting. No ROM
verdict depends on any image.

The [field data](../screenshots/vi/deadline-fields.csv) retain
one row per run, generation and decoded field. The two published
`ae1` images are `tag` generations 3 and 4, requests 3 and 4
(zero-based). `miss` and `win` are the largest original end that
missed and the smallest that extended. `dot` is the interpolated
crossing. `x` estimates the source pixel from the first bright
column. `lo` and `hi` give the lead relative to H_VIDEO.
`offer_lo` and `offer_hi` use the CPU stamp. `bias` is the median
offset in dots of the 16 preceding short edges from their expected
positions, measured at local half-height. Subtract it from both
endpoints to cancel the calibrated horizontal origin.

To recover the timing inputs, use `ticks` for the interval between
the first and last upper CURRENT stamps. Within a field set the
upper stamp to zero and the lower to minus `bracket`. Add the
17 entries in `lag` to `count + 17875 × i` for the store stamps.
The [image tests](../../tests/test_vi_window.py) replay both examples
from these values.

For the [single-write sweep](../screenshots/vi/commit-unit.csv)
we took the last timely still of each of the 64 settings. These
images have no tag. We checked the preceding bank pattern, compared
image hashes with the previous hold and checked the new color at
each accepted split. The two images marked `repeat` in `complement`
(generations 10 and 18) showed the preceding format throughout.
We excluded both from the optical analysis. Of 62 remaining frames,
26 had an interior split. A blank column estimate means no usable
split. `new` lists newly bright half-open column ranges. Only five
delay and bank settings gave an interior split in both formats.
The published `aab` pair comes from `confirm` generations 14 and
13 for RGBA16 and RGBA32 respectively.

## Interrupt-referenced live writes

The standard ROM with code from `b36ed5bb`, built with the tested
display revision `7a7d32c`, reproduced SHA-256
`138b084fbc40f69b9d62400dee861565ce05de734a220a8e586a419106293dca`
byte for byte. We used direct boot on an original NTSC N64 with an
Expansion Pak and neutral controllers. This qualification covers
the [optional IRQ settings](../vi-output-banks.md#timing-a-commit-from-the-vi-interrupt).

On the first boot (`matrix`) we ran all 32 parameters on each
of 2703 and 2707. On the second (`repeat`) we ran 12 parameters
on each, then repeated the `ae1` H_VIDEO control in both formats.
Both boots opened and closed with the 2707 `200` chart. All
94 holds matched. The 88 VOI1 holds each passed 89,115 checks.
They contain 26,400 fields and 79,200 timed stores. Every timed
store spanned 13 Count ticks from offer to the final stamp. Five
holds crossed a Count wrap. The apparent CPU/VI offsets over each
hold were +6.16…+6.49 ppm.

The [C fixture](../../src/vi/vi_output_irq.inc) programs each gate
and stages the payload before the [worker](../../src/vi/vi_output_irq.S)
warms its image at `0x801a2800`. Interrupt delivery stays disabled,
as in [VCS1](timing-state.md#vcs1-vi_current-read-sample-versus-causeip2).
See the VR4300 manual on [Count](https://hack64.net/docs/VR43XX.pdf#page=164),
[Cause](https://hack64.net/docs/VR43XX.pdf#page=171) and
[interrupt inputs](https://hack64.net/docs/VR43XX.pdf#page=356).
The worker holds the schedule in registers and uses no stack.
Each failed interrupt poll decrements a register budget and branches
back without accessing memory. The gates poll Count in five slots.
All eight post-store samples are in registers before any trace store,
SYNC or ordered read. Between events the worker samples the settled
state, acknowledges VI and selects the next comparator. It also sets
and restores four tag widths between compares 54 and 234. It returns
in blank for inspection and reseeding.

The ROM checks the compare and line, ordered transition samples,
the polling schedule, the 26-clock span enclosing each timed store,
settled MI and Cause agreement, the two distant ACK controls, the
unacknowledged pixel interrupt and all 128 slots in every visit.
We checked the RAW identities, complete 300-field holds, full maps
and restoration. Only the two payload words changed. The crossover,
exact propagation delays and analog splits remain observational.

### Decoding the timing

In CPU clocks, a ten-instruction burst reads Count at slots 0 and
9 and Cause in slots 1…8. A Count difference of four means slot 0
was even, five means odd. The last sample of a missed burst is at
slot −7 relative to the next one because the loop takes 15 clocks.
Keep the entire eight-clock gap if the first sample is high. The
shift before the poll varies by two clocks to sample different phases.

Use unsigned 32-bit Count differences even when the counter wraps.
For a burst opening `o`, closing `c` and first high at slot `k`,
the following times are relative to the start of tick `o`. The
second of two adjacent pre-store Count reads is `offer`.

```text
phase = (c − o) − 4
rise = [phase + (k == 1 ? −7 : k − 1), phase + k]
issue stamp = 2 × (offer − o) + 1 − (offer − prior)
r = 299 × 263 × 3094 / (8 × ticks)
age = [issue stamp − rise.high, issue stamp − rise.low]
IP2 lead = [dot − r × age.high, dot − r × age.low]
```

Here `ticks` spans the first through last commit burst openings of
the hold. Use the CURRENT 234 burst for the pixel and CURRENT 42
for the acknowledgement race. For the latter, add `4641 / r` to
both rising edge endpoints to predict IP2 six lines later. Subtract
the race offer stamp to get the lead of the acknowledgement. A
cleared interrupt gives a lower bound on how early the store could
clear it. A retained interrupt gives an upper bound.

### Data and controls

The [hold table](../screenshots/vi/irq-holds.csv) gives the
first CURRENT 42 burst opening as `origin`. Compute the issue stamp
above relative to that origin and take it modulo three. In each hold
use the first 32 fields to identify the residue with a first low at
clock 20. Call it phase 0 and number the others in order. The
decoder reports the original residue. The CSV files subtract
`fast_phase` modulo three to compare across holds.

Three CPU clocks span two RCP clocks at the usual
[3:2 ratio](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26).
This makes a repeating phase plausible without identifying which
part of the path introduces it. For the settled ACK the first low
was always at clock 20 in phase 0 (8,878 fields) and at 21 in
phases 1 and 2 (8,837 and 8,685 fields). The prediction from the
first 32 fields matched all 23,584 subsequent observations.
This calibration is specific to a hold.

The [race table](../screenshots/vi/irq-edges.csv) groups the second
store by that same phase. The columns `clear_lower` and
`retained_upper` give the largest lower and smallest upper endpoints
respectively. The `fall` columns count observed high-to-low transitions
in the eight samples, excluding pulses that ended outside the burst.

| Phase | ACK cutoff before predicted rise, CPU clocks | Fall at 20 | 21 | 22 | 23 |
|---:|---:|---:|---:|---:|---:|
| 0 | 18.228…19.220 | 4,214 | 0 | 253 | 140 |
| 1 | 19.232…20.221 | 0 | 3,829 | 224 | 0 |
| 2 | 19.232…20.221 | 0 | 4,257 | 0 | 251 |

Pooling phases puts the lower bound just above the upper bound
(19.232 versus 19.220). The extrapolation uses an average rate
over 299 fields, so the small gap alone says little. The directly
observed one-clock difference on the settled ACK recurs in every
hold. Near compare, 868 falling edges came later than the settled
ACK for their phase. We observed 850 low-high-low pulses, including
284 with only one high sample. In another 1,174 cases IP2 was still
high at clock 23 and clear at the settled read. We used the settled
state for the cutoff in all cases (14,342 cleared, 12,058 retained).

For the conditional subtraction in the [fixed-term analysis](../vi-output-banks.md#what-the-fixed-term-includes),
take the commit phase and use the corresponding settled ACK interval
`[19,20]` or `[20,21]` in CPU clocks. Subtract its upper endpoint
from the lower lead and its lower endpoint from the upper lead
after converting to dots. This uses the same-phase control even
when the first and third stores in a field have different phases.

The [field table](../screenshots/vi/irq-fields.csv) records each
accepted picture's commit timestamps, IP2 sample bits, split column,
interpolated dot and lead endpoints. `grid_error` is the measured
dot minus its nearest source pixel boundary. The two published
examples are `matrix` generations 4 and 14. The
[image test](../../tests/test_vi_window.py) checks both field numbers
and crossings and recomputes every timing bracket from the CSVs.

We used the [uncropped capture path](../vi-output-blanking.md) and
the same five-second request cutoff as for the H_VIDEO sweep.
Of 483 VOI1 requests, 17 completed late, 55 lacked a matching
tag and 164 repeated a decoded field within a hold. The remaining
247 covered every hold. Each chart supplied a locked frame. In the
two H_VIDEO controls the six timely pictures gave leads between
2.62 and 4.54 dots across all endpoints, consistent with the earlier
unit-scale result. We kept these controls separate from the IRQ fit.

The rising edge at CURRENT 234 fell in the eight-clock polling gap
in 8,106 of 26,400 fields. The other brackets were one CPU clock
wide (0.13 dot). Restricting the fit to the 171 pictures with that
narrower bracket gives the same 3.331…3.436 dots for three pixels.
For a free slope, intersect the strips
`L − s ≤ a × s + b ≤ U` across all rows. For each pair of different
scales, the lower bound for one must be no greater than the upper
bound for the other. Solving those inequalities gives the reported
range for `a`.

## Reserved pixel type

The original VOT1 recordings below establish what reached the
capture device. [VOT2](#scoring-type-1) adds an automatic test
and measures the portion of each burst away from refresh.

The [type 1 experiment](../vi-output-banks.md#what-does-pixel-type-1-do)
used the normal ROM on an original NTSC N64 with an Expansion Pak,
neutral controllers and direct cartridge boot. Building code
`9cc9b82b` with the tested display revision `6291cea` reproduced
the ROM byte for byte, SHA-256
`75e40eada4a22c4a0507f017bfc8dbcacb94895588871844ccdf249227409114`.
On each of two independent boots we ran 2700, then all 16 settings
of 2707 from `c00` through `c0f` in different orders. The first
boot also repeated `c03` after `c00`. All 33 VOT1 holds matched
with 32,234 checks. This covers the optional profiles.

The [fixture](../../src/vi/vi_output_type.inc) fills the source
with CPU stores. Both halfwords are odd so both hidden pairs are
set. Before launch it checks the diagnostic seed and crosses an
empty field. It arms compare 240 and clears MI.VI. The ROM checks
the requested control, compare, vertical window, interrupt states,
source integrity, final 128 slots and restoration. It checks
progress during every burst for types 1…3 and a stationary
CURRENT for type 0. All 2,400 band records passed both control
readbacks and the interrupt checks around compare, including
1,800 with type 1 selected during compare.

The [assembly worker](../../src/vi/vi_output_type.S) warms its
image in the shared slot at `0x801a2800`. It has no calls or stack
references. In the band path the inputs stay in registers and every
missed CURRENT poll checks a CPU timer. On success it changes
the type, acknowledges the interrupt and stores the entry stamps.
It samples MI_INTR at 232 and 248 and restores the outer type at
320. Capture happens before the CPU contention probe. See the
[VI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)
and VR4300 manual on [Count](https://hack64.net/docs/VR43XX.pdf#page=164)
and [CP0 hazards](https://hack64.net/docs/VR43XX.pdf#page=620).

On the load path the worker first warms all 82 consecutive
16-byte lines of the aligned burst record. Between CURRENT reads
it accesses only the fixed uncached witness at the start of the
source allocation and cached stamp lines in that record. Each
read feeds an XOR before its Count stamp. The host checked
strictly ordered stamps within the recorded endpoints using
unsigned differences across wrap. The ROM checks the XOR, control,
interrupt and beam movement in each burst. It parks the comparator
before the final acknowledgement.

To reproduce the original whole-burst counts,
decode the [VOT1 packet](../vi-output.md) with
`python3 tools/check_vi_output.py raw.bin --check`. Each visit
has 319 intervals between stamps. The decoder uses the 25-tick
threshold from the [train probe](../vi-fetch-timing.md#full-fetch-train-profile).
Filter on `before` between 48 and 496 inclusive for running
types to avoid vertical boundaries. The 896 bursts under static
type 1 had two or three slow intervals each, even including blank.
All advanced by four or six CURRENT units modulo 526. The empty-V
control showed the same ranges. These free-running VOT1 counts
and the photos were observational.

On the [uncropped path](../vi-output-blanking.md#where-the-capture-clips)
we requested stills from 2.25 through 4.45 seconds after READY.
Both type 0 holds returned no frames in eight requests each.
For the others we retained 200 images, of which three completed
at or after five seconds. Seven early images with unexpected
row profiles were byte-identical to the menu or a prior hold.
The last timely image in each of the 31 running holds matched
its expected row profile. Untagged black frames alone cannot
identify a particular hold. The band comparison gives an
independent visible reference within the picture.

The published images are the last timely stills of first-boot
generations 4, 5, 7 and 9 (`c09`, `c0b`, `c0c`, `c0a` respectively).
The [image test](../../tests/test_vi_window.py) averages RGB over
columns [90,650) per row and compares with 10 on a 0…255 scale.
All four show the outer edges at rows 1 and 238. Only the three
type changes add edges at rows 62 and 142.

### Scoring type 1

[2721](../vi-output-banks.md#what-still-fetches-while-the-screen-is-black)
uses two consecutive fields to check whether a live type change
has the same effect as selecting the new type before active video.
The [fixture](../../src/vi/vi_output_type.inc) seeds both banks,
crosses an empty RGBA32 field and selects type 1
before opening V [101,511). Compare 240 falls between the two
replicate samples in field one. MI.VI must go from clear to pending
and stay pending until acknowledged. Only the first field varies AA.
The two RGBA32 visits late in that field, the next blank visit and
the first active visit of field two all use the same uninterrupted
`0x3383` setting. Only the last has a train.

The first draft opened in RGBA32 TEST_MODE and assumed that
changing to type 1 and clearing TEST_MODE preserved both seeds.
Exactly 32 data words changed, starting at diagnostic address 64.
Holding AA at replicate throughout reproduced the failure with
source block zero in the upper bank. Reversing the order preserved
the seeds but lost the eight expected stalls on each of two late
RGBA32 visits. Neither static control alone explained both results.

The final row changes both source blocks 0 and 1 **after** the
CURRENT 324 burst in plain type 1. It checks completion of the
stores before the next burst, leaves the type unchanged, finishes
the field and reads the stopped map. Only the upper bank's data
words must match the inverted first block. The other 96 slots must
match the seed. This distinguishes continued reads from a transfer
already pending at the type switch. The VOT2 holds on 2707
separately check the all-seed result when type 1 is selected
before the window opens.

#### Anchoring and scoring

The [copied worker](../../src/vi/vi_output_type.S) warms its entire
instruction image and the 82 cache lines of the destination before
waiting for the preceding line and then the requested line. A shared
2²⁰ Count timeout covers both polls, longer than one NTSC field.
The Count read immediately before the matching CURRENT read anchors
the burst. The loop uses only registers, cached stores to the warmed
record and the uncached witness. There are no calls, stack accesses,
RI reads or diagnostic-port accesses between warmup and return.
Each new burst warms its own record. Control changes and the two-block
source update happen outside that interval, with 26 lines between
starts in 2721. The ROM verifies both CURRENT endpoints, ordered
stamps across Count wrap, full coverage of the detection window,
control readback, load XOR and MI.VI. Stopped type 0 uses no edge
wait and must retain its initial CURRENT. Cleanup parks the compare,
clears MI.VI, stops scanout and restores both banks, the diagnostic
address, VI registers and RDP ownership.

The [2717 detector](vi-replicate.md#vft1-ordered-vi-fetch-train)
uses a gap of at least 25 ticks and an endpoint strictly between
+3150 and +5900 Count. This excludes both neighboring line heads
for the supported NTSC clock range. At H [160,720) and dx 512
the later RGBA32 requests start at dot 160 and recur every 64 dots
through 608. RGBA16 uses every other position. The ROM requires
exactly the predicted number of stalls **in every anchored burst** and
grades each endpoint in Count against the midpoints to either side
of its predicted slot. The slot half-width is about 123 Count.
At ±500 ppm, clock error contributes less than three ticks by
the last event. The existing replicate observation allowance of
10…49 ticks, including polling phase, fits well inside those limits.
Missing or extra stalls are functional failures. A correctly counted
stall in the wrong slot fails timing. No line-head duration or
analog color enters the verdict.

#### Original-console runs

Code `8067c05e` rebuilt with the tested display revision `176d3b6`
reproduced the direct-boot ROM byte for byte, SHA-256
`958e12b5a0da4374208fc0704634c8bdcac55b74027e99d8cacdb5e4a41edd50`.
The standard NTSC build used an original console with Expansion
Pak, direct boot and neutral controllers. Two boots ran 2707 in its
default configuration and all 16 pixel-type profiles in opposite
orders, with 2721 first on the first boot, after ordinary 2707 on
the second and repeated warm on both. All seven 2721 runs passed.
The USB command through test end took 77.101…89.929 ms including setup,
grading and cleanup. This is scoped preflight evidence for Default.
The five-second and 300-field image holds remain on demand.

The 39 VOT2 packets passed 43,117 exact checks including all 2,400
band records. The stopped controls had 128 unanchored bursts. Of
the 2,032 anchored bursts, 1,122 had no delayed reads, 256 had four
and 654 had eight. All 6,256 timing checks passed. In-window gaps
were 20…21 or 30…42 Count. Repainting finished at CURRENT 328. In every
2721 run the upper bank held all 32 new words and the lower bank
retained its seed. The photographs above come from the earlier
display holds. These runs used the ROM and raw packets alone.

A host replay of the C grader accepted every anchored burst.
Adding a stall to a quiet sample or removing the last of eight
caused an exact failure. Moving the last stall into the preceding
slot while preserving the count caused a timing failure.

## VFP1 stopped tag selection with competing reads

Test 4027 parameters `01` and `02` each completed 320/320 visits
on independent direct SummerCart64 NTSC Expansion Pak cold boots.
Each boot ran both orders and both physical placements. The compact
Default row completed with MATCH in 71.803 ms from USB dispatch to
test end. ZVB3 (#1509 `03`) passed 306/306 visits and the full VFT1
holdout (#2717 `05`) passed 108/108 on the same candidate.
[Fixture and address layout](../vi-fetch-timing.md#first-fetch-selection-with-another-rdram-requester)

The worker at `0x801a8000` brackets CURRENT 158→160 in 35–38
Count and stops VI on CURRENT 164. Its two RI_REFRESH reads
straddle one BANK change with refresh enabled. The first opens
257–259 Count before the upper beam stamp. The second returns
142–143 Count after that stamp. Both BANK parities were observed.
The CPU donor, incumbent RD_LEN, successor RD_LEN, uncached CPU
load, local SP load and SP_STATUS instructions are at `0x801a81cc`,
`0x801a81e0`, `0x801a81fc`, `0x801a8210`, `0x801a8224` and
`0x801a8234`, respectively.

The table pools both placements and reciprocal orders at each
programmed donor cut across the two boots. Ages are relative to
the upper beam stamp. Each interval covers the SD and SYNC.
It bounds the CPU observation window around an old/new selection.

| VI window and block | Donor aperture (Count) | New / old pairs |
| --- | ---: | ---: |
| Ordinary head | +2950…2952 | 8 / 0 |
| Ordinary head | +2958…2962 | 1 / 7 |
| Shifted head | +2950…2952 | 8 / 0 |
| Shifted head | +2958…2962 | 1 / 7 |
| Ordinary continuation | +3306…3310 | 8 / 0 |
| Ordinary continuation | +3315…3317 | 0 / 8 |
| Shifted continuation | +3315…3317 | 8 / 0 |
| Shifted continuation | +3430…3433 | 6 / 2 |
| Shifted continuation | +3437…3440 | 1 / 7 |
| Shifted continuation | +3445…3447 | 0 / 8 |

The head retained the same transition cuts across the horizontal
translation. The later window shifted with H_START. The empty
vertical window left both banks at their seeds. Near the head,
7 of 16 SP-plus-donor comparisons with intersecting beam and RI
openings and the same sampled BANK changed a quiet new tag to old.
One of 27 continuation comparisons changed old to new. Some tag
changes occurred with the short offer bracket after the donor
bracket. The exact selection edge and posted-store visibility
within these overlapping cohorts remain open.

At the ordinary head, the uncached load opening at +2988…2989
took +9…+15 Count relative to its matched blank visits. The
independent SP local read at +2984…2985 took +8…+15 Count extra.
It returned the new word, as did every solo short-SP tap. These are
signed elapsed times from matched openings within each boot.
They include the observer's return path.

The 1 KiB incumbent RD_LEN bracket was +3407…3411 and the
queued short RD_LEN bracket was +3424…3428. All 24 independent
STATUS taps at +3442…3457 saw `0x0d` (HALT, BUSY and FULL).
All 24 independent local taps still saw the old word at
+3489…3573. Both transfers and their guards were complete at
settled readback. This establishes the queued SP side near the
shifted continuation. Every queued-donor visit with visible VI
retained the old continuation tag. The fixture cannot observe
VI readiness behind the incumbent directly. The two blocks
therefore have different measured apertures, while an exact
shared priority rule and FIFO occupancy remain unresolved.

Both pinned native engines completed the exact 320-visit ROMs in
both orders. Every native row returned the bank-check flag and
the native packets provide no old/new VI selection comparison.
The signed CPU and SP return measurements are retained alongside
those verdicts. At the ordinary head the matched CPU ranges were
−3…+4 Count in ares and +7…+18 Count in Mupen. The matched local
SP read ranges were −1…+1 and +18…+32 Count, respectively.
These are each engine's own visible-minus-blank comparisons.

| Scope ROM | SHA-256 |
| --- | --- |
| VFP1 `01` | `09af5afb41da6258b9a6df06a0e02afe824973d22a135f21257ae3fe4ce7ecc4` |
| VFP1 `02` | `3f588d7a050bae5ecd7921e683e749b09649cfd5b5fcb767d6fae569a45c66f2` |
| Compact preflight | `72f62e1df1abd9f29f59552c4ce1e30170571d84278d982df7e15137d0288c3a` |

The exact addressed request SHA-256 is
`202d351983d598c1366444160dd0360066905fdaaa36ca1785c24b2e5205c996`.
The evidence is indexed in
`Accu64Validation/runs/rdram-vi-fetch-eligibility-priority-37d4b990d954-scoped/`.
The earlier ZVB3, SPW2 and AQR1 evidence remains indexed under
[arbitration controls](contention.md#cpu-sp-dpc-ai-and-vi-arbitration-controls).

## VFR1 SP donor publication and VI fetch selection

Independent reciprocal direct SummerCart64 NTSC Expansion Pak boots
passed all 296 visits apiece on #4043/1 and #4043/2. Each boot used both
physical placements and the same ordinary, shifted and empty windows.
The warmed sampler at `0x801a8000` bracketed CURRENT 158→160 in 35–38
CP0 Count and stopped VI at CURRENT 164. RI samples opened −277…−257
Count before the upper beam stamp and returned +142…143 Count afterward.
Both BANK parities occurred with the same programmed refresh state.
[Fixture and selectors](../vi-fetch-timing.md#tagged-sp-writes-across-the-first-two-fetches)

The table gives the last uniformly new and first uniformly old SP
donor offers for the continuation in the tested schedules. Each
entry includes both physical placements on each boot. Interior
cuts can select either value, so the offer separation does not
directly date the VI read clock.

| H window | Last uniformly new WR_LEN | First uniformly old WR_LEN |
| --- | ---: | ---: |
| Ordinary | +3304…3306 | +3317…3319 |
| Shifted | +3420…3424 | +3437…3439 |

At the same +3317…3319 SP offer, the ordinary continuation took the
old word and the shifted one took the new word on both boots. A
same-placement pair with matching BANK and intersecting beam and
RI opening brackets reproduces the difference on each boot. At the
graded central cut the same selection split occurred for both the
SP donor (+3347…3349) and posted CPU SD (+3342…3345). Independent
uncached LW probes saw the old backing word before the donor, at
+3253…3272, and the new word by the end of the nearest independent
CPU read for both geometries. Those return brackets were +3364…3382
for SP and +3359…3378 for CPU. The central backing taps did not
change the selected tags. The same-value, same-page disjoint,
remote-disjoint and no-write controls all retained the old VI tag.

Near the head, either direction of tag change appears in pairs
with intersecting beam and RI brackets and the same BANK. The
head cuts leave a repeatable signed shift unresolved. On each
boot three strictly matched backing taps changed the selection
observed in their quiet control. Those taps bound software-visible
data and leave the actual publication edge and in-flight VI read
order unresolved.

The separate SP reader had BUSY and FULL at the +3442…3457 status
cut. Local data was still old at +3489…3571 and new at +4209…4225.
Ares matches those queue/data witnesses, while Mupen64Plus
publishes all six early words before the observer per boot. Both
exact-ROM native replays fail the bank checks. Thus neither supplies
a matched native tag transition on this fixture. Queue occupancy
alone leaves the internal VI eligibility and grant order open.

The draft crossed-CPU check at +3315…3317 saw new ordinary data
in one forward visit and old in its reverse counterpart. Its
raw packets are retained. The final scope measures that cut
without a fixed tag grade and uses the central CPU control above
for the checked crossover. The parent #4027 result and bound remain
independent.

The 14-visit compact scope and 320-visit parent #4027/1 passed. The
unselected Default row returned MATCH in 121.914 ms from USB RUN
to test end under the 200 ms budget. The host suite ran 481
tests with 42 optional dependency skips.

| Scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| #4043/1 | `be4d633a4fc7009e0185cb30be15e657da68fc2c43594bd273ba7d51c756cb56` | `1c04b556405fa68cbb3eededcf11f1f5f17d80890a3ed50a427ab7025a9a068a` |
| #4043/2 | `e792d6cdb2a149171e03e906ad239606d271019501c857e7843209c83ab569ae` | `60594fd3b3833948ad44de7e390dbcb809469ff50c9b1999076ea1f3cdebc0f6` |
| #4043/3 | `5298486e685a8de7d5b4c43827a3986d053c5387fbff248fe31409e7ef13b843` | `a64c0ffd6520dfc889048fa23c91ab9805c6baec70bdfdb28f30a75b2c21466a` |
| #4027/1 | `cbfd547ef55c69b96e3ef1f5243d9444a623df9a1cf0e241d6ff419963c28db8` | `9ec292261cc72de887b34415cb564c32c92597abca585a3aebd952c056d86e6c` |

The exact packets, ROMs, addressed request SHA, pinned components and
signed matched comparisons are in
`Accu64Validation/runs/vfp1-first-and-following-fetch-tag-race-41f54fc4696f-scoped/`.
