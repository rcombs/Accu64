# Programmable combiner and key qualification

Original NTSC N64 with Expansion Pak, SummerCart64 direct boot and four
neutral controllers. The identified-read receiver reported `JF:V 1`,
`JY:V 1` and `JY:STATE 900 900 900 900`. Every independent cold boot used the
standard power-off interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Each boot had its own shared console lease, including power-off and receiver
restoration.

The branch was rebased onto main
`6961d83a52a9c11945221379ce8fe1a5d5843d0c` after the precision landing.
The final tested unselected ROM SHA-256 is
`8996262dac5d9c624d8cda0e7357832fa5fd0d40818d83d348626945440375a1`.
Every final cold and regular scope used this frozen image. Its consumer,
helper and numeric vector sources match the submitted files byte for byte;
later commits add documentation and Git display. Both generated-data
commits preceded the consumer and built independently.

| Default ID | Arms | Checks per visit | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2640 | 256 | 34,566 | 70.356 | 132.905, 110.161 |
| 2641 | 256 | 34,566 | 70.356 | 95.960, 94.499 |
| 2642 | 256 | 34,566 | 70.356 | 94.934, 94.277 |
| 2643 | 256 | 34,566 | 70.356 | 98.583, 94.360 |
| 2644 | 256 | 34,566 | 70.356 | 95.914, 95.550 |
| 2645 | 256 | 34,566 | 70.356 | 96.377, 94.794 |
| 2646 | 256 | 34,566 | 70.385 | 94.959, 95.754 |
| 2647 | 256 | 34,566 | 70.379 | 95.376, 108.375 |
| 2648 | 150 | 20,256 | 41.252 | 66.783, 69.082 |
| 2649 | 180 | 24,306 | 49.056 | 75.605, 106.832 |

All ten final independent cold scopes and all twenty regular visits passed
every check. The regular sequence ran2640 through2649, controls2630,2627,
2600,1100,2004, then2649 through2640. Every control passed; timing1100
reported20,868 Count ticks within unchanged19,200–24,000 bounds. Complete
new-row dispatch ranged66.783–132.905ms, including overlay loading, setup,
rendering, grading and cleanup. Raw export follows the interval. All rows
run in Default, safely below200ms without a parameter.

An initial image,
`cbc25e697506b2adc481f7efac550adb0bee22bdb27c7c269e4a12319accca01`,
also passed ten independent cold scopes. Its version1 key rows observed one
threshold predicate per input. Before final qualification, each key arm
was strengthened to test two adjacent thresholds in separate halves of its
window. This bounds the exact observable eight-bit alpha and supplies a
live-write control for every arm, including expected zero alpha. Version2
retains the complete two-primitive list and both halves' raw pixels. The
decoder also reads the archived version1 captures. No hardware observation
failed, no sample was discarded and no timing bound changed.

Full byte domains are covered for both primitive-fraction paths and all
three components of raw key center/scale. Both halves of every nine-bit
K4/K5 encoding are exercised. The native key rows cover each limiting RGB
channel, signed offsets, halfway residues and width boundaries through4095.
Host predicate checks establish a scored contrast for every width bit.
Pixel checks also verify key mode's RGB bypass, rejected writes and every
untouched framebuffer/guard word. Completion, cursors, IRQ assertion/ack and
restoration passed in all packets.

The host suite completed235 tests with ten optional skips. Numeric fixture
reproduction, generated index and whitespace checks passed; data, consumer
and documentation commit boundaries build. All test state belongs to named
scratch and the owning overlay. No binary checker or custom ROM setting
was added. The key-fixup reference pin is documented with the construction.

Durable archive `rdp-combiner-inputs-8996262dac5d` retains both frozen images,
all selected cold images and packets, numeric decodes, complete USB
transcripts, regular timing receipts, reference provenance, source
archive/bundle, host/build logs and verified SHA-256 manifest.

## Full-suite landing and screenshots

The landing ROM built from `cdb47bf38943b22963a6e0767046af5415dc73f5`
on `6961d83a52a9c11945221379ce8fe1a5d5843d0c` with pinned RDK
`db6698d2dcf744353053bdfde152761b6e0e3275` and no build-time exclusions.
Its SHA-256 is `09fbfaed6a68e6341adb6dacf3bf50316d53dbf20bf5531a5e5650bfbcfa37e4`.
On the original TAS-Mini console, cold Default and same-boot warm ALL
each finished 1,577 rows with 258 expected skips and zero failures.
New rows 2640–2649 passed both runs. The per-ID comparison found no
regressions, including #2443 and the earlier RDP texture and combiner
rows. RDP rows 2482 and 2486 matched their reported phase.

The summary and multicolor results pages 28–41 came from warm batch 2.
The timing detail shows test 24 in batch 3 from the same boot and lease.
Every native 320×240 image and its nearest-neighbor 640×480 replacement
decoded to results matching its USB generation. The scaled images were
visually inspected and replace the three tracked screenshots.
The validation archive under the landing ROM digest retains both full
reports, the exact ROM, all original images and their verification data.

[Construction, packet contract and references](../rdp-combiner-inputs.md)
