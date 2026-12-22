# Texture cycle and mip qualification

Original NTSC N64 with Expansion Pak, SummerCart64 direct boot, four neutral
controllers and identified-read receiver (`JF:V 1`, `JY:V 1`,
`JY:STATE 900 900 900 900`). Each independent cold boot used the standard
power-off interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Each boot had its own shared console lease, including power-off and receiver
restoration. No fixture or launcher exception was needed.

Final scopes are based on main `39ddf86e426b4a552ec2f027826efa793fd6f6d9`.
The ten final cold scopes used unselected ROM SHA-256
`a97b5e75d0284480148a79a98ceee09ff0defbd545602bf6c7daa41a1f8ef897`.
The regular forward/reverse sequence used
`d9853d64f4527cb1a0d317f78946150f4d62c0c8499613075ea58b32bf4892aa`.
Between these builds, only an inline/generated reference comment changed
its manual table citation from 25 to 19, and the displayed Git revision
changed after amending that comment in the numeric-fixture commit. Numeric
vectors, executable source and build configuration were unchanged. The
regular image's frozen consumer/helper/vector sources match the submitted
files byte for byte. Subsequent commits add documentation and Git display.

| Default ID | Arms | Checks per visit | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2620 | 144 | 28,662 | 60.223 | 126.869, 95.302 |
| 2621 | 144 | 28,662 | 60.299 | 97.735, 95.244 |
| 2622 | 144 | 28,662 | 60.301 | 98.723, 97.829 |
| 2623 | 144 | 28,662 | 60.298 | 100.338, 92.503 |
| 2624 | 144 | 28,662 | 60.277 | 97.522, 93.073 |
| 2625 | 144 | 28,662 | 60.293 | 98.321, 88.474 |
| 2626 | 144 | 28,662 | 60.304 | 96.848, 87.743 |
| 2627 | 171 | 34,035 | 71.420 | 108.503, 112.166 |
| 2628 | 48 | 9,558 | 20.443 | 54.763, 62.060 |
| 2629 | 48 | 9,558 | 20.108 | 53.708, 102.136 |

All ten final independent cold scopes and both regular visits per new row
passed every check. The regular order was 2620 through 2629, followed by
2600, 2610, 1100, 2004, then 2629 through 2620. Controls matched; timing1100
reported 20,852 Count ticks within unchanged 19,200–24,000 bounds. Dispatch
includes overlay loading, setup, all rendering, scoring and cleanup. Raw
export follows the interval. Every new row is safe for Default and below
200 ms without a parameter. No timing bounds were widened.

Retained calibration failures established three fixture corrections:

- V1 (`5075240ac709d4c22a0cdebad9085fc8bccc7ed83a3c82163bbbf4439f304869`)
  passed uniform routing2620, then spatial2628 failed360 RGB checks. Its S
  descriptor clamped at texel7 while the expected pattern wrapped. Correcting
  the descriptor to mask3 preserved all expected values.
- V2 (`5e0c90d56648973ad6586675811dec9bc92e0c855014172f6d2c4bec83e40636`)
  reduced spatial failures to eight: one-cycle pipelined input at the first
  scanline's last traversed pixel sampled the following line's initial
  coordinate. The final fixture uses separate one-row primitives ending at
  the scissor bottom. It scores every original expected pixel and makes no
  claim about general multi-row prefetch behavior.
- V2 fraction2627 failed1,760 checks because the triangle traversed right to
  left while the independent X-gradient reference assumed increasing X.
  Complement-based negative magnitudes differ by one at mip boundaries.
  Reversing the non-spatial triangle orientation aligned the offered input
  with the reference, without changing a single expected value.

All pixel/source guards, completion and restoration checks outside these
RGB mismatches passed. Each failed batch stopped normally. V3 requalified
all ten rows after the fixture corrections; no arm was discarded and no
passing retry was substituted for a failing observation. The final regular
sequence independently exercises restoration and reordering.

Host tests passed226 tests with ten optional skips. The generated numeric
fixture reproduces; the source index and whitespace checks pass. Fixture,
consumer and documentation commit boundaries build. No resident test state,
custom ROM configuration or binary-inspection validator was added.

Durable archive `rdp-texture-cycles-d9853d64f452` retains all four frozen
images, selected scope images, complete USB transcripts, raw packets and
numeric decodes, regular timing receipts, source bundle/archive, build/host
logs and verified SHA-256 manifest.

## Full-suite landing and screenshots

The landing ROM built from `7768f6c39fabc085e95a665d4a42588b51636811`
on `39ddf86e426b4a552ec2f027826efa793fd6f6d9` with pinned RDK
`db6698d2dcf744353053bdfde152761b6e0e3275` and no build-time exclusions.
Its SHA-256 is `75ac9a0c058bdfa8ba19bd21356b0713ed1258f7d5685870dffe25c0ad68e9f5`.
On the original TAS-Mini console, cold Default and same-boot warm ALL
each finished 1,560 rows with 258 expected skips and zero failures.
New rows 2620–2629 passed both runs. The per-ID comparison found
no regressions, including #2443 and the earlier RDP texture rows.
RDP rows 2482 and 2486 matched their reported phase.

The summary and multicolor results pages 28–41 came from warm batch 2.
The timing detail shows test 24 in batch 3 from the same boot and lease.
Every native 320×240 image and its nearest-neighbor 640×480 replacement
decoded to results matching its USB generation. The scaled images were
visually inspected and replace the three tracked screenshots.
The validation archive under the landing ROM digest retains both full
reports, the exact ROM, all original images and their verification data.

[Fixture construction and primary references](../rdp-texture-cycles.md)
