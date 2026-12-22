# Texture-coordinate and filter qualification

Original NTSC N64 with Expansion Pak, SummerCart64 direct boot, four neutral
controllers and the identified-read receiver (`JF:V 1`, `JY:V 1`,
`JY:STATE 900 900 900 900`). All boots used the standard isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`
and at least 5.02 seconds powered off. Every job used the shared console
queue and scope runner, with console power-off and receiver restoration
inside its lease.

The final scoped ROM is based on main
`0f58c7c058d4f8e5bd876166dc6f596f3ceea28a`. Its unselected SHA-256 is
`660e394f0dfaec6e0e849e9ae5f390274c7bffeb875f233816959ade5b83b058`.
The frozen consumer, shared functional helper and numeric vectors match
the submitted sources byte for byte. Later commits add documentation and
the displayed Git revision. Both generated-data commits preceded their
consumer and built, including after rebasing onto the formats landing.

| Default row | Arms | ROM checks per visit | Cold guest time | Regular dispatch times |
|---|---:|---:|---:|---|
| 2610 coordinates | 177 | 35,229 | 73.238 ms | 121.449, 110.285 ms |
| 2611 filtering | 162 | 32,244 | 66.881 ms | 101.840, 100.305 ms |
| 2612 filtered edges | 144 | 28,662 | 59.410 ms | 99.274, 110.756 ms |

All three independent cold scopes and six regular visits passed every
check. Regular visits used the unselected main ROM and the order
`2610,2611,2612,2600,1100,2004,2612,2611,2610`. Controls 2600 and 2004
matched; texture-load timing 1100 reported 20,886 Count ticks inside its
unchanged 19,200–24,000 bounds. Dispatch includes overlay loading, setup,
rendering, scoring and cleanup; raw export follows the measured interval.
Each new row therefore runs in Default without an opt-in parameter.

Every packet retained all expected and actual pixels, complete source
guards, commands, completion observations and restoration state. The nine
final new-row packets contain zero failures and no outstanding ownership.
The 259,256-byte coordinate packet also exercises the generic export path
near its existing capacity. No additional binary validation pass was added.

An earlier provisional image, SHA-256
`5d8db88c9831df7c7c5d573703da38ff83d31969478983ecc6d28c42bbbe6b3b`,
passed a cold 2610 scope with all 35,229 checks. It used the exact queued
formats helper while that branch awaited landing, before the separate edge
row was added. This observation is retained; qualification above repeats
2610 on the final rebased image. There were no failing hardware samples,
discarded arms or changed acceptance bounds.

The host suite passed 222 tests with ten optional skips. Fixture
reproduction, generated index checks and whitespace checks passed.
Durable archive `rdp-texture-coordinates-660e394f0dfa` retains both ROM
versions, selected images, raw packets and decodes, transcripts, receipts,
source archive/bundle, host/build logs, runner and verified SHA-256 manifest.
## Full-suite landing and screenshots

The landing ROM built from `82113d52ab98223c9ae584741df1a4bc97179200`
on `0f58c7c058d4f8e5bd876166dc6f596f3ceea28a` with pinned RDK
`db6698d2dcf744353053bdfde152761b6e0e3275` and no build-time exclusions.
Its SHA-256 is `2a9d6483c61ccf040aa641531091a89690838c82e1bf1beb08a8ec81342afdad`.
On the original TAS-Mini console, cold Default and same-boot warm ALL
each finished 1,550 rows with 258 expected skips and zero failures.
New rows 2610–2612 passed both runs. Compared by ID against the matching
main receipt, all previous verdicts passed, including 2443 and 2600.
The RDP phase rows 2482 and 2486 matched their reported phase.

The summary and multicolor results pages 84–97 came from warm batch 2.
The timing detail shows test 24 in batch 3 from the same boot and lease.
Every native 320×240 image and its nearest-neighbor 640×480 replacement
decoded to results matching its USB generation. The scaled images were
visually inspected and replace the three tracked screenshots.
The validation archive under the landing ROM digest retains both full
reports, the exact ROM, all original images and their verification data.

[Construction and primary references](../rdp-texture-coordinates.md)
