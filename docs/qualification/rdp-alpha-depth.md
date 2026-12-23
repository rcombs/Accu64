# RGBA16 alpha coverage and depth interactions qualification

Original NTSC N64 with Expansion Pak, SC64 direct boot, neutral four-port
receiver (`JF:V 1`, `JY:V 1`, `JY:STATE 900 900 900 900`). Each independent
cold scope used the shared console queue, the standard ≥5.02-second off
interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Every lease includes power-off and controller restoration.

Branch base `ebc55694bc4e24d67ad8415a67073fbeb41316bf`. Qualified unselected ROM SHA-256:
`d6f881edf15dc8f9fb7c392faa1e3b1d59084ae71ab43440ab093ed77d4119a2`. Its consumer and numeric include match the submitted files exactly;
later commits change documentation and the displayed Git revision.
Standard ROM settings, RDKdb6698d2, GCC16.2.0, binutils2.45 and Newlib4.4.0
are unchanged. Every commit boundary builds.

RGBA16 alpha0/filtered128/255, all alpha/coverage controls, AA and forced blend, pixel/memory RGB and inverse/memory alpha factors, active depth compare/update, hidden-coverage readback and farther-draw occlusion.

| Default ID | Arms | Checks | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2830 | 48 | 31,398 | 57.951 | 94.976, 91.664 |
| 2831 | 48 | 31,398 | 57.985 | 91.516, 93.070 |
| 2832 | 48 | 31,398 | 57.952 | 91.144, 91.453 |
| 2833 | 48 | 31,398 | 57.955 | 91.064, 98.856 |
| 2834 | 48 | 31,398 | 57.990 | 91.786, 86.309 |
| 2835 | 48 | 31,398 | 57.963 | 91.593, 95.436 |
| 2836 | 48 | 31,398 | 57.975 | 94.293, 91.941 |
| 2837 | 48 | 31,398 | 57.952 | 90.999, 103.202 |

All 8 independent cold scopes and 16 regular visits pass.
The regular order is `2830,2831,2832,2833,2834,2835,2836,2837,2600,2655,1100,2004,2837,2836,2835,2834,2833,2832,2831,2830`. Every interleaved control passes. A complete
visit to the new rows covers 384 arms and
251,184 checks. Complete dispatch,
including overlay load, setup, rendering, grading and restoration, spans
86.309–103.202ms. Raw export follows the measured interval. Every row is
Default with no parameter, below200ms; no timing bounds were added or widened.

Exact output, untouched neighbors/guards, source backing, completion/cursor
and interrupt paths, and ownership restoration are graded in-ROM. Host
suite: 266 tests run with 15 optional skips. Numeric reproduction,
index and whitespace checks pass. No failed hardware observations or retries
were needed. No new binary-inspection checker or resident state was added.

Durable archive `rdp-alpha-depth-d6f881edf15d` contains the frozen tested ROM/ELF,
all cold and regular packets, decoded numeric observations, complete USB and
controller transcripts, source archive/bundle, build/host logs, EEPROM seed,
and a verified SHA-256 manifest. The merge worker must rebase current main,
run full cold Default and same-boot warm ALL, and refresh normal USB README
screenshots per runbook. Physical-output screenshots are optional, not gates.

[Construction and references](../rdp-alpha-depth.md)

## Rebased full suite and USB screenshots

The integration ROM at `d258db63ed5c52015d9f4b0ccf99206f453432db` on
`579da3cabfa8b05f3ec5a0a0d502b5a1d6dd38da` had SHA-256
`174c969b2d468d33e8e8dc44178bfd0937af70ea9f263d0cc20a893f2cc4a49b`. Cold Default and same-boot warm ALL each
completed 1,646 rows with 1,387 passes, 259 expected
skips and zero failures. All eight RGBA16 alpha/depth tests and all three VI replicate tests passed. The comparison by test ID found no inherited changes.

The original-console USB summary and pages 28–41
of results matched warm generation 2. The #24 timing detail matched
generation 3 from the same boot. The published 640×480 images preserve
the decoded result packets with 2× nearest-neighbor scaling. Rebuilding
the screenshot commit with the tested display revision reproduced
the capture ROM byte for byte.
