# Alpha, coverage and blender qualification

Original NTSC N64 with Expansion Pak, SC64 direct boot, neutral four-port
receiver `JF:V 1`, `JY:V 1`, `JY:STATE 900 900 900 900`. Every independent
cold scope used its own shared console lease, the standard ≥5.02-second
power-off interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
All leases include power-off and controller restoration.

The branch starts at main `1808036418a7b6e68630fdbd839558a294d1e7fa`.
The final tested unselected ROM SHA-256 is
`1c2b2bdb9874c7c845f4f154e81fa7540c55bec8867d4e8bd6ea1fc11cdbe880`. Its two consumers, shared helper, three numeric includes and
decoder match the submitted files byte for byte. Later commits change
documentation and the displayed Git revision. The initial fixture and
its coefficient correction precede the consumer; all commit boundaries
build with the pinned RDK/toolchain and standard ROM settings.

| Default ID | Arms | Checks | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2650 | 236 | 31,866 | 60.702 | 124.413, 98.059 |
| 2651 | 256 | 34,566 | 65.379 | 105.909, 87.761 |
| 2652 | 256 | 34,566 | 65.755 | 89.056, 102.702 |
| 2653 | 256 | 34,566 | 65.325 | 94.514, 88.648 |
| 2654 | 256 | 34,566 | 65.402 | 104.139, 102.866 |
| 2655 | 256 | 34,566 | 65.461 | 103.629, 101.401 |
| 2656 | 224 | 30,246 | 59.613 | 83.019, 98.319 |
| 2657 | 224 | 30,246 | 59.694 | 94.969, 94.187 |
| 2658 | 224 | 30,246 | 59.640 | 94.695, 93.032 |
| 2659 | 224 | 30,246 | 59.615 | 95.905, 92.682 |
| 2660 | 224 | 30,246 | 59.611 | 95.429, 93.552 |
| 2661 | 224 | 30,246 | 59.699 | 94.877, 94.729 |
| 2662 | 224 | 30,246 | 59.568 | 94.014, 94.310 |
| 2663 | 224 | 30,246 | 59.635 | 94.476, 97.321 |
| 2664 | 256 | 34,566 | 65.461 | 100.622, 134.818 |
| 2665 | 256 | 34,566 | 65.538 | 107.202, 97.888 |
| 2666 | 192 | 25,926 | 49.029 | 88.218, 80.000 |
| 2667 | 192 | 25,926 | 49.563 | 82.266, 88.532 |
| 2668 | 256 | 34,566 | 65.739 | 98.029, 88.915 |
| 2669 | 256 | 34,566 | 65.560 | 91.470, 95.170 |
| 2670 | 192 | 25,926 | 50.776 | 89.565, 88.243 |
| 2671 | 256 | 34,566 | 68.116 | 99.208, 100.504 |
| 2672 | 192 | 25,926 | 49.156 | 72.469, 72.848 |
| 2673 | 256 | 34,566 | 68.080 | 99.242, 112.959 |

All 24 final cold scopes and 48 regular visits pass every arm: 5,612 arms
and 757,764 checks across one visit to the new rows. The regular sequence
runs 2650–2673, controls 2648,2630,2627,1100,2004, then 2673–2650. Every
control passes. Timing 1100 reports `[20910, 19200, 24000, -690, 0]` in its existing
bounds. Complete new-row dispatch spans 72.469–134.818 ms, including
loading, setup, rendering, grading and restoration. Raw export follows
the measured interval. Every row is Default, below 200 ms without a parameter.
No timing bounds were widened.

Three earlier images remain in the archive. Version 1's two-cycle row2670
failed one first-pixel check: a uniform framebuffer and PipeSync had not
initialized the preceding memory-color latch. Version 2 adds an explicit
preserving image read; that row passes with unchanged expected colors.
Its automatic-coverage row2655 then failed 56 RGB checks. The reference had
incorrectly assumed zero numerator implied zero output for an arbitrary
hardware-divider coefficient. The corrected control uses fog alpha zero
and the exact divisor32, preserving its coverage experiment and expected
pixels. The reference generator now rejects unsupported divisors even for
zero numerators. Neither failure was accepted or averaged away.

Version 3's first scope was an overlay-load skip with no test packet. A
temporary data-only build had compiled the smaller overlay count; restoring
the definition with its older timestamp prevented the dependent loader
object rebuilding. Refreshing the restored definition's timestamp rebuilt
the existing dependency correctly. Version 4 is the final image qualified
in full above. This was a local staging error; no new binary checker or
build setting was added. Every failed scope and its transcript is retained.

All 128 frame words per arm are scored, including stored coverage bits,
rejected pixels, untouched neighbors and guards. Command cursor, completion,
IRQ assertion/ack and ownership restoration checks all pass. The two-cycle
seed pixel is included in that full-frame check. Raw RAC1 packets retain
the complete command path and observations, up to223,360 bytes per row.

The host suite passes241 tests with ten optional skips. Numeric reproduction,
generated index and whitespace checks pass. All live state uses named
scratch; numeric constants and helpers belong to the owning overlays.

Durable archive `rdp-alpha-coverage-1c2b2bdb9874` contains all four images,
all cold packets and receipts, the regular sequence, decoded numeric
observations, complete USB/controller transcripts, source archive/bundle,
build/host logs, EEPROM seed and a verified SHA-256 manifest.

## Full-suite landing and screenshots

The landing ROM built from `a157af8807531d9b436bdec0081ee1cef57c382f`
on `1808036418a7b6e68630fdbd839558a294d1e7fa` with pinned RDK
`db6698d2dcf744353053bdfde152761b6e0e3275` and no build-time exclusions.
Its SHA-256 is `4996885d9704999e1415a0e21d38339b0fb3b5eaf2a1df885cb5044dd44ce60b`.
On the original TAS-Mini console, cold Default and same-boot warm ALL
each finished 1,601 rows with 258 expected skips and zero failures.
New rows 2650–2673 passed both runs. Every inherited verdict matched
main by ID in both generations.

The summary and multicolor results pages 28–41 came from warm batch 2.
The timing detail shows test 24 in batch 3 from the same boot and lease.
Every native 320×240 image and its nearest-neighbor 640×480 replacement
decoded to results matching its USB generation. The scaled images were
visually inspected and replace the three tracked screenshots.
The validation archive under the landing ROM digest retains both full
reports, the exact ROM, all original images and their verification data.

[Construction and references](../rdp-alpha-coverage.md)
