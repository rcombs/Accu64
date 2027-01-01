# RDP command fetch and completion qualification

[Qualification overview](../qualification.md) · [Test documentation](../rdp.md)

## Pending-wrap polling placement

On an original NTSC N64, #1431's first live-linear visit reached the
successor at 1,303,326–1,303,608 Count after release on the cold batch
and 1,303,245–1,303,518 on warm `ALL`. Both runs still passed because
the other visits overlapped the reference. The compiled poll repeatedly
read the report's IRQ witness at `802610D0` and wrote a stack snapshot
at `807F90D0`. The two addresses share data-cache index `10D0`.

Moving the trial stack down by `0x120` bytes on the same ROM brought
all eight live-linear visits into 1,233,793–1,234,447 Count. All 1,048
verdicts matched by ID on both cold and warm batches. A separate
observer that stopped reading the report on every poll eliminated the
large outlier but moved four modes outside their calibrated timing
bands. The placement fix keeps the original observer and puts the live
trial outside its stack's data-cache indices.

The original and displaced-stack ROMs used direct SummerCart64 launch,
an Expansion Pak, four neutral controllers and libdragon `e356bf3f56f7`.
The validation archive for the stack control
`77a5671801648f3ade974c25dd3045366a0ed07abec9201524110483bbb61371`
retains the two-instruction frame change and the raw packets. A fresh
cold replay of `ffd68a8` also showed the slow live-linear visit and
reported `MATCH`. Its previously archived `DIFFERENT 2` did
not reproduce.

With the placement fix applied to `fccd429`, all 40 arms from the
cold and warm diagnostic packets passed the existing schedule, cursor,
data and timing checks. The eight live-linear visits all reached the
successor in 1,233,791–1,234,259 Count. Both full batches matched
the `fccd429` baseline on all 1,047 verdicts. The raw export changed
two instructions after the measurements. The uninstrumented ROM
`3b231caebaf91c75d79872e235f0930e92c77ef542cf6ce2e968da5ea5019218`
also matched every baseline verdict on an independent cold boot and
warm `ALL`. The archive for ROM
`cb54dacc7d3eb90dcd733e3e9a8c00d12e5c8230689bb4dba59e454d3d32df45`
retains both ROMs, the full transcripts, the raw packets and the
per-ID comparisons.

### Fixed-address cache control

The on-demand `RUN 1431 conflict` and `RUN 1431 disjoint` profiles
completed all 20 visits in both orders on three direct SummerCart64
cold boots. The original NTSC console had an Expansion Pak, four neutral
controllers, and a dedicated 4 Kbit EEPROM. The relay-command off
intervals were 30.701, 31.297, and 30.653 seconds. Every observer
recorded stack pointer `807F9300`. The first scout used the default
192-Count cadence and the conflict observer fell over 100,000 Count
behind schedule. The qualified pair uses 256-Count slots. The
maximum lateness across the six scoped packets is 12 Count.

The conflict-first boot and the independent disjoint-first holdout
intersected at release +4,101 through +4,102 Count from the trial
epoch. Both retained the same live-linear command state and surface
hashes. The first live-linear visit yielded these intervals in Count.

| Milestone | Conflict | Disjoint | Signed difference |
|---|---:|---:|---:|
| Release to successor CURRENT | 1,307,133–1,307,470 | 1,232,382–1,232,720 | +74,413…+75,088 |
| Release to terminal CURRENT | 1,355,007–1,355,344 | 1,276,925–1,277,265 | +77,742…+78,419 |
| Release to raw MI.DP | 1,366,525–1,366,858 | 1,287,935–1,288,268 | +78,257…+78,923 |
| Terminal CURRENT to raw MI.DP | 11,182–11,850 | 10,672–11,341 | −159…+1,178 |

The other first-profile cold comparison missed the release
intersection by one Count. Its absolute measurements remain in
the archive. The live-linear delay persisted through the later
matched visits. The shared-index intervention establishes that
observer traffic can delay successor admission with an unmoved C
stack. The original stack control's cold-only behavior remains a
separate observation.

The exact same ROM on staged ares `e9253a6` with detached posted-SI
completion passed the functional checks and had a live-linear
successor contrast of −334…+336 Count across four visits. Mupen with
the staged `f03f483` renderer already had CURRENT `1A8E40` at the
first live-linear cut, versus `1A6140` on the console. Both Mupen
profiles completed 20 visits. Several arms finished before a
pending poll could store the tagged snapshot, which precluded
a paired timing score. Native component
receipts are bound to reference lock `46208f0456a3`.

The validation archive
`a28fa292307c6599b3b27b79d17218074bb1e6b90295a98b2d0b6f013ce09949`
contains both ROMs, raw console and native packets, per-visit
Count and register brackets, and the timing comparison. The
candidate had identical verdicts for all 1,072 IDs through
the cold run, two warm runs and three shuffles, with zero
failures or unexpected skips. Unchanged main `f253ef8`
reproduced its existing #1431 timing miss in the cold batch and
ordinary rerun. The raw rerun had matched release and cursor
apertures, with the difference accruing before successor entry.
An independent scoped boot of main passed #1431 and #1511.
The candidate preserves the ordinary observer bytes and timing bounds.

### Alternating snapshot targets

Two independent direct SummerCart64 cold boots of ROM
`6fba4e77ce1fef1571a2c1b4c6b2bcfa7438a249efd532da2c15a5cfd6e05b03`
completed all 80 numbered visits each with an NTSC Expansion Pak
console, libdragon `e356bf3f56f7`, and four neutral ports.
The second boot reversed the four schedule runs. The copied
observer, snapshot addresses, RDP commands, and stack
`807F9300` are fixed across schedules. Maximum poll lateness
was five Count for the alternating and disjoint schedules,
and 12 for fixed conflict.

These are signed Count intervals against the matched fixed
disjoint live-linear visits from the same boots.

| Snapshot schedule | Successor CURRENT | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: |
| Fixed conflict | +73,138…+75,088 | +76,724…+78,159 | +77,235…+79,179 |
| Alternating, conflict first | +40,627…+42,062 | +42,419…+43,604 | +42,675…+44,111 |
| Alternating, disjoint first | +40,886…+42,065 | +42,675…+43,600 | +42,931…+44,110 |

Three live-linear visits share a release aperture across all
four schedules and match the launch state, commands and final
surfaces. Their alternating successor delay is 55–58% of the
fixed-conflict delay. Five of seven eligible comparisons
between the alternating orders include zero at successor entry.
The other two have opposite signs. The alternating-versus-disjoint
terminal-to-IRQ contrasts all include zero.

Selected ares `e9253a6` under lock `6515ba671133` completes
all 80 arms with default SI timing. Every live-linear successor
contrast includes zero. Its first visit reaches the successor
near +670,600 Count in all four schedules. A passive observer
reproduces the four native packets byte for byte and gives
these counts while DPC has unread bytes.

| Snapshot schedule | Write-allocates at the conflict target | Dirty evictions by the source load |
| --- | ---: | ---: |
| Fixed conflict | 22,987 | 22,972 |
| Fixed disjoint | 0 | 0 |
| Alternating, conflict first | 11,493 | 11,492 |
| Alternating, disjoint first | 11,492 | 11,480 |

The detached refill-to-raster timing trial also completes all
80 arms. Its matched live-linear successor contrast is
+35,248…+35,920 Count for fixed conflict and +17,073…+17,744
for alternation. The four-way release matches give 48–50% of
its fixed-conflict delay for the alternating schedules.

The hardware records the store schedule and tagged words.
The refill and eviction counts are observations of the native
cache implementation. The archive under the ROM hash retains
the original packets, signed intervals, layout proof and native
build receipts.

[Fixture and decoder](../rdp.md#alternating-snapshot-targets-at-the-same-cadence)

### Early old-range timing calibration

The archived direct-console #1431 replay from main `f253ef8`
returned `DIFFERENT 0x10`. Its raw packet
`59c3b11b76db97f50ca21256168c4c14cf01d55c29608ecdc893e673e685c40b`
passes the independent schedule, device, interrupt and surface checks
for all 20 visits. The 16 timing misses cover every held and live
configuration with a nonempty old range. The drained control passes.

Against the companion passing packet in archive `a28fa292…`,
successor entry for the faster boot was 500–2,478 Count earlier
across the four live and held modes, comparing both endpoints.
Terminal CURRENT and raw MI.DP shifted with it. The
successor-to-terminal and terminal-to-DP differences each include zero. The release and
initial cursor match. The poll lag stays at five Count or less.
The retained observations place the difference before successor
entry. They leave its device-level cause unresolved.

A fresh cold boot of main `d01c9ce` passed the default suite
and #1431. The byte-identical #1431 overlay on ROM `51e6b2fb…`
reproduced all 16 timing misses during the full suite and twice
in scoped replays. Both scoped packets pass the independent
functional decoder. Their new minima agree with the earlier
old-range shift and extend some lower bounds by up to 292
Count. The stage from successor entry to terminal CURRENT and
the stage from terminal CURRENT to raw DP still pass their
original checks.

The #1431 calibration includes the measured lower bounds for
the early nonempty-range milestones. It includes the archived
range and both new captures. The drained control, both
post-admission intervals, and the separate #1511 and fixed-address
collision controls retain their original criteria. The fixture's
assembly and timed instruction layout are identical.

| Direct console packet | SHA-256 |
| --- | --- |
| Current main control | `cb713ec480e70fd16028ef118964623a96910ab842fc47651afbb3a8824fd6fb` |
| Uncorrected candidate, scope A | `497ca66aea33d94ad1199af9cd6e2add0383e66afb7ac6b72ef426fb1e777ebd` |
| Uncorrected candidate, scope B | `d009de4de9111a9207b4538d74168e743ecfa7c967188ba291d8adfbae9d0e52` |

[Fixed early and late polling](#fixed-early-and-late-polling)

### Rebasing and landing

Separate direct SummerCart64 cold boots of main at `759f87d` and
the rebased fix at `856af82` used the original NTSC N64 with Expansion
Pak, four neutral controller responders and libdragon `e356bf3f56f7`.
Each run completed the default startup suite, USB selections #24 and
#524, and warm `ALL` without a reset.

| ROM | SHA-256 |
| --- | --- |
| Main | `39cd423b8f9873613e99a9ead5bd9324e2da6012d0aa58ef91b584215d2ed2d3` |
| Candidate | `f82745cc15b6415e6d1449d572c3d7e50584a6a20a5741a57cf950b817b90865` |

On main, #1431 returned `DIFFERENT 2` in both full batches. The
candidate matched #1431 in both batches. The other 1,047 verdicts
matched by ID. Each candidate batch had 413 exact matches, 145
timings within bounds, 280 observations, one expected fault and 209
expected skips. The OBS capture helper exited before producing the
first screenshot. The existing screenshots remain.

A separate cold boot of the main ROM with post-measurement USB
export captured the first live-linear visit at
1,303,360–1,303,649 Count after release. That replay returned
`MATCH`, so the raw packet does not identify the two checks
behind the baseline's `DIFFERENT 2` verdict.

The validation archive under the candidate ROM hash retains the ROMs,
complete USB transcripts, the baseline diagnostic and the per-ID
comparison.

## Fixed early and late polling

The #1431 observer runs at `0x80265800`. Its trial and poll work use
separate data-cache indices at `0x80264800` and `0x802652A0`.
The assembly uses no C stack or report accesses during polling. Both
profiles preserve the timed CPU offers, SP yield/resume, RDP command
bytes, and framebuffer checks. #1511 defers the observer until shortly
before successor entry. In the empty-old control it begins earlier to
catch terminal CURRENT and raw MI.DP.

Two original NTSC N64 cold boots used direct SummerCart64 launch, an
Expansion Pak, four neutral controller responders and libdragon
`e356bf3f56f7`. Each boot measured two sweeps per profile, reversing
selector order on the second boot. Across 160 calibration visits the
first poll opened 3–5 Count after the scheduled slot and the greatest
lateness anywhere in either observer was 5 Count. The largest recorded
event bracket was 1,039 Count and straddled a scheduled recording pause.
Command hashes, pixel and guard checks, and SP and DP acknowledgements
matched on every visit.

| Mode | Early release to successor | Late release to successor | Median early minus late |
| --- | ---: | ---: | ---: |
| Held wrap | 1,238,847…1,239,693 | 1,229,310…1,229,964 | 9,632 |
| Held linear | 1,239,038…1,239,692 | 1,229,406…1,229,967 | 9,726 |
| Live wrap | 1,235,776…1,237,388 | 1,226,334…1,227,661 | 9,727 |
| Live linear | 1,235,966…1,236,717 | 1,226,240…1,226,801 | 9,824 |

Values are CP0 Count. The first two columns are envelopes of the measured
negative-to-positive brackets. The last column pairs their midpoints by
boot and visit. The early observer is a defined CPU/RDP interaction with
reproducible bus traffic. The late observer preserves the same command
scenario with substantially less polling during old-list rendering.
The ROM grades each visit against the reference for its profile and mode.

The first full candidate reproduced #1025 `DIFFERENT 0x20` in each
batch. Its RSP program and CPU poll routine matched main. The link
moved the sample table from `0x801290E8` to `0x80129128`.
On the cold run, one tight-poll BNE bracket grew from 33 to 101
Count, putting the paired contrast at 115 Count against the existing
96-Count limit. Moving the live table to `0x801A10E8` preserved the
passing data-cache indices and restored the exact cold-main bracket
of 18,432…18,465 Count. The report gets a copy after measurement.

The full comparison used `010f528` and the candidate with the fixed
#1025 trial table. Both ran the cold suite, two warm `ALL` batches,
and shuffles `1`, `3735928559`, and `1`. The candidate ran a final
warm `ALL` after the targeted tests. The 1,066 shared default verdicts
matched by ID except for #1505 in one warm main batch and #1137 in
both main seed-1 shuffles. The candidate matched both of those IDs
and reported zero unexpected skips or failures in all seven full
batches. #1431 and #381 matched throughout. Two targeted runs of
each pending-wrap observer matched, with 80 raw arms and a maximum
poll lateness of 5 Count.

The earlier candidate recorded one #544 port-2 reset-reply error
with the [documented fixture signature](contention.md). The corrected
ROM passed #544 through all full batches and three explicit replays.
The first miss remains in the archived comparison.

The separate on-demand #1361 recorded one `DIFFERENT 0x100` result
on the corrected ROM. In a visible-scanout, 16-dirty ordered-read
visit, the eight-clock gap issued in 179 Count and the zero-gap
control in 184 Count. The resulting −5 fell outside the existing
−4…+6 band. Both phase checks and the data guards passed. The later
#544 result tables carried the earlier #1361 verdict forward.

| ROM | SHA-256 |
| --- | --- |
| Main | `bc0bcf73ff5478bfbce2b046bbf611cd00849e50ea4ee7fe471ec16840c70bc7` |
| Calibration | `f10bd2745bfb2e397eb7431d665e0450a9a3e005969fa6a627c9a9b79f6d7abb` |
| Early and late observer build | `520f285dd7c711e7c40f4c1bd72ea06fed4eb573a155323b938dd1cf5fcefa34` |
| Candidate with fixed #1025 trial table | `dbafa0f93f88e6d7d18d805c4cce0f63f4955b80aaacfc6cacd509daf96fa615` |

The archive under the last SHA-256 retains the ROMs, both calibration
boots, the exact full transcripts and per-ID comparisons, and the
raw targeted packets.

The [rebased full-suite comparison](cache-writeback.md#current-main-replay)
at `ad67912` repeated both pending-wrap observers and #1025 alongside
the calibrated #1361 test. Both observers passed again.

### Drained-wrap warmup record

The version 3 packet appends the existing 848-byte DRAINED_WRAP
warmup and keeps it outside the 20 numbered trials. The first
pass used the maintained observer and workspace on a cold
direct SummerCart64 NTSC boot with Expansion Pak and neutral
controllers. The #1431 and #1511 reruns both recorded setup 0,
20 numbered attempts and a completed warmup with two SP edges.
The console returned MI `08` and SI `08` at fixture entry.

| #1431 warmup snapshot | Count from epoch, boot A | SP_STATUS | DPC START / END / CURRENT / STATUS | Raw MI |
| --- | ---: | --- | --- | --- |
| Yielded | 1,720–1,795 | `143` | `1A6000 / 1A6000 / 1A6000 / 0A2` | `08` |
| Resumed | 2,528–2,604 | `343` | `1A6000 / 1A6000 / 1A6000 / 0A2` | `08` |
| CUT | 3,971–4,047 | `343` | `1A4800 / 1A5E60 / 1A48F0 / 162` | `08` |
| SETTLED | 60,228–60,303 | `343` | `1A4800 / 1A5E60 / 1A5E60 / 080` | `28` |

The recorded raw MI.DP edge lay 55,935–56,204 Count after the
release write, followed by a clear DP bit after ACK. Cold boot B
returned the same CURRENT values and `0A8` at SETTLED, with raw
DP at +55,935 to +56,205 Count. Both profiles again passed the
20 numbered arms. The export copies the warmup after its last observation. The stack
frame, timed run body, installed poll and active scratch
addresses retain their main layout. The linker moved the
deadline table used before the Count bracket by 32 bytes, and
its contents are identical.

A detached ares `d0cab4d` relink ran the same version 3 ROM under
lock `46208f0456a3a4ce4f5acbd484cc417cfb8845ff564e646f5a23d5a099673333`.
With the posted-SI completion option off, setup 1 returned MI
`02`, SI `19B9` and no warmup. With the option enabled, setup 3
returned MI `00`, SI `08` and a drained-wrap record with calculated
command addresses and hashes. All of its Count brackets stayed
zero and neither SP edge was recorded. The guest exits from the RDP primer before installing
or releasing the timed SP program. The record bounds setup 3
to that primer path.

The exact version 1 hardware and native packets from the
archived `0ea5acce…` and `77a56718…` stack-placement comparison
decode under the new tool. The launch comparison also retains
the native EEPROM observer fix and the opt-in SI change in
the frontend receipt.

| ROM or raw packet | SHA-256 |
| --- | --- |
| Cold boot A ROM | `179f66096cbead37281dacd09f17299e80bc16d0306e76d798403dad654593e1` |
| Cold boot B and validation archive | `be924ef227a3f107d47ff222afe81a88750e648bbd5c643ee8b107430991abd3` |
| #1431 cold A | `3a93ca52cec01575b67d8fead53a7fe87067083ecd9fae04affd9394b517840d` |
| #1431 cold B | `eafc2960303ad05710a6d225e1bcdc83a42e6d7980d10cd94034d7d1cd3a9b5f` |
| #1511 cold A | `576f0a4470faf04bbf02826c7e740e148ecef810231ac1e348d8e319943c7bd0` |
| #1511 cold B | `c0e3b78b8dedb3701435048cad46cf853c316f1afdd57ca70d2f84ebd5e96093` |
| ares, posted-SI option off | `8cdfe27e1dd5c0278bb9b982b32ee7d787f1e17fb43807d734ee02bce565d236` |
| ares, posted-SI option on | `def553702e860657d2710ae3ef1ce133406822d90a6769cd53478dace1924af4` |

#### Full-batch primer and isolated timing

On the exact `be924ef2…` ROM under lock `46208f04…`, selected
Mupen64Plus with Angrylion reaches setup 3 after the default
batch. Selected ares first reports setup 1 with SI `19B9`.
The detached posted-SI completion option gives ares SI `08`
and reaches setup 3, with zero numbered attempts in both
setup-3 captures.

The ares ledger records a crash latch from the earlier aligned
RGBA4 LoadTile at `001A1140`. It uses RGBA4 for the source and
tile, a 64-texel source width, a 4×4 window at S=0/T=0, tile
line one, and TMEM offset zero. During the later primer,
START/END read `1AB000/1AB078`, CURRENT holds at `1AB000`,
STATUS reads `0A0`, and raw MI.DP stays clear. The qualified
[TMEM transfer in #1410](../rdp.md#tagged-tmem-readback-after-4-bit-loadtile)
covers this upload, and the [#1414 draw-burst control](../rdp.md#4-bit-loadtile-around-a-draw-burst)
checks forward progress and the fresh successor interrupt.
The transfer trials let both stacks reach setup 0 and run all 20
trials after the default batch. The ares replay also uses the
posted-SI option.

On an independent boot, the B shortcut bypasses the default
batch. Scoped `RUN 1431` then completes the warmup and all 20
trials on both selected stacks, with both SP edges and clean
color and guards. The isolated ares packet is byte-identical
with and without the posted-SI trial. Both stacks still miss
the isolated timing verdict.

| #1431 drained warmup | CURRENT / STATUS before thaw | Terminal CURRENT after thaw, Count | Raw MI.DP after thaw, Count |
| --- | --- | ---: | ---: |
| Two direct SummerCart64 NTSC boots | `1A48F0 / 162` | 44,991–45,453 | 55,935–56,205 |
| Selected ares | `1A4800 / 1A2` | 27,711–27,984 | 34,432–34,702 |
| Ares detached frozen-fetch trial | `1A48F0 / 162` | 28,670–28,943 | 35,581–35,853 |
| Selected Mupen64Plus | `1A4800 / 162` | −128…+4,115 | −128…+4,115 |

The Mupen64Plus bracket straddles thaw. The detached ares
frozen-fetch trial reproduces all 24 exact frozen CUT
CURRENT/STATUS pairs across #1431 and #1511. Its drained
warmup DP still arrives early, as does DP in both selected
stacks. The full-batch primer, frozen CUT, terminal CURRENT,
and raw DP remain independent observations.

The SM64 research report `reports/accu64-1431-primer.md` indexes
the console archive and exact native receipts for the following
captures.

| Receipt | SHA-256 |
| --- | --- |
| Ares prior upload and primer trace | `230370d3900f784ba1a4376a64fc86a4704ce7d8839dd12616334222e57e4d10` |
| Ares full batch with transfer and posted-SI controls | `3099fdeb38278f69deba101548571c243f865a320d8bc48bf7ad9226c6059e3d` |
| Mupen64Plus full batch with transfer control | `cddbbc7a9e08abd95bc0e507e886b6160ff9c18fb20637e890a30719c8cc949f` |
| Ares isolated #1431 | `cb5e396dfc5b219c844ebd5959bf920192028c5e2313bb1303f2faff283b53df` |
| Mupen64Plus isolated #1431 | `1e3218e00f3c2d6c5055691889a34572e5984ec63346d9dd2021323fa7292cc6` |
| Ares frozen-fetch #1431 and #1511 | `6d2fbd7de07c9b095f493fe2cb98a6903c8ea31c595b6d171cbfeed34484c6a5` |

[Fixture and decoder](../rdp.md#matched-post-yield-dpc-wrap-checkpoint)

## Frozen END cursor retry

Independent cold boots of main at `2765f1b` and the rebased candidate
at `49aeb26` used libdragon `e356bf3f56f7`, the original NTSC N64 with
Expansion Pak, direct SummerCart64 USB launch and four neutral controller
responders. Each boot followed about 5.03 seconds powered off. Both ROMs
completed the default startup batch, USB selections #24 and #524, and a
warm `ALL` without a reset.

| ROM | SHA-256 |
| --- | --- |
| Main | `a4233b577aa72c353b86e63367192bed1080216d362e64eb2cbae91aa3ae6273` |
| Candidate | `652e269f587f708a57b60098271828df8cc4a2d0cb8ee58d885588930c2f35ab` |

All 1,047 verdicts matched by ID in each cold and warm comparison. Each
batch recorded 413 exact matches, 145 timings in bounds, 280 observations,
one expected fault and 208 expected skips. #1144 passed in all four
batches. The six earlier instrumented console misses were replayed
through the candidate scorer. Each passed with the new CURRENT on
retry and failed when the replay kept the old CURRENT.

The validation archive under the candidate hash retains both ROMs, the
complete USB transcripts, and the per-ID comparison. The OBS capture
helper exited before producing the first screenshot.

## Late FullSync after an acknowledged list

Two cold direct SummerCart64 NTSC boots of standalone ROM
`518b92d10bb14b9115e0f3e6770e19c1d0bb52c155b69b7141250142e66e3532`
with libdragon `e356bf3f56f7` passed all 16 arms. The two lists
contain 9 and 414 qwords, respectively. Each pair's final qword
changes FullSync to TileSync by toggling one opcode bit.
Both versions reached the same terminal CURRENT. Every TileSync
arm retained raw MI.DP clear across 3,750,000 Count (80 ms).
Settled STATUS was `080` for FullSync and `0A8` for TileSync.
SP remained halted, and the recovery IRQ, ACK and data checks passed.

| List | N64 END → terminal CURRENT | N64 END → raw MI.DP | Mupen64Plus END → raw MI.DP | ares END → raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Short | −25…+276 | +53…+793 | −2…+92 | +27…+759 |
| Mixed | +20,145…+20,500 | +21,245…+21,585 | +722…+904 | +6,165…+6,404 |

All values are Count brackets from the measured FullSync arms.
The second boot's IRQ brackets overlap the first boot's ranges
for both profiles. In the mixed pair, the early N64 CURRENT was
16–24 bytes past START with STATUS `1E8`. Mupen and ares had read
960 and 240 bytes respectively, both at `168`. On the console,
raw MI.DP followed terminal CURRENT by +780…+1,341 Count. The
mixed TileSync reached END in +20,329…+20,566 Count.

Pinned Mupen bundle `79439f6b` and ares executable `7e095cd1`
passed all functional arms. The signed mixed-list END-to-IRQ
deviations from the console ranges were −20,863…−20,341 Count
for Mupen and −15,420…−14,841 for ares. The short-list envelopes
overlap, although three individual Mupen brackets fall before
the hardware range. The complete apertures, including negative
lower bounds due to sampling, are retained.

All 853 default outcomes matched by ID against `b877464`.
The candidate's strict #1157 checker recorded the known
−808-byte opening sample. The archived `33b2675` pre-change
boot recorded the same cursor difference and the same active
and idle Count brackets. Its default ROM, current main, and
the candidate have identical loadable bytes apart from the
displayed revision. The #1157 bound is unchanged.

The separate parked SM64 comparison motivates the fixture. It
observes a supplied range after a previous ACK. The live accepted
range remains unobserved. Accu64 supplies private texture and
framebuffer data and measures its own command lists. Raw captures,
native packets and the default-suite comparison are in
`Accu64Validation/runs/518b92d10bb14b9115e0f3e6770e19c1d0bb52c155b69b7141250142e66e3532/`.
[Fixture and decoder](../rdp.md#late-fullsync-after-an-acknowledged-list)

### Drained STATUS at the IRQ and after 80 ms

Version 2 ROM
`eaeb159a4e6b6b1b0363565a502aa72d6cd1666f51f7590f10c3ccc7641133f8`
keeps both original authored lists and holds off ACK until
80 ms after END. Two direct SummerCart64 cold boots passed all
16 arms each. Both profiles reported STATUS `080` at the
FullSync IRQ and at 80 ms. Both TileSync controls reached END,
reported `0A8` at 80 ms and kept MI.DP clear. The checker
scores these STATUS observations separately from the functional
checks and the IRQ timing. An offline change to `0E0` in
both FullSync snapshots failed only the STATUS checks.

| Profile | N64 END → terminal CURRENT | N64 END → raw MI.DP | Mupen END → raw MI.DP | ares END → raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Short | −25…+279 | +53…+791 | −2…+92 | +27…+759 |
| Mixed | +20,228…+20,623 | +21,354…+21,601 | +718…+898 | +6,165…+6,421 |

Both native builds pass the authored STATUS and data checks.
Mixed raw MI.DP was 20,456–20,883 Count early in Mupen
`a87f5782` and 14,933–15,436 early in ares `e747e7d4`.
The second console boot passes the first boot's timing ranges.
Version 1 packets and the original timing reference remain
supported.

The independently supplied parked range has a different STATUS
result on the same ares build. It reaches CURRENT `001688` and
asserts raw MI.DP at +5,201…+5,473 Count with STATUS `0E0`,
which persists at 80 ms. The N64 and promoted Mupen report
`080` at both samples. Their parked IRQ brackets are
+35,149…+35,418 and +29,501…+29,762 Count respectively.
All three parked TileSync runs finish at CURRENT `001688`,
STATUS `0A8` with raw MI.DP clear. The archive preserves the four
parked receipts separately from the version 2 packets.

All 853 default outcomes matched by ID against `d2fa27f`.
The separate strict #1157 checker reproduced the known
−808-byte opening sample on both ROMs. Both captures and
their signed timing apertures are in the same archive.

A later cold Default recorded a mixed FullSync IRQ bracket ending
at +21,351 Count. The prior qualifying window began at +21,354.
The failed visit's opening poll began at +8 Count, compared with
+28 on the closest passing control. The fixed observer keeps the
opening stamp and poll state independent of linked C layout. Its
two targeted runs placed the first mixed poll at +4 Count and the
first positive bracket endpoints at +21,509…+21,537. Both runs
passed the existing windows and all terminal and recovery checks.

`Accu64Validation/runs/eaeb159a4e6b6b1b0363565a502aa72d6cd1666f51f7590f10c3ccc7641133f8/`

## Empty successor acceptance during an RDP draw

EPS1 (#2483) uses two generated RGBA16 fill rectangles and a fixed
960-NOP gap. The first gate triggers inside the old command range
after the first draw command. The second gate uses the old terminal
CURRENT and checks PIPE_BUSY with DMA_BUSY clear. The idle control
finishes and acknowledges an old FullSync. SP is halted and VI is
parked throughout the measured arms.

Both physical scout boots completed the 480-visit reciprocal matrix.
At the immediate CURRENT cut, the fetch gate kept the old CURRENT
with successor START_VALID and END_VALID set in independent STATUS
visits. CPU END reads already echoed the successor in those same
conditions. The PIPE and idle empty-pair arms reached the successor
by the first CURRENT read. The PIPE pixel visits still saw the old
clear value after acceptance. All final color and command guards pass.

The ROM scores END readback, pending latches during the open fetch
window, the separate CURRENT edges, the clear last pixel across
active acceptance, and the FullSync sentinel and ACK. The timing
grade checks the acquisition regime with a 128-Count ready aperture
and a 512-Count minimum while the old fetch is active. The narrower
counts in the capture describe these observed phases. Raw Status
keeps command busy, pipe busy, DMA busy, and both valid bits. The
NOP control can expose DMA_BUSY right after a PIPE offer. Empty
offers showed no DMA_BUSY in the corresponding visits.

Both independent NTSC SummerCart64 cold boots of the scored scope
passed all 480 visits. All 480 gate-relative offer brackets intersect
between boots. These intervals use the independent immediate CURRENT
visitors from both boots, in Count from the CPU offer bracket.

| Old state and successor | First acceptance | Second empty acceptance from its own offer |
| --- | ---: | ---: |
| Fetch active, lower empty | +3,385…+3,431 | −2…+19 |
| Fetch active, higher empty | +3,386…+3,463 | −2…+19 |
| Fetch active, one NOP | +3,403…+3,480 | |
| Pipe active, lower empty | −2…+20 | −2…+22 |
| Pipe active, higher empty | −2…+19 | −2…+22 |
| Pipe active, one NOP | +3…+51 | |
| Idle, either empty address | −2…+19 | −2…+19 |

The negative lower endpoint represents CPU store-bracket uncertainty.
Every visit verified the entire old image before exposing the final
FullSync and verified raw MI.DP and its ACK afterward. The compact
Default path took 118.181 ms from USB RUN to test end. Its cold
mailbox and warm EPS1 runs around the established #300–304
START/END and FullSync controls passed.

The pinned ares replay completed all 480 visits with identical final
surfaces and command hashes. It missed 52 immediate or paced CURRENT,
STATUS and pixel checks. Its immediate PIPE CURRENT visits place
acceptance at +4,315…+4,342 Count, and its separate acceptance-pixel
visits already read the filled word. In the active-fetch arm ares
accepts the first empty pair and delays the second by +4,317…+4,344
Count. The console's comparable second pair is visible by the first
poll. The exact scored ROM is
`478a5459ee1e7aae30699bcdf0f7669b928370b357915bc1f7b2a7ed37471158`.
The Accu64Validation directory under that hash contains the scoped
ROM, request revision, independent boot packets, and native component
receipts.

[Fixture and decoder](../rdp.md#empty-successors-during-an-active-draw)

## START/END ownership before the old FullSync IRQ

Optional test #1163 used ROM
`3b23bace946f0782294c463605ee200790bd28e73a80333343bd5178c08ed953`
with libdragon `e356bf3f56f7`. Two independent cold direct SummerCart64 NTSC
boots used an Expansion Pak and four neutral controllers. Each startup
batch and targeted rerun passed all eight arms. All 32 trials retained
the old color/depth hashes, all 32 successor pixels and both guards,
and delivered two independently acknowledged raw DP edges.

The old range was `270000…271D70`. All 16 early arms reported accepted
START/END `273000/273028`, CURRENT `273000`, STATUS `160` or `168`, and
raw MI.DP clear across the offer and snapshot. All 16 completed arms
reported CURRENT `273028`, STATUS `0A8`, and old raw MI.DP pending.
The earlier independent `3cb11ffd` cartridge measured `0E8` in its
completed controls. The gate uses the ownership, DMA_BUSY and
pending-range bits and retains the complete statuses.

| VI | Old terminal CURRENT to early START/END offer | First successor advance observed to old raw DP | Successor END observed to old raw DP |
| --- | ---: | ---: | ---: |
| Blank | +52…+206 | +3,825…+3,951 | +3,730…+3,951 |
| Visible | +52…+261 | +4,198…+4,395 | +4,198…+4,395 |

All ranges are signed CPU Count apertures. Both MI reads around each
qualifying successor cursor were clear. In six blank arms the first
advance sampled `273018`. In the other ten early arms it sampled
`273028`. This locates the sampled progress relative to the old
interrupt and retains the aperture of each cursor read. The early
post-ACK marker still held the sentinel before the END-only extension.
The completed controls had already painted it. The separate final
FullSync produced raw DP +71…+183 Count after its offer in the early
arms and +49…+136 Count in the completed arms.

On the exact new ROM, each pinned emulator failed the four early
snapshots and passed the completed controls, both interrupts and
the render checks. Mupen had already published MI.DP and CURRENT
`273028` at the early offer. Ares reported old CURRENT `271D70` with
STATUS `768` and raw MI.DP clear, then later showed successor END
before the old interrupt. The provenance index retains the earlier
independent ownership and chronology captures separately.

[Fixture and decoder](../rdp.md#startend-ownership-before-the-old-fullsync-irq)

### Post-ACK successor paint

ROM `cc4d2f714013201959f0f01bd1c71e3afbc429035c0588ac4c74f35b93774ca3`
passed all 32 arms over two cold direct SummerCart64 boots
and targeted reruns. The 16 early arms reached successor
END with raw MI.DP clear on both sides of CURRENT. After
the old ACK, CURRENT stayed at successor END with STATUS
`0C0` and marker `11231123` in every sampled aperture.
The 16 completed controls reported STATUS `0A8` and marker
`913F913F` in their first post-ACK sample. Every arm passed
the second DP, acknowledgements, pixels and guard checks.

| VI | Successor END observation to old raw DP | First to last pending sample after ACK |
| --- | ---: | ---: |
| H_START zero | +3,746…+3,931 Count | +4,000…+4,162 Count |
| Visible | +4,205…+4,334 Count | +3,975…+4,161 Count |

The observer stops after the sample that crosses the
4,096-Count window. These intervals include polling
apertures. The last unchanged sample gives a lower
bound on pending paint. The later END extension and
FullSync verify final paint.

The earlier independent chronology ROM `2ecb140b` also
observed successor END before old raw DP and held paint
after ACK in all four early arms. On the new exact ROM,
selected Mupen reported `0A8` and `913F913F` immediately
after ACK in all four early arms and missed the quiet
successor END witness. Both DP acknowledgements, the
completed controls and the final pixels and guards passed.

### END-only updates of a retained lower successor

Two independent direct SummerCart64 cold boots on an NTSC N64 with
Expansion Pak passed all 12 RSE1 visits. The scoped ROM SHA-256 is
`c31dd06dfd070ccef7e0dbd8ac8f9746d0720e59eecbffadf69b9c4b6907ba71`.
The old range is `270000…271D70`. The lower successor starts at
`26F800` and its accepted data ends are `26F828`, `26F840` and
`26F858`. The final FullSync advances END to `26F860`.

All eight staged visits observed each predecessor CURRENT and
offered both END-only updates with old raw MI.DP clear on both
sides. The table shows signed offer intervals relative to old raw DP.
Each interval encloses both visits on both boots.

| VI | END-only extension to 64 bytes | END-only extension to 88 bytes |
| --- | ---: | ---: |
| H_START zero | −3,717…−3,629 Count | −3,073…−2,993 Count |
| Visible | −4,609…−4,233 Count | −3,857…−3,541 Count |

The single-offer controls also fetched their 88-byte payload
before old DP. The already-retired controls issued all partials
after old DP. Before final FullSync, all three marker regions
still held their sentinel in the staged and single-offer live
controls. The retired controls had already painted all three.
Every arm ultimately matched old color/depth and successor
marker hash `70B70B35` with both raw IRQs and ACKs intact.

The exact pinned ares replay also makes every live data offer
before old DP and preserves all final hashes. Its already-retired
controls still show all three sentinels before FullSync. The
pinned Mupen replay only exercises post-old offers. It has
already painted all three marker regions at the pre-FullSync cut,
including the live arms, and matches the final hashes. The raw
packets keep these publication differences and the first positive
IRQ samples separate from the guest's functional score.

The archive named by integrated ROM SHA-256
`8acf043973687fd6131dfcd660488c542c6a3370cb50a24176ca06ce5bc1a627`
contains the ROMs, original #1163 chronology results, cold and native
packets, and signed comparisons.

## Draw retirement with SP DMA released after terminal CURRENT

Opt-in test #1162 used ROM
`d8711368d2de9fdc9fe13d4f02a897bf27630339e0db5c025157e9a610400c1e`
with libdragon `e356bf3f56f7`. Two independent cold SummerCart64
direct NTSC boots used an Expansion Pak and four neutral controllers.
Each initial batch and targeted repeat passed the functional and host
timing checks. All 16 draw pairs qualified, eight for each VI aperture.
MI.DP was clear on either side of both SP_STATUS writes, with SP still
parked at terminal CURRENT. Active SP advanced 261…263 rows in
blank and 320…345 rows in visible by its post-DP sample.

The intervals below are CPU Count ticks, including the sampled
edge apertures. Signed rows are paired on the same learned END
schedule and order. The decoder retains absolute Count for every
bracket and all intermediate END/CURRENT/STATUS/MI samples.

| Aperture | Arm or difference | Final END → terminal CURRENT | Final END → raw DP | Terminal CURRENT → raw DP |
| --- | --- | ---: | ---: | ---: |
| Blank | active | 59,133…59,323 | 76,357…76,619 | 17,192…17,350 |
| Blank | sham | 59,281…59,382 | 66,925…67,039 | 7,611…7,699 |
| Blank | active minus sham | -188…+42 | +9,383…+9,692 | +9,507…+9,736 |
| Visible | active | 74,131…74,535 | 97,162…98,195 | 22,709…24,056 |
| Visible | sham | 73,949…74,525 | 82,534…83,110 | 8,500…8,653 |
| Visible | active minus sham | -392…+586 | +14,358…+15,532 | +14,075…+15,556 |

The early-release NOP tails included zero in every pair, spanning
-345…+335 Count blank and -118…+537 visible. All color, depth,
SP payload, guards and ACKs passed. The timing check uses
post-fetch draw envelopes of +9,250…+10,000 blank and
+13,750…+16,000 visible, allowing at least 256 Count per side.
The NOP allowance is ±600 Count and requires the interval to span zero.

The pinned ares capture on the exact ROM qualified all four startup
draw pairs, including 156…157 real SP rows, but every draw tail
contrast included zero (envelope -88…+88 Count). The pinned Mupen
capture stopped at the shared learned arm's SP progress guard.
Those raw captures are retained separately from the hardware bounds.
The regular option-off build retains the original CPU instruction
section byte for byte. Its separate cold boot passed #1157’s existing
timing checks in both the initial batch and targeted run.

[Fixture and decoder](../rdp.md#draw-retirement-with-sp-dma-released-after-terminal-current)

### Z-update control for post-fetch SP DMA

The optional `ACCU64_RDP_LATE_SP=2` build ran as #1162 on ROM
`f01125e2823081bda4dab71d3081261ef4bae1eba98cbb729a0129e890b30876`.
Two cold direct SummerCart64 NTSC boots and their targeted reruns
used an Expansion Pak, four neutral controllers and libdragon
`e356bf3f56f7`. Every visit passed the late-release, SP payload,
depth and color surface, guard and ACK checks. All eight blank
comparisons met the within-mode CURRENT match at the END offers.
Visible timing is observational. Three of the eight visible
comparisons met that cursor match in both depth modes.

The late-SP penalty is the active-minus-sham terminal-CURRENT to
raw-MI.DP interval. All values are signed CPU Count brackets.

| VI | Z update on | Z update off | On minus off |
| --- | ---: | ---: | ---: |
| Blank | +9,445…+9,712 | +6,445…+6,708 | +2,737…+3,236 |
| Visible | +13,513…+15,206 | +9,667…+10,678 | +2,835…+5,496 |

The NOP tail overlapped zero in all visits, spanning −85…+69
blank and −118…+84 visible. The extended build allows +13,250…+16,000
for its primary visible draw tail. The extra timing check requires
at least one eligible blank interval and checks each eligible
interaction within +2,400…+3,500 Count. Mode 1 keeps its original
bands. With Z update off, the blank sham CURRENT could be up to
1,120 bytes ahead of the Z-update-on sham before release. The
contrast therefore includes the render and fetch history leading
to release. The packet preserves absolute Count brackets and
the separate final-END-to-CURRENT and final-END-to-DP contrasts.

Selected ares passed the functional gates on the same ROM. Both
strict blank interactions included zero, with a combined envelope
of −110…+165 Count. Selected Mupen returned 0x80 from the learned
SP progress check and yielded no qualifying interaction. The earlier
`5d115390` research ROM independently provided two strict blank
intervals of +2,734…+2,960 and +2,714…+2,941 Count.

[Fixture and decoder](../rdp.md#optional-z-update-control)

## Command fetch and raster work under matched-END SP DMA

ID 1157 passed on two independent cold SummerCart64 direct
boots and a targeted USB run after each boot. The N64 used an
Expansion Pak, four neutral controller ports and libdragon
e356bf3f56f7. The exact scoped FAST ROM SHA-256 is
b02d32fc2492aa811356c90f03d4da1bc24412d5cca4161b7742fc75126fedef.
The existing batch-skip option limited unrelated telemetry.
All 64 measured arms and 16 learning runs matched their
surface, SP DMA and IRQ acknowledgment controls.
[Fixture and decoder](../rdp.md#command-fetch-and-raster-work-under-the-same-sp-dma)

All learned replays started their END writes 4–6 Count after
the recorded deadlines. Active and idle pre-write timestamps
were within two Count. Both VI modes started at half-line 192.
Each stream occupied 7,536 bytes and made nine END offers.
The in-page 320-byte SP read started at physical 279400.

The table gives active minus idle. Opening bytes use the
+256 Count sample, and the final cursor bytes use the first
read after final END. Terminal fetch and raw DP are measured
from each run's actual final END bracket. The tail has its own
CURRENT-to-DP comparison.

| VI | Workload | Opening CURRENT, bytes | Final-offer CURRENT, bytes | Terminal CURRENT, Count | Raw MI.DP, Count | Post-fetch tail, Count |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Blank | NOP | −728 to −648 | 0 | +372 to +480 | +362 to +442 | −102 to +54 |
| Blank | Draw | −704 to −648 | −1,488 | +146,614 to +147,597 | +156,687 to +157,564 | +9,876 to +10,209 |
| Visible | NOP | −664 to −568 | 0 | +560 to +685 | +561 to +655 | −116 to +85 |
| Visible | Draw | −744 to −568 | −1,648 | +217,197 to +221,258 | +231,034 to +236,102 | +13,745 to +15,788 |

The +256 Count aperture caught each NOP arm partway through
the shared burst. It spanned +256 to +318 Count relative to
the first END write bracket. The second aperture spanned
+512 to +587 Count across all arms and retained a −1,144
to −904 byte lag. At DP the active draw arms had completed
4,389–4,410 SP rows in blank and 5,294–5,384 in visible.
The NOP arms had completed 1,142–1,143 and 1,072–1,074,
respectively. Draw and NOP finish with verified surface
hashes and different color/depth outcomes.

The console calibration cart first sampled CURRENT too soon
to see advance in the opening burst. It also observed 144–145
Count of nominal cold learning-write lateness. The qualified
cart retains that first sample, adds the two later apertures,
and uses #1156's 256-Count nominal learning allowance.
Matched replay lateness is checked separately. The host
timing check uses rounded allowances around the signed bands.

On the exact qualified ROM, selected ares v21 214dd02e
passes the guest's functional row. Its opening and final
cursor contrasts are zero and its raw DP contrasts include
zero. Selected Mupen64Plus 4c5b7f3f reports flag 80
because the SP DMA loop has finished before the expected
observation. Its cursor and raw DP contrasts also miss
the hardware timing check. Native RDRAM captures retain
the full paired timing and SP records. This independent
workload has its own hardware expectations.

| Console capture | Raw wire SHA-256 |
| --- | --- |
| Cold A and USB selection | 297fd0a24690b431fbb53359ff1ac77ec0b8e5e0045fbce1725e77dca753bd36 |
| Cold B and USB selection | 9ddd63da91ac5b56f25940a1834a9d848e4b6a5a37a0c26be2baa9fc158a3b54 |

The archive indexed by the qualified ROM SHA-256 retains
the exact ROM, raw wire, decoded intervals and emulator
component receipts.

### First SP snapshot and matched END preparation

During the TFR1 landing, the reversed visible active #1157 arm
recorded its first SP sample at +1,038…+1,282 Count. The pre-END
DPC read began at +2,129 and END opened at +2,184 against learned
targets of +2,052 and +2,053 Count. Both startup and warm ALL hit
the same first-offer miss. A same-lease main boot opened the
corresponding END at +2,077 and +2,080 with matching output guards.

The first SP sample is now scheduled 1,536 Count ahead of the first
matched END target. This leaves an additional 512 Count for the
first sampler to warm after recording the SP state. The 128-Count
matched allowance, the learned END schedule and the installed
DPC sampler retain their existing definitions. The formerly late
arm opens 5 and 3 Count after its learned target in cold Default
and warm ALL. The first END opens within 5 Count of its target
across all 20 visits in each batch. The strict #1157 timing and
#1163 chronology checks pass on both. The TFR1 archive retains
the original candidate and same-lease main comparison.

## Mapped NOP fetch during a single SP read

The two scoped cold boots of ROM
`54a977dc8670642d9fd7aab5966d4ebe3681d7922d6a0c28162486cf5145b9bd`
passed all 936 visits each. The setup was the original NTSC N64 with an
Expansion Pak, direct SummerCart64 USB launch, four neutral controller
responders and libdragon `e356bf3f56f7`. Both boots measured 5.030 s
with the relay off. Each pre-FullSync raw MI.DP sample was clear.
The separate FullSync published DP, the guest acknowledged DP and
each active SP BREAK independently, and the command, source, DMEM
and guard checks passed.

The single-read milestone sweep used a first END nominally 96 Count
before SP release. The table pools the actual release-relative read
brackets where each cursor value was returned. The +320 row includes
the early apertures through the nominal +52 visit.

| SP_DRAM_ADDR relative to source | H_START zero | Visible H_START |
| --- | ---: | ---: |
| +128 bytes | +15…+42 Count | +12…+37 Count |
| +256 bytes | +30…+57 Count | +27…+51 Count |
| +320 bytes | +42…+64 Count | +40…+67 Count |

The separately sampled RD_LEN returned `0B8`, `038` and finally
`FF8`. At the nominal +16 cut, STATUS showed BUSY and the independent
tag loads started as early as +12 Count. They returned all three new
tags with closing bounds up to +82 Count. The wider CPU DMEM reads
include the DMA drain. Separate CURRENT reads at the nominal +32,
+48 and +64 cuts still saw +480 bytes with H_START zero and +400
bytes with H_START visible. By the nominal +96 cut they reached
+560…+632 and +448…+456 bytes, respectively.

| Matched CURRENT pair | H_START zero | Visible H_START |
| --- | ---: | ---: |
| N64 single, END −96 and sample +256 after END | −160 bytes | −160 bytes |
| N64 single, END −96 and sample +512 after END | 0 bytes | 0 bytes |
| N64 repeated, END +192 and sample +512 after END | −904 bytes | −984 bytes |
| Selected ares and Mupen, corresponding pairs | 0 bytes | 0 bytes |
| Detached ares grant trial, single | −152…−144 bytes | −144…−64 bytes |
| Detached ares grant trial, repeated | −584 bytes | −584…−568 bytes |

Each difference is active minus parked across intersecting apertures.
The scored single pair offered END −98…−92 Count from actual release
and sampled at +254…+272 Count from END. The scored repeated pair
offered END +190…+196 Count from release and sampled at
+510…+527 Count from END. The probe retains each write and read
bracket and the separate raw SP, DP and ACK controls. The selected ares build exposed live SP
progress but failed the DPC timing score. Selected Mupen also
missed live SP progress. Both references passed all 936 functional
visits. The opt-in grant trial restores part of the early lag and
still misses the repeated margin.

The archive is indexed by the scoped ROM hash. It contains the USB
transcripts, packet verifier, initial coarser scout, and pinned
native packets. The native startup selects #1507 directly. The
archive records that ROM and the separate launch-only change.

| Direct cold boot | RAW 1507 SHA-256 |
| --- | --- |
| A | `4e342f6c29a4149030f8ed311ad2382c3fd92a4c710d9b3063fa59ded45cf20d` |
| B | `79660a716a79c1b1fa75c991ac81f4863d75d4879c5f8741667ab66a966b9f40` |

The landing check compared the cold default ROM from main
`c76ac31` with ROM
`d4059032db15f0e1d0baad7064209669345b57697357a74022b40b6ea6ca6db0`.
The candidate matched all 1,049 existing verdicts by ID on cold
startup, two warm `ALL` runs, and `SHUFFLE 1`, `SHUFFLE 3735928559`
and `SHUFFLE 1`. In each batch, #1507 reported its expected on-demand
skip. The landing archive retains both full transcripts and the
comparison by ID. The scoped and default candidate images agree in
all allocated bytes apart from the displayed Git revision.

[Fixture and decoder](../rdp.md#mapped-nop-fetch-during-a-single-sp-read)

### Repeated SP progress at the two END cuts

Two direct SummerCart64 cold boots of ROM
`69346d6f61a50f97d74fe6b0ee914425821cb0579bd8ddd4cf525a670df5bfda`
passed all 988 visits each. Both used an original NTSC N64 with an
Expansion Pak, four neutral controllers, and the same isolated 4 Kbit
EEPROM image as the `061abbd` baseline. The measured off intervals were
30.702 and 30.689 seconds. Boot A measured #1507 after the repeatability
batches, and boot B measured it after cold startup.

At the END offer scheduled for release +192 Count, the CURRENT reads
bracketed +5…+22 Count after the actual END and had fetched zero bytes.
The separate DMEM counter reads closed 56 Count after END at most with
H_START zero and 69 Count at most with visible scanout. All returned
three completed SP reads. At the late cut, CURRENT bracketed
+510…+527 Count after END. The counter, cursor, LEN, STATUS and tag
apertures all intersected the corresponding CURRENT aperture.

| VI mode | Completed SP reads, early / late | Late CURRENT bytes fetched, boot A / B | Late SP_DRAM_ADDR offset, bytes | Late SP_RD_LEN |
| --- | ---: | ---: | ---: | --- |
| H_START zero | 3 / 11 | 640 / 640 | 256, 320 | `038`, `FF8` |
| Visible | 3 / 10 | 320 / 560 | 0, 128, 256 | `038`, `138` |

Late STATUS was `044` in both modes. All three tags were present at both
cuts. The repeated-minus-parked CURRENT contrasts were −904 bytes with
H_START zero and −1,224 or −984 bytes with visible scanout. Both visible
visits agreed within each boot, while the completed-read counts agreed
across the two boots. These were separate reads with finite brackets.
The observations leave the cause of the visible cursor spread open.

The two reference engines under lock `2f3fe7c4…` each passed all 988
functional visits and fetched all 1,544 bytes by the late cut. Ares
counted 3–4 and 16 completed reads at the two cuts. Its packet frontend
limit was increased from 1,100 to 1,400 fields and the earlier 936-visit
ROM replayed byte for byte as a control. Mupen counted all 64 completed
reads at both cuts. The historical version 2 hardware packets still
pass the strict decoder.

Both candidate cold startup reports and boot A's two warm `ALL` and
three shuffled batches matched all 1,068 default outcomes by ID against
the original-console baseline. The archive at
`Accu64Validation/runs/69346d6f61a50f97d74fe6b0ee914425821cb0579bd8ddd4cf525a670df5bfda/`
retains both ROMs, full reports, and the raw hardware and native packets.

| Direct cold boot | RAW 1507 SHA-256 |
| --- | --- |
| A | `10e179e7fc7e9f5394401d14c329d9984967fb1b2619af24b61869704ede2712` |
| B | `178640ba7c8ff66f9a6e2419ff931ee0d487c6fd3fa8e7aae1457999cdd67d4a` |

### Intermediate repeated SP and DPC apertures

The version 4 packet adds 40 one-read visits to #1507, for 1,028
visits on NTSC. The first paced END is still due 192 Count after
SP release. The +128 and +256 Count cuts reuse the existing
CURRENT, SP_DRAM_ADDR and SP_RD_LEN apertures, and add separate
SP_STATUS and RSP completion-counter visits. The +384 cut has all
five observations and a parked CURRENT control. Each packet also
retains the simultaneous-deadline and +512 Count controls.

| Planned Count after END | Completed reads, blank / visible | Fetched bytes, blank / visible |
| --- | ---: | ---: |
| +128 | 5 / 4–5 | 160 / 80–160 |
| +256 | 7 / 6 | 320 / 160–240 |
| +384 | 9 / 8 | 480 / 240–400 |

These are sampled values across the cold console boots and both
reciprocal visits. The two direct cold boots used off intervals
of 30.638 and 30.523 seconds. At +384, the CURRENT apertures span
+382 to +399 Count after actual END. The completion-counter
apertures span +382 to +440. DRAM_ADDR, RD_LEN and STATUS retain
their own brackets. The two types of observer can close at
different times because the counter is in DMEM. The ROM checks
the three matched counter cuts (timing bit `0x800`) and
at least 800 bytes of matched repeated-minus-parked lag at +384
(timing bit `0x1000`). It retains the original timing bits.

At +384 the selected ares build logs 13 reads in both video modes
and the selected Mupen64Plus build logs 64. Both fetch all 1,544
bytes, matching their own parked arms. They pass all 1,028
functional checks and miss both new timing checks. On console,
the blank and visible counter readings form distinct plateaus,
and visible CURRENT varies even at the same completion count.

The pinned comparison uses lock
`2f3fe7c4e7d4fd6706ba795fa78b21730128079f3c9d1f643642d28c7d83ad96`.
The ares packet frontend uses the existing capture-only 1,400
field limit. It reproduces the earlier 988-visit native packet
byte for byte. The archive retains the launch-only native change,
both reference packets, console transcripts, decoded signed
comparisons and the original score-free scouts.

| ROM or raw packet | SHA-256 |
| --- | --- |
| Integrated ROM and archive | `fe3f5afbe0e472ca168ecdc0978248577e2306f5067f4f73c794bb85c3c07542` |
| Console packet A | `22b5b98b4311b2ced5f6cdaa0742b5cb1c7d81f5835f31f966ec2120389700aa` |
| Console packet B | `262f97d53265c99830053d69351756254c4299e8a9da93d633b6d3fc519c183d` |
| Native capture ROM | `eb6dee301e25f9c147e82226bc908b5c660500150d8488abc7cda80d8bd70e9e` |
| ares packet | `b35867ea395b24bfec869cefb43d5f0b3a1cbcc4b5fcf33ffc688b02a70f08c9` |
| Mupen64Plus packet | `007ca2d415e7fe356ece7bd9b2b278b1e7e581eac2365dd464644e5bbb2a553c` |

[Fixture and decoder](../rdp.md#mapped-nop-fetch-during-a-single-sp-read)

### RSP-local parcel publication with mapped fetch

The on-demand parcel profile passed 504 visits on each of two
NTSC direct SummerCart64 boots with Expansion Pak and four neutral
controllers. The off intervals were 30.724 and 30.686 seconds.
Each visit scheduled the initial PipeSync/NOP END for 96 Count
before SP release. The table combines both reciprocal orders and scanout
modes. The spacings are programmed RSP instruction counts
between RD_LEN and LW. The marker interval is the CP0 Count
bracket for the SP signal following the first sampled new tag.

| Destination tail | Greatest spacing still reading old | Least spacing reading new | Marker after release at the least new spacing |
| --- | ---: | ---: | ---: |
| 128 bytes | 25–34 | 28–37 | +47…+66 Count |
| 256 bytes | 40–46 | 43–70 | +62…+96 Count |
| 320 bytes | 46 | 70 | +87…+96 Count |

The old and new ranges overlap for the first two tails across
visits. One visit also returned the 128-byte old tag at spacing
34 after reading the new tag at spacing 28 in a separate trial.
The score requires an early old value, a late new value and a
matched partial-publication observation. The intermediate
samples and their ordering remain visible in the packet. All 336
matched LW-minus-register-only marker brackets include zero
and lie within −9 to +14 Count. All 72 visits with a single late
CPU STATUS read agreed with the early-old and late-new controls.

At planned release +48 and +52, all 16 console address taps
returned source +320, all 16 length taps returned `FF8`, and
all 16 separate STATUS taps returned `044`, with DMA_BUSY set.
The actual register brackets span +45…+64 and +50…+67 Count
respectively. The final DMEM tail could still read old at a
later RSP-local cut whose signal bracket was +62…+71 or
+67…+76 Count. The register visits and the payload visits
are independent, and the signal follows the RSP load.
[Fixture and decoder](../rdp.md#rsp-local-dmem-parcel-publication)

Both pinned native captures completed all 504 visits and missed
the partial-publication score (`4000`). Ares `d0cab4d…` first
returned all three new tags at spacing 34 in every group.
Mupen64Plus returned all three new tags even at spacing zero.
The capture-only hooks use sealed device components under lock
`46208f0456a3a4ce4f5acbd484cc417cfb8845ff564e646f5a23d5a099673333`.

The unchanged main ROM independently reported seven visible
completed reads at END +256 with a +255…+306 Count bracket.
A separate direct scout observed nine visible completed reads
at END +384 with a +383…+429 bracket. That aperture overlaps
the eight-read observations. The repeated score now admits
6–7 and 8–9 at those two visible cuts, with the original
matching brackets and cursor checks. Both final console runs
also passed the complete 1,028-visit sweep.

| ROM or raw packet | SHA-256 |
| --- | --- |
| Console and native ROM and archive | `c371755b465890f238ca8a287d2dd84921e1a43e3462d4c4ccb5b13274c2f022` |
| Console parcel A | `8befa8d482dea7943bb87e2bbeee03611a937928bbf74d08876e836735d5366f` |
| Console parcel B | `2d6a0b95d6a2dbfb545b76d5c01ed6da1c218a354e928413bb96d4d345b28caa` |
| Selected ares parcel | `910edff088c1412d787442ddb04669ab6eb48c5883cd160a57bb585866ab91ed` |
| Selected Mupen64Plus parcel | `2a61d923b7aae7857b7ae4e9dc0129aadd531ee4f3a14f33c1d3e7feced59b4e` |

All 1,071 default outcomes matched the clean byte-identical main
baseline in both cold runs, two warm ALL batches and three
shuffled batches. The fresh replay of that main ROM also
reproduced the documented #1152 force-only surface mismatch
with the exact `D44CA16D/73817381/03870381` tuple. The archive
retains both baseline and candidate receipts and the independent
#1507 profile packets.

### RD_LEN issue and late parcel retirement

Two independent NTSC direct SummerCart64 boots of ROM
`51e6b2fbc3ea69bc89d5d5b25a844f640f5231196160ab74058fd6a12fa285d5`
passed all 776 visits. They used an Expansion Pak, four neutral
controller ports and the 900-cycle receiver. The version 2 profile
retains the earlier command source, video geometry, and release −96
Count END schedule. The marker controls disable interrupt on BREAK.
The other marked programs use the same SIG0 and SIG1 writes with
their ordinary drain or tag-reading tail.

All DMA and dry before/after pairs overlap at their release and END
apertures. Across the two boots, the signal before the offer is
observed at +12 to +26 Count after release. The signal after the offer
is observed at +17 to +26. Both dry markers span +17 to +26.
After minus before spans −9 to +14 Count with DMA and −9 to +9 dry.
These independent CPU polls bracket the signals without resolving a
nonzero separation between their assertions.

| Marked active tap | Planned release-relative cut | Realized Count bracket | Observed values |
| --- | ---: | ---: | --- |
| STATUS | +16 | +15 to +32 | `1C4`, both signals and BUSY |
| SP_DRAM_ADDR | +52 | +50 to +67 | Source +320 |
| SP_RD_LEN | +52 | +50 to +67 | `FF8` |
| STATUS | +52 | +50 to +67 | `1C4`, still BUSY |
| STATUS | +68 | +65 to +84 | `1C0` or `1C3` |
| STATUS | +76 | +72 to +89 | `1C3`, halted and broke |
| STATUS with the local tag sample at 58 slots | +76 | +72 to +91 | `180` or `183` |
| STATUS with the local tag sample at 58 slots | +80 | +77 to +96 | `183`, halted and broke |

The final tail's first observed new word occurs at 50–55 slots.
The latest old word occurs at 49–56 slots across the reciprocal
groups, with old and new results also overlapping within individual
groups. The marker following the first observed new word spans +72
to +86 Count after release. The separate unmarked STATUS control
returns `044` at +16, either `040` or `043` at +72,
and `043` at +96. Intermediate status values and both local tag
outcomes remain in the raw packets.

Both selected emulators use lock `6515ba671133`. Ares reports
both `040` and `1C4` in the marked +16 STATUS cuts. The CPU-observed
before/after brackets are disjoint and reversed in one DMA pair and
one dry pair. Its dense final-tail rows are already new at the first
sampled spacing.
Mupen reports the issue signals in −2 to +6 Count from release, and
the final DMEM tail is already new at the first-slot control.
For matched releases and END apertures, the Mupen after-offer
signal samples are −28 to −11 Count relative to the two console
brackets. The independent raw register and local samples retain
their separate signed comparisons.

| Packet | SHA-256 |
| --- | --- |
| Direct console A | `23fc430ba7ad7f61da02ac4b131a940beaa4422b2cd83dd9a14fb87f6bc7a923` |
| Direct console B | `62bd650e92464329eb473ff7eaba1b86c771b94904a96affb0c909eb5cea0026` |
| Selected ares | `0aa3d949ddaa7f374810ae50475c37194e0800a9616b82a300543082fe26d060` |
| Selected Mupen | `9f8c53b5db3bd3918381f96709f7e33b443e2938a6f04c71cb57c486fd3ea446` |

The third scoped packet, collected after a full repeatability sequence
on the same ROM, also passes all 776 visits. It reproduces an old final
word at slot 56. Its SHA-256 is
`e7aedc7b2ca4445feda2426b391c875f11ca775307b0fc3fdf3e726116422ce3`.
Both original #1507 profiles passed on that boot.

The integrated hardware replay after the final repeatability sequence
passes 776/776. Its final tag first reads new at slots 50–54,
with an old word still observed at slot 57 in another visit.
It repeats the terminal cursor and LEN at the planned +52
cut with BUSY in the separate STATUS visits. The exact packet is
`121ec659f60f7c954f52b565d071af83ba671632d4db3389cf27a74c554a6683`.

The final scoring ROM
`2f373c0716e48165740c49d8042784cf2d09f1a45078d5b3a5aeb407ead3a197`
repeated the selected emulator comparison. Ares still observes the
new final word at slot 49 and both `040` and `1C4` at +16. Its
matched after-offer sample intervals span −14 to +24 Count relative
to the direct-console brackets. Mupen retains its −28 to −11 Count
after-offer residual, with the new final word already visible in
the first-slot control.

| Final ROM emulator packet | SHA-256 |
| --- | --- |
| Selected ares | `df416d4fb540b5ab76ede49800a14374ff7cc6bed5be35407465f28bc46c946c` |
| Selected Mupen | `9aec1fc84bb82d108f37c4f4dda05522e266abc30a66bdc132b29f16428e588f` |

The ROM-hash archives under `Accu64Validation/runs` preserve the
phase-matched comparisons, complete raw packets and build pins.
[Fixture and decoder](../rdp.md#rd_len-issue-and-late-parcel-retirement)

### Idle RSP release phase

Two direct SummerCart64 cold boots of
`66816d2086a3342b64f32d8687daace029be0901ba496376edb302e82c70a852`
passed all 512 visits each. The NTSC Expansion Pak console used
four neutral controllers, the 900-cycle receiver and the isolated
4 Kbit EEPROM, with 30.726 and 30.899 seconds powered off.
H_START stayed zero at the original programmed halfline 192.
The mapped END opening used the same Count phase on every visit.
Release opened 96–111 Count later across 32 half-Count positions.
All dry/DMA and before/after comparisons on each boot overlap
at the measured beam and END-relative launch apertures.

| CPU-observed event | Dry, Count after release | 320-byte DMA, Count after release |
| --- | ---: | ---: |
| SIG0 before offer | +18 to +28 | +18 to +28 |
| SIG1 after offer | +21 to +31 | +21 to +31 |
| Fixed-slot SIG2 | +73 to +81 | +73 to +84 |
| First observed BUSY | Clear through timeout | +4 to +39 |

The first positive BUSY read completes on the second poll in all
128 DMA visits. Its own Count bracket spans +22 to +39 across the
two boots. The event bracket includes the preceding clear read.
The DMA-minus-dry intervals span −9 to +9 for SIG0, −10 to +10 for
SIG1 and −8 to +11 for SIG2. Every paired interval includes zero.
Across the 256 before/after pairs, SIG1 is strictly later in 12,
and the remaining brackets intersect.

Under lock `6515ba671133`, the selected ares and both opt-in parcel
trials reach all 512 guest checks. With synchronized STATUS and
external BUSY, without release-edge alignment, the matched SIG0
residual spans −22 to +25 Count. Enabling release-edge alignment
makes SIG0 7–22 Count early and SIG2 2–20 Count early in every
same-phase comparison with both cold boots. That includes the dry
visits, before any DMA service. Mupen reports no live BUSY in the
64 active status visits and returns the three signals within a
single −2 to +7 Count envelope relative to the CPU release bracket.

| Packet | SHA-256 |
| --- | --- |
| Direct console A | `0b44309a8d71aa67ba679174a7001a3177e1828f5635c50b44367ba9eb4d7d96` |
| Direct console B | `ea7820c45afb90ab8f8c29580602e3a497d03245df20aa1e3bb7d659803dab2b` |
| Selected ares | `a3968c363f79e504d410544428514bb696e38ad03aa7d36e912358a886546648` |
| Synchronized STATUS and external BUSY | `29d440a0806ae4a172d61adfcfc74b952c33da1cfd31829ad6f80295d6b32355` |
| With release-edge alignment | `9a792bb3bf93f82861f0313baa0ce3df35d11e792127f345ebf66940d27be8ee` |
| Selected Mupen | `cd99c22ffe591dc3a54d973ef9f22dd27ff3fc872106ef48dd90b58691e2ebb8` |

The ROM-hash archive contains the raw Count and register records,
signed comparisons and linked emulator receipts.
[Fixture and decoder](../rdp.md#idle-rsp-release-phase)


## SP source placement at the first mapped fetch

Two independent direct SummerCart64 boots on an NTSC N64
with Expansion Pak each completed all 608 MSL1 visits.
The command bytes, local DMA destination, staged primer,
RSP program and H_START-closed VI setup are common.
All payload, terminal cursor, and raw SP/DP IRQ and ACK
checks passed.

Across all four placements and reciprocal visits, the
+40 and +48 Count gates measured −80 bytes active minus
parked. The +80 gate measured −160 bytes. These are
release-relative scheduled gates with intersecting actual
release, END and CURRENT apertures. The first positive
CURRENT observations were bounded at release +21…+53 Count
parked and +54…+94 active. The next distinct positive
observations were bounded at +29…+68 and +61…+141. They
bound sampled advances at different thresholds. Separate
STATUS reads observed BUSY by +22…+38 and DRAM_ADDR reads
observed source progress by +33…+38 Count. The observed
positive source progress was 128 bytes on the command and
adjacent rows and 256 on the original and remote sources.
Release provides an earliest bound for these SP samples.

The placement contrast emerges after the opening lag.
The +272 gate sampled CURRENT at actual END +252…+271
Count. The later pre-FullSync cursor was bracketed at
release +1,018…+1,050 Count. Every parked placement was
at the full 1,544-byte prefix by that later cut.

| Active source | At +272, active minus parked | At +272, interaction versus original | Bytes fetched before FullSync |
| --- | ---: | ---: | ---: |
| Original, `0x279400` | −720 | 0 | 1,120–1,200 |
| Command row, `0x270680` | −480…−456 | +240…+264 | 1,544 |
| Adjacent row, `0x270e80` | −720 | 0 | 1,120–1,200 |
| Remote, `0x470680` | −520…−480 | +200…+240 | 1,544 |

All 192 corresponding CURRENT cuts across the two cold
boots had intersecting apertures and differed by at most
32 bytes. The discovery scout exposed a partial pre-FullSync
cursor on the original and adjacent sources. The final
scope checks the cursor's alignment and offered bounds at
that cut and checks drain separately after FullSync.

Selected ares and Mupen64Plus under `3d012faa…` each pass
608 functional visits. Both give zero active-minus-parked
at +40, +48, +80 and +272 and reach the full prefix before
FullSync in all arms. Ares observes BUSY in its separate
STATUS visits. Mupen always reports idle there and the
first positive DRAM_ADDR observations read the terminal
320-byte value. The hardware contrasts characterize these
address placements independently of a device map.

The exact ROM and ELF, raw SC64 wire packets, decoder,
selected native build receipts and matched Count and byte
comparisons are in
`Accu64Validation/runs/64964463438f1b4b4dd253ccd1a3a8b77aaed88829ba63e5d850cec809d3a8f9`.

The build rebased onto `f7d9143d` repeated all 608 visits
on two more independent cold boots. The early −80 and −160
byte contrasts repeat at the same gates. At +272, the
original and adjacent sources give −720…−696 bytes, the
command row gives −480 and the remote source gives
−520…−504. The two partial placements have 1,120–1,200
bytes fetched at the later cut and the two other placements
reach 1,544 on every reciprocal visit. All 192 corresponding
CURRENT cuts per boot pair match the original openings and
the rebased-minus-original byte differences span −48…+32.
Both selected native stacks again pass all functional
checks and give zero at the four listed time gates.
The matching rebased ROM, ELF, packets and decoder are in
`Accu64Validation/runs/ec22a9c45412fd5f2a8e79e5ff1a37616083832b221d4d67e1485f847feb22ae`.
[Fixture and decoder](../rdp.md#sp-source-placement-at-the-first-mapped-fetch)

## CPU posted stores at matched DPC phases

ID 1514 completed 216 visits on each of two direct SummerCart64
NTSC boots with an Expansion Pak, four neutral controllers, and
libdragon `e356bf3f56f7`. The measured power-off intervals were
30.720 and 30.703 seconds. The high NOP range is
`A70700→A74700` and the ordinary mapped FullSync starts at `274700`.
Both console runs retained the writes, half-phase witnesses,
cursor and status brackets, and final data and interrupt checks.
[Fixture and decoder](../rdp.md#cpu-posted-stores-at-matched-dpc-phases)

Pairs match the START and END apertures, the derived CPU/RCP
phase and the END-relative opening, and the sampled before/after
CURRENT and STATUS. These are device register observations.
There were seven equal-service odd-SYNC pairs on boot A and
15 on boot B. The table shows the common opening-cursor groups.

| Capture | SYNC CPU clocks | Half 0 / half 1 Count | CURRENT before / after, relative to START | STATUS before / after |
| --- | ---: | ---: | --- | --- |
| N64 A and B | 91 | 45 / 46 | `+880 / +BC0` | `1A8 / 1A8` |
| N64 A and B | 93 | 46 / 47 | `+880 / +BC0` | `1A8 / 1A8` |
| Selected and staged ares | 83 | 41 / 42 | `+880 / +B80` | `1A8 / 1E8` |
| Selected and staged ares | 89 | 44 / 45 | `+880 / +BD0` | `1A8 / 1E8` |

The other console odd pairs took 85 and 87 CPU clocks from
`+7E0` with STATUS `1E8` to `+B20` with STATUS `1A8`.
The measured half-1 minus half-0 difference was +1 Count in
every odd pair above. The earlier seed slot produces half 1
on the console and half 0 on both native builds. The decoder
retains the observed half and seed slot separately. The console
common-cursor groups opened 1,210–1,211 clocks after the first
Count read before END. The native common-cursor groups opened
at 1,207 clocks. Their closing cursor and status differ from
the physical groups. The console active sweep spans 31–85
Count across all visits. The score uses the equal-service
half-phase contrast and the raw packet retains the absolute
timing and the unequal-service visits.

Selected ares `d0cab4d…` under lock `46208f04…` and staged ares
`629d3d4…` both completed 216 visits, with the same 82 matched
odd pairs and the same cursor and timing groups in the table.
The captures used the scoped command/export hook with sealed
device objects. The historical `9a005c5f…` ROM remains a separate
holdout. The 41/42 half-phase effect can be reproduced here
without changing the boot path or the DPC offer within a pair.

The first integration build moved a shared claim helper out of
the LoadBlock overlay, shifting the #1464 completion sampler
from `80084320` to `800842C0`. That build repeatedly missed the
#1464 schedule check on console. The fixture now uses the
separate existing claims, restoring the LoadBlock overlay's
original membership and timed addresses. Both final boots
passed #1464, and its targeted capture passed the independent
packet checks.

Rebuilt main `a69f5e8` passed its full cold batch and targeted
#1431 and #1464 controls. Boot B of the candidate matched all
1,071 existing outcomes through startup, two warm ALL batches
and three shuffles. ID 1514 is one additional on-demand row.
Boot A of the identical ROM reproduced #1431's documented
16-arm failure. The copied #1431 observer remains byte-identical
and linked at its original address. The archive retains both
boot histories and the scoped #1431 pass from boot B.

| ROM or raw packet | SHA-256 |
| --- | --- |
| Qualification ROM and archive | `b7f434c100f4a0d73b36262091066b327340067445bd1031199484a40d8f0ba5` |
| Console packet A | `24d38b4641329632c0d6a65544861d85463723fcc2384ae5b686c27e0a531129` |
| Console packet B | `e78c1d0e8c5c289b5ea4fddd1226ccf678e14c9df60ff894676d61066d75751e` |
| Selected ares packet | `e9ec05a80c09e6f9d505b9dd362b741b7755858fce189944d6c1f0aa05296009` |
| Staged ares packet | `d7c38de9b60724b57797c16c8d1ff2cd6512ff4dbddf613f5df82770d1306177` |

### Store-count prefixes at the same opening

Two independent direct SummerCart64 cold boots of
`dedc407b112744a3b27041040521c920ffbe5e492a838d678a8c0982fcba728e`
each pass all 648 visits. Both use the NTSC Expansion Pak console,
libdragon `e356bf3f56f7`, and four neutral ports with the
900-cycle receiver. The warmed program remains at `80082000`,
with the opening Count at `80082694` and the first store at
`800826A4`. Each prefix preserves its original store opcodes.
The seven-store restoration matches the original fifteen slots.

| DPC state | One store | Two stores | Four stores | Seven stores | Seven minus four, after subtracting three instruction clocks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle | 2 | 3 | 5 | 40–42 | +32…+33 |
| Active | 2 | 3 | 5 | 55–88 | +52…+80 |

All values are CPU clocks. Absolute ranges cover both scored
cold boots. The final column uses matched opening phase, Count
half, END-relative clock and pre-store DPC tuple. There are
426 eligible idle pairs and 267 active pairs for that comparison.
Every primary issue-to-post-SYNC interval is three clocks.
The extra delay appears between the four- and seven-store issue
taps. The separate scout also finds two, three and five clocks
for the short prefixes, with wider seven-store issue ranges
of 40–64 idle and 60–163 active.

The observer visits retain the five-clock issue tap with four
stores. Reading the last written word returns `835C26A9`.
Reading the distinct anchor returns `917BA427`. Both are
dependent reads before SYNC. Last-word issue-to-post-SYNC takes
94–162 clocks idle and 153–191 active. The distinct read takes
94–107 idle and 153–260 active. These measure CPU read
observations with their ordering costs.

At lock `6515ba671133` both selected emulators complete the
648 visits with valid functional witnesses. Mupen takes 2/3/5/8
issue clocks at either DPC state and resolves no phase from its
quiet anchors. Its seven-store rows fail the issue check.
Ares takes 40–48 issue clocks for seven stores idle and 80 active.
Its one-, two- and four-store rows have isolated eight-clock
increases in eleven primary visits. It shares two eligible idle
one-store comparisons with console, with identical issue and
closing observations. The active windows stay incomparable
under the full opening match. Both engines retain the primary
three-clock issue-to-post-SYNC interval.

| Raw packet | SHA-256 |
| --- | --- |
| Cold console A | `f271d47ca4167a08e3def3597f9c40dfd8019460b0c05b7fdc8cfc831e65525f` |
| Cold console B | `79e9c9fde14eb26ff99de932f60296530aa51c9ee3d2b61df97689b89e5380e8` |
| Earlier console scout | `77fc570070fe9cd247621c054d2688ff6d9e488d6d62ab010efa844f801ef6db` |
| Selected Mupen | `66cb6ffad438d4a8b4e8f5d297a5942406ae1b50eef839c6fdbfee33ed4d190d` |
| Selected ares | `6a0c9708c24191939b74afbc5c9fc1e565b606ad61e145b58250cccb5855bc4a` |

The archive under the scored ROM hash contains the raw packets,
phase-pair comparisons, and native build receipts.
[Fixture and decoder](../rdp.md#store-count-prefixes-at-the-same-opening)

## Paced DPC cursor visits and in-flight surfaces

Two independent cold NTSC N64 boots used SummerCart64 direct boot,
an Expansion Pak and libdragon `e356bf3f56f7`. ROM
`4c9fa38574289127374e4793171ec30f3cc0210f6ef5c1b149d29d1bc6c4b929`
completed 48 measured arms and four warmups. The command checksum
`C29D9EA7`, physical buffer addresses, terminal color/depth hashes,
guards and DP acknowledgment match the original paced fetch fixture.
[Fixture and decoder](../rdp.md#first-sampled-cursor-visits-and-in-flight-surfaces)

The table gives paired visible-minus-blank Count relative to actual
final END in the color/depth readout arm. Both ends of each timing
bracket contribute to the signed contrast.

| Landmark | Halfline 192 | Halfline 416 |
| --- | ---: | ---: |
| Group 8 | +33,577 to +34,646 | +22,081 to +22,788 |
| First cyan triangle | +53,983 to +54,912 | +42,642 to +43,455 |
| First cyan group | +56,404 to +57,383 | +45,064 to +45,872 |
| Group 20 | +78,444 to +80,046 | +78,195 to +78,986 |
| Terminal CURRENT | +97,620 to +99,113 | +97,166 to +97,884 |
| Raw MI.DP | +100,105 to +101,629 | +99,567 to +100,386 |

The surface-read arm brackets the crossings within 96–103 Count.
21 of 80 observations read CURRENT exactly at the landmark.
The other observations keep the overshoot. Cursor-only brackets
span 96–210 Count with 19 of 80 exact observations. The raw
snapshots preserve STATUS, END and MI before and after each
readout. For example, the group 8 sample first reads 24 bytes
past the landmark, with STATUS `160` or `168` and raw DP clear.

The group 8 reads saw two yellow and two clear footprints.
At the first cyan triangle, just one of the two cyan footprints
had changed. The other had changed by the first cyan group.
Subsequent visits show depth changes while the colors stay fixed.
At terminal CURRENT the colors have all been written and raw DP
is still clear. From terminal CURRENT to raw DP, blank takes
+16,877 to +17,153 Count and visible takes +19,350 to +19,704
in the surface-read arm.

The eight surface reads occupy 211–352 Count. The cursor-only
aperture occupies 4–37. At halfline 416, adding surface reads
moves raw DP by +456 to +1,345 Count in blank and +163 to +1,073
in visible. At halfline 192, the cursor-only control reproducibly
spans a much wider range across reciprocal visits. The signed
surface-minus-cursor raw DP bands there are −95,376 to +518 in
blank and −110,601 to +549 in visible. The three sampling
schedules keep their own timing ranges.

On the exact ROM, selected ares v21 `214dd02e` and Mupen64Plus v29
`171dd570` pass completion and surface guards. Both put zero inside
the visible-minus-blank terminal CURRENT and raw DP bands.
In ares, some landmark reads still see the clear color after
the N64 has drawn, and the depth progression differs. Mupen
already sees both cyan footprints at the first cyan landmark
and reports raw DP pending by its terminal landmark read.
Both miss the qualified landmark check.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `10933a46ec5563b2bc85328da7f5bc688be767b774058679c567f220286f9f1e` |
| N64 B | `d84ddc87e9e2f7d0ed77bb03bff279680f6851e4b5a0dc73a395c7635fa20508` |
| ares v21 | `a6973ef6eeba628ee1dd616792cf652b18316a7dd530e190f4f342283836c285` |
| Mupen64Plus v29 | `cc1b44dddea2cf8c95a34d15440766a5e7f29363024bddcf0f1560512bb7028d` |

The archive indexed by the ROM SHA-256 keeps the wire captures,
decoded observations and component receipts.

## VI scanout and the post-END fetch cursor

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`075228d8295d045db91e76368e4e138d89dbf1b8733daba499b9f7d8fd741ef6`
with libdragon `e356bf3f56f7`. All 32 measured arms and four
warmups passed. All four packets agreed on the color and depth
hashes `3F4095F7` and `63A6B4A5`, the four sampled colors and
depths, untouched guards, terminal CURRENT and DP acknowledgment.
[Fixture and decoder](../rdp.md#vi-scanout-and-the-post-end-fetch-cursor)

At all three post-END cuts on both boots, END was the offered
address and raw MI.DP was clear. The table compares paired
arms of an identical 17,904-byte list. Positive unread bytes
mean CURRENT was behind in the visible arm.

| Launch halfline | Cut after final END (Count) | Blank unread bytes | Visible unread bytes | Visible minus blank bytes |
| ---: | --- | ---: | ---: | ---: |
| 192 | Immediate | 12,928 | 13,568 | +640 |
| 192 | +65,536 | 11,280 | 12,048 | +768 |
| 192 | +147,456 | 9,472 | 10,400 | +928 |
| 416 | Immediate | 12,928 | 13,328 | +400 |
| 416 | +65,536 | 11,280 | 11,888 | +608 |
| 416 | +147,456 | 9,472 | 10,240 | +768 |

The paired visible-minus-blank offer brackets cover −63 to +67
Count across all 26 writes. On the same clock relative to final
END, the paired delayed read brackets differ by −65 to +67 Count.
CURRENT, END, STATUS, MI and VI_CURRENT are sequential reads. The
full packet preserves their surrounding Count reads and each
individual END write.

| Launch halfline | Final END to terminal CURRENT | Final END to raw DP | Terminal CURRENT to raw DP |
| ---: | ---: | ---: | ---: |
| 192 | +99,355 to +100,746 | +101,726 to +103,075 | +2,270 to +2,498 |
| 416 | +99,941 to +101,017 | +102,413 to +103,265 | +2,203 to +2,523 |

The timing table reports signed visible-minus-blank Count
intervals bracketed by the CPU. The scanout check requires the
delayed cuts to precede raw DP in both modes and retain more unread
bytes with scanout. Final END to terminal CURRENT and final END
to raw DP must both increase. The magnitudes remain measurements.

Selected Mupen64Plus v29 `171dd570` shows CURRENT at END in all
post-END cuts. Selected ares v21 `214dd02e` retains 11,120, 8,912
and 6,624 unread bytes at the three cuts in both modes and at
both launch phases. Both pass the functional check and miss
the paired scanout checks.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `589d1a21549cd94830f496a5740054f61e9409b29c30b09de6da08efc87621f3` |
| N64 B | `bf5760ac400be1733e96990c461fa8280762635571e3288e26a8beb636fc27df` |
| Mupen64Plus | `0436318ea70649ccc4b0c60b326d769825d8b8706d34633c80a18334a677ca1d` |
| ares | `59dd76ff2dbc1c3bf5d1c315c28afb626c222d98bd9e39c4eba0b7448281f2d0` |

The validation archive is indexed by the standalone ROM SHA-256.

## RDP range handoff after upper fetch

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`933b5480ba0cc5a01ef281dd121b93cafe5649ef5a717cd99e31e5a34a5edfdb`
with libdragon `e356bf3f56f7`. All 24 trials passed the
handoff, surface, guard and interrupt checks. The upper list
runs one opaque 304×208 primitive after PipeSync and fetches
eight trailing NOPs. The successor draws a separate 24×8
marker before FullSync. [Fixture and decoder](../rdp.md#rsp-range-handoff-after-upper-fetch-with-paint-outstanding)

Across the eight live-wrap trials, the RSP saw CURRENT at the
upper END `0230F8` and STATUS `0E0` or `0E8` before the offer.
After a lower START write, it still saw CURRENT and END
`0230F8` with START_VALID set. After the END write, its snapshot
was START/END/CURRENT `022800/0228B8/022800`, STATUS `1E0`
or `1E8`, with both pending bits clear. The CPU first saw
successor CURRENT at `022800` or `0228A0`, with the old first
row red, its last-row marker still grey, the successor marker
grey and raw MI.DP clear.

The END-only arm also accepted fetch while the old last-row
marker was grey and kept START unchanged. The drained control
verified the old FullSync and ACK before the offer. Its
post-START snapshot was `480` and its post-END snapshot `1A8`
with CURRENT at the lower START. Both controls reached the
same final color hash `5DBAE145`, red and blue markers,
terminal CURRENT and fresh raw DP as the live wrap.

| Arm | Offer to first successor CURRENT | Offer to old last-row pixel | Offer to successor pixel | Offer to raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Live wrap | −501 to +501 | +264,033 to +265,540 | +265,181 to +266,652 | +265,354 to +266,880 |
| Drained wrap | −459 to +218 | −1,524 to −579 | +655 to +1,428 | +671 to +1,659 |
| Live END-only | −302 to +363 | +264,389 to +265,355 | +265,518 to +266,643 | +265,674 to +266,870 |

Values are signed Count bounds from CPU sampling apertures.
Intervals that straddle zero have overlapping offer and first
cursor samples. The ordering check uses the RSP snapshots
and requires an early observed successor cursor and old marker
still grey in the live arms. Numeric timing remains telemetry.
The #1151 wrap holds both pending bits while upper command
bytes remain unread. This fixture starts its offer at upper END.
[Related #1151 qualification](graphics-scheduling.md#graphics-renderer-tail-timing)

Selected ares `214dd02e` and Mupen64Plus `171dd570` complete
all 12 arms and match all terminal surfaces. ares live wrap
keeps CURRENT at upper END with STATUS `7E8` after the END offer
and admits the lower range +140,579 to +141,241 Count later.
Selected Mupen64Plus admits it promptly and exposes both old
markers as red before the offer.

The exact opt-in retained core `461665ae` with Angrylion
`5b1d4a41` first shows lower CURRENT `022800`. At cutoff,
it republishes old CURRENT `0230F8`, STATUS `0A8`, with
the lower marker grey and no raw DP. Controls after that arm
are unobserved. A source-matched paint-owner rebuild
`7f17e4ae` gives a byte-identical packet with its switch off.
Switch on keeps the old CURRENT and both pending bits with
STATUS `6A8`, then completes all 12 arms. Live wrap
admission is +143,378 to +144,313 Count from offer and the
old framebuffer was already published at offer in this build.
The switch repairs eventual service and leaves the physical
early-admission witness unmet.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `a3fa3944bb994df1f2714fbef65259903c2bd8dbf209a5436cb0d8541ce7bd0f` |
| N64 B | `8f49abd2e5f1aa356c8738aa7d91a65643f50c5e56e40e4d690ad29d304ed564` |
| ares | `de2644e6c0358d09c1031ad4c080ca1f19fa2f1a25133474037178da4bb5ff49` |
| Mupen64Plus | `b9ab3c78be9fb090f59b778a74bdcdbb741f2d66ccd9785dfcd94436fc5fee32` |
| Retained and source-matched switch-off | `7023e55a4ba796ec48b6ce0363d3928b9f4952004e49cebd5a0d6d0304b84890` |
| Source-matched switch-on | `e3f0e23279fad6fbf048a52ddf4182c159489bfb479fc729970a13f6f72d40cf` |

The validation archive is indexed by the standalone ROM SHA-256.

## Short single-row SP DMA at matched END deadlines

ID 1156 matched all 64 active/idle pairs on two independent
cold NTSC N64 boots and their dedicated USB selections.
The ROM SHA-256 is
`9f714b322307220664f7edf04b369359a4fedc71174d803006efdef4d801805a`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The existing
#1154 control matched in the cold and targeted batches.
[Fixture](../rdp.md#short-single-row-sp-dma-at-matched-end-deadlines)

Every launch was at VI half-line 192 with AI idle. Blank
and visible used the same RGBA16 mode and origin with
H_START either zero or `006C02EC`. The idle END writes
began 4 to 6
Count after the paired active pre-write samples. At least
455 SP rows remained immediately after DP ACK in every active
arm. Each direction passed its payload, guard, final cursor,
LEN and raw SP/ACK checks. Every draw reproduced the full
color/depth hashes `438D4965/16F0EEC5` and both surface guards.

Cursor differences are taken immediately after the last
END write. Timing differences are active minus idle-SP
and use each run's last END bracket as its clock origin.
Rows count completed descriptors by the final offer.

| DMA | VI | Final cursor, bytes | Terminal CURRENT, Count | First raw MI.DP, Count | Completed rows |
| --- | --- | ---: | ---: | ---: | ---: |
| 320-byte read | blank | −1,704 | +146,269 to +148,228 | +156,162 to +158,257 | 1,015 to 1,019 |
| 320-byte read | visible | −1,464 | +226,995 to +232,435 | +241,448 to +247,713 | 902 to 906 |
| 320-byte seam read | blank | −1,704 | +165,152 to +166,278 | +176,124 to +177,384 | 954 to 961 |
| 320-byte seam read | visible | −1,864 to −1,624 | +245,055 to +248,160 | +260,587 to +264,189 | 847 to 854 |
| 176-byte write | blank | −1,464 | +119,921 to +121,239 | +127,548 to +128,822 | 1,638 to 1,642 |
| 176-byte write | visible | −1,464 | +188,785 to +191,630 | +201,031 to +203,909 | 1,470 to 1,482 |
| 8-byte write | blank | −560 | +34,860 to +35,526 | +37,161 to +37,742 | 2,982 to 3,011 |
| 8-byte write | visible | −800 to −560 | +48,525 to +49,863 | +51,653 to +52,991 | 2,598 to 2,622 |

The extra raw DP delay with scanout enabled, after
subtracting the corresponding blank active/idle contrast,
was +83,914 to +89,521 Count for the in-page read,
+83,203 to +88,065 for the seam read, +72,568 to +75,536
for the 176-byte write and +14,194 to +15,345 for the
8-byte write. The signed reports retain the independently
bracketed terminal CURRENT, raw DP and their tail.

The fixture scores final post-write CURRENT within a
480-byte allowance of the calibrated signed difference.
It scores terminal CURRENT and raw DP against their own
rounded centers with 10% allowance for this geometry.
The earlier #1154 and q1701 emulator receipts motivate the
short descriptors. They use separate cartridges and workloads.

Both 813-row cold batches and their USB selections reproduced
every prior outcome, including the known X7 #139 difference.
All eight diagnostic build combinations compiled within the
4 MiB budget. The host suite ran 75 tests with three skips
and no failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `70c8b7ff9b6895e7c8f01be79ba41342dfafa9ca47298cbf090ee0f3148ae7ed` |
| Cold boot B and USB selections | `268fdbd1f66342c8ca03059a97c98bffcfb7a8d1d78c840fae6a0d1436577a1d` |
| Calibration boot and USB selections | `9c120fc91510a4fe8ff084675fc1bfb45825b0e9c8041b48306f56c9d36caf1b` |
| q1701 ares SP descriptor census | `89bf0214e04d275821299e714bde3d6a8f7ab5c424374d9e2db0e1d60b4b1cda` |
| #1154 ares composition comparison | `ba4ac69176dfc20cc7c28f68febd311a1044c27a95dbb0dc235acdd841ecd851` |

The exact ROM, verified brackets and raw captures are
archived by ROM SHA-256 under `Accu64Validation/runs`.

## Raw DP timing after a drained ring restart

The #1155 extension matched on two independent NTSC N64
cold boots and their targeted USB reruns. All 16 restart
trials passed the original latch, CURRENT, marker, guard
and ACK checks and the new timing score. The ROM SHA-256
is `73290fc060a177ed952131d1c8e61870e117607b709a6ea1f49e03cd0110c9bb`.
The captures used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
[Fixture](../rdp.md#drained-whole-command-ring-restart)

The successor's signed END-to-raw-DP bracket must fit
inside +88 through +192 CPU Count. The range covers the
original hardware observations and the wider reused-START
aperture on this build. The prior list's completion remains
a functional control. The trace preserves signed CURRENT-to-DP
intervals for each reciprocal trial with the same observer.

| Successor | END to CURRENT | END to raw MI.DP | CURRENT to raw MI.DP |
| --- | ---: | ---: | ---: |
| N64 reused START | −4 to +109 | +109 to +177 | +4 to +177 |
| N64 lower START | −4 to +109 | +124 to +152 | +19 to +152 |
| Mupen v27 posted SI, prior ROM | −4 to +57 | −4 to +62 | −57 to +62 |
| Mupen v27 retained renderer, prior ROM | −4 to +57 | −4 to +62 | −57 to +62 |

The two Mupen rows come from the pinned `4B99E856…`
offline receipt. Both recorded MATCH on that ROM. The
new timing comparison applied retrospectively flags all
four successor samples in each variant and yields
`0xF0` with the functional bits clear. The original
intervals include the guest's polling aperture.

Both 811-row cold batches reproduced prior outcomes,
including the known X7 #139 difference. The host suite
ran 75 tests with three skips and no failures. All eight
build configurations compiled. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `089e96007fea35cdf6cf11764e0982a86fa573bdaa1912f40fd1ba70ddaa02c8` |
| Cold boot B and USB selections | `9fa3c8023775c53e170485e5583caec93c971a45d00f92fbb61536c48a3cd2bc` |
| Offline Mupen comparison | `24c6ffcecdc08de328c30cec0a944e8e575866a3932d7c5190f86598f6cdbde0` |

The exact ROM, raw captures and timing verifier are
archived by ROM SHA-256 under `Accu64Validation/runs`.

## Drained whole-command ring restart

ID 1155 passed all 16 reciprocal pairs across the same two
cold boots and their USB reruns. The long primary consumed
312 bytes from `270000` or `270800` and was acknowledged.
The successor used `270000` to `270038` in both arms.
The newly latched START initially coexisted with the old
END and CURRENT. The post-END snapshot read CURRENT at
`270038` and STATUS `0E8` with raw MI.DP clear in every
successor. Each successor later raised and acknowledged
its own raw MI.DP.
[Fixture](../rdp.md#drained-whole-command-ring-restart)

| Successor | END write to terminal CURRENT, Count | END write to raw MI.DP, Count |
| --- | ---: | ---: |
| Reused START | −4 to +109 | +109 to +159 |
| Disjoint lower START | −4 to +109 | +124 to +152 |

The CURRENT lower bracket can fall inside the END write
aperture. The first range painted `07C107C1` and left the
new marker `22232223`. The successor retained the first
marker and painted `F801F801`. The surface guard stayed
`716D9BC3`. The captured q6 renderer comparison motivated
this new whole-command case and is archived separately
from the independent hardware result.

Both 811-row batches reproduced every prior outcome,
including the known X7 #139 difference. The test catalog
gained a report page. One map snapshot moved to the existing
deferred allocation and the large SP I/O trace now allocates
after earlier timing tests. The pilot with early allocation
skipped #1036, and the intervening build affected #1153's
cached shadow timing. One intervening cold boot also recorded
`00010022` at #551. The final catalog passed #551, #1034,
#1036, #1153 and #1154 on both cold boots and retained all
780 SP I/O records. All eight build configurations and the
75-test host suite passed, with three host skips. Qualification
used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Final cold boot A with USB selections | `e9cf26c2b404c2527fbf7f72c1437d3f76d6d4b19884695baf9285eaf87bad19` |
| Final cold boot B with USB selections | `b6083d907c1ece2f7a5d92739a6e2202f0c866595760989326f132290c4fd516` |
| Cached Cause calibration wire | `4dcb85eed1ffc4bff1ae10094481011e8b7be5b42d2f71c1ea2dd3ea7edbe68a` |
| Motivating #1154 Mupen receipt | `dcbcac6afdd25ea4eda98e295669dc9989f588b3eefe3e505026df85b1778867` |
| Motivating retained renderer receipt | `c5531187889f4c939a718b7ddecbfc0691974f8c2f312d115cc5b0d92ed12407` |

The exact ROM, raw wire captures, pilot runs and signed
verifier output are archived under the final ROM SHA-256
in `Accu64Validation/runs`.

## Short SP DMA at matched END deadlines

ID 1154 matched all 32 trials on two independent cold NTSC N64
boots and their targeted USB reruns. The ROM SHA-256 is
`5baf7131931db13a07d92e90c19a86660a303b953a8d9917875c85ca8c52948f`.
The capture used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
[Fixture](../rdp.md#short-sp-dma-at-matched-end-deadlines)

The idle-SP replay reached each learned pre-write timestamp
4–6 Count after the paired active arm. Active writes began
4–43 Count after their nominal targets. The final-END write
brackets gave active minus idle of −9 to −1 Count. The SP still
had 630–632 read-only or 604–606 read/write rounds left at the
final offer. Both DMA payloads, end cursors, raw MI acknowledgement
and guards passed. The complete color/depth hashes were
`438D4965/16F0EEC5` in every draw arm.

The table gives signed active-minus-idle Count bounds. Each
arm uses its own final END write bracket as the origin.

| Draw order and SP traffic | Terminal CURRENT | First raw MI.DP |
| --- | ---: | ---: |
| Original, read-only | +112,783 to +112,999 | +112,851 to +112,999 |
| Original, read/write | +111,522 to +111,966 | +111,559 to +111,900 |
| Reversed, read/write | +111,836 to +112,166 | +111,858 to +112,114 |
| Reversed, read-only | +112,324 to +112,683 | +112,377 to +112,616 |

The extra time is already visible at terminal CURRENT. The
separate timing gates allow +100,000 to +125,000 Count for
each contrast. The USB records retain absolute brackets,
launch-relative differences, and both endpoints of every
END write. The motivating ares v20 receipt relates to the
longer q2755 research workload on cartridge `D79FC192…`.
Its matched raw DP difference was −817 to −748 Count
against +105,337 to +106,183 Count on that workload's N64.
Those figures were compared separately from this qualification.

An intermediate build exposed a late first #1153 bulk snapshot
with cold observer code. The final build caches Count and poll
bookkeeping during the wait and schedules that first snapshot
earlier. The END targets and checks are the same. #1153 and all
prior batch outcomes repeated on both final boots. The known
X7 #139 result was retained. All eight build configurations
and the host suite passed, with 75 host tests and three skips.
The calibration boot and both intermediate runs are archived
with the final captures.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A USB wire, including both selections | `b31d091738f9986d5e64f96ec1bcac9fb510cfd17cb334aa575279abde43c823` |
| Cold boot B USB wire, including both selections | `9a94292e014f274c4c02eca6f8143b9c24a54cd90d3bc69aed3661eacfaee49f` |
| Motivating ares v20 comparison | `f6ee7ac78d2ddc46a36525ee96280e98c0044e82070c7d07491d032a677e8058` |

The ROM, raw captures and signed verifier output are archived by
ROM SHA-256 under `Accu64Validation/runs`.

## DPC command admission during the bandwidth window

The extended #1023 passed two independent cold NTSC N64 boots
and a targeted USB rerun after each boot. The exact scored ROM
SHA-256 is `3c2da6c7572f0eb54de5a84f1bb4568e9855f24271dce89cfea2030534f07fb5`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The four batches
each ran the original 12 bandwidth trials and four additional
observer trials. The existing CPU checksum, SP cursor and
transfer arithmetic, final DMEM payload, framebuffer and DP
acknowledgement checks passed.
[Fixture](../rsp.md#dpc-command-admission-during-the-bandwidth-window)

The archived `bb5c1727…` ROM observed CURRENT at START with
STATUS `1A8` in all 32 SP-active edges and CURRENT at END with
STATUS `068` in all 16 SP-idle edges across its two cold boots.
Calibration of the new build observed a fetched prefix of
`+0x50` or `+0xA0` while SP was busy. The scored build accepts
an aligned cursor inside the submitted range with DMA_BUSY set
and MI.DP clear for each active window edge. The idle control
requires terminal CURRENT, clear DMA_BUSY and clear raw MI.DP
at the same edges.

| Scored arm | CURRENT minus START across all window edges |
| --- | --- |
| SP active, CPU parked | `+0xA0` (32) |
| SP active, CPU reading | `+0xA0` (32) |
| SP idle, CPU reading | `+0xE8` (32) |

The separate paired observer retains these signed CP0 Count
brackets relative to the DPC END offer. Both arms use launch
halfline 192. All eight SP-active runs observed both BUSY edges,
the incomplete cursor late in the window and its later advance.

| Observed edge | SP active | SP idle |
| --- | ---: | ---: |
| SP BUSY rise | +2 to +243 | No edge |
| SP BUSY drain | +30,957 to +35,020 | No edge |
| first CURRENT advance | −28 to +243 | −6 to +83 |
| CURRENT at END | +30,957 to +35,020 | +11 to +359 |
| raw MI.DP | +300,101 to +326,729 | +269,274 to +269,673 |
| resumed CURRENT | +30,752 to +35,020 | No edge |

First CURRENT advance minus SP BUSY rise was −243 to +191 Count.
The two sampling apertures overlap, leaving first fetch and
DMA onset order unresolved. The last incomplete
cursor with DMA_BUSY and SP BUSY set was sampled
+30,752 to +34,752 Count after the END offer.
Resumed CURRENT advance minus SP BUSY drain was
−391 to +391 Count. These brackets include observer traffic and
sampling width. The timing data is separate from the admission gate.

The analogous #1035 pre-release samples on the same cartridge
read `319E68/060` (8), `319E68/068` (8), all with MI.DP clear.
That fixture retains its own launch timing and witnesses ingress
already finished before SP release.

Both provisional ares v20 modes in the archived same-ROM audit
reported END/`068` at every #1023 arm edge. Applying the current
admission check to those captured registers yields `0x08000000`
for each mode. The archive distinguishes this retrospective
check on the pinned `bb5c1727…` packets from the new ROM's
hardware qualification.

The prior-row outcome changes were none on boot one and #1137 on boot two.
One #1137 first-extension sample read `270058/1E8` inside
the +8 to +50 Count aperture. The prior #1153 qualification
captured another incomplete prefix in that aperture. The
existing #1137 check is unchanged.
The compact snapshot placement restored #1153's cold result
and both dedicated USB reruns passed. The original #1153
guest and scorer are unchanged.
The known EverDrive #139 outcome was retained. All eight
diagnostic combinations built and the host suite ran 75 tests
with three skips and no failures. Qualification used raw USB.

| Capture or receipt | SHA-256 |
| --- | --- |
| Calibration boot and USB rerun | `5da1eaf5c4487e3048988ca83d4665e6b9953d359de3fe5197e905262d55d3ea` |
| Cold boot 1 and USB rerun | `578f722adb6e844d694c18d38df6bd151632de28dd01f375e04f60a1f76d33bc` |
| Cold boot 2 and USB rerun | `0992cb28b7adbb27a57b95c46d860a53b8f8b006c8dd39123c931dada19cc09b` |
| Prior N64 verification | `7df88b1aea2ae876b5385017e522ca997d91a6598e65ea0ad7680084255be51d` |
| Provisional ares mode 4 receipt | `683eecbbfacfcc12922c3f3702c1747233baeadd6e83134a8c5d4611f2247fbb` |

The exact ROM, raw captures, signed analysis and source provenance
are archived by ROM SHA-256 under `Accu64Validation/runs`.

## Frozen END-only extension after CURRENT reaches END

ID 1144 offers #1137's prologue and first work group at the
same addresses and first two Count targets. One START opens
the list. When the guest proves CURRENT equals the accepted
old END at `270310`, it either freezes at the first proof
or waits 16,384 additional Count. The single FullSync
successor extends only END to `270318`. The SP stays halted
and the RDP runs after VI is parked and AI is idle.
[Fixture](../rdp.md#frozen-end-only-extension-after-current-reaches-end)

The scored ROM, SHA-256 `6608e88942b6413dbafbc14e52dda0924d482487041e8f4936c59d3462e83171`, passed #1137 and
#1144 on two independent cold NTSC boots and targeted USB reruns
with the Expansion Pak, EverDrive-64 X7 and four neutral controllers.
The final integration ROM, SHA-256 `ca39f8c0567d235ba0faab60bb0ef3da51a99c504075c962366b623ae61db1a5`, passed
the same checks on two more cold boots. Each cold batch contained
796 rows. The six #1144 trials per sweep used reciprocal order.
All 48 trials completed with the expected surfaces, guards and
separately acknowledged raw DP. OBS was unavailable. The USB
wire and decoded brackets preserve the qualification evidence.

The first scored ROM also exposed a #1140 lower timing bracket
that opened seven Count below the padded NoOp band. Its fixed
CURRENT snapshot proved the range was still outstanding above
the band's lower limit. The landing scorer uses that sample to
tighten the bracket. #1140 matched on the final cold report and
targeted rerun. One landing cold boot received a no-response
packet on port 2 in the seventh trial of #558, the four-port reset test.
The same ROM passed #558 on its next cold boot and targeted rerun.
The known X7 #139 difference appeared in every cold batch.

These snapshots read END, CURRENT, STATUS and MI in order.
The table gives CURRENT / STATUS with the raw MI.DP bit clear.
After the END-only write all three arms read END at `270318`.

| Observation | #1137 backlogged | #1144 first observed old END | #1144 settled old END |
| --- | --- | --- | --- |
| Immediately before FREEZE | `2702A8 / 160` | `270310 / 0E0` or `0E8` | `270310 / 0A8` |
| After frozen END-only offer | `2702A8 / 162` | `270318 / 062` | `270318 / 0E2` |
| Held FREEZE | `2702A8 / 162` | `270318 / 062` | `270318 / 0E2` |

The first-fetched arm read an intermediate late depth word
`1F801F80` before and during FREEZE. The settled arm read the
final value `1E801E80` at that pixel in both samples. Both
reached the same final depth and color hashes after thaw.

The timed ares v20 trial was passively captured on the exact
scored ROM before the later SI portion of the batch. It matched
the first-fetched `270318/062` held state. In the settled arm
its held CURRENT was correct and STATUS was `0A2`, with
CMD_BUSY clear. #1144 reported `0x0800` for that arm. Its late
depth sample remained `FFFCFFFC` through the hold in both arms.
The final surface hashes and guards agreed after FullSync.
The two feature settings, with and without the held-retirement
busy option, produced byte-identical packets on the first
scored ROM. The integration ROM kept the same register, Count and
result readings in both settings and had one differing late-depth
sample. On that ROM one of the three settled held reads showed the
final word and the other two still showed the clear word.

On that same trial, #1137 still matched its scored conditions.
Its CURRENT reached the old END by the frozen status sample
and advanced to `270318/062` after the successor offer. This
is the snapshot sequence that the N64 exhibits after reaching
old END. The silicon #1137 sequence retains the original
backlog and keeps CURRENT at `2702A8` throughout the hold.

Signed intervals are CP0 Count ticks relative to the bracketed
CLEAR_FREEZE write. Negative lower endpoints can result from
the polling aperture.

| Arm | N64 thaw to raw DP | Timed ares trial | Trial minus N64 |
| --- | ---: | ---: | ---: |
| #1137 backlogged | +8,046 to +8,158 | +6,027 to +6,081 | −2,131 to −1,965 |
| #1144 first observed old END | +6,868 to +7,065 | +5,940 to +6,150 | −1,125 to −718 |
| #1144 settled old END | +4 to +401 | −516 to +54 | −917 to +50 |

The hardware old-END offer-to-proof bracket was +7,856 to +8,051 Count
for first-fetched and +7,862 to +8,032 for settled. The lower edge of
the FREEZE write was +319 to +546 Count after the first proof in
the first-fetched arm and +16,555 to +16,593 in the settled arm.

The captures used libdragon `e356bf3f56f7`. Timings, the exact ROM
and ELF, the scored traces and the native component manifests are in
the qualification archives. The final rebuilt ELF matches the
console image's loadable sections apart from the Git revision label.
All eight diagnostic build combinations and the 75 host tests
were checked, with three host skips.

| Capture | Raw SHA-256 |
| --- | --- |
| First scored cold boot and USB reruns | `8b31d1ce441154d7580be2128425b28f991bea2a0cc5bc7a5af18cf0dbe31e2b` |
| Second scored cold boot and USB reruns | `c0ef1aa0ca80ea074afeabd398ca267cd07d9571b427595517e708bf3228a1d0` |
| First landing cold boot and USB reruns | `4a0ed0ca0e8b18d2707c9ae1f000481a9946b8c6574f770d6642b7c59a0feee5` |
| Second landing cold boot and USB reruns | `c33e59feaad7f40d0b98977e8b7b87605457e711e3f88346cbdaaf8b010cc9e5` |
| Scored ROM, timed ares trial with either busy setting | `88f48dba45410e459891877c14580a3083c467e114349a3376010e86af5c0835` |
| Landing ROM, timed ares trial | `c3d01635fbf23ee25acaa1f974da170d65f79736f2e682ed65f814dd7303a7ab` |
| Landing ROM, timed ares trial with held-retirement busy | `38f676f3d6ceb04acc99413c3da90a9b22d86883e30965f3aae24e5d8d17e9a1` |

`Accu64Validation/runs/6608e88942b6413dbafbc14e52dda0924d482487041e8f4936c59d3462e83171/` contains the scored and calibration evidence.
`Accu64Validation/runs/ca39f8c0567d235ba0faab60bb0ef3da51a99c504075c962366b623ae61db1a5/` contains the final integration evidence.

## FullSync interrupt publication to CPU Cause

ID 1142 passed all 32 trials across two independent cold N64 boots
and their targeted reruns. Both boots used the NTSC console,
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
Both 714-row cold batches matched all 713 earlier outcomes.
The batches had 279 exact matches, 265 observations, 145 timings
in range, one expected BREAK, the known X7 #139 difference and
23 planned skips. USB reports and wire captures were retained.
OBS was unavailable.
[Fixture and controls](../rdp.md#fullsync-interrupt-publication-to-cpu-cause)

The ROM SHA-256 is
`32123168487d6d9251bba8a0c4b050156d29234fd959ac3522285a6f39382fa0`,
built from `210ae11` with libdragon `e356bf3f56f7`.

CPU Status.IE stayed clear. The only enabled MI source was DP.
Each draw and no-draw list ran with DP already enabled and with
DP initially masked. The first bracket with raw DP high on both
sides of Cause always found IP2 high when DP was enabled. The
masked trials held raw DP pending and IP2 clear before the
mask write. Both bits cleared on ACK. All trials matched terminal
CURRENT, full color and depth hashes and the two guards.

The raw DP sampling aperture was 14–15 Count. The interval
bounds include the time between polls and the surrounding MMIO
writes. Each signed publication interval is relative to raw DP
if already enabled, or relative to the mask write otherwise.

| List and MI policy | END to raw DP (Count) | Terminal CURRENT to raw DP (Count) | Signed IP2 publication (Count) |
| --- | ---: | ---: | ---: |
| FullSync only, enabled | −302 to +108 | −342 to +433 | −355 to +376 |
| FullSync only, masked | +23 to +130 | −70 to +121 | −164 to +18 |
| Opaque draw, enabled | +242,256 to +242,505 | +7,400 to +7,621 | −51 to +161 |
| Opaque draw, masked | +242,618 to +242,775 | +7,428 to +7,582 | −144 to +37 |

The wider first no-draw interval in each run begins at the
pre-submission clear sample. In the enabled draw, the first
IP2 bracket ended within 118 Count of the opening timestamp
of the first raw DP sample. These measurements do not resolve
the edge order within an overlapping bracket.

Selected ares v20 matched all eight trials on the identical ROM.
Selected Mupen v27 reported `0x4080` in #1142. DP asserted in
both initially enabled draw trials and Cause.IP2 stayed clear
through the settled sample. The one-command FullSync and
mask-enable controls passed. The selected emulator's renderer
hashes and ACK controls also passed. A separate Mupen build
with the deferred-renderer trial enabled matched with IRQ
publication enabled and reproduced `0x4080` with publication
disabled. Both settings gave the same raw DP brackets on the
initially enabled draw. Absolute RDP service time remains an
independent measurement.

Exact ROM, wire reports, native component receipts and signed
brackets are indexed under
`Accu64Validation/runs/32123168487d6d9251bba8a0c4b050156d29234fd959ac3522285a6f39382fa0/`.
The earlier-outcome comparison uses
`Accu64Validation/runs/91d513addbc3e418948972ce061188d137bfbdcd83be0115d352f301d04c4f3f/boot-a/console.txt`.

## Partial triangle across disjoint RDP ranges

ID 1139 passed 40 scored trials across two independent cold
NTSC N64 boots and a targeted rerun on each boot. An earlier
cold calibration and rerun passed all five arms in both orders.
All runs used the EverDrive-64 X7, Expansion Pak and four
neutral controllers. Both scored 707-row batches had 272 exact
matches, 265 observations, 145 timings in range, one expected
BREAK, the known X7 #139 difference and 23 planned skips. All
706 prior outcomes matched the preceding qualification.
[Fixture](../rdp.md#partial-triangle-across-disjoint-rdp-ranges)

The scored ROM SHA-256 is
`c53e0756c6b8722eb0c4982e61063a8c37bd848bf0fac0c6dbbe406d474a36b2`.
Its loadable segments match fixture revision `372eb77` apart
from the build label `f6d55e3`. Boot A supplied the corrected
summary, results and timing screenshots. All three optical
packets matched their USB generations.

In the split arms the old prefix stopped at CURRENT and END
`263020` with STATUS `0E8`, both pixels grey and raw MI.DP
clear. A disjoint START latched with STATUS `4E8` while END
and CURRENT stayed at `263020`. All four draw arms reached
their new END, raised raw MI.DP, and returned `F801` for the
first and last covered rows. ACK cleared MI.DP. The empty
range accepted CURRENT `263E00` with STATUS `0A8` and
stayed grey with raw MI.DP clear through the 1,024 Count
hold. Extending END to `263E08` raised a fresh DP without
changing the pixels. The `716D` guard survived every arm.

These signed intervals combine both cold boots and their
targeted reruns. They bound the differences from the final
END write to fetch completion and raw IRQ, using the polling
brackets and the early post-END snapshot. Overlapping
brackets can give a small negative lower bound.

| Arm | Terminal CURRENT | END to CURRENT (Count) | END to raw MI.DP (Count) |
| --- | --- | ---: | ---: |
| Lower START | `262058` | −3 to +223 | +27 to +258 |
| Upper START | `263858` | −3 to +129 | +214 to +254 |
| Contiguous END only | `263078` | −3 to +153 | +215 to +256 |
| Bulk | `263078` | +4 to +153 | +245 to +301 |
| Empty, then FullSync | `263E08` | −3 to +129 | −2 to +166 |

Selected Mupen v27 passed the cursor, pixel, guard and IRQ
checks on the identical ROM. It already had both red pixels
and raw MI.DP set in every disjoint post-END snapshot. The
N64's corresponding samples kept raw MI.DP clear. The upper
START raw IRQ interval was −2 to +24 Count in Mupen.
Selected ares v20 also passed the functional checks. Its
upper START raw IRQ interval was +310 to +342 Count. Its
host relink reads the final guest packet using sealed
machine objects. Timing and early STATUS are recorded
separately from the score. The reference lock SHA-256 is
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.

The calibration ROM is
`7cd1c45be81f383ee438fa8a6c0e8fb7abbcea436a7ad4c3848b81aa4ef98f79`.
The motivating native-only retained-renderer comparison used
another authored ROM and is indexed by receipt SHA-256
`6596a98a24b16373e858a3b079b15449ee70a54ad5dab005295433d3b4585804`.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration USB | `8e135c05fa79f22ff144ffc788d99389020735d7e49667ea7f497528c1298fca` |
| Scored boot A USB | `f1aa0822610efe64eb2a1d0b5050a4b5e32956651bf7c880412ba377acb38449` |
| Scored boot B USB | `598947a1f5bca8bb36534583b3669c3a6788fc991e4a9481d96a346629eca4fb` |
| Selected Mupen scored trace | `cc8121ebff1b71c3fe1aa7d9fd499cd682e9268746b4995c615c5897c5c97ca1` |
| Selected ares scored trace | `776edc4f0ef4fab55927266db9b7c50b44813eedf926cc7adbf375290b738dff` |

The exact ROMs and ELFs, raw USB and corrected optical
captures, signed timing ranges and verifier are archived
under the scored ROM SHA-256.

## Leading PipeSync and the first END extension

ID 1137 first ran as an unscored calibration on one cold NTSC N64
boot and a targeted rerun. Both arms reproduced the first-extension
pair in all 12 trials. The scored ROM then passed 24 trials on two
independent cold boots and their targeted reruns. These runs used
the EverDrive-64 X7, Expansion Pak and four neutral controllers.
The 705-row batches recorded 270 exact matches, 265 observations,
145 timings in range, one expected BREAK, the known X7 #139
difference and 23 planned skips. All 704 earlier outcomes held,
including #1135 and #1136.

The tested scored ROM SHA-256 is
`3f6f0b85269a5dabe75f89ef346213f4622390a8757d1232e3afa5e6cd1f30ce`.
Its loadable segments match fixture revision `46fca97` and the
landed build apart from the base build label `6620817`. Scored
boot A supplied the refreshed summary, results and #24 detail
images, with all three optical packets verified against USB.
[Fixture](../rdp.md#leading-pipesync-at-the-first-end-extension)

All cases use #1135's five-qword prologue at `270000`, the
first work group through `270310` and a single FullSync
successor ending at `270318`. Both arms share the first two
offers, before their sham or FREEZE status write. The brackets
contain sequential END, CURRENT, STATUS and MI reads.

| Observation | Scored N64 CURRENT / STATUS | Sealed ares v20 CURRENT / STATUS |
| --- | --- | --- |
| First prologue read | `270000/1A8` or `270028/0E8` | `270028/0A8` |
| Before the first extension | `270028/0A8` | `270028/0A8` |
| First extension to END `270310` | `270078/1E8` | `270118/168` |
| After the sham successor offer | `270310/060`, `270310/068` or `270318/060` | `270310/1E8` |
| After the frozen successor offer | `2702A8/162` | `270310/1EA` |
| Held FREEZE sample | `2702A8/162` | `270310/1EA` |
| First read after thaw | `2702A8/160` | `270310/1E8` |
| Terminal | `270318/080` | `270318/080` |

The first-extension END write fell within +8,195–8,201 Count
from the post-START epoch on both. The following snapshot fell
within +4 to +50 Count from the write on hardware and +4 to +52
on ares. The physical pair
advances ten qwords with READY set. Ares advances thirty with
READY clear. The opening prologue is retained as an observation
because the initial hardware cursor varies.

The matched successors both report CMD_BUSY at their first
post-offer reads, at +16,395–16,442 Count from the post-START
epoch on hardware. At +24,581–24,624 Count, sham has drained
and raw MI.DP is set. The frozen arm retains its successor
cursor and raw MI.DP is clear. Thaw lets the frozen arm complete.
The guest acknowledges FullSync in both arms. The upper color/depth words `07C107C1` and
`1E801E80`, untouched lower footprint, surface hashes and both
trailing guards agree across all calibration and scored trials.

The same scored ROM on sealed ares v20 returned `00008080`.
Only the first-extension gate failed in both arms. The
successor state gate and render witnesses passed, and #1135
and #1136 still matched. The host-only relink retains the
sealed machine objects under reference lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The motivating timed-PipeSync trial receipt SHA-256 is
`c640e4a68b1ce0ba7e21b6d6dcade7fa757b04da5c869491e2b0305afde89d16`.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration boot USB | `f029a26d202897f78c2d3bd13560e7608326429acbeae74f53a7a055b74d5149` |
| Scored boot A USB | `2c9f1d24149203c3f6978c499729e78ff42d1c3350e509f50c79f2395a126546` |
| Scored boot B USB | `129551176f2532b55d7db4f320e5f7e73bbbb28e974f7bc29ac98a6c7c179d3f` |
| Selected ares scored trace | `61cf9c88bfa2b62b3438fc5f49d3d100b604be315d5f78299aa135c7bcd9c789` |

The calibration ROM is
`625921c2696d8db5e26c336685fc928ae08428b250ce0b254ee90f123746233d`.
Both ROMs, the calibration source diff, all USB and optical data,
the native captures and the joint-state verifier are archived
under the scored ROM SHA-256.

### Observer instruction-cache dependency

The archived #1137 schedule failures closed the first snapshot at
101–114 Count from the opening of the END write, beyond the previous
96-Count limit. The four register reads took 42–43 Count. The extra
time accumulated between the write-barrier timestamp and the start of
the first read. CURRENT/STATUS remained `270078/1E8`, raw MI.DP was
clear, and the pixel and depth witnesses matched.

In a same-ROM diagnostic on the original N64, prefilling the CPU
dispatch line gave a 6-Count gap from the write-barrier timestamp
to the start of the register reads. Invalidating just that line
increased the gap to 27–32 Count in 48 arms. Cache tags confirmed the
intended state in all 48 arms of each setting. The absolute gap in the
worst archived failures remains larger than this controlled effect.
The original traces, tag captures, and instrumented ROMs are archived
under
`efba9ee1ea9b10051b4ffb135d88d6fff83badb33a65244870b641f2324bdd45`.

The revised observer places the preloader and the three timed lines
at consecutive distinct cache indices. It preloads the entire
timed block, with the last line containing the four register reads.
The `icache-miss` profile invalidates that line after preloading.
There are no calls or stack accesses between the timed wait and the
last Count read. A relink with 96 extra bytes of padding before the
preloader retained the instruction sequence and cache-line
relationships at a different linked address.

A calibration ROM at `64c39bb` with the observer change ran a
cold default batch, seed-1 shuffle, and 24 alternating scoped
runs on the original NTSC N64. It used an Expansion Pak, direct
SummerCart64, four neutral controller ports with the verified
900-cycle receiver setting, and the isolated qualification
4 Kbit EEPROM. Every #1137 trial captured `270078/1E8` with
raw MI.DP clear and matched the existing result.

| Cache setup | Arms | Measured read start (Count) | Measured completion (Count) | Scored read start (Count) | Maximum scored completion (Count) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Warmed | 84 | 3–4 | 47–76 | 3–4 | 78 |
| Invalidated sampling line | 72 | 25–28 | 68–91 | 24–29 | 94 |

Read start is measured from the Count sample after the END write
barrier. Completion is measured from the opening of the END write
bracket. The extra read-start latency is the cache miss the second
profile exercises. The MMIO sequence has its own latency variation,
so completion intervals can overlap.

On an independent cold boot of the scored ROM at `d3c24e0`,
#1137 passed the default batch, two warm `ALL` batches,
`SHUFFLE 1`, `SHUFFLE 3735928559`, and `SHUFFLE 1`. Five
targeted runs of each profile also passed. The 66 warmed arms
opened at 3–4 Count and closed at 47–75. The 30 invalidated arms
opened at 25–28 Count and closed at 68–91. All 96 captured the
direct first-extension pair, clear raw MI.DP, and matching pixels.
The host suite ran 101 cases with three skips.

The scored cold batch matched all 1,072 outcomes in the archived
`64c39bb` baseline. Both warm batches and all three shuffles
reported #1443 raw PI timing bit `0x80`. The exact-main cold
and warm controls and its five scoped replays passed #1443.
In the candidate's three scoped packets, the blank +2 first-block
raw IRQ bracket closed at 36,637–36,638 Count against its 36,620 upper
bound. The corresponding polling bracket widened from 22–23 Count
on exact main to 44–45 on the candidate, while WR_LEN still issued
at the calibrated phase. The [earlier PI qualification](contention.md#phase-matched-pi-publication-at-offset-192)
records a historical +17 Count upper-bound miss in the same arm.
On the same scored ROM, a warm batch with #1137 deliberately
excluded still produced the corresponding PI miss. Its blank +2
first-block bracket closed at 36,637–36,638 Count. This full-suite
difference remains a landing blocker for the branch.

The ROMs, hardware transcripts, scoped PI packets, and layout
comparison are archived under
`006fa90c7ca62b6a0b54747b26e98cda7a59a3ccca3be63e5b3fcade9055059b`.

## RDP fetch backlog across paced END extensions

ID 1135 passed two independent cold NTSC N64 boots and a targeted
USB rerun on each boot. Both used an Expansion Pak, EverDrive-64 X7
volatile USB upload and four neutral controllers. The 703-row
batches each recorded 268 exact matches, 265 observations, 145
timings in range, one expected BREAK, the known X7 difference at
#139 and 23 planned skips. All 702 earlier outcomes matched the
preceding qualification.

The tested ROM SHA-256 is
`c30d3bb2f8569ce676a5e29fa8aa70b22d8822f54b3129ce3175475a4d39a913`.
The captured ROM carries base revision label `6a93769`.
Its loadable segments match fixture revision `5bbc5fe` and the
landed build apart from that label.
[Fixture](../rdp.md#rdp-fetch-backlog-across-paced-end-extensions)

Across eight paced triangle trials, 16 of the 17 pre-extension
samples had unread commands. The first final-END observations had
END `272EB0`, CURRENT `271A80`, STATUS `160` or `168`, and raw
MI.DP clear. The cursor was eight bytes into a 176-byte triangle.
Each trial still had 5,168 bytes unread. The paced NOP trials
caught up before every extension and had no unread bytes in the
first final-END sample.

| Arm | Final END to CURRENT at END (Count) | Final END to raw MI.DP (Count) |
| --- | ---: | ---: |
| Paced triangles | +106,476 to +106,714 | +113,966 to +114,209 |
| Bulk triangles | +238,747 to +238,990 | +246,237 to +246,458 |
| Paced NOPs | −4 to +187 | −4 to +199 |

The paced and NOP final END writes were bracketed at
+139,267–139,273 Count from the post-START epoch. From each arm's
**first** END, raw DP arrived +6,384 to +7,051 Count later in paced
triangles than in the paired bulk trial. From final END, the paced
triangle tail was +113,818 to +114,212 Count longer than paced
NOPs. Negative lower endpoints on an immediate observation reflect
overlap with the write bracket.

All 24 trials passed terminal cursor, interrupt ACK and surface
guards. Both draw schedules yielded color hash `438D4965` and depth
hash `16F0EEC5`, with the green and red interior words and the
expected updated depth in each footprint. The guest scores fetch
backlog and device and rendering controls. Its timing intervals
remain measurements of the authored command stream.

The exact same ROM on selected Mupen v27 scored `00000008`.
Every paced pre-extension sample had already caught up. At the
first final-END sample only the eight-byte FullSync remained.
Paced raw DP was bracketed at −3 to +269 Count from final END,
or −114,212 to −113,697 Count against the N64 interval. The
bulk and NOP controls, draw hashes and guards matched the guest
checks. The core SHA-256 was
`34b5b9c3b96d490bdcfaa7817b87348d9a0e48cb3da2893fe19e8c3d44caa4da`
under lock `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.

Boot A produced complete USB round trips and two decoded optical
frames. Its screenshot reader expected the selected row to be the
first row of the timing page. Boot B used the actual first row
and verified the summary, first result page and #24 timing detail
against the USB generations. The refreshed screenshots are from
boot B. The two console leases were separate and restored the
neutral controller configuration before release.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `fcd38ed9190b11bbeea1eafa0643ab5eb2e5e43a68662004bd71944dd4e63397` |
| N64 boot B USB | `2f48903429835948d35ca592ea8c32bec56d602cd0d77d3e105f5081f30c6e25` |
| Selected Mupen trace | `29579d92883f4216dc2752389956e2fe045d0190fd79a4d53c3bd40473406883` |

The exact ROM, USB and optical data, selected-emulator packet and
decoder are archived under the tested ROM SHA-256.

## Mapped triangle fetch during FREEZE

ROM SHA-256 `6ae3d49ab04bb946f0864e8fe446bace34e5b564932525d7b6d5c4e653f61088`,
source `a808937`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 679-row cold
batches had 248 exact matches, 143 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23 planned
skips. The targeted #1127 reruns matched all 16 trials on each boot.
Boot A supplied all three optical packets, which matched USB. The #24
round trip measured 129 Count and #524 detected four controllers.
[Fixture](../rdp.md#mapped-triangle-fetch-during-freeze)

The five frozen arms at 42–50 NOP slots advanced CURRENT inside the
triangle on each boot. At 46 slots the RSP sampled `3F1808 → 3F1828`
and STATUS `1E2`. The CPU saw the original END at `3F1878/E2`, then
the successor END and CURRENT at `3F3038/E2` while frozen. Both targets
stayed grey and raw MI.DP stayed clear. Thaw produced the original
marker, followed by raw MI.DP at STATUS `C0` while the successor was
still grey. The CPU acknowledged DP and repeated only END. A fresh DP
arrived with the successor marker and the settled state was
`3F3038/80`. Both surface guards held. The original standalone
END-only ROM `50e0dfd0…` recorded the same order. The isolated
46-slot packets and the earlier duplicate-START control retain the
intermediate CMD_BUSY witness.

| Freeze-arm interval in CP0 Count | N64, two boots | Selected ares v20 | Selected Mupen64Plus v27 |
| --- | ---: | ---: | ---: |
| Thaw to first observed post-thaw DP | +207 to +284 | +250 to +322 | −75 to +110 |
| END-only write to fresh DP | 0 to +204 | −253 to +209 | Unobserved |
| First observed post-thaw DP to fresh DP | +342 to +612 | +169 to +623 | Unobserved |

These are conservative bounds from CPU reads around the writes and
polls. A negative lower bound can result from an overlapping bracket.
At the matched 46-slot setting, ares differs from the N64 by +25 to +99
Count for thaw to first DP. It preserves the draw and IRQ order, yet
holds both range latches and does not fetch through the successor END
during FREEZE. It scores `0x82`. Mupen draws and raises raw DP during
FREEZE, then shows both markers with the first observed DP after thaw.
The post-thaw bracket is −315 to −98 Count from the first N64 post-thaw
bracket at 46 slots. Its event already includes the successor and it
scores `0xBE`. Both engines finished all 16 arms and preserved the
final cursors and guards.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `6826f77a39d0502675bdbd58b772630b5c11aa5b247ae91a22fe43d1f7cb0b69` |
| N64 boot B USB | `dda34c49be398fa5c1c1efcb0760ee436e4fb9f35702ac46bbd6d8feb29979e0` |
| Selected ares v20 trace | `de722bc894b159f1c2bf5bc77ea9d1d04def7bb48fad817cfb20cc438b58947c` |
| Selected Mupen64Plus v27 trace | `8278c24f508ce96b2a32e60a01835d91063065c9a1fc3159d8727476369529b2` |

The ROM, USB and optical captures, standalone reference packets, exact
emulator component hashes, raw trials and signed per-slot comparisons
are archived by ROM SHA-256.

## Deferred FullSync with an unread FIFO tail

ROM SHA-256 `b1fc2251c64ea99bab0a6bd6cc0484a6172d4ec1c90469df30be7142550bb23d`,
source `9e1c45e`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 675-row cold batches had
246 exact matches, 143 timings in range, 262 observations, one expected
fault, the known EverDrive #139 difference and 22 planned skips. #1031
matched in both batches. Both targeted #1124 runs matched all four arms.
Boot A's three optical packets agreed with the USB packets. The #24
roundtrip measured 129 Count and #524 detected all four controllers.
[Fixture](../rdp.md#deferred-fullsync-with-an-unread-fifo-tail)

Both deferred unread arms held CURRENT at list offset `0F0`
through the equal END. The equal END left both pending flags
set with STATUS `762` and raw MI.DP clear. After CLR_FREEZE,
CURRENT advanced to `C00` and raw MI.DP rose. The settled status
was `740` before and after DP ACK. That retains DMA_BUSY,
CMD_BUSY and both valid flags with PIPE_BUSY clear. The old END
stayed at `1800` relative to the old list. The fresh recovery range
reached `1808` and posted its own acknowledged FullSync. All
surfaces and guards matched, with SP halted throughout.

| Arm | N64 first raw DP relative to release, Count | Settled CURRENT offset / STATUS |
| --- | ---: | --- |
| Empty tail | Clear through +4,276 | `008 / 0A8` |
| Unread tail, NOP in the fill slot | 760–826 | `C00 / 740` |
| Unread tail with fill | 1,867–1,930 | `C00 / 740` |
| Direct fill, release at the END write | 1,923–1,992 | `C00 / 140` |

The paired fill-minus-NOP change was +1,041 to +1,170 Count.
Deferred fill minus direct fill was −124 to +7 Count across
both boots. These intervals subtract both endpoints of the
release bracket. The guest scores ordering, state and rendered
data. The Count differences remain measurements. A shorter
calibration list reached END and released the pending flags,
while the retained post-FullSync NOPs in the final fixture
keep the old fetch frontier inside the private range.

Selected ares v19 raised raw DP in both deferred arms by the
first post-release poll and settled at `700`. This specific
legal list reproduces the missing CMD_BUSY with synthetic
commands and no palette load. Its signed raw-DP difference
was −831 to −551 Count for the NOP tail and −1,935 to −1,658
for the fill tail. Selected Mupen64Plus v25 passed the direct
fill and posted its recovery DP. STATUS remained `680`
at the recovery cursor and the remaining arms were unobserved.
The direct raw DP bracket was 702–761 Count, a signed
difference of −1,290 to −1,162 Count from hardware.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `8b0281119a577f3df1921f6307caf57fc3f661f4b3b0c989da89df52a9c14826` |
| N64 boot B USB | `7d1e6bc5bb747ad9e489111f28b0990eba44412bd7aefa001a094fafe4d564f1` |
| Selected ares trace | `752949d445dc7cd9ca20a2a84d3b0bd90dfc138de5a064b0cc31843ba654becd` |
| Selected Mupen64Plus trace | `cfeccbcb913ff41d803be97846ed25d9ed073587726bd4dcac701413888f5796` |

The exact ROM, raw packets, signed intervals, optical captures
and padded and short-list calibration packets are archived by
ROM SHA-256.

## DPC FLUSH after a COPY16 stall

A diagnostic ROM based on `16aa1c3` ran on the NTSC N64 with the
EverDrive-64 X7 and four neutral controllers. In one cold boot it ran
the completing controls in 1102, then reproduced the stepped Z-off
COPY16 stall in 1104. After each case, the guest set `DPC_FLUSH` with
a `DPC_STATUS` write of `0x20`, held it for 1 ms, then cleared it with
`0x10`. It acknowledged any pending DP interrupt and submitted a fresh
START/END range containing a tagged fill and FullSync.

| Case | DPC status before, during and after FLUSH | Fresh list cursor | Fill marker | Raw MI.DP |
| --- | --- | --- | --- | --- |
| 1102 control | `0x080 → 0x084 → 0x080` | Reached END | `0x6D27F5B3` | Asserted |
| 1104 stall | `0x0E0 → 0x0E4 → 0x0E0` | Reached END | Stayed at `0x18631863` | Clear through the 100 ms timeout |

The stalled pipeline remained busy through the timeout. The fresh list's
cursor demonstrated fetch progress while the fill and FullSync witnesses
showed that rendering had not recovered. The trial covered one FLUSH
pulse on this stall. Power cycling remains the verified recovery.

ROM SHA-256 `d3bf1e0e2f04a63e41d78da20f22498fe914de01ec5bc2175c1189bbc92942e3`.
USB transcript SHA-256 `0b20a7bb697560afcd9eb244d137c05ef16224197071d4eac1827dca62406ddd`.
Use the 1102 trace from report generation 2 and the 1104 trace from
generation 3. The diagnostic also emitted the generation 3 trace under
1102 when it reprinted that earlier result.

## Frozen and blocked COPY16 ranges

ID 1109 used the source in `102ffa8`, the pinned SDK, and
`ACCU64_RDP_FROZEN_QUEUE=1`. ROM SHA-256
`aa1106b3653aec97a6ea68a9aecabaf4addad52726b8d5af6737854686c6661d`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers passed all three arms on `RUN 1109`.
Both startup batches included the planned manual skip. Each
corrected optical packet matched its USB generation. The
diagnostic layout moved the timing-sensitive #378 buffers and
that row exceeded its standard timing band. Both build modes
passed compilation and the standard build retained the established
DMA arena address. [Fixture and cold-restart procedure](../rdp.md#frozen-and-blocked-copy16-ranges-with-pending-start-and-end)

The open control painted both primary markers, completed SP,
ACKed it, then offered the successor END. The successor painted
and raised a fresh DP after the earlier primer ACK. The two
frozen arms observed START_VALID first at `562`, then both
pending bits at `762`. An ordinary SP completion at PC `634`
and status `243` arrived against that same pending tuple. Its
ACK cleared raw MI.SP and retained both pending DPC addresses.

| Arm | Primary CURRENT minus primary START at first observation | STATUS just before clear | STATUS at endpoint | Raw DP observation |
| --- | ---: | --- | --- | --- |
| Open | `0x2000` | `0E8` at END sample, FREEZE already clear | `080` | Already asserted at the post-clear MMIO sample |
| Healthy frozen | `0x0F0`, within the triangle packet | `762` | `080` | +2,467 to +2,488 Count from clear |
| Stalled frozen | `0x1E0` | `762` | `760` | Clear through 16,377 Count from clear |

Raw SP sample minus successor END sample was −547 to −537
Count for the open arm, +3,537 to +3,552 for the healthy
frozen arm and +3,496 to +3,499 for the stalled arm. The
stalled arm retained its CURRENT through the hold and
post-clear window. Its before-triangle marker was present,
with the primary trailing and successor markers untouched.

On the exact ROM, selected Mupen v24 and ares v17 passed the
open arm. Their healthy frozen arms held the cursor at the
primary START while the offers were pending, with STATUS
`762` and `7A2` respectively. Both independently raised
and acknowledged SP. After clear both painted the primary
trailing marker and timed out with no successor marker and
no raw DP. Mupen reached the primary END at `6A8`. Ares
reported CURRENT zero at `0A8`. Both returned `00003000`.
The healthy-arm failure stopped the sequence before the
covered-triangle arm on both reference engines.

- N64 boot 1 USB wire SHA-256 `bc47b8e260c6712b4baac972c674cd05fd6c3805abe174f751bde9c1dddecb66`.
- N64 boot 2 USB wire SHA-256 `05ca8c1ed1b147b4950415a84e252e369e76f3f12757c44547c296616837363d`.
- Mupen v24 exact-ROM RAM packet SHA-256 `9e35d170c3adfcfd287e0a73cb949621b95bfc5d0ca15c734a81e87347750a1f`.
- ares v17 exact-ROM RAM packet SHA-256 `a57550c2d93c11dbee316bc579f18d12061d6cef83e5fa0d1004614f43236579`.


### Scored frozen CURRENT and mapped command custody

The exact ROM
`66e3bd7fa184457af1fac8e4f4181954af60197e1a7e416f5689801daadc2eca`
passed all three original #1109 arms and all six fill-only latch arms
on each of two cold direct SummerCart64 boots. The console was NTSC with
Expansion Pak and four neutral controllers. Each cold interval was
5.030 seconds. Both full default suites matched all 1,015 outcomes
from current main `707e10e` on the same console.

The stricter original score confirms the healthy +0xF0 and blocked
+0x1E0 at all seven held samples, with healthy prefill intact and the
blocked first marker painted. The existing X7 transcripts also pass
the new cursor and marker checks. Their healthy thaw-to-DP bracket
remains +2,467…+2,488 Count. The direct SC64 original arms measured
+2,375…+2,407 Count, and the unchanged main control measured
+2,386…+2,406. The older exact-ROM ares and Mupen packets under lock
`a49d2fc7` fail all seven new healthy cursor checks with offset zero.

The fill-only follow-up held CURRENT at `0x13F4B0` (+0xF0) throughout.
The before-pending, START and END samples gave STATUS
`162→562→762`. Both address latches survived the independent SP
BREAK and MI.SP ACK. Markers remained prefill and raw MI.DP was
clear during the hold.

| Follow-up observation | Two cold SC64 boots |
| --- | --- |
| Source rewrite at primary +0x24 and +0x124 | RDRAM held both new color operands |
| Primary draws after the rewrite | Original early color `4CB94CB9`, new late color `07C107C1` |
| Duplicate START write `2615F8` | Visible START stayed `2615C0` |
| Second END write `261630` | Replaced `261668` with CURRENT and STATUS unchanged |
| Short successor after thaw | The first and second markers painted, the long extension stayed prefill |

All visits retain the independent SP and DP assertions and ACKs
and clean output guards. The controls witness command-byte custody
and visible draw effects. Silent parser issue remains unobserved.
Thaw-to-DP is recorded separately for the fill-only sham
(+2,303…+2,459 Count), overwrite (+2,303…+2,387) and latch replacement
(+2,263…+2,337).

Both pinned native captures on the scoped fill-only ROM complete
all six visits, retain the first START and replace the pending END.
Both park CURRENT at START and draw both replacement colors. Ares
reports held STATUS `7A2` and Mupen reports `762`. The native
ROM, build manifests, both physical ROMs and transcripts, and raw
and decoded observations are in
`Accu64Validation/runs/66e3bd7fa184457af1fac8e4f4181954af60197e1a7e416f5689801daadc2eca/`.
The archive also retains the COPY-based pilot separately. It twice
stalled at +0x1E0 on the reverse-order overwrite visit after thaw.
[Fixture and decoder](../rdp.md#command-custody-and-pending-address-writes-under-freeze)

## Queued START and END behind a wrapped range

ID 309 was built from revision `4dfd1c9` with the pinned SDK.
ROM SHA-256
`a5c9831bcdf3b54cd8e2e6d47c674fbaaaa20d0326f19746b1e560e8e433c24c`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
twice from volatile USB with four neutral controllers. Both
603-row batches recorded 225 exact matches, 142 in-range timings,
231 observations and one expected breakpoint. IDs 306–308 were
intentionally skipped. ID 139 retained the EverDrive boot result.
Both startup batches and the targeted `RUN 309` and `RUN 305`
round trips matched. The three corrected optical packets matched USB on each boot.
[Standalone schedule](../rdp.md#queued-start-and-end-behind-a-wrapped-range)

The prior DP and SP BREAK each asserted and cleared independently
before the wrapped list ran. SP reached PC `770` with STATUS
`043` and kept that status across ACK. Frozen CURRENT was
`0000F0` before and after the high START and END offers.
START_VALID set first, followed by END_VALID in the two-write arms.
The table combines both launches of each arm on each boot.
The FullSync rows held the shown tuple through raw MI.DP, ACK
and the terminal sample. The NOP row entered the queued range
and painted its marker with raw MI.DP clear. Each arm verified
the final marker, guard and a separate cleanup FullSync, then
restored the low page.

| Arm | Terminal START/END/CURRENT/STATUS | START to END, Count | Unfreeze to raw DP, Count | Mupen minus N64, Count |
| --- | --- | ---: | ---: | ---: |
| FullSync, START+END | `000380/0003C0/000140/740` | 139–148 | 119–190 | -190 to -24 |
| NOP, START+END | `000380/0003C0/0003C0/0A8` | 95–104 | None | — |
| FullSync, START only | `000380/000340/000140/540` | — | 143–170 | -170 to -95 |

Selected Mupen v23 returned `DIFFERENT 0x040404` on the exact ROM.
Its frozen CURRENT stayed at `FFFFF8` during the high offers in
all three arms. After unfreeze the raw/ACK/terminal tuples, SP
BREAK and marker checks matched. The raw DP brackets were 0–95
Count with both writes and 0–48 with START only. The signed
bounds above subtract the full measured console bracket from the
emulator bracket. The raw captures retain all MI bits. The guest
scores MI.SP and MI.DP independently of MI.VI.

The cursor-r29-r2 six-VI witness motivated the paired queue
offers. The standalone guest uses its own command words and
bounded low-RAM ranges. The game receipt
`upper-q3903-y79-cursor-r29-r2-six-vi-n64-02.json` has SHA-256
`43f7e6901285b2bfd3f5081877e06843886fe2f9fad0f10f78158b984d998160`.

First USB wire SHA-256 `2e7c748f0a17ea3483e2cc08bdf427602490ee67cf210db9e4ff7b143ec25055`.
First USB text SHA-256 `2285897fb4af23be4310daa04a4ca0b9e408cf234aa3edceae1501d437f56bbe`.
Holdout USB wire SHA-256 `3fc5ad5478532643f2538dda776fda55e5b1e8f52749129941dd66673338204a`.
Holdout USB text SHA-256 `8bd4e18869461703575de7d1053340c705cd5b3b2a795cb5326ed5e56e3937e0`.
Mupen RAM packet SHA-256 `2f9fb3ae7821ed269d78ae8bdd6fc92019704006f7d886f7eebd8bdb70f58b54`.

## Second FullSync across the 24-bit RDP wrap

ID 305 was built from revision `68137d0` with the pinned SDK.
ROM SHA-256
`b11cec891f3cdfa9da5deeb07f229235dbdec9c7a57e706e31839afb30ba28e1`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB with four neutral controllers. The 598-row
batch had 223 exact matches, 142 in-range timings,
231 observations and one expected breakpoint. ID 139 retained
the known EverDrive boot difference. The targeted `RUN 305`
passed on both cold boots. The first boot returned blank OBS
frames. All three optical packets on the second boot matched
their USB generations.
[Standalone schedule](../rdp.md#wrapped-low-rdram-fullsync)

The hardware observed the first DP and its explicit ACK in each
arm. It advanced into the low range with FREEZE set and the raw
DP bit clear. The pending START survived a duplicate offer and
remained pending while CURRENT reached the bounded END `000240`.
Both arms painted the same marker with the guard intact. Only the
masked FullSync raised a second raw MI.DP. The RSP was running at
that sample, with MI.SP and BROKE clear. The cleanup grant
completed independently, and the guest verified all saved low-RAM
words after restoring them.

| Machine | Second DP after unfreeze, Count | FullSync terminal STATUS | NOP terminal STATUS | NOP pixel |
| --- | ---: | ---: | ---: | ---: |
| N64 | 256–270 | `480` | `4A8` | `9C679C67` |
| Sealed Mupen v23 | 28–128 | `480` | `4A8` | `9C679C67` |
| Sealed ares v15 | 38–150 | `480` | `4A8` | `12341234` |

The Count brackets bound the CPU's observations. The NOP control
kept MI.DP clear through its full observation window on all three
machines. Mupen matched the test. At the frozen checkpoint Mupen
read CURRENT `FFFFF8`, ares read zero, and hardware read a positive
low cursor. Ares retained the initial pixel in the NOP arm and
returned `DIFFERENT 0x1000`. Both reference runs reproduced the
independent DP and pending START sequence on this synthetic schedule.

An independent calibration cold boot reproduced both cursor
endpoints, both fills and the IRQ only in the FullSync arm
(281–318 Count). It exposed the running SP_PC readback
of zero on hardware. The qualification build uses SP_STATUS and
raw MI.SP to check that the RSP stays active, with SP_PC preserved
in the trace. After the CPU halted the loop, the hardware read
its loop PCs at `760` or `764`.

Qualified USB wire SHA-256 `d1aa225f9e6513a28fdefe8dd800c7618c4fc76ae5316772821d7c0befbaf7aa`.
Qualified USB text SHA-256 `0a98f59d1180fdde711373c9632ae4960ae73fe1dd5c8095e5918137166c62af`.
Holdout USB wire SHA-256 `0f1f7f15d091457475ace45388dd0b5cdbf9b517ea3a8c16756024892d4268db`.
Calibration ROM SHA-256 `79269b6aa729d665806526f7ea6e9043efed9f2c48c8c9a3a5be74f3124349d4`.
Calibration USB wire SHA-256 `05c7fe328f0c625a349e82679d6c64cc4c169a20b4951bf75b4c905a6b753a5b`.
ares RAM packet SHA-256 `a6eda456b112e49cb2cd496e9da37a562d3845d32942aed038f838a49efbb77b`.
Mupen RAM packet SHA-256 `97e7bb3c33b5bddb2204c8ef28cb13730952ecb3efe6b45e6c23e7d4fd00c622`.

## First queued DPC CURRENT and raw interrupt observations

Test 394's new observation was qualified at revision `feb549a`
with the pinned SDK. ROM SHA-256
`e1a8cc4b6fadb03831bd89f9c7b3f719f966c8624abea2d4442596c10e171c78`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 used four neutral
controllers and a cold volatile USB upload. The 595-row batch had 220
exact matches, 142 timings in range, 231 observations and one expected
breakpoint. The known EverDrive difference at 139 was the sole
exception. The targeted `RUN 394` also matched. All three corrected optical packets matched their USB generations.
[Standalone schedule](../rsp.md#fetch-position-and-dpc-offer-before-a-queued-write)

| Machine | Batch result for 394 | First queued CURRENT minus START | Raw MI.DP / MI.SP | First queued Count bracket |
| --- | --- | ---: | --- | ---: |
| N64, three boots | MATCH | +0 bytes | 0 / 0 | 6,458–6,902 |
| Sealed ares v15 | MATCH | +16 bytes (END) | 1 / 0 | 6,512–6,752 |
| Sealed Mupen v23 | DIFFERENT 0x0E | Unobserved | Unobserved | Unobserved |

The physical span combines 12 samples on the qualified image
(6,458–6,902 Count) and 24 on two independently booted layout pilots.
The sampler and the new reporter were byte-identical in the two
images. Raw queued MI was either `00` or `10`; the new record
reports only DP and SP. All 36 physical samples retained the
selected START while DP and SP were clear. The accepted END
had already been read back by the RSP. The drained checkpoint
still observed END and DP before the separately requested BREAK.

The qualification-ROM ares capture reproduced END and raw DP in
all six repeats with the same aggregate result as the N64. Earlier
mapped-fetch trials on the original qualified 394 ROM restored
the physical queued ordering in all six ares repeats with the
same Count brackets and RSP offer/FULL observations. The composed
Mupen trial on that original ROM also restored the ordering and
matched the aggregate result. This check remains informational
while the physical distribution is characterized.

The layout-pilot ROM SHA-256 was
`fe8dbf3fc36733c56ee08bae34b132ea72554b6f3b6867ce94be243541150293`.
Moving the cached polling tables by 192 bytes in that build
shifted ID 396's measured Count-only-minus-polling progress from
+128 bytes on the preceding qualified ROM to +1,280 bytes on both
layout-pilot boots. The paired upper bound is now +1,536 bytes.
The absolute cursor bounds and the lower paired bound still apply.

Qualified USB wire SHA-256 `7ea57357a3e5c8a0b24577dfc392d0bcd1860b2fa183fab893156e95c9a3b49b`.
Qualified USB text SHA-256 `c64b48136cc2108e663ccdf78b0c76461b1314220f65ffb594e97e93087388da`.
First layout-pilot USB wire SHA-256 `4456da8edcc19af7215073fd30760061c33237c9eff7e5f09b7acc2392b77184`.
Second layout-pilot USB wire SHA-256 `96153fcddc869bf1b20274ffa0889aa409300f521a2d312595ac6fddeac56a98`.
ares RAM packet SHA-256 `41dacde8a7ab7616d9b5149822aaab195b8660a20a7c0b85e6d0a33ed1714491`.
Mupen RAM packet SHA-256 `356c01115041e51583148e65d05f426f79a71ecfc74bc5756314c137e1d4eab6`.

## Autonomous second READ in the wrapping DMA pair

The exact on-demand ROM
`7c8ce0967420dc1603131198f47ab57c39caf0b424e580c7ed03764e73fa364a`
passed all six #1050 arms after each of two direct SummerCart64
NTSC cold boots with Expansion Pak and four neutral controllers.
Both descriptors move 1 MiB. The first ends at MEM/DRAM
`0000/5FE808` in the handshake control. The wrapping IMEM read
ends at `13F0/5FE810` with both LEN aliases `FF800FF8` in
both arms. The copied words, raw BREAK and ACK agree. The
original #390 and #395 RSP program bytes are unchanged.

Values are CPU Count. Launch brackets are relative to the
HALT clear. The service column subtracts the admission
bracket from the separate drain bracket. The last row
uses signed within-visit subtraction.

| Arm | First visible second-read BUSY | Second-read drain | Second-read service |
| --- | ---: | ---: | ---: |
| CPU handshake | +122,862…+123,176 | +245,680…+246,038 | +122,744…+122,985 |
| Autonomous | +122,770…+122,928 | +245,567…+245,640 | +122,666…+122,845 |
| Autonomous minus handshaked | −406…+66 | −471…−40 | −230…+99 |

On both boots, the independently sampled +250,000 Count
checkpoint already sees the entire second transfer drained in
this quiet synthetic fixture. The game Compare cut motivates
the checkpoint. Timing bands come from the two synthetic cold
runs.

The separately built startup selector
`b0200ef19efaeca9cd7c75f7629d3c2e1d59682b11d20ebb2bdbff86774342d5`
runs the same #1050 program after #1. Its direct SC64 control
also passes six of six. Against this exact selector ROM,
selected ares `b6d16d02…` puts autonomous admission
+57,323…+57,516 Count later and service +12…+256 Count
longer. Mupen core `9be5ccb4…` records SIG2, BREAK and the
terminal payload in all six arms but exposes no second-read
BUSY window. Its admission-to-drain interval stays unobserved.
The first prototype only patched the resident SIG2 instruction.
The qualified ROM also places it in the copied image, so
immediate replacement of that instruction retains the witness.

| On-demand ROM capture | Full transcript SHA-256 |
| --- | --- |
| Direct SC64 A | `124312bd39047c1839dcae5ba4ffce42f543b7982a1f0c7c3168b08c9ac099c8` |
| Direct SC64 B | `62d66fd40dfafd3f63b2f672c56a79b3c5a6e83ecde85cab0da88b6a6e09243b` |

The validation archive indexed by the on-demand ROM SHA-256
retains the exact ROM and ELF, raw USB transcripts, signed
differences, native trace exports and component lock
`39496a0d96acc64473407334c99065e76b8053873d5698ee1b6a355e6ae433d9`.
Candidate `b8f092a` and the exact cold repeat of main
`531a5a7` matched all 872 prior default outcomes. The added
default entry is the expected on-demand skip. Main also
recorded the known #1144 mixed-aperture result in two other
cold batches. Candidate cold boot B hit one #1137 first-pair
miss, with CURRENT/STATUS `270030/1E8` then `270118/1E8`
on its retry. The #1137 object and linked sampling and
scoring instructions are identical. Another exact cold boot
and six targeted reruns on each ROM all passed #1137. The
archive retains the miss, both matched default batches and
the repeated #1137 controls.

[Fixture and decoder](../rdp.md#autonomous-second-read-timing)


## RDP completion with the wrapping read overlapped or deferred

#4014 SWR1 passed all four visits in each independent direct
SummerCart64 cold boot on the original NTSC console with an
Expansion Pak. Selector 1 starts with overlap and selector 2
starts with deferral. Every active arm observed coherent SP
BUSY before both terminal CURRENT and raw MI.DP. Published
CURRENT was `2701E0` at both the first and last retained long
BUSY cuts. The deferred arms held the long gate closed at the
first raw MI.DP observation. Final cursor, LEN, short result,
wrapped final row, surface hashes, guards and ACK all passed.
[Fixture and decoder](../rdp.md#rdp-completion-with-the-wrapping-read-overlapped-or-deferred)

Each interval below is overlap minus deferred in CPU Count.
The measured release skew relative to the beam-edge upper stamp
was zero or one Count.

| Boot and pair | END to terminal CURRENT | END to raw MI.DP | Terminal CURRENT to raw MI.DP |
| --- | ---: | ---: | ---: |
| 1, first | +123,280…+124,529 | +123,284…+124,525 | −1,243…+1,243 |
| 1, reversed | +123,279…+124,530 | +123,284…+124,524 | −1,244…+1,243 |
| 2, first | +123,283…+124,526 | +123,284…+124,525 | −1,240…+1,240 |
| 2, reversed | +123,282…+124,533 | +123,283…+124,525 | −1,248…+1,241 |

Both END-relative intervals fit 121,000–126,500 Count on both
boots. The absolute post-CURRENT tail was about 7,050–8,300
Count in both schedules. Their signed difference spans zero at
the sampler's resolution. The earlier standalone physical
receipts give comparable END-relative delays. Its pinned ares
and Mupen receipts enclose zero for both END-relative contrasts.

The unselected Default dispatch passed its one pair in 165.606 ms
from USB command to test completion. The independent #4013 SP
scope passed all eight visits, and the #1050 and #1135 compact
holdouts passed. Host checks ran 478 tests with 42 optional skips.

The exact ROMs, raw timing apertures and independent holdouts
are preserved under
`Accu64Validation/runs/github-issue-12-1741e83a05ea-scoped/`.

## Wrapping SP DMA poll spacing

WPP2 crosses 42, 43, 44 and 105 NOPs with three first-access phases in
#1576 parameters 3 and 4. The reciprocal scopes share the two wrapping
DMA descriptors and retain continuous SP_STATUS, paced MI_INTR and
resident controls. Both timed gaps check their opening against the
quiet DPC-derived CPU/RCP Count origin. Each visit keeps its RI-edge
release age, drain bracket and payload guards. Both final cold orders
passed all 42 measured visits and both warm-up guards. Every measured
cohort had a common RI release-age interval of 521–578 Count.

The three near SP_STATUS settings measure about 36–37 Count per slot.
The slow setting measures about 68 Count per slot. At phase 0 the
43-NOP arm drained later than both 42 and 105 NOPs in all four final
cohorts, accounting for release and drain uncertainty. Those
comparisons span zero in two earlier cohorts of the wider Default
build. WPP2 retains the new timing contrasts as observations.

The original NTSC Expansion Pak console passed the compact #2857
case in 198.6 ms on its first menu dispatch and 176.6 ms warm, measured
between the test progress markers. These markers include overlay load,
setup, scoring and cleanup. The near SP arm exercises phase 2 after a
phase 0 warm-up. The existing WPP1 launch-to-drain allowance is unchanged.
The #1576 parameter-zero and WPP1 holdouts and #1050 also passed.

TAS-Mini validation archive
`Accu64Validation/runs/sp-wrapping-poll-cadence-276f755175d2` retains the
exact selected ROMs, raw packets, wider compact preflight and host checks.

[Fixture and decoder](../rdp.md#wrapping-read-poll-pressure)

## Wrapping SP_STATUS cadence with parked controls

WPC1 #1576 parameters 5 and 6 passed 108 measured visits and three
warm-up visits apiece on independent original NTSC Expansion Pak
boots. The full cohorts cover all three CPU/RCP opening phases and
both reciprocal traversal orders. The same hardware passed #2860 at
195.289 ms on its first menu dispatch and 172.566 ms warm, measured
between the test markers. #1050, #1576 parameters 0, 1 and 3, and
Default #2857 also passed.

The packet retains the quiet DPC-derived Count origin and the two
opening stamps in each active, halted and running SP visit, including
the compact profile. Every measured triplet shared an RI release-age
interval. The second opening in the parked runs falls at 123118–123121
Count after release. The full DMA sweep opens its second gap at
122992–123326 Count. The recorded slot count removes the resulting
gap-length difference from the recurrence comparison.

| SP_STATUS padding | Quiet Count per slot | Extra Count per slot with wrapping DMA |
| ---: | ---: | ---: |
| 42 NOPs | 35.994–35.997 | 0.317–0.342 |
| 43 NOPs | 35.994–35.997 | 0.415–0.436 |
| 44 NOPs | 36.748–36.751 | 0.394–0.415 |
| 105 NOPs | 67.471–67.473 | 0.411–0.440 |

The extra cost is present with wrapping DMA and absent when the RSP
only updates local DMEM. The MI_INTR and resident CPU controls retain
their quiet recurrences during DMA. WPC1 grades each duration from the
actual iteration count. The quiet allowance covers the opening and
the observed phase-dependent settling cost. For DMA SP_STATUS, the
per-slot envelope allows 0.20–0.65 Count above that quiet model,
covering the measured variation across lengths, gaps and opening
phases. The total duration is rounded outward at the Count tick.
The resident CPU schedule has an exact Count prediction. The samples
resolve the transfer-dependent cost across each gap. Individual
iteration conflicts remain unresolved.

TAS-Mini validation archive
`Accu64Validation/runs/sp-status-cadence-parked-control-60c2ab812187`
retains the selected ROMs, raw packets, scope and compact receipts,
comparison tables and host checks.

[Fixture and decoder](../rdp.md#wrapping-sp_status-cadence-with-parked-controls)


## Signed START-to-NOP timing for sequential wrapping DMA

Test 395 was built from revision `81f80ee` with the pinned SDK.
ROM SHA-256
`54b5e1682351c8429ad61479a103f2934c34643f6ee34c1df592374c2bae9bb7`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 ran the ROM
from volatile USB with four neutral controllers. Both cold boots
completed 594 rows with 219 exact matches, 142 timings in range,
231 observations and one expected breakpoint. The known X7 boot
difference at 139 was the sole exception. Both `RUN 390` and
`RUN 395` passed. The second boot provided all three refreshed optical packets, which matched USB generations 1, 1 and 2.
[Standalone schedule](../rdp.md#sequential-wrapping-dmem-and-imem-reads-before-dpc-admission)

The ID 395 batch result is the median of the three signed midpoints
from ID 390's immediate, zero-spacing START and NOP brackets. The
raw USB trace reproduced that value on each boot. `RUN 395`
measured a new cohort and preserved the preceding ID 390 trace.
The two batches and two standalone timing reruns returned
123,696, 122,924, 123,798, 128,066 Count, all inside the
120,000–132,000 Count window. The spaced N64 brackets were
122,558–128,520 Count.

| Machine | ID 395 batch result | Immediate START to NOP | Drained START to NOP | First DMEM drain from launch |
| --- | ---: | ---: | ---: | ---: |
| N64 | 123,696 | 122,588–128,444 | 146–396 | 122,764–128,604 |
| Sealed ares v15 | 306 | 146–630 | 149–281 | 180,257–180,356 |
| Opt-in ares first-fetch hold | 122,780 | 122,606–123,008 | 149–281 | 180,257–180,356 |
| Sealed Mupen v23 | 998 | 949–1,031 | 941–1,033 | 0–248 |

All entries use CP0 Count. The N64 bracket ranges cover both cold
USB batches and their targeted ID 390 reruns. The selected ares build
and the opt-in first-fetch hold both pass ID 390. ID 395 now shows
the selected build outside its lower limit by 119,694 Count and
the opt-in inside the window. The drained bracket and the separate
first-DMEM bracket coincide in the two ares captures. The opt-in
comparison uses the same ROM, the existing experiment with a
separately linked RDP object, and the extended host packet reader.
The selected Mupen capture retains its ID 390 structural difference
and supplies an independently observed START-to-NOP interval.

Initial USB wire SHA-256 `fe444a11b0dbe629c71ec3a8b097119d4147f02f1c4173e7fb3c3e7d9a0889ef`.
Initial USB text SHA-256 `4e65e2662d3d271e9f43c05a401fb25984cf64b86d978e2fc75458688c1e17fa`.

### Layout check during SIE1 qualification

Adding a separate SIE1 menu range moved the resident `pair_spacing`
table from `0x80065510` to `0x80065548` and `dp_inflight` from
`0x80077d7c` to `0x80077dbc`. The #390 data guards and the drained
arm still passed. #395 measured 150,066 Count in cold Default and
148,832 in warm ALL, while the same-lease parent measured 123,682 and
122,826. An isolated cold #395 stayed inside the original window.

Settling and stopping VI before #390 kept the relocated data and the
batch delay, at 148,865 and 148,858 Count. Grouping the two
consecutive SP parameter choices restores the original linked
addresses and the byte-identical #390 CPU and RSP measurement bodies.
The grouped build measures 123,644 Count in cold Default and 122,831
in warm ALL. Removing the redundant cleanup store leaves the shifted
build at 150,087 and 148,887 Count.

The tight NOP-acceptance loop reloads its stacked prefix argument
and the libdragon console type used by `TICKS_FROM_MS` in every
iteration. In the cold batch the argument is at `0x807f8124` and
the shifted console type is at `0x80078124`. They occupy different
tags at D-cache index `0x120`. In the parent and grouped-range link,
the console type is at `0x800780e4`, index `0x0e0`.

The revised observer brackets NOP acceptance at 128-Count cuts
using the same register-only loop on both layouts. It reads the
console type before entering that loop and retains the target
address in a register. The installed RSP program and the #395
range stay fixed. On the shifted build, both 1,318-row suites pass.
#395 measures 123,653 Count in cold Default on both layouts and
122,751–122,753 in warm ALL. All 1,318 rows pass in the cold and
warm batches of the grouped layout as well.

Second USB wire SHA-256 `bb09f52f2ef104864e04440810f95adf65ee8ae6a33d3da9c04182ff820cf43a`.
Second USB text SHA-256 `6bba06a5ec8546dc0fd09d5604e4cf2487268d4aa7cf6ef8974df7573570ab91`.
ares RAM packet SHA-256 `2984b26fde2202e082e16d2291a379bef51f58b0916f40e0e712385053d9725b`.
Opt-in ares RAM packet SHA-256 `167eec60b2ac8ad6682d8d4896f4f383997264b012f50551bfec1900c277dd9b`.
Mupen RAM packet SHA-256 `0f8d05ad1f0d3c2efca0510042c2983251c9ac4a25afe2bbfe2b655f74e1a9b3`.

## Sequential wrapping DMA and DPC admission

Test 390 was built from revision `ed5cc0f` with the pinned SDK.
ROM SHA-256
`678960d86f5a88b99f899e9be57a65fc56e721b6763c6a1fa287bfedaba4e717`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
volatile USB upload after 5.025 seconds powered off,
with four neutral controllers. The 589-row batch and targeted
`RUN 390` passed. The batch had 215 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. The known
X7 display format difference at 139 was the sole exception.
All three optical packets matched USB generations 1, 1 and 2.
[Standalone schedule](../rdp.md#sequential-wrapping-dmem-and-imem-reads-before-dpc-admission)

The RSP latched DMEM words `3460fc00` and `3460ffff` after the
first read. The immediate arms executed the resident gate with
operand `08` at both spacings. The drained control executed the
replacement with operand `18`. All final IMEM images contained
the replacement instruction `34060018` at the gate. Both final
banks matched their source views, including the shifted IMEM
source. The START-only state left CURRENT and END at the prior
range. The NOP prefix reached its own END before the FullSync
extension. MI.SP and MI.DP were observed and acknowledged separately.

The ranges below combine three repeats per arm in the batch and three
in the targeted run. All values are CP0 Count. BUSY is relative to the
CPU's release following the first drain. The other columns are relative
to the original RSP launch. The ranges include guest polling overhead.

| Gate schedule | Release to second BUSY sample | START offer | NOP prefix accepted | Raw MI.SP | Raw MI.DP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Immediate, zero iterations | 82–278 | 124,063–129,187 | 247,899–257,181 | 248,084–257,402 | 248,120–257,644 |
| Immediate, 2,048 iterations | 6,185–6,312 | 130,114–134,848 | 253,386–261,998 | 253,571–262,240 | 253,607–262,240 |
| Drained, 2,048 iterations | 6,187–6,335 | 253,327–263,177 | 253,464–263,524 | 253,644–263,754 | 253,680–263,945 |

On the same ROM, sealed ares v15 matched the three gate choices,
the bounded DPC ranges and the final data. It still had DMA BUSY
set at raw MI.SP in both immediate arms. The N64 had drained by
that snapshot. In the zero-iteration arm, the ares START-to-prefix
bracket was 103–723 Count, compared with 123,583–128,484 on N64
(-128,381 to -122,860). The guest retains that timing
difference in the trace. Ares used sealed machine objects and the
extended host packet reader.

Sealed Mupen v23 gave the replacement operand in all three arms
and exposed no second BUSY sample. It completed both banks and
the DPC sequence through the replacement range. The raw event
brackets and gate outcomes come from this authored program. The
parked Y79 trap and continue receipts use their own helper schedule.

The independent N64 pilot used ROM SHA-256
`203e4053038d451e0d6d84254271bd142e1e710c8cadd0bca5d1d94d07099530`.
It reproduced the gate choices in the batch and targeted rerun.

USB wire SHA-256 `5cdf28f01d9166394eebe4ad40b76b615510ffb6f9ff45b4994d777acf828101`.
USB text SHA-256 `6e72fc21e552f8550afd4c48f7c81fbc7c21c7ec864679fc6bf5be63d798e3a5`.
ares RAM packet SHA-256 `f7358e5bb221f46c504b628022697af85ce30c4845b3b3dae9eb454d9015c57f`.
Mupen RAM packet SHA-256 `ce1f77f47e0e27e034674d44c4feaf356e47f57e25272fe159bbc52a741a79d5`.

## VI scanout and paced RDP FullSync

Tests 378–379 were integrated on top of `900affc` using the
[pinned libdragon SDK](../development.md#build-locally). ROM SHA-256
`34ff1928b32abb0d33d13a8c50cf14c4004f8f5f54cc57227286d147a7625d7c`.

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted
the ROM from volatile USB with all four controller ports supplied
by the neutral Teensy fixture. The qualifying boot followed 5.025 seconds powered
off. The full batch completed 563 rows with
197 exact matches, 132 timings in range,
231 observations and one expected breakpoint.
The documented X7 boot-format difference (139) and early controller
fixture timing (539) were the only exceptions. An earlier
link layout produced a repeatable cold-batch outlier at LW timing
ID 789. The isolated fixture layout passed ID 789 in the cold
batch and targeted rerun without changing its timing band. The pacing rows
apply their reference bands before display initialization. Later USB
reruns preserve all raw timing and register samples as observations.

Each arm used the same 16-bit VI mode, the same eight fill rectangles
and the same four CPU END offers. The blank arm set H_START to zero.
Each arm allowed a full field for VI to settle. Separate warmup draws
in both modes removed a fast first blank draw from the scored windows.
The qualifying USB reruns retained the cold-start contrast. An earlier
boot produced near-zero contrasts in its post-display reruns.
[Test schedule](../rdp.md#vi-scanout-and-paced-fullsync)

| Launch halfline | N64 H_START=0 latency | N64 visible latency | N64 paired contrast | Calibration paired contrast | N64 median | Mupen v23 median | v23 minus N64 median |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 192 | 319,389–319,492 | 307,555–307,784 | −11,857 to −11,676 | −11,917 to −11,616 | −11,721 | +0 | +11,721 |
| 416 | 302,206–302,683 | 293,885–294,046 | −8,797 to −8,163 | −8,662 to −8,160 | −8,335.25 | −0.25 | +8,335 |

The bounds include uncertainty from bracketing the final END write
and the first MI.DP assertion. DPC_CURRENT was 56 bytes short of the
terminal address at the pre-END sample. After the write, END showed
the terminal address while CURRENT was either 56 bytes short or
already at END. At MI.DP, END
and CURRENT both reached the terminal address, STATUS was `0x80`,
and both framebuffer corner words had changed to their final color.
ACK cleared MI.DP. The conservative paired final-END skew bounds over both phases were −7 to +8 Count.

Selected Mupen v23 ran the same ROM. Its contrast medians were +0 and -0.25 Count at 192 and 416, and both medians exceeded the N64 bounds. MI.DP was visible
by the first poll after the final END snapshot. The terminal cursor, framebuffer and ACK controls passed.

The distinct parked-list comparison on N64 used 731 paced END offers
and measured a positive visible-minus-blank contrast of 55,248–55,529
Count at halfline 192 and 54,570–54,854 at halfline 416. The parked
RSP and same-visible AI-only controls are retained with the receipts.
The sealed ares and Mupen receipts for that list showed zero contrast.
The live observer saw prior graphics busy at the next audio launch
and dispatched DP before the first SI callback. The historical
software worker had already finished the same list by that launch.
These timings describe distinct schedules and workloads.

The N64 parked-list comparison receipt hashes are
`f8f6ca9387162a0ec151e929d4d0ea2c13c74eb4bd51075d40857ea64a1841ba`
(halfline 192) and
`9150c2078479add7554656f46e63aa98334a9e9f0d1b59de349ec892c9e0a1f8`
(halfline 416). The phase-192 software receipt hashes are
`92277f3f16268ba31badb7359f9efb50c85bdfa23c90077f3cee04ed5764c8b5`
(ares) and
`c8a28268a5f1fc6e54f9f196d3d168dafb50c135e11989c6bd79be16f00e4d27`
(Mupen).

USB round trips for IDs 24, 524, 378, 379 and 789 completed.
All three corrected optical packets matched their USB generations.
Qualification wire SHA-256
`8acbbcd7d739d91a05b801e14d4f3be0bbc2d3dfb8c1180746d2feb3a874dae4`.
The locked v23 RAM export SHA-256 was
`cd5b29cd486f67cb43aaeb93f1a79be219a29558d2dfeca7fd5a39059feb865e`.
The calibration ROM retained in the same run archive has SHA-256
`ac17f11570c9f93fa080aede89079fd54823a87039b1b25577ef03fa1ce85366`.
The calibration used the same relocated buffers and timing sequence.

## CPU response to a DPC CURRENT read

Two independent direct SummerCart64 NTSC cold boots of DCR1 each completed
all 2,108 functional visits with an Expansion Pak and four neutral
controllers. Both boots kept pixel type, H_START and beam at zero, with
V_START at `03ff0000`, H_SYNC at `0c15`, and RI_REFRESH readbacks
`007e3634` or `007f3634`. VI was stopped after an empty field. The CPU
LW ran from cached address `801db13c`, the END store from `801db0c0`,
and the independent RSP MFC0 from IMEM `0828`. Commands occupied
`1ba000–1ba3ff`. The SP transfer read `1bb330–1bc2af` into DMEM.

| Control | Console Count | Console CPU clocks | Pinned ares Count | Pinned Mupen64Plus Count |
| --- | ---: | ---: | ---: | ---: |
| Dry | 2 | 4 | 2 | 2 |
| CURRENT, idle | 13–14 | 26–27 | 13–14 | 2 |
| CURRENT, mapped fetch | 13–14 | 26–27 | 12 | 2 |
| CURRENT, drained | 13–14 | 26–27 | 13 | 2 |
| CURRENT, SP active with DPC idle | 13–15 | 26–31 | 12 | 2 |
| CURRENT, SP active and mapped END offered | 13–15 | 26–31 | 12 | 2 |
| MI_INTR across all states | 7–8 | 15–16 | 12 | 2 |

START, END and STATUS on the console share the corresponding CURRENT
Count ranges. Phase- and half-matched CURRENT minus dry takes +22 to
+23 CPU clocks for idle, fetch and drained, and +22 to +27 across the
two active-SP contexts. The native packets also complete all 2,108
functional visits. At the active control aperture, the independent
SP_STATUS reads show BUSY on both consoles and ares. Mupen reports idle.

With SP active and a mapped END offered, both consoles observe START+0
over the +410 to +429 Count aperture after END, with BUSY set in the
matched SP_STATUS visits. At the next programmed cut the aperture is
+473 to +492 Count. CURRENT is START+16 to START+224 and the separate
SP_STATUS visits are idle. Both native cursors are already terminal at
the +320 Count programmed delay from release. The CPU reads retain
separate opening and close stamps, so the data leave the order of the
physical BUSY and first cursor transitions open.

With SP DMA parked the independent RSP samples START+0/+24/+56/+80
at slots 72/76/80/84 on all four reciprocal visits. The corresponding
CPU Cause marker brackets relative to END are +18 to +27, +23 to +32,
+29 to +38, and +29 to +38 Count. The slot-matched no-read marker
brackets overlap them. The brackets describe marker observation. The exact MFC0 sample
time and the physical RDRAM grant order remain open.

| Evidence | SHA-256 |
| --- | --- |
| Cold scope ROM | `62ef67c6964d40347cac39f9937dcf4a2d82b60077d30dcc993fc94d85ca8405` |
| Console A DCR1 | `42fe022bcc2b8ccce4b83ac10c79c62c14ff587d8fc6eb3264a9209a6825fc41` |
| Console B DCR1 | `537050fcedd1eb9fe5440aefdf70b031ab753efe71730b8c0482d86b8ab42226` |
| ares DCR1 | `14641393f21cc5f33169188e07ff4adf668a8acabbdda8ee6281c9c4197564d2` |
| Mupen64Plus DCR1 | `97d319f8624403eff28725ac62b2a5ddd678e3d36a1b3af40d68a670d37af876` |
| Native reference lock | `df2222749f2de787993be80ca16539df2cab3b8ace1eb43829dfd2ab8dbe4f1a` |
| Handoff read at intake and qualification | `175af3b0f025e6d89cde85d985b0ecf16c22dd26348699cafc93900f0cacdac0` |

The later handoff separates a fixed 11-Count MRH1 CPU response charge
from the trial's four-Count sample offset. DCR1 independently constrains
the CPU response and the RSP-visible cursor sequence. Its CPU LW
aperture and RSP marker brackets leave the precise within-LW sample
offset open. The follow-up revision used for this interpretation was
`43e03ca727881c51bdf9796f0bf733fc44dfc84ba1d7e1bf9bdf82ee5643225a`.

The exact ROMs, ELF, both hardware mailboxes and native build receipts
are archived under Default ROM SHA-256
`24f9b8e110273368b1b35778f99939e7b952bf263991828b562db65caf4256ce`
in the console validation archive.

#### Lower successor during predecessor fetch and paint

Two direct SummerCart64 cold boots each completed 12 RSE2 visits.
The terminal-paint arms posted the lower START/END 424–851 Count
after the old terminal CURRENT bracket and 7,092–9,518 Count before
the old raw MI.DP bracket. At all eight offers CURRENT was
`271D70` with PIPE_BUSY and clear MI.DP, then read `26F800`.
The 88-byte payload reached `26F858` before the old ACK and before
the later FullSync-only END.

Each of the 16 queued END-only writes across both boots retained
predecessor CURRENT in both samples. CURRENT was `271370` with
H_START closed and `2711E0` with visible scanout. START stayed
`26F800` and the END echoes followed `26F828`, `26F840` and
`26F858`. The last staged END was 60,208–76,345 Count before the
old raw DP bracket. The eight queued single-offer controls reached
the same final extent and drew the same three marker regions.
Three of the eight staged and single controls have intersecting
opening brackets relative to their final old END. The raw report
retains each bracket and its paired extent and signed Count values.

All arms kept the old surfaces, the last-extension marker, both raw
DP edges and both acknowledgements. All 40 early write brackets
read old MI.DP clear on both reads. The pinned ares replay passed all
12 visits. In the pinned Mupen64Plus replay all 20 comparable
write brackets opened with old MI.DP asserted and the ownership
aperture failed. Its payload, marker and both IRQ/ACK paths completed.

The scope ROM SHA-256 is
`baa8bc6ed66235994619a258695a0aeea042b969a2816e44237ef5e767f2d37d`.
The two direct captures, emulator receipts and the RSE1 rerun are
archived under integrated ROM SHA-256
`a9b25feb0b556438c50ea4c7a8d6f19fb8a706ce1d37d3c1bf4549c3ed009290`.
[Fixture and decoder](../rdp.md#lower-successor-while-the-predecessor-owns-fetch-or-paint)

#### Successor START and the first FIFO fetch

Two direct NTSC SummerCart64 cold boots completed 12 RSE3 visits
each. Every terminal-paint visit first read the lower START
`26F800` within a bracket that closed by +23 Count after the offer.
Queued visits retained the old CURRENT, `271280` with H_START
closed and `2711E0` with visible scanout. All offers had raw MI
`08` on both sides, with MI.DP clear.

With H_START closed the short tail's first positive lower cursor
bracket falls between +0 and +59 Count. The loaded tail falls
between +39,903 and +40,159. With visible scanout the corresponding
bounds are +0 to +75 and +44,343 to +44,791. The paired loaded
minus short first-fetch bounds are +39,844 to +40,159 closed and
+44,286 to +44,791 visible. Both IRQs, ACKs, successor payload,
predecessor color and depth and untouched guards pass.

The pinned passive ares trace records 23 of 32 modeled FIFO words
occupied against a ten-word fetch reservation at all four loaded
offers. Coupling START admission to this reservation leaves the
first read on the predecessor in all four. The change in first
fetch timing spans zero in each native pair. The physical visits
measure admission, first data fetch and pipe state independently.
Silicon FIFO occupancy remains unmeasured.

The RSE3 scope ROM SHA-256 is
`b2ec381f7c2ff33d2bf159a42d7b6a07b65af71ae7c3ceb6451a52cc909a0ac8`.
The cold raw packets have SHA-256
`10933fd9cfaf4d66c1965fdda8f32179658e17bdd05947b2a8b3112208ebb12f`
and `4d23e57e1eab718a6469e9f4ab06636b70ce4985ab2caf5fee5e65ec8e35648a`.
The same build's RSE2 holdout completed all 12 visits on a separate
cold boot. Its packet SHA-256 is
`38a04301232e5e65c1b9ba3c48698b8852ddc68085c9509f5eaf41c71d3b836c`.
All receipts and signed pairs are archived under integrated ROM
SHA-256 `a064abc3d067d8ed228b460e2d542a7c7089b365ac4d4537f37e3df8c56f0a26`.
[Fixture and decoder](../rdp.md#successor-start-and-the-first-fifo-fetch)

## Frozen command-word retention in the pending wrap

Two direct SummerCart64 cold boots of #1431 parameter `0x30`
passed all 20 visits each. Wrapped and linear successors kept
primary START `1A6000` and CURRENT `1A60F0` on both sides
of the edit. The no-write visits saw neither marker painted
during the hold. Both edited operands were verified in backing
RDRAM. The same-word sham and edit windows all include +3,589 Count
from the trial epoch. Old and next command hashes at launch were
`DC06A715` and `586B9BC8`.

| Operand | RDRAM after the edit | Marker after thaw |
| --- | --- | --- |
| `1A608C`, behind CURRENT | Short scissor | Original red `F801`, depth `3000` |
| `1A618C`, beyond CURRENT | Short scissor | Clear color `2223`, depth `FFFC` |

The late edit keeps the early red marker. Both shams preserve the
red and blue markers and their `3000` depth. The early edit keeps
the full color and depth hashes of its sham. All guards, SP ACKs,
separate terminal CURRENT, raw MI.DP and DP ACK checks pass.
The early edit-minus-sham terminal and raw IRQ differences are
−661…+270 and −846…+462 Count. The late edit differences are
−1,040…+652 and −1,037…+652 Count.

Under reference lock
`72b80a17b7add69d7edbed8577049899403dbbfd6ecab29af82f5521754a4be1`,
selected Mupen and the rebuilt option-off packet are byte-identical.
They hold CURRENT at START and clip the early marker after its
overwrite. The exact detached prefetch components pass all 20 visits
with the option enabled and match all 40 console color, depth and
backing witnesses. Native raw DP still arrives 1,288,289–1,292,047
Count early across the corresponding release-relative brackets.

ROMs, ELF symbols, raw and decoded packets, loaded component pins,
source bundle and both console captures are archived under
`Accu64Validation/runs/ceed51aa20612da491d67af38a44391cdd608fe0b36e06ce2e72a6a40bdde33b/`.
The addressed handoff revision is
`d6d6c1a0600ff23112304fe03f7ae65ebaf59d4bc9b724f802545094b03700af`.

[Fixture and decoder](../rdp.md#frozen-command-words-in-the-pending-wrap)

#### TEQ1 reciprocal cold thaw cuts

Two direct NTSC SummerCart64 cold boots of scoped ROM `b20b4a635e3539348b29b048d0f7c3d4b121ece2433cc60cbe56f464ef187b4a` pass
all 312 visits. At the matched cuts the sham stays at the frozen
frontier. Both END reoffers advance by the +64 Count cut. NOP raw
MI.DP is 731–777 Count for END only and
731–753 Count for queued START/END. Fill raw MI.DP
is 1,847–1,904 and 1,848–1,904 Count.
The sham stays clear through at least +4,091 before its
independent old-tail restart. The original four-arm #1124 holdout,
cold Default, warm ALL, and ordinary and partial USB/optical exports
pass. The archive `runs/b20b4a635e3539348b29b048d0f7c3d4b121ece2433cc60cbe56f464ef187b4a` retains the exact ROM, ELF, raw
apertures, and addressed handoff SHA-256 `259beb4b45fdf3ba4565ce1372b1410e0cd636bcd315a51cbe665e52d36bc03a`.

### TEQ2 late PipeSync after equal-END thaw

Two cold original-console boots of scoped ROM `f48f4230e4fd921fee4083bcc1252307f501339419497775da0a52bcbad17b04`
pass 108 visits each. Independent raw MI.DP polling gives
724–781 Count with PipeSync and
700–722 with NOP. Paired NOP minus PipeSync is
-81 to -3 Count. CURRENT, STATUS and one-shot raw MI.DP
retain separate brackets and held-queue and early-cut controls.

The original #1124 and TEQ1 controls, cold Default, warm ALL,
and USB/optical parity pass. Validation archive `runs/f48f4230e4fd921fee4083bcc1252307f501339419497775da0a52bcbad17b04`
retains the linked ELF, raw packets, signed outcomes and handoff
SHA-256 `fafbd5e6453397211a297fced3b1e318de18cfc0d13db0e8702d8a46c1a3f112`.

## FRT1 CPU fetch resumption after DPC_CLOCK

Two direct SC64 cold boots passed 444/444 visits each, including
both sweep orders. The cartridge checks all six phases against
the guarded DPC origin. The RI BANK samples bracket the rising
edge by 30–32 Count and the measured openings follow its last
stamp by 320–324 Count. The final prime closes 45–53 Count
before the opening and each prime read bracket spans 21 Count.
Both cold boots produced the same timing tuples for each phase
and order.

| Instruction source | Tap-free sham at residues 0/1/2 (CPU clocks) | CLOCK service after ALU, next word / one word later / JR delay (CPU clocks) |
| --- | --- | --- |
| KSEG0 | 11/11/11 | 22/21/22 at residue 0, 21/21/21 at 1, 21/22/21 at 2 |
| KSEG1, code row primed | 267/269/268 | 24/24/21 |
| KSEG1, next row primed | 276/275/277 | Sham only |
| Halted IMEM | 242/241/243 | 21/21/22 |

The compiled runner places JALR at `0x801db248` and the first
return MFC0 at `0x801db250`. Neither the optional Count tap nor
the loaded CLOCK word feeds the closing stamps. The ROM grades
outer CPU clocks, the quantized Count witness and the independent
CLOCK projection by phase. The original DFS1 and SIQ1 captured
verdicts were rechecked against their exact ROMs and raw packets.

On the exact forward ROM SHA-256
`6664c1e2c9934ce268f26ab1b5e700e28004fe43c29a21c46c5bf6c4f6c536f5`,
a480 and m480 show no difference when the next-row primer replaces
the code-row primer. With the inert prefix, both project the
KSEG1 CLOCK latch 66 half CPU clocks early at the two interior
slots and match it in the JR delay slot. The IMEM interior
projections are 57 half CPU clocks early with that prefix. Both
match its delay-slot projection.
[Fixture](../rdp.md#cpu-fetch-resumption-after-dpc_clock)

## DCE1 CLOCK reads across a dependent DMEM store

Both #2429 `0x01` and `0x02` passed all 288 visits on original hardware.
The matched DMEM CLOCK and STATUS slots each added 21 CPU clocks over
their ALU controls. Two CLOCK loads added 42 clocks. In cached code,
the single CLOCK or STATUS loads added 21–22 clocks without the prefix
store and 23–26 with it. The warmed caller checked both Count halves at
each of the six launch openings and carried the DPC reference across
the unchanged Count epoch.

The DMEM pair samples were 54 DPC ticks apart with the ALU prefix
and 53 with the store. Relative to launch, the dependent store moved
the first observed sample 4.5 CPU clocks later and the second 3 clocks
later. Relative to the warmed return, the first sample moved 1.5
clocks later and the second held its position. The interior MFC0
taps bracket those samples at Count resolution.

On the same forward ROM, Mupen `09d48133` charged 11 CPU clocks for
one DMEM CLOCK read and 21 for two. Mupen `3c5fa5ae` charged 22 CPU
clocks for one CLOCK read and 43 for two. Its STATUS read still
added 11 clocks, and its CLOCK pair stayed 54 ticks apart after the
prefix store. The ares `b8fe4a59` rebuild charged 20 CPU clocks for a
DMEM CLOCK or STATUS read and 40 for two CLOCK reads. Each emulator
reported a scoped mismatch.

The compact #2429 DRP2 row passed all 300 visits and completed in
94.57 ms from USB RUN to test end. The forward scoped ROM SHA-256
`89aadc6ecebc4adee34796401e91405dd23444e7a401804cdf4e5b6a35feeb1b`
identifies the archive. [Fixture and decoder](../rdp.md#dpc-clock-around-a-dependent-count-store)

## SWE1 external word returns after an SP store

The scoped SWE1 ROM with forward order first has SHA-256
`14593af4390f71b6fc0af7fcaf9a7edf6797f129bc5ae5f7692c23d235001690`.
Both starting orders passed all 576 visits on direct SummerCart64
NTSC Expansion Pak boots. The rising BANK brackets span 30–33 Count.
The verified openings occur 216–221 Count after the upper BANK stamp,
with all six DPC-derived phases represented. Every body runs from the
same halted IMEM address. The original SPC1 control provides the
matched IMEM DPC observations with no leading Count.

| Prefix | Sham, CPU clocks at residues 0/1/2 | DPC, SI and PI cost over sham at positions 1/2/3 | MI_VERSION cost over sham at positions 1/2/3 | DPC latch shift from OR at positions 1/2/3, half CPU clocks |
| --- | --- | --- | --- | --- |
| OR | 332 / 331 / 333 | 21 / 21 / 21 | 9 / 9 / 9 | 0 / 0 / 0 |
| DMEM SW | 335 / 334 / 336 | 24 / 21 / 21 | 15 / 12 / 9 | +12 / +9 / +6 |
| IMEM SW | 341 / 340 / 342 | 18 / 21 / 21 | 9 / 9 / 9 | +12 / +18 / +18 |

Residues repeat at phases 3–5. DPC, SI and PI show the same change
in matched cost after the DMEM store. MI_VERSION retains an extra
cost through position 2 in that arm. The first DPC read gives the
same absolute duration and projection after either store. Its net
cost differs because the IMEM sham already takes six more CPU
clocks than the DMEM sham. The status and version values verify the
loaded word. Only DPC_CLOCK locates a sample inside the interval.

The 576-visit Default selection passed compact dispatch in 138.357 ms
and a warm repeat after DFS1 in 120.300 ms. The replayed SPC1 holdout
matched all 1,056 archived visits, including the 96 CLOCK and sham
visits shared with SWE1. The candidate DFS1 holdout matched all 768
archived visits.

Sealed ares `1d8eca66be` and Mupen `755a4cf98b` completed all 576
visits and failed the same 192 timing rows. Both models add 21 CPU
clocks over the sham at every position for DPC, SI and PI, and 11 for
MI_VERSION. Both report a +6 half-clock DPC projection shift at all
three DMEM store positions and +18 at all IMEM store positions.

The cold, warm and model packets, ROMs and matching original SPC1
control are in the validation archive under
`sp-store-external-word-turn-scoped`.
[Fixture](../rdp.md#external-word-reads-after-an-sp-store)

## MIO1 MI load timing around JR

Both direct SummerCart64 NTSC Expansion Pak cold boots passed all
576 visits. The 96-visit compact scope matched every corresponding
full-scope observation. The unselected ROM's Default dispatch
passed in 68.814 ms from USB RUN to test end.

| Scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `4442cc632c5dcaee67beb4b85f5fe88a0a3bc24df3b3e1dca9006af9523a2b56` | `403e5cf540a77baea1872df2fbe556fe57f1aefd206e58f0e140ef807b0390f9` |
| Reverse | `13743828c7e1901d9658173cc79408ee7fc7ea1b110ea1b3a4d85814fbbbe7fa` | `558e196434d67cf83d5b4863a18f7d1bd99269c929d46eca224b44b826efbba6` |
| Compact | `4b55ffca6451a5ecc8d21efec4cd86adeafe34b4a8cb9ff7a0170e8ced053927` | `700de158cd50177d46978669c4588278d4855add43ace9bb0d7a98f1bc85f5bd` |

The phases use the guarded DPC Count origin and the checked opening
triplet. Both full scopes bracketed the rising BANK edge to 30–33
Count. The compact brackets were 30–32 Count. In all three captures
the opening followed the upper BANK stamp by 320–324 Count, and
the same-row uncached prime ended 45–53 Count before that opening.
RI read back `0x007f3634` at both BANK endpoints. The absolute
sham duration and each column below are CPU
clocks at opening residues 0, 1, and 2. Phases 3–5 repeat the three
residues with the opposite Count half. Each listed increment is
relative to the sham at the corresponding instruction site.

| Instruction source | Absolute sham | MI regular | MI delay | MI adjacent independent | MI adjacent dependent | DPC regular | DPC delay |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Hot KSEG0 | 11 / 11 / 11 | 10 / 11 / 11 | 11 / 10 / 11 | 11 / 10 / 11 | 12 / 11 / 12 | 21 / 21 / 22 | 22 / 21 / 21 |
| Halted IMEM | 242 / 241 / 243 | 10 / 10 / 10 | 11 / 11 / 11 | 9 / 9 / 9 | 12 / 12 / 12 | 21 / 21 / 21 | 22 / 22 / 22 |
| Primed KSEG1 | 267 / 269 / 268 | 12 / 12 / 12 | 10 / 10 / 10 | 12 / 12 / 12 | 12 / 12 / 12 | 23 / 23 / 23 | 21 / 21 / 21 |

MI_VERSION and quiescent MI_INTR have identical regular and
delay-slot costs. The adjacent arms read MI_VERSION. Moving the
load into JR's delay slot adds one clock in IMEM and saves two
in primed KSEG1. Under IMEM, allowing an independent ALU
instruction to follow the load exposes the nine-clock cost from
SWE1. Requiring that instruction to use the returned word adds
three clocks in IMEM, one in hot KSEG0, and zero in primed
KSEG1. The load and XOR results both pass
the guest data check. These observations establish that the
nine-clock increment depends on the following instruction and
fetch path. The static MI words leave the internal bridge return
and the exact onset of the successor fetch unresolved.

The independent DPC_CLOCK projections relative to the first
cached reference are in half CPU clocks. The absolute durations,
matched contrasts, and these projections are checked in the ROM.

| Instruction source | Regular projection | Delay projection |
| --- | --- | --- |
| Hot KSEG0 | 12 / 13 / 14 | 18 / 16 / 17 |
| Halted IMEM | 417 / 415 / 419 | 480 / 478 / 482 |
| Primed KSEG1 | 462 / 466 / 464 | 528 / 532 / 530 |

SWE1 #4020/1 and FRT1 #4018/1 matched all 576 and 444 archived
timing and guard tuples. The host suite ran 478 tests with 42
optional skips. In both sweep orders, the pinned ares
`1d8eca66be` and Mupen64Plus `755a4cf98b` completed 576 visits
with the same 60 timing mismatches. Both models charged 11 clocks
for the regular IMEM MI_VERSION and MI_INTR loads and for both
adjacent-use arms. The primed KSEG1 regular DPC_CLOCK cost was one clock
high in both models, with the original CLOCK projection intact.
The scope, holds, and same-ROM native packets are in
`Accu64Validation/runs/mi-register-opcode-overlap-bd001eb9642f-scoped/`.
[Fixture](../rdp.md#mi-response-in-a-regular-slot-and-in-the-jr-delay-slot)

## MIR1 MI response before a fixed-site redirect

Both direct SummerCart64 NTSC Expansion Pak cold boots passed
528 visits. Every normalized tuple matched between starting
orders. Selector 3 passed 240 visits and matched their full-sweep
counterparts. The unselected ROM's warm Default dispatch ran the
full sweep and reported timing MATCH in 134.92 ms from USB RUN to
test end. The original MIO1 selector 1 retained all 576 archived
timing and guard tuples.

All paths use the original MIO1 guarded DPC origin at the actual
opening, capture both Count halves, and bracket the rising RI BANK
edge by 30–33 Count. The opening follows the upper BANK stamp by
320–324 Count. Only the halt-safe CPU view of SP IMEM is used for
the load instruction at `0xa4001a10`. The load PC, resolved
destination and executed word count are fixed within each
load/sham pair.

The table gives absolute sham clocks by opening residue 0/1/2 and
the load increment. Both Count halves give the same result at a
given residue. Gap counts the independent XORs before JR.

| Path | Sham CPU clocks | MI_VERSION and quiet MI_INTR increment | DPC_CLOCK increment |
| --- | ---: | ---: | ---: |
| Warm KSEG0, gap 0 | 216 / 215 / 217 | +10 | +21 |
| Warm KSEG0, gap 1 | 245 / 244 / 246 | +9 | +21 |
| Warm KSEG0, gap 2 | 274 / 273 / 275 | +9 | +21 |
| Halted IMEM suffix, gaps 0–2 | 332 / 331 / 333 | +9 | +21 |
| IMEM sequential / JR to next | 332 / 331 / 333 | +9 each for MI_VERSION | |
| Warm KSEG0 / IMEM suffix, adjacent consumer and gap 2 | 274 / 273 / 275 or 332 / 331 / 333 | +12 each for MI_VERSION | |

An immediate non-consuming redirect adds the tenth clock when it
launches the warmed KSEG0 suffix. The same immediate redirect to
local IMEM and the redirect to the sequential continuation both
retain nine clocks. Inserting one independent XOR before JR to
KSEG0 also retains nine. The adjacent consumer adds three clocks
over the independent gap-2 control in both destinations. These
are end-to-end differences at a fixed load site. The static MI
words leave the internal reply latch unobserved.

The separately scored DPC_CLOCK latch projections against the
first cached reference are 357 / 355 / 359 half CPU clocks for
every destination and gap. The guest scores absolute duration,
signed load-minus-sham duration, and the CLOCK latch projection
at the admitted phase after collecting all visits.

The pinned ares
`efba6008bc2d4b21ab0e07c57943621f8674a4f7fdd7788d8912249b176bab6d`
and Mupen64Plus manifest
`5aa16227f50f1c91a15761f1a956b38037b50e779c6440820cd44e568f799442`
match 504/528 normalized rows in each order. The 24 residual
rows are the immediate warm KSEG0 MI_VERSION and MI_INTR loads.
Each is one CPU clock early. All values and CLOCK projections
match. The host suite ran 487 tests with 42 optional skips.

Addressed request SHA-256
`c1ab0ec8d342815d231c4127a8331d6e48d5b5286e216c1c45e10591221f3e65`.
Unselected ROM SHA-256
`05b4d53ab019375f33d55fb4bcd50f93127ce159f694464f7aeb4f593a833717`.
The ROMs, both reciprocal captures, and native comparisons are
in `Accu64Validation/runs/mi-return-edge-separation-4dcf78f0-scoped/`.
[Fixture](../rdp.md#mi-response-before-a-fixed-site-redirect)

## DFS1 CLOCK and STATUS by CPU fetch source

Both starting orders passed all 768 visits on original NTSC hardware,
with all six checked openings after each rising RI BANK anchor. On
both cold boots, prefix dependencies and the added NOP contribute
the same signed differences in forward and reverse order. Cached
slot costs for residues 0, 1 and 2 are 21/21/42, 22/21/44 and
21/22/43 CPU clocks for the first read, second read and pair. The
KSEG1 costs are 24/24/48. Both SP instruction sources give 21/21/42.
The first and second STATUS controls match the corresponding
single CLOCK costs at every opening.

The archived m473 Mupen build matches all independent SP ALU
controls. The dependent OR and SW each add one CPU clock on that
build and zero on the physical SP paths, with or without the leading
NOP. Its SP CLOCK and STATUS costs match the console, while its
dependent SW moves the pair's two latch projections by 9 and 9
half CPU clocks (console 9 and 6). The archived a451 ares build
also adds one CPU clock for the dependent SP OR. It adds zero for
the dependent SW and charges 20 CPU clocks for one DPC read
(console 21). KSEG1 single reads cost 12 CPU clocks on m473 and 20
on a451, compared with 24 on the console.

The forward scoped ROM SHA-256
`7a84bd5ef4d7d46447b606085a942eb347e7b62b03c377e881a32a252bb57119`
identifies the capture and native replays.
[Fixture](../rdp.md#clock-and-status-by-cpu-instruction-source)

## SPC1 CLOCK and Count after an independent store

Two direct SummerCart64 NTSC Expansion Pak boots passed all 1,056
scored visits each, starting in opposite orders. They reproduced the
same phase-indexed values as the two characterization boots. The
forward ROM SHA-256 is
`b8ef33088039bf550eff4ddf3590d8466a6f7d1c55dabd4643619099c54bff5d`.
The two halted SP fetch sources agree at every measured opening.
The preceding `MFC0 Count` and its independent ALU control give
the same results in both memories.
The BANK brackets span 30–33 Count, and the measured openings follow
the positive BANK stamps by 216–221 Count.

| Position after SW | CLOCK latch shift, half CPU clocks | CLOCK adds to store-only sham, CPU clocks | Early Count shift | Late Count shift |
| ---: | ---: | ---: | ---: | ---: |
| 1 | +12 | +24 | 0 | +2 |
| 2 | +9 | +21 | +2 | +2 |
| 3–5 | +6 | +21 | +1 or +2 by phase | +2 or +1 by phase |

The latch and Count shifts compare the SW and OR prefixes at the
same position and phase. In the OR controls, CLOCK adds 21 CPU clocks
at every position. The store adds three clocks to the no-probe sham.
For the delayed Count taps at positions 3–5, the early/late shifts
are `1/2, 1/2, 2/1, 2/1, 2/1, 1/2` in opening phase order. An additional
SP instruction slot advances the CLOCK projection by 60 half CPU
clocks in the OR control and advances both Count values by 15 Count.
The guest uses the exact phase-indexed absolute intervals, the
matched sham costs and the CLOCK projection independently. The
extra service at position 1 and the distinct latch at position 2
make different parts of the store's effect visible.

The 672-visit Default selection passed the compact hardware preflight
in 155.257 ms from USB RUN to test end and in 141.867 ms after a warm
DFS1 run. DFS1 and CSS1 passed their own cold holdouts and matched
768 and 480 archived timing tuples, respectively.

The sealed ares `b711b90e0d` and Mupen `09852c1959` both finish all
1,056 full visits and fail timing in 576. Both also fail the Default
case. At position 2 both give +6 half
CPU clocks where the console gives +9. The first position has a
phase-varying result on both emulators. At positions 3–5 both reproduce
the +6 CLOCK shift. The original-console measurements, emulator
receipts, exact ROMs and DFS1 and CSS1 holdouts are retained in the
validation archive under `sp-store-clock-progression-scoped`.
[Fixture](../rdp.md#clock-and-count-after-an-independent-dmem-store)

### Paired CLOCK recovery in halted IMEM

Two independent direct SummerCart64 boots passed all 216 visits each,
starting in opposite orders. Both used the same fixed IMEM body,
guarded DPC origin and cached CLOCK reference pair as the original
fixture. The realized six opening phases and both Count halves matched.
The positive BANK stamp preceded the opening by 216–221 Count.
Each pair matched BANK brackets with its no-load and two single-load
controls.

The first projection equals its single-load projection in every pair.
The second-edge residual below subtracts the later single-load
projection and the earlier single load's measured elapsed cost in the
same prefix. All OR residuals are zero.

| Slots after prefix | SW minus OR projections (half CPU clocks) | Second-edge residual after SW (half CPU clocks) | SW minus OR duration (CPU clocks) |
| --- | ---: | ---: | ---: |
| (1, 2) | +12 / +12 | −3 | +6 |
| (1, 3) | +12 / +12 | 0 | +6 |
| (2, 3) | +9 / +9 | +3 | +3 |
| (3, 4) | +6 / +6 | 0 | +3 |

The paired elapsed time adds the two single-load costs over the
no-load sham in all 96 paired visits per boot. The paired separation
is 34 DPC ticks for adjacent slots and 54 for (1, 3) under either
prefix. The two opposite one-tick residuals require an effect on the
later sample beyond the additive elapsed costs. The internal fetch
and response boundaries remain unresolved.

The guest checks both exact projections, total duration and contrasts
with the matched controls. The scorer rejects either a shifted first
edge or a common shift that preserves separation in all 96 paired
visits per boot. It also rejects a one-clock return change throughout.
For the additive second-edge model, all 24 visits with a one-tick
residual reject that model. Default's single-order sweep exercises
48 pair visits, including 12 with a nonzero residual, and preserves
the original 672 visits. The expanded 780-visit Default dispatch
took 167.782 ms from USB RUN to test end and 151.263 ms after the
warm expanded SPC1 and DFS1 holdouts. All normalized legacy timing
tuples matched the previous SPC1 and DFS1 receipts.

The selected ares and Mupen builds pass the functional guards on the
exact forward ROM and fail the timing grade. For (1, 2) and (1, 3), ares
projects a store shift of +63 and +6 half CPU clocks at the two edges,
and Mupen projects +66 and +9. Ares gives zero for both adjacent
second-edge residuals. Mupen gives zero for (1, 2) and −2 half clocks
for (2, 3).

The ROMs, reciprocal captures, preflight, pinned replay packets and
scorer evidence are in the validation archive under
`sp-store-clock-pair-recovery-13cce3708fa5-scoped`.

### Intervening word between slot-two and slot-four CLOCK

Both original-console scouts sampled all six verified CPU/RCP openings
in reciprocal orders. The (2, 4) pair gave the same projections and
elapsed time with a NOP and with a dead-register Count read in slot 3.
The matching shams and singles also agreed across the two bodies.

| Pair | SW minus OR projections (half CPU clocks) | OR / SW separation (DPC ticks) | Added CPU clocks over same-prefix sham |
| --- | ---: | ---: | ---: |
| (2, 3) | +9 / +9 | 34 / 34 | 42 |
| (2, 4), NOP | +9 / +6 | 54 / 53 | 42 |
| (2, 4), Count | +9 / +6 | 54 / 53 | 42 |

In the (2, 4) visits, the first projection matches the corresponding
single read. The second matches its own single read plus the first
read's elapsed cost. Both bodies show the settled six-half-clock shift
at slot 4. The store contributes three CPU clocks to each sham.

Both reciprocal scored scopes passed all 336 visits. Default passed
all 840 visits and took 179.132 ms from USB RUN to test end. Both
warm Default passes completed in 169.288–178.948 ms with original
SPC1, DFS1 and DCE1 holdouts in the same boot.

The same-ROM ares `c2098754` and Mupen `4289d9c5` replays match all
336 elapsed durations in each order and preserve the functional
guards. In the 24 SW (2, 4) visits per scope they sample slot 2 a DPC
tick early and match slot 4 in both bodies. ROM scorer replay also
rejects carrying the slot-two shift into slot four and making that
recovery specific to Count. The former fails 24 visits per scope
and 12 in Default. The latter fails 12 per scope and six in Default.
The request SHA-256 is
`41db47d7ac30394005937203f6aecbbd935e3f48398a6541724b01db4c47238f`.

## ERA1 idle END and RAM returns

The result in each cell gives the independent and immediate-use
durations in CPU clocks. Relative residue zero is the 28-clock idle
STATUS reference. The closing STATUS sweep verifies the same anchor
without moving the END or RAM phase cells.
[Fixture and decoder](../rdp.md#idle-end-and-uncached-ram-return-phase)

| STATUS-relative residue | END independent / use | RAM independent / use | RAM minus END |
| ---: | ---: | ---: | ---: |
| 0 | 28 / 29 | 38 / 39 | +10 |
| 1 | 27 / 28 | 37 / 38 | +10 |
| 2 | 27 / 28 | 38 / 39 | +11 |

Both register-only schedules take six CPU clocks. Every measured LW
checks its value independently of the early consumer. The raw record
also keeps the RI transition and the same-page primer's Count stamp.

Three separate original-console cold boots pass all 84 visits per
boot, with 5.028, 91.002 and 5.021 seconds powered off. Each begins
and ends at absolute STATUS anchor zero. Every phase cell matches
across all three boots. Both RI BANK polarities are represented
across the boots. The edge bracket spans 27–30 Count, the primer
closes 537–538 Count after the edge bracket and the opening stamp
follows the primer by 30–33 Count. The warm compact Default dispatch
passes in 111.053 ms. The host suite runs 181 checks with ten
optional skips.

The earlier DRP1 same-boot series from the exact ROM
`863235205d6ba0137be168b5f9a45cc592432f4928c35cc06a89d416b983c628`
changes raw anchor from 2 to 0 between visits 10 and 11, where free
Count wraps from an opening at `0xfc49f0ad` to `0x0a613c7c`.
Removing one full Count lap from the raw clock labels shifts
the CPU residue modulo three by one. That observation shows how an
absolute phase label can move in a single boot. The ERA1 cold boots
all measured the same anchor.

The ares rebuild from `47ac6dbb0d20` matches all 84 durations after
the same STATUS-only rotation. The Mupen rebuild from
`e09142353590` with paraLLEl-RSP `09b988fe58e5` and Angrylion
`155236d5f465` matches the archived component hashes and reproduces
the earlier BVR1 packet byte for byte. It matches STATUS, END, and
the sham on ERA1. Its RAM load
takes 39 clocks in all 24 visits, including the independent arm.
Eight RAM visits match the console and 16 differ by one or two
clocks. The ROM reports a two-clock miss at the 37-clock independent
RAM cell. The RAM discrepancy persists with the same STATUS anchor
that matches END.

The scoped ROM
`1ac44675a21237e12c2512968be22c6453fc7e1b4f461bceed44b6a0588da5de`
was built from `eebe090857ab5d1cebc7599b7f83de702016c76b` with
libdragon `e356bf3f56f7` and an empty exclusion list. The ROM,
packets and receipts are archived under the scope hash in
`Accu64Validation/runs/`. The addressed handoff SHA-256 is
`4bbed7682aecbff0ecce3126cc3e89f851752e47cb26352e39c15404292a7e39`.

## FREEZE during an external command fetch

FEP1 (#2485 parameter `1`) passes 96/96 visits on each of two direct
SummerCart64 cold boots. Both finite ranges passed the CPU read scan,
80-byte DPC pilot, drain, raw MI.DP and color-canary checks. The 48
FREEZE and sham pairs per boot overlap at the gate-to-write aperture.
The installed Default profile passes four cold visits and completes
in 53.857 ms from USB RUN to test end. The 96-visit installed sweep and
idle DPC controls #300–304 pass in the same warm boot.

| External observation | Cold A | Cold B |
| --- | ---: | ---: |
| CURRENT increases after a FREEZE-positive STATUS read | 32/32 | 32/32 |
| Quiet CURRENT-first reply to plateau, bytes | +176…+240 | +176…+240 |
| Three-store CURRENT-first reply to plateau, bytes | +240 | +240 |
| Quiet FREEZE first read, Count | 12–14 | 12–14 |
| Three-store FREEZE first read, Count | 58–64 | 58–64 |
| Three-store FREEZE snapshot after first read, Count | 47–48 | 47–48 |
| Thaw to last observed cursor, bytes from plateau | +464…+624 | +480…+624 |

In 95 of the 96 frozen visits the first confirmed plateau is at the
first delayed cut, nominally +64 Count for quiet and +150 for three
stores. One quiet visit first reaches it at the following +150 cut.
Held STATUS is `0x162`, with DMA_BUSY and CMD_BUSY set and command
buffer ready clear. The preceding stores primarily change the first
register reply. Quiet snapshots after the first read take 46–47 Count
in the FREEZE visitor, and one posted sham reaches 99 Count for the first
read with a 47-Count tail. The separate START and END reply brackets
remain in each packet.

The pinned ares run passes the guest and shows later CURRENT movement
in all 32 STATUS-first observations. Its posted START-first and
END-first visits advance a further 144–160 bytes, compared with 96
on both console boots. Pinned Mupen completes the visits but shows no
movement while frozen and fails the cursor check. The experiment
establishes visible progress after the CPU confirms FREEZE and a held
frontier before END. Internal queue depth and the number of outstanding
RDRAM requests remain unresolved.

Archive
`runs/838f9f4a3191feae8887cb33085d2a6b073fd011fb1f01f1d44433ff4983087a`
retains the exact scoped ROM, decoder, signed comparisons, request
revision and original-console and pinned native packets.

### One CURRENT read per visit

Parameters 4 and 5 use separate visits for every freeze and thaw
cut. The first external quiet read returns CURRENT at START+240.
With three posted stores it returns START+400, and the issue-to-return
bracket changes from 12–14 to 55–56 Count. The late quiet cursor is
START+400 in external space and START+480 in installed RAM at
matched gate apertures. The late posted cursor is START+640 on
the 4,096-byte list and stops at END on the 512-byte list.

The longer list also reached START+720 in two different opening
conditions. The external gate saw START+104 instead of START+80
and the offer-to-write interval grew from 54–56 to 99 Count. The
installed gate still saw START+80, but gate reply to FREEZE write
took 24 Count instead of 23. Both cases gained one 80-byte group.
They show why the ROM selects the exact frontier using the gate
cursor and the two opening intervals. At other openings, the late
cut still checks for a held group boundary on the long list. The
later thaw cut verifies progress beyond the nominal frozen frontier.

The single-read path reproduces post-write progress without the
earlier multi-register snapshot loop. The endpoints distinguish the
first cursor publication, a held frontier, and advancement after
thaw. They leave the timing of individual fetches and the internal
queue depth unresolved.

The pinned ares single-read run reproduces the two external long-list
frontiers. At the nominal +8 Count thaw cut, the CPU read brackets
overlap and ares is one 80-byte group ahead in both store treatments.
The console still reads START+400 and START+640. Ares reads START+480
and START+720 respectively. Ares also reaches the FREEZE write
15–17 Count earlier from the offer. That difference puts the emulator
outside the exact-frontier conditions, so the currently scored
checks pass. The thaw samples provide an earlier divergence to
investigate than the terminal cursor.

The console packets and the pinned ares comparison are retained in
`runs/7916145d3ec87bdb0cda078013d844a8ece29f8777cc03ec64f80d9580a8ff9c`.

## ERV1 idle returns with programmed scanout

The original console gives the same phase law with VI off, with H
closed, with normal H and an empty vertical window, and with the
beam inside visible 320-pixel RGBA16 scanout. Both corrected scouts
completed all 300 visits. Independent RAM takes 38, 37 and 38 CPU clocks by
relative residue, and immediate use adds one clock. END takes 28,
27 and 27 clocks before the same dependency cost. The sham takes
six clocks in both placements.
[Fixture and decoder](../rdp.md#era1-with-programmed-scanout)

The type-zero VI control stops the beam counter on the original
console. The off arm records the parked beam without waiting for
an edge. Enabled arms start from halfline 192 and observe the same
RI edge protocol before priming and sampling. The visible scout
opening stamps are +3,562…+3,585 Count from the closing beam
bracket. Its 72 rows close on halfline 194 and cover both RI BANK
polarities. The fixtures exercise the low-latency response at
that phase and retain any longer return separately in the raw
report.

The ROM scores every sample against the ERA1 phase law using the
opening STATUS rotation alone. The full scope rechecks that
rotation with VI off and the compact test rechecks it in the
visible window. The compact test keeps the two consumer
placements and all four VI controls.

Two cold boots of the final scoped ROM pass all 300 visits each.
The compact Default comparison passes 84 cold visits, with
80.493 ms of guest time. Its warm USB run takes 123.655 ms
against the 200 ms budget. The inherited ERA1 passes all 84
holdout visits with the same phase cells and returned words as
the previous hardware capture. Its warm USB run takes 64.715 ms.

The source-matched ares and hash-matched Mupen runs each complete
all 300 visits and preserve the raw words, anchor and sham. In ares,
H closed takes 45–46 CPU clocks for independent RAM and 46–47 for
immediate use. Visible RAM has 12 returns of 71–77 clocks in the
forward order and 12 of 38–39 clocks in reverse. The visible RI
edge also moves from +3,754…+3,761 Count in reverse to +3,782…+3,788
in the forward order. Both are later than the hardware beam-to-RI
interval of +2,994…+3,017 Count, so those long returns have a
different launch phase within the scanline.

The updated Mupen core recovers ERA1's VI-off cells. H closed shifts
its 37-clock independent cell to 39 and changes the immediate-use
comparison. All RAM cells in V blank and visible take 39 clocks
in both schedules. The respective ROM misses are 77 against 38
clocks in ares and 39 against 37 in Mupen.

The complete results and raw packets are archived under
`runs/7075966dddaf27800401db9706b56dcb24a213a1db624b54ec50665ffdeb967d`.
The addressed request SHA-256 is
`500e7c2e969bc1bf16354fae83088fd08e0478106f8a17e10cb7cbd9061d6d8d`.

## RFC1 adjacent command rewrite and FREEZE

Both original NTSC SummerCart64 cold boots pass 288/288 visits.
The 48-visit Default profile passes on a cold boot and takes
63.180 ms from USB dispatch to test end. The warm sequence
RFC1, DSV4 (#1507 parameter `0x78`, 1,808 visits), the installed
FEP1 control (#2485), and RFC1 passes all four rows.
[Fixture and decoder](../rdp.md#rfc1-adjacent-command-rewrite-and-freeze)

The single qword occupies reserved scratch at physical `0x1f7000`.
The adjacent block begins at `0x801a6320`, and the first CURRENT
load is at `0x801a6334`. The final pre-train Count stamp falls
192–225 Count after the bracketed BANK transition. The first
CURRENT read opens +2…+3 Count from that stamp. All six launch
phases and both observed BANK directions give the same command
choice in both visit orders.

| Command treatment | Immediate → held CURRENT relative to START | Command selected | IRQ relative to thaw, Count |
| --- | ---: | --- | ---: |
| Unchanged NOP, frozen | +8 → +8 | NOP | Clear through the deadline |
| Initially FullSync or adjacent removal, frozen | +8 → +8 | FullSync | +33…+48 |
| Adjacent insertion, frozen | +8 → +8 | NOP | Clear through the deadline |
| Insertion 16 or 64 slots before START | 0 → +8 | FullSync | +42…+57 |
| START/END moved 16 or 64 slots earlier | +8 → +8 | NOP | Clear through the deadline |
| Adjacent insertion, live | +8 → +8 | NOP | Clear through the deadline |
| Initially FullSync or adjacent removal, live | +8 → +8 | FullSync | Already positive at the held cut |

The IRQ bounds above use the last-negative opening and first-positive
close. For the early insertions, the matched first-positive close is
+9 Count later than the initially present FullSync in every pair.
The frozen adjacent cases share early and held STATUS `0xa2`.
The early insertions read `0xe2` at both cuts, with command busy
asserted even after CURRENT reaches END. Backing retains the CPU's
edited opcode in every case. The adjacent edit thus changes RAM
without changing which command executes in this fixture. The
no-FREEZE controls give the same command selection. The captures
leave the exact fetch and command acceptance cycles unresolved.

The archive
`runs/40991be61246040c10dea1a170ea3ab2fb3e5869512169c8d017a9d45bee4407`
contains the exact ROM, decoder, console packets, and addressed
request SHA-256
`1ce11cc11e6de041d725e6d80cbbea046672d1b3f31d62e1138bd0437e12a680`.

## DRO1 ordered read after a mapped DPC offer

Two independent NTSC SummerCart64 cold boots passed all 816
visits each. The 72-visit Default scope passed on a separate
cold boot. A warm USB run passed Default DRO1 on both sides
of the original 288-visit RFC1 sweep.
[Fixture and decoder](../rdp.md#dro1-ordered-read-after-a-mapped-dpc-offer)

| Extra issue slots | Read opens after pre-store stamp (Count) | Empty END issue to return (Count) | Real END issue to return (Count) |
| ---: | ---: | ---: | ---: |
| 0 | 2–3 | 34–35 | 43–44 |
| 8 | 6–7 | 30–31 | 39–40 |
| 16 | 10–11 | 26–27 | 35–36 |
| 32 | 18–19 | 18–19 | 27–28 |

The drained single read took 11–12 Count from issue to return
and 14–15 from the pre-store stamp. From that stamp the empty
range returned in 37–38 Count and the real range in 45–46 Count
at all four gaps. At each gap on each boot, real minus empty
was +8 Count in 64 matched pairs and +9 in 32. CURRENT minus
RI_REFRESH and edit minus disjoint were both zero in all their
matched pairs. The empty range still added +7…+8 Count over
the drained control at the longest gap. These intervals measure
the delay visible to the CPU and leave the underlying completion
edge for each posted store unresolved.

The first raw CURRENT was `0x1f7000` (empty), `0x1f7008` (real)
or `0x1f7028` (drained). RI_REFRESH returned `0x7e3634` or
`0x7f3634`. The pre-store stamps fell within 192–227 Count of
the bracketed BANK transition. Held STATUS was `0xa2` for both
offered ranges and `0x80` for the drained control. MI.DP stayed
clear through the thaw deadline, and all terminal and backing
guards passed.

The archive
`runs/375d6b29920296728eb1b85934b419d6dce7d4739dd450b053fbb97d57526635`
contains the exact ROM, raw packets, signed comparisons, and
addressed request SHA-256
`f2b686a2f6373f0197761ceb639b121ec38893e25850e608548e922717df958b`.

### DRO2 independent CURRENT publication

[Fixture and decoder](../rdp.md#dro2-independent-current-publication)

Two independent direct-SC64 NTSC cold boots per selector passed all
704 visits each. The realized pre-store stamp fell 193–197 Count after
the closing BANK stamp and 221–227 after the opening stamp. In the ordered
visits the real and empty ranges returned at +46 and +37 Count from the
pre-store stamp respectively. All 704 real-minus-empty comparisons across
both ordered boots were +9 Count. The matched RSP probe and running sham
had identical CPU cuts, as did the running sham and the halted control.
The real-minus-empty contrast was zero in all 704 cached-tail comparisons.

On both cached-tail boots, the RSP read the primed CURRENT `0x1f7028`
at slot 248 and START `0x1f7000` at slots 256 and 264. It read terminal
CURRENT `0x1f7008` in 20 of 32 real-offer visits at slot 272 and
all 32 at slot 284 per boot. In all 104 fresh observations the CPU
already saw RSP BREAK via Cause.IP2 by +45 Count at gap 0 or +43 Count
at gap 32. The paired ordered CPU reads returned at +46 Count.
The real range can publish with the CPU's ordered read deferred. The
Cause bracket bounds RSP completion after the sample. The test leaves
the exact first-fetch and FREEZE commitment clocks unresolved.

The pinned ares a576 and Mupen m576 matched the functional checks and
recorded −2 Count for real minus empty in the ordered visits and zero
in the cached tail. Mupen exposed the terminal cursor at slot 256 in
25 of 32 real ordered visits and in zero real cached-tail visits.
The hardware saw START at that slot in both arms.

The original full DRO1 and RFC1 scopes retained their timing grades.
Stock #2492 passed the compact check in 63.778 ms from USB RUN through
test END. The addressed request SHA-256 is
`0346b4857e8556321fbc47355eef29b4318848be09bc92fba71352ee93a880f4`.
The exact ROMs, raw packets, joint apertures and signed comparisons
are under `Accu64Validation/runs/dro-independent-publication-0346b4857e85-scoped/`.

### Qualified DRO2 grades and DRO3 write isolation

[Fixture and selectors](../rdp.md#dro3-ram-write-and-early-freeze-isolation)

DRO2 keeps the original capture layout. The renewed phase-0 scopes
score the CPU opening, the Count return or cached-tail contrast, and
CURRENT after an ordered read. The two renewed direct-SC64 selectors
each passed 704 visits. Within the qualified SP release bracket,
slots 248, 256/264 and 284 require the primed cursor, START and terminal
cursor respectively. The earlier release-to-offer brackets are 184–188
Count from issue and 169–173 from the SP_STATUS read close. A shifted
slot-256 tap remains an observation. Slot 272 accepts START or terminal
CURRENT for a real range without a frequency requirement. The raw
packet retains setup flags independently of the final grade.

The safe DRO3 matrix holds the RI load at the original PC and uses the
same Count and BANK gates. Two independent direct-SC64 boots passed
160 visits each. These real-minus-empty contrasts, in Count,
repeat in both BANK directions and visit orders, with either initially
idle or pre-frozen DPC and the timed FREEZE store.

| Write treatment | Gap 0 | Gap 32 |
| --- | ---: | ---: |
| Register sham | +2 | 0 |
| Same 2 KiB page | +9 | +9 |
| Adjacent page in the same 1 MiB interval | +12 | +12 |
| Same page, write shifted two slots later | — | +3 |
| Adjacent page, write shifted two slots later | — | +7 |

For pre-frozen empty offers, the timed FREEZE adds +5 Count over the
sham, with a zero contrast at gap 32 when the RAM write also uses a
sham. This establishes a separate FREEZE-related contribution to the
CPU's empty-range timing. The larger real-minus-empty delay depends on
the store's address and issue slot. These apertures leave the exact
write-buffer and RDRAM grant clocks unresolved.

The exploratory real FREEZE-sham visits stalled at START and passed
END during recovery, including with a post-read safety FREEZE and a
pre-armed FREEZE. The failing packets are retained. The qualified
FREEZE-sham comparisons use pre-frozen empty offers. The original
DRO1 timing grade remains active. The full DRO1 and RFC1 holdouts
passed and the compact #2492 Default check matched in 71.426 ms from
USB RUN to test END.

The addressed request SHA-256 is
`7eb54af193e8237625d3ea0c33be2ce5d35becdeda16b0a7e1e8b5ac37c2a672`.
Exact ROMs, qualified and exploratory packets, and pinned native
comparisons are under
`Accu64Validation/runs/dro-ordered-write-isolation-7eb54af193e8-scoped/`.

### Qualified DRO4 write placement and FREEZE order

[Fixture and selector](../rdp.md#dro4-write-placement-and-freeze-order)

Two independent direct-SC64 boots passed all 160 visits of #2492/5.
Each boot covered both BANK directions, both visit orders, and
initially idle and pre-frozen DPC. VI was stopped. The uncached
command and edit-target prime closed 54–69 Count after the BANK
edge. The recorded BANK-relative offer brackets were 193–197 Count
at the opening and 221–227 at the close. The warmed START and first
RI load PCs were `0x801a62a0` and `0x801a6334`.

| Treatment | Edit slot | FREEZE slot | Real minus empty, Count |
| --- | ---: | ---: | ---: |
| Register sham | 2 | 3 or 5 | 0 |
| Same page | 2 | 3 | +5 to +12 |
| Adjacent page within the bank interval | 2 | 3 | +15 |
| Other bank interval | 2 | 3 | +8 |
| Expansion Pak device | 2 | 3 | +8 |
| Same page | 4 or 6 | 3 | +3 |
| Same page | 2 | 5 | +8 |
| Same page | 4 | 5 | +5 to +12 |

At fixed edit slot 4, delaying FREEZE past the edit added 2–9 Count.
The same FREEZE shift at edit slot 2 had a signed change of −4 to
+3 Count with six of eight phase-matched cohorts at zero on each boot.
The crossed interaction was +2 to +9 Count in every cohort. At fixed
FREEZE slot 3, edit slots 4 and 6 had identical contrasts. This ties
the first reduction to whether FREEZE precedes the edit within the
tested slots. Both distant writes still incurred +8 Count. The
adjacent page added a further +7 Count relative to either, consistent
with a shared delay plus an additional locality cost. The CPU stamps
leave the internal write-commit and DPC grant clocks unresolved.

Pinned ares a589 and Mupen m588 completed all 160 visits and passed
the data, cursor, and IRQ guards. Both returned zero at the two
distant placements. Their adjacent-page contrasts were +4 and +3
Count when initially idle, and zero when pre-frozen. Both missed the
console timing grade.

The original #2492 selectors 1–4 passed 816, 704, 704 and 160
visits respectively. DRO3 reproduced all scored elapsed values from
both original cold packets. The compact Default row matched in
62.848 ms from USB RUN to test END. The exploratory DRO4 runs each
flagged a 511-Count IRQ quiet observation. Two more Count of polling
runway in this selector preserved its 512-Count requirement. The
qualified captures closed the quiet interval at 514–520 Count.

The addressed request SHA-256 is
`12ba041f0f183ef2f303c203ae4bf1f004b4ae588815457e8fe7e53c0317b2f1`.
Both raw console packets and exact ROMs are under
`Accu64Validation/runs/dro-write-order-bank-12ba041f0f18-scoped/`.
