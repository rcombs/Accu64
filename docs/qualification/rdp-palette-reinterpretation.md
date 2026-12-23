# Palette upload layout and reinterpretation qualification

Original NTSC N64 with Expansion Pak, SC64 direct boot, neutral four-port
receiver (`JF:V 1`, `JY:V 1`, `JY:STATE 900 900 900 900`). Each independent
cold scope used the shared console queue, the standard ≥5.02-second off
interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Every lease includes power-off and controller restoration.

Branch base `d9ff9a286861589bb46560dbcbc2f53d6f834aab`. Qualified unselected ROM SHA-256:
`10bd3bf629698ef6ec102ab9ac7d653d6ffeb1c8fe08f4fb257dde6c82475dca`. Its consumer and numeric include match the submitted files exactly;
later commits change documentation and the displayed Git revision.
Standard ROM settings, RDKdb6698d2, GCC16.2.0, binutils2.45 and Newlib4.4.0
are unchanged. Every commit boundary builds.

LoadBlock versus LoadTLUT palettes, RGBA4/8/16/32 tile sizes, RGBA16/IA16 lookup, two patterns, separate RGB/alpha and palette-lane/neighbor filtering.

| Default ID | Arms | Checks | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2810 | 80 | 28,726 | 53.402 | 93.284, 85.992 |
| 2811 | 80 | 28,726 | 53.421 | 96.912, 73.122 |
| 2812 | 80 | 28,726 | 53.440 | 75.294, 85.732 |

All 3 independent cold scopes and 6 regular visits pass.
The regular order is `2810,2811,2812,2600,2655,1100,2004,2812,2811,2810`. Every interleaved control passes. A complete
visit to the new rows covers 240 arms and
86,178 checks. Complete dispatch,
including overlay load, setup, rendering, grading and restoration, spans
73.122–96.912ms. Raw export follows the measured interval. Every row is
Default with no parameter, below200ms; no timing bounds were added or widened.

Exact output, untouched neighbors/guards, source backing, completion/cursor
and interrupt paths, and ownership restoration are graded in-ROM. Host
suite: 259 tests run with 15 optional skips. Numeric reproduction,
index and whitespace checks pass. No failed hardware observations or retries
were needed. No new binary-inspection checker or resident state was added.

Durable archive `rdp-palette-reinterpretation-10bd3bf62969` contains the frozen tested ROM/ELF,
all cold and regular packets, decoded numeric observations, complete USB and
controller transcripts, source archive/bundle, build/host logs, EEPROM seed,
and a verified SHA-256 manifest. The merge worker must rebase current main,
run full cold Default and same-boot warm ALL, and refresh normal USB README
screenshots per runbook. Physical-output screenshots are optional, not gates.

[Construction and references](../rdp-palette-reinterpretation.md)

## Rebased full suite and USB screenshots

The integration ROM at `3566a9742b5aa8eb0dc62c35213c934fbeea9ca2` on
`ebc55694bc4e24d67ad8415a67073fbeb41316bf` had SHA-256
`f89f2b7b284deb65ec52aa05c841492515e3c94c0b077f200f28123412cb8599`. Cold Default and same-boot warm ALL each
completed 1,631 rows with 1,372 passes, 259 expected
skips and zero failures. All three palette tests passed in both generations. The comparison by test ID found no inherited regression.

The original-console USB summary and pages 28–41
of results matched warm generation 2. The #24 timing detail matched
generation 3 from the same boot. The published 640×480 images preserve
the decoded result packets with 2× nearest-neighbor scaling. Rebuilding
the screenshot commit with the tested display revision reproduced
the capture ROM byte for byte.
