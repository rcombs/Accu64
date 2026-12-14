# Warm-summary presentation and branch launch preparation

The automatic pager now defers timed changes whenever input or USB requests
a redraw. `ALL`, `FAST` and `SHUFFLE` select the summary before publishing
their report. Previously, report transmission could use its four-second
interval, and the main loop checked the automatic pager before applying the
requested redraw. It switched to result pages before drawing that summary.
Trace playback already deferred for pending redraws; both paths now share
the same guard. The interval still starts at successful frame presentation.

This fixes the [earlier warm-summary reproduction](usb-screenshot-timing.md).
Host requests must still wait for completed responses: an early screenshot
command can independently exceed the cart's one-second command deadline.

## Branch timing preparation

Qualification exposed a separate measurement-path bug at ID 1025. Its first
CPU Count read preceded an unprepared instruction-cache line containing the
SP release store. The first arm included a cold instruction fetch whose delay
changed with surrounding code. Later arms used the warmed line.

The fixture now prepares a 1,024-byte window around the entire `branch_trial`
function before each arm. This covers the release, both polling cadences,
terminal reads and return. Trial storage keeps its existing scratch indices.
The build rejects a trial that exceeds the window, a caller or setup helper
that shares its I-cache indices, or an unaudited call in the measurement path.
Six host tests cover those checks. RSP instruction bodies, checksums, absolute
timing bands, dependency contrasts and taken-branch contrasts are unchanged.

## Original-console landing gate

Source `0815dd21fa42e56fee9071ab3fb40380444e61fa` is based on main
`9ac86c8161dee9bf97d555da8361007c86217132`. The qualified ROM has SHA-256
`3c6c68ea29fa461db12e0305ef436aaf91f676cac41a0c9792493072da40f9f8`.
The checks ran on 2026-12-14 with the pinned SDK at libdragon
`e356bf3f56f7afbf7e5246329562f145965cfdfc` and GCC 16.2.0.
Host tests: 132 passed, seven expected skips.

| Candidate batch | Rows | Passing | Default skips | Failures | Unexpected skips |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cold Default | 1,242 | 1,016 | 226 | 0 | 0 |
| Warm ALL | 1,242 | 1,016 | 226 | 0 | 0 |
| Shuffled overlays | 1,242 | 1,016 | 226 | 0 | 0 |

The cold and warm landing batches were clean, so the prepared current-main
ROM was not booted, following the baseline rule. Every batch contains the
same test IDs. The shuffle uses seed `224226228`.

The warm summary request was sent 0.752 ms after report END. The completed
frame was a generation-2 summary, and another request 3.008 s after END
still returned that summary. The request at 4.605 s returned result pages
29–42. The corresponding shuffled controls are recorded below.

| View | Request after END | Image completed after request | Decoded frame |
| --- | ---: | ---: | --- |
| Cold immediate | 2.889 ms | 91.242 ms | Summary, generation 1 |
| Warm immediate | 0.752 ms | 86.454 ms | Summary, generation 2 |
| Warm held | 3,007.545 ms | 73.843 ms | Summary, generation 2 |
| Warm later | 4,605.207 ms | 75.711 ms | Result pages 29–42, generation 2 |
| Shuffled immediate | 1.125 ms | 86.319 ms | Summary, generation 3 |
| Shuffled held | 3,006.084 ms | 75.591 ms | Summary, generation 3 |
| Shuffled later | 4,609.444 ms | 71.298 ms | Result pages 29–42, generation 3 |

The eight verified images also include `SHOW 24`, a generation-2 timing
detail captured without rerunning that test. Report transmission takes
4.012 s cold, 4.062 s warm and 4.064 s shuffled. A report of this length no
longer consumes the summary's visible interval.

## Layout control

The control uses the same cache preparation with the alternate pager condition
placement. It moves resident setup/alignment helpers by 36 bytes while keeping
the branch trial and sample storage fixed. Its default cold suite and two
`RUN 1025` reruns check that the preparation survives this placement change.
The control source is the archived candidate plus `control/main.patch`.

The trial remains at `0x80080ad0`, size `0x240`, inside the prepared range
`0x80080ac0`–`0x80080ebf`. The caller starts at `0x8008366c`. The candidate's
`write_program`/`wait_beam_line` start at `0x8001dee8`/`0x8001e010`; the
control moves them to `0x8001df0c`/`0x8001e034`. The build verifies the
complete function sizes, disjoint cache indices and audited call path.

Control ROM SHA-256
`872e719a4acc73e7ad60b3701d3845d0ed58a7017b2ac43929615e2d1017a01c`.
Its full cold suite passes all 1,242 rows with 226 default skips and no
failures or unexpected skips. Both subsequent targeted `RUN 1025` reports
pass; other rows in those two reports retain the cold batch's measurements.

Across the candidate's three batches and the control's cold and targeted
runs, all 288 release brackets are 2–3 Count. The candidate's first release
is 2 Count in every batch; the control's first releases are 3, 2 and 2.

| Layout | Tight dependency contrast brackets | Spaced dependency contrast brackets |
| --- | ---: | ---: |
| Candidate, three full batches | −48 to +47 Count | −216 to +117 Count |
| Control, cold plus two targeted runs | −48 to +49 Count | −216 to +118 Count |

These intervals fit the existing ±96/±224 limits. All branch checksums,
terminal states, absolute completion bands and taken-minus-untaken contrasts
also pass. The preparation removes the cold first-arm launch delay without
changing the scored RSP work or relaxing a timing bound.

## Evidence

The original NTSC console uses Expansion Pak, direct SummerCart64 boot,
isolated 4 Kbit EEPROM, and four neutral responders. The receiver identity and
900-cycle settings are checked within the console lease: JY:V 1, JF:V 1,
and JY:STATE 900 900 900 900. The candidate uses
the pinned libdragon SDK with an empty `ACCU64_SKIP_TESTS` list.

Cold Default, warm ALL and `SHUFFLE OVERLAYS 224226228` run in one boot. Each
image's checksummed optical packet is compared with that generation's complete
USB report. Warm and shuffled summaries are captured immediately after END
and again three seconds later; later captures verify automatic paging. `SHOW
24` selects the warm batch's existing timing detail. The three documentation
images are scaled 2× by nearest neighbor, verified again and inspected.

The rejected candidates are retained with their same-lease main controls.
The first missed ID 1025 by 7/5 Count in cold/warm batches; its main control
passed. The second shared-guard candidate missed by 4/7 Count, also with clean
main controls. Its comparison is recorded separately. No timing bound was widened and no original-console regression
was waived.

The archive `warm-summary-3c6c68ea29fa` retains the exact candidate, prepared
main and relocation-control ROMs/ELFs, candidate source and control patch,
complete USB reports, EEPROM seed, receiver identity/settings, command and
image timestamps, native and enlarged PNGs, verification results and build
logs. The rejected builds are in `warm-summary-rejected-443883c0bae7` and
`warm-summary-shared-guard-rejected-8b7a492031f8`.

The landing record and refreshed screenshots change only documentation and
the displayed revision. A rebuild is checked against the qualified ELF and
ROM to verify identical code, data placement, symbols, overlay assets and
bootstrap apart from the revision string and cartridge CRCs. The hardware
runs are reused under the documentation/revision exception.
