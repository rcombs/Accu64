# Peripheral contention qualification

[Qualification overview](../qualification.md) · [Test documentation](../contention.md)

## Short default contention and audio checks

Independent cold boots of `main` at `58e0fea` and the rebased candidate
at `d672fa9` used libdragon `e356bf3f56f7`, the original NTSC N64 with an
Expansion Pak, direct SummerCart64 USB launch, and four neutral controller
responders. Each boot followed about 5.03 seconds powered off.

| ROM | SHA-256 | Rows | Exact matches | Timings in bounds | Observations | Expected fault | Skips | Complete USB report |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Main | `24031f9d19430e78aaed63a6e9a5302ba4e40023f7f00de647784d272ef58e7c` | 1,015 | 412 | 145 | 284 | 1 | 173 | 120.913 s |
| Candidate | `dd85f6fd7292807bd8680f035014af202f289a93aebadb382509dedd9bb32cb7` | 1,046 | 412 | 145 | 280 | 1 | 208 | 90.263 s |

Times start at power-on and include the startup countdown. All 31 new
default rows completed. The 35 replaced rows reported intentional
on-demand skips. All other verdicts matched by ID. Targeted USB runs
of #24, #524, #1431, and #421 also completed on the rebased ROM.

The #1431 fix keeps snapshots in registers across the closely spaced
scheduled writes. Before rebasing, two cold batches and five targeted
reruns matched. The five raw rerun packets contain 100 arm traces with
scheduled writes bracketed 3–8 Count after the targets, inside the
existing 96-Count window. The original full DAC and contention workloads
also completed through targeted USB selection.

During the comparison against the earlier main revision `bbd05e3`,
the first candidate boot reported port 2's reset-reply bitmap `0x2` in
#544. The same bitmap is recorded for the earlier baseline `d0a6d3a`
in the earlier graphics acceptance qualification.
The identical-ROM repeat matched all unrelated outcomes and passed three
explicit #544 reruns. Its archive retains the initial failure and the
passing comparison separately.

The validation archive under the rebased candidate hash retains both
ROMs, revision metadata, full USB transcripts, and the per-ID comparison
in `short-default-landing/`. OBS did not respond to the screenshot
preflight on the first rebase, and the existing screenshots remain.

## Serialized domain-1 PI timing under VI

Standalone ROM
`43bd4d2fe05cc5bd30a4733f83a2f696ce848ca11f42ffc47c9e96af471918ed`
completed 324 transfers on three independent cold NTSC boots
with direct SummerCart64, an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. All payload, guard,
terminal cursor, ACK and duplicate-completion checks passed.
The three blocks used the same RDRAM destination on every
visit and were issued at VI halflines 208, 288 and 368.
PI domain-1 LAT/PWD/PGS/RLS read back as `40/12/07/03`.
[Fixture and decoder](../memory.md#serialized-domain-1-pi-dma-under-vi-scanout)

The table pools the 162 issue-to-raw MI.PI brackets from
the three cold boots. Offsets are bytes into a 512-byte
PI page. The paired column subtracts the blank bracket from
the visible bracket at the same offset, block and visit.

| Offset | Block | H_START zero (Count) | Visible (Count) | Visible minus blank (Count) |
| ---: | :--- | ---: | ---: | ---: |
| 0 | First 4,096 B | 36,531–36,629 | 36,606–36,777 | −23 to +245 |
| 0 | Second 4,096 B | 36,490–36,567 | 36,606–36,679 | +39 to +188 |
| 0 | Final 2,528 B | 22,525–22,634 | 22,641–22,675 | +17 to +150 |
| 2 | First 4,096 B | 36,532–36,556 | 36,784–36,841 | +228 to +309 |
| 2 | Second 4,096 B | 36,532–36,588 | 36,669–36,705 | +81 to +172 |
| 2 | Final 2,528 B | 22,515–22,549 | 22,622–22,679 | +74 to +163 |
| 256 | First 4,096 B | 36,543–36,654 | 36,679–36,777 | +25 to +233 |
| 256 | Second 4,096 B | 36,543–36,588 | 36,669–36,728 | +81 to +181 |
| 256 | Final 2,528 B | 22,589–22,688 | 22,693–22,717 | +5 to +128 |

The first two cold boots set the decoder's grading bands
with 64 Count of slack on each side, rounded outward
to 20 Count. The third cold boot passed every band.
On the exact same ROM the pinned Mupen core `5156cb4d0d40`
missed 9 of 54 bands, and the pinned ares executable
`c2f77240a7e0` missed 51 of 54. Both passed the functional
checks.

The raw observer holds CPU delivery until after observing
the edge. On the first block, raw MI.PI to the unmask request
was 42–135 Count and the request to the post-ACK libdragon
callback was 180–978 Count. On the last two blocks those
intervals were 43–96 and 180–375 Count. The separate observer
leaves delivery enabled throughout. Its callback to token post
took 46–106 Count, and the post to foreground receipt took
29–116 Count. Those software intervals are observations.
The original title measurements bracket a different endpoint
at kernel handling.

### Integrated PI launch phase

Rebasing the ROM grader onto `010f528` moved the clock epoch to
`8005EDD0`. It shared a D-cache index with the live fields near
`80260DD0` for visit 0 of the visible +2 arm. In two scoped replays,
its first WR_LEN bracket closed 150–151 Count after its target and
its lower DMA duration bound fell below the qualified 36,720 Count
minimum. Other visits to that arm and all other brackets passed.
The same arm on unchanged `010f528` closed 47–51 Count after its
target and passed with a duration bracket of 36,771–36,822 Count.
Both ROMs read the same cartridge page into the same RDRAM destination.

Holding the schedule in registers and storing witnesses after WR_LEN
reduced the write bracket to two Count. This also advanced the issue
phase. The same arm still fell below the band when the write closed
16–19 Count after its target.

With an explicit 24-Count delay, the visible +2 first-transfer brackets
closed 40–43 Count after their target. Across three scoped replays the
duration brackets for those nine visits lay within 36,777–36,814 Count.
All 162 scored brackets passed with the original bounds.
[Full-suite comparison](landing.md#rom-verdicts-and-timing-placement-on-current-main)

### Instruction-cache-stable raw PI IRQ poll

The PI callback dispatcher in the previously failing #1137 layout
used the same I-cache index as #1443's closing Count path. The
callback ran between transfers and evicted that line. On the next
transfer, the positive MI.PI sample incurred the refill before
the closing timestamp. Moving the Count read into a branch delay
slot still allowed a cold branch target to stretch the bracket.
In a matched layout, filling that target reduced all 162 observed
bracket widths from 39–58 to 17–18 Count.

Revision `d2a1604f` takes both Count reads and the MI.PI sample in
one aligned, assembler-checked cache line. The closing read
precedes the branch. With the new loop deliberately linked to the
callback dispatcher’s I-cache index, #1443 passed startup and three
scoped reruns. All 162 captured brackets were 17 Count wide and
met the existing limits. The same poll passed the default, phase,
audio, and cause profiles on the earlier build at `10d7983`.

The landing ROM, SHA-256
`9d2186b36c4148e5dbc8b18a68f4a5c72875c194776b11467693736ebd0bb5ac`,
was built on `3ea5000` using libdragon `e356bf3f56f7`. The original
NTSC N64 with an Expansion Pak used direct SummerCart64 USB,
four neutral controllers, and isolated 4 Kbit EEPROM. The cold
startup batch and warm `ALL` each completed 1,072 rows with 413
exact matches, 145 timings in bounds, 293 observations, one expected
fault, and 220 expected skips. Both
batches passed with zero failures and zero unexpected skips. The
archive under the tested ROM hash retains the landing USB reports
and both ROMs. The earlier archive under
`ad63ee805f6056a797768cb8b1b0b9ac4cb384a5a6e58afedff0af9e14103197`
retains the branch-placement controls and raw packets.

### Phase-matched PI publication at offset 192

ROM `1e05d0b90e93d38a5d95e4c6a451845292a36b5511445cc8339ce72470954ce3`
passed 144/144 functional arms on each of two independent cold direct
SummerCart64 boots. The console was NTSC with Expansion Pak and four
neutral ports. Both boots used a 5.030-second off interval. Every
planned within-boot comparison had overlapping actual issue-phase
brackets. The priming transfer led the matched +192 transfer by
95,061–95,163 Count. The device snapshots show zero AI_LEN and idle AI
in all tested arms.

These are the pooled +192 issue-to-raw MI.PI intervals from the no-read
sham, with processor delivery held.

| Launch halfline | Scanout | First transfer, Count | Prior transfer completed, Count |
| ---: | :--- | ---: | ---: |
| 208 | H_START zero | 36,541–36,657 | 36,527–36,613 |
| 208 | Visible | 36,644–36,724 | 36,642–36,757 |
| 288 | H_START zero | 36,542–36,644 | 36,536–36,631 |
| 288 | Visible | 36,623–36,753 | 36,628–36,755 |

The last-word tap observed the final value in 11 of 16 +192 visits
per boot. The other visits retain the last sentinel with no positive
sample in the aperture. In those 22 observed transitions, the
last-word-to-raw interval spans −62…+197 Count. No positive tap
stayed MI.PI-clear on the following read. The tap and sham each
preserve their actual raw brackets so read perturbation can be
estimated independently.

When delivery was enabled at issue, the +192 exception-entry Count
preceded the callback by 288–738 Count and callback preceded foreground
return by 159–238. Those measures include the vector observations
and SDK service. All original payload, final cursors, callback count,
ACK and guard checks passed in both the phase matrix and the version 1
control.

Scoped pinned ares and Mupen captures passed all 144 functional arms.
Ares was +12…+355 Count later than the console in all 32 matched
+192 no-read comparisons. Mupen's signed range was −207…+141 Count,
with 23 overlaps, five early and four late. Component identities,
native and physical ROMs, signed observer comparisons and the original
packets are in
`Accu64Validation/runs/1e05d0b90e93d38a5d95e4c6a451845292a36b5511445cc8339ce72470954ce3/`.

The original version 1 bands still accept all three archived
standalone captures. In each new full-ROM cold repeat, three
version 1 first-block +2 blank witnesses put their upper edge
4–17 Count outside the published band. Both of those archived startup repeats also
report a #398 difference.
[Fixture and decoder](../memory.md#phase-matched-4-kib-pi-publication-and-delivery)

### Offset-192 PI with a short predecessor and queued PCM

ROM `01fcd3f3420a11fdf35f5f11530c4403d94c4a4495c1bd9fcbbe667b3d8eef0b`
passed all 96 arms on each of two direct SummerCart64 NTSC cold
boots with Expansion Pak, four neutral controllers and 5.030 s
relay off. The leading and measured WR_LEN brackets were separated
by 38,184–38,295 Count. The measured launch apertures span +533…+651
Count after the observed edge at halfline 208 or 288. BUSY and FULL
were set at the queued checkpoints. AI_LEN went from
1,008 at the early checkpoint to 904 before the measured transfer
and 696–704 at the final checkpoint. The actual age since the
second PCM offer was 38,812–39,026 Count at the measured PI offer.

These signed intervals pool reciprocal visits with intersecting
PI openings. The raw column uses the masked no-read sham.

| Paired contrast | H_START | Issue to raw MI.PI, Count | Issue to normal pre-ACK entry, Count |
| --- | --- | ---: | ---: |
| Queued AI minus idle | Zero | −110…+177 | −25…+55 |
| Queued AI minus idle | Visible | −171…+154 | −33…+79 |
| Short pair minus isolated | Zero | −190…+105 | −48…+27 |
| Short pair minus isolated | Visible | −170…+124 | −99…+29 |
| Visible minus zero | | −38…+287 | +63…+176 |

The raw AI and short-history differences bracket zero in all
matched shams. Normal delivery has a positive visible-minus-zero
difference in all 32 matched pairs. At overlapping PI and PCM
ages, the queued short-history shams span −110…+90 Count with
H_START zero and −170…+122 visible. The raw data retain each
specific halfline, observer, age bracket, and AI_LEN.

The final-word tap observed a positive sample in 23/32 and 21/32
visits. Its publication-to-raw bracket spans −49…+199 Count.
Every positive tap overlaps its raw MI.PI bracket, and the following
MI read sees PI pending. The ordinary pre-ACK vector-to-callback interval is 801–937
Count and callback-to-foreground receipt is 238–367. These
include the fixture's observer and SDK service. Both buffers
pass payload, terminal cursor, last word and guards. Every
measured transfer produces one acknowledged completion.

Both scoped native targets under lock `a49d2fc7` pass all 96
functional arms. Mupen core `3385d37e` sees zero positive tap
visits. For the phase-matched normally delivered arms, native
minus N64 is +5…+95 Count with H_START zero and −115…−5 visible.
Pinned ares `cf2d580e` is +206…+292 and +77…+195 respectively.
Its tap sees 6/32 positives. All signed native residuals remain
available separately from the hardware timings.

The first cold boot also passes the 144-arm long-gap phase
mode and all 108 published version 1 transfer checks. On that
boot, the idle short-minus-long raw sham is −109…+99 Count with
H_START zero and −103…+186 visible at matched issue phases. Each
history uses its own priming destination and observation schedule.
Cold B matches all 1,015 default result IDs on unchanged main.
Cold A differs only in #1464's `BAD_REFERENCE` timing verdict.
An earlier main capture recorded the same #1464 signature.
Both contemporary default baseline boots and the additional
current-main cold boot and four targeted reruns pass #1464.
The PI topic remains separate pending resolution of the
default-suite timing difference.
Exact ROMs, console transcripts, raw packets, source patch,
component identities and matched comparisons are in
`Accu64Validation/runs/01fcd3f3420a11fdf35f5f11530c4403d94c4a4495c1bd9fcbbe667b3d8eef0b/`.
[Fixture and decoder](../memory.md#offset-192-pi-with-a-short-predecessor-and-queued-pcm)

### PI-only Cause.IP2 near the final word

ROM `4974a5bb04d0228c4131d686da7e5304ccae70d368329ccb19c98638cc103e51`
passed all 192 Cause arms on each of two independent NTSC N64 cold
boots with an Expansion Pak, direct SummerCart64 launch, four
neutral ports and 5.030 seconds powered off. The same ROM passed
the original 108 transfers and their published timing checks,
the 144-arm long-gap phase matrix and the 96-arm PCM matrix.

| Cause observer | Last-clear to first-set IP2, Count | Word or sham aperture, Count |
| --- | ---: | ---: |
| Register-only sham | 4–8 | 1–2 |
| One uncached final-word load | 7–31 | 17–34 |

Of 192 word visits, 109 returned the final word. Twenty-four word
apertures overlapped the observed IP2 bracket and all 24 returned
the final word. The packet keeps both brackets and the sampled
Cause before and after the read. MI and PI were checked outside
the aperture, and CPU delivery stayed disabled until the final
pending-state sample.

With AI idle, all 48 phase-matched no-word pairs have a positive
visible-minus-blank IP2 difference, spanning +67…+254 Count. The
queued equivalent is positive in 46/48 pairs and spans −76…+272.
The visible delay is therefore already measurable at IP2 with
CPU delivery held. The same-ROM ordinary pre-ACK control remains
separate. The matched tap-minus-sham contrasts contain both signs
and include the actual tap and PCM-age brackets.

The full cold and warm comparisons against unchanged `5fe8b58`
preserve all 1,047 result IDs. The exact-ROM repeat completes both
`ALL` runs and all three documented shuffles with zero unexpected
results. The first attempt completed cold and both warm batches,
then stopped after the #1285 save-window marker during its first
shuffle. The archive keeps that transcript and the earlier
occurrence of the same marker before the PI Cause change.
The completed comparison and raw Cause, PCM, phase and default
packets are retained under the measured ROM hash.
[Fixture and decoder](../memory.md#pi-only-causeip2-near-the-final-word)

## PI entry drain and INFO timing bounds

### Landing integration on current main

The landing integration was clean-built on `a884fef` with the pinned SDK;
its displayed source build ID was `d988dc1`. ROM SHA-256
`bab4c79f2528f027354e8d3fce2ee7445f99a07b29aab3d88bb4498686902f9a`.
The NTSC N64, Expansion Pak and EverDrive-64 X7 loaded the ROM over
volatile USB after 5.030 seconds powered off with four neutral controllers.
The cold batch completed all 579 rows with 205 exact matches,
141 timings in range, 231 observations and one expected breakpoint.
Only the known X7 format difference at 139 remained. No rows were skipped,
pending or missing, and there were no unexpected faults.

ID 600 passed cold, in a full runtime `ALL` batch, and in all 26 explicit
reruns: twenty with four controllers before `ALL`, one after `ALL`, and
five after switching to P1 alone. INFO 539 and reset/identify 544 passed
with both controller layouts. All 34 complete generations had no other
exceptions. The runtime batch recorded 139 timings and 233 observations;
the two paced-FullSync rows become observations after display startup.
The earlier runtime failures documented below did not recur in this
integration. The console was powered off, neutral playback restored,
and the shared queue released normally.

The three checked-in ordinary-view captures come from this clean run.
All were visually checked, and their optical packets matched USB
(generations 1, 1 and 2). The cold transcript passed
`tools/check_text.py --rows 579 --allow-everdrive-boot 139`.
Wire SHA-256
`eaefdc598ed03c6c7f27bef1216e3b4a2f6dd81a1685e118e70b30dc2b5acf62`;
text SHA-256
`89ac35a0ef9670bf83808e568fbaf37ea50c1424bfdf59b6278caa0cd828db2d`.

An earlier incremental integration build retained objects compiled with
pre-rebase flags. That diagnostic ROM (`c957dda8…bfb8e75`) moved the
paced FullSync buffers by 8 KiB and failed timing 378. A clean rebuild
restored their qualified addresses; the final integration passed 378
without changing its timing bounds. That diagnostic capture is retained
separately from the qualifying run.

### Earlier control comparison

The PI ownership and INFO range changes were built on `e97983e` with the
pinned libdragon SDK. ROM SHA-256
`e3eb87d3f8240730cd89d02e738076e0e7f3af5f181cbb52c3399e71f16705e9`.
The shared console queue supervised both the candidate and baseline runs.
Each used the NTSC N64, Expansion Pak, EverDrive-64 X7 volatile USB loading,
and a 5.030-second power-off interval with four neutral Teensy controllers.
This validates the local X7 setup; the user-reported JP console and 64drive
were not available for this run.

The candidate cold batch completed all 576 rows: 202 exact matches,
141 timings in range, 231 observations, one expected breakpoint, and the
known X7 boot-format difference at 139 (format bits 2 rather than 0).
There were no skips, missing observations, out-of-range timings,
unexpected faults or pending rows. The cold transcript passed
`tools/check_text.py --rows 576 --allow-everdrive-boot 139`.

ID 600 matched zero on the cold boot, in a full runtime `ALL` batch, and
in all 26 explicit USB reruns. The explicit reruns comprised twenty with
four controllers before `ALL`, one after `ALL`, and five after switching
the fixture to P1 alone. All 34 result generations were complete.
USB round trips for IDs 24 and 524 also completed.

INFO 539 and reset/identify 544 passed in the cold batch, the full runtime
batch, and targeted reruns with four controllers and P1 alone. The INFO
brackets exercised both the early and slower four-controller groups.
The following spans include the cold, runtime and targeted cohorts, with
repeated publication of an unchanged cohort counted only once.

| Command | Responding controllers | Poll-bracket endpoint span, Count | Accepted range |
| --- | ---: | ---: | ---: |
| INFO | 4 | 77,394–77,689 | 77,330–77,826 |
| INFO | 1, P1 | 75,330–75,361 | 75,021–75,487 |
| Reset/identify | 4 | 76,674–76,741 | 76,610–76,821 |
| Reset/identify | 1, P1 | 75,066–75,121 | 75,021–75,247 |

The extra runtime `ALL` batch was not a clean full-suite qualification:
854 measured 780 against 710–726, 856 measured 100,032 against
74,624–81,824, and 1022 returned failure bit 25 (`0x02000000`).
All three passed in the candidate cold batch. Their cause remains open.

An unmodified `e97983e` control, built with the same SDK and Git build
identifier, ran the same command sequence. Control ROM SHA-256
`81962facb9dbfb9cb8b1b95b5050efbd99638dff504092fdd6b3aa1ed53d1b31`.
Its ID 600 passed cold but skipped all 26 explicit reruns and the runtime
`ALL` execution with reason 1. The control reproduced the runtime failures
at 854, 856 and 1022 with identical result values, establishing that these
failures also occur without the PI and INFO changes. Its cold batch also
recorded the old INFO-range failure and a separate 1024 bitmap
`0x00820820`; the candidate cold batch passed 1024.

The three refreshed ordinary-view screenshots were visually checked, and
their checksummed packets matched USB generations 1, 1 and 2. Earlier
photo-mode captures retain their original qualification. Both hardware
jobs released normally after powering off and restoring neutral playback.

Candidate USB wire SHA-256
`14a94dc615fb54ec02782fe20e563b5d5d745c94168ab91450c6e724efe9d6fd`;
decoded transcript SHA-256
`825cf44225654489c87221fb45ae5643b9e3d97cb0a79cbef1a7c8199b60454d`.
Control USB wire SHA-256
`4f3489f998376f8422f4621c8e6e2887866b1989795e407f96c20039b6074a8c`.

## Integrated memory and contention suite

The 546-row suite integrates the memory/combined-contention probes and fast
mode on top of `0fba356`, including the newer CPU, RSP and controller timing
checks. It uses the [pinned libdragon SDK](../development.md#build-locally). The full ROM has
SHA-256 `902b1b8daff58f32a46193c0abd6fbef5a98c298f136e2f8375ba16833dc9933`;
the fast-start ROM (`ACCU64_FAST=1`) has SHA-256
`0a7246a01a71af49040c20062a8fbf6010dc0bdc14dc2bafd821268c38772126`.
Both were cold-booted from volatile USB on the NTSC N64 with Expansion Pak,
EverDrive-64 X7 and neutral Teensy replay on all four controller ports.

| Result | Full cold boot | Fast-start cold boot |
|---|---:|---:|
| Exact matches | 190 | 190 |
| Known boot difference, ID 139 | 1 | 1 |
| Timings in range | 122 | 122 |
| Known replay-board INFO timing outside range, ID 539 | 1 | 1 |
| Recorded observations | 231 | 215 |
| Intentional fast skips | 0 | 16 |
| Unintentionally missing observations | 0 | 0 |
| Expected faults | 1 | 1 |
| Other faults or pending rows | 0 | 0 |

The known boot difference remains `VI_CONTROL = 0x00013002`. ID 539
reproduces the replay board's early port-2 INFO response documented in the
controller qualification below. Its reference was preserved. Runtime
batches also encountered the existing PI 600 entry-state guard (skip reason
1); the cold batches did not. All memory/contention witnesses and retained
audio checks passed. No timing expectations were relaxed for this landing.

### Modes and phase controls

USB `FAST` completed in **18.035 seconds** and `ALL` in **43.423 seconds**,
including their reports. Fast mode omits only audio observations 412–415
and dense combined PI/SI cohorts 824–835 with reason `0x00020000`.
All other memory probes, core gameplay combinations and both
refresh-anchored profiles remain enabled. The fast-start cold boot checks
the build option independently of the runtime command. `RUN 412` completed
in 2.315 seconds; `ALL` restored all 16 excluded rows.

Fresh `RUN 836` and `RUN 842` cohorts completed in 2.388 and 2.395 seconds.
The cold refresh-anchored VI/RDP/AI and VI/RDP/AI/SP profiles reported maximum
edge brackets of 35 Count each (about 0.75 microseconds). Their
starting-phase envelopes were 190–320 and 203–342 Count after the observed
marker. These are measured polling bounds, not electrical bus timestamps.
`RUN 900` also verified the relocated memory ID. The provisional `mem.*`
range 700–798 is now 900–998 to preserve main's existing COP1/refill IDs;
older transcripts retain their original IDs and ROM identities.

### Evidence and checks

[Reference rows](../landing-reference.txt) preserve recovery, audio and all
153 memory/contention rows from the full cold, runtime-fast and runtime-full
batches. [Provenance](../landing-reference.json) records both ROM hashes,
source revision, full transcript/wire hashes, counts, expected exceptions,
command timings, optical packets and durable archive locations. The raw
captures and pinned ROMs are retained under the runbook's
`~/Library/Developer/Accu64Validation/runs/<ROM SHA-256>/` directory.
Earlier memory measurements remain in the separate
[pre-integration qualification](../memory-qualification.md).

The full cold report transferred 43,872 text bytes in 0.215 seconds; launch
to its first report took 44.303 seconds. CPU 24 and SI 524 USB round trips
completed on both builds. The three README screenshots show the full cold
summary, first result page and CPU 24 timing detail. The fast summary below
shows 215 observations, 16 skips and zero missing observations. Corrected
640×480 images were visually inspected, CRC-decoded and checked against
the corresponding USB generations.

Every commit boundary built successfully and passed its host tests.
Both final build modes reproduce their qualified ROM hashes. All 12 host
tests and the extracted-reference validation pass.

![Integrated fast-start summary](../screenshots/console-fast-integrated.png)
