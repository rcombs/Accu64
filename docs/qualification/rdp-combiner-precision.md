# Combiner precision qualification

Original NTSC N64 with Expansion Pak, SummerCart64 direct boot and four
neutral controllers. The identified-read receiver reported `JF:V 1`,
`JY:V 1` and `JY:STATE 900 900 900 900`. Each independent cold boot used the
standard power-off interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Every boot used its own shared console lease, including power-off and
receiver restoration.

The final scoped ROM is based on main
`0dc98cdfdc740b9a7cdef4a59f3d0346efc080e1`, after the texture-cycle landing.
Its unselected SHA-256 is
`0b227d6c880866668d943ceae5e59df6a3e1675d6ef126b64107d40ac479e4b2`.
All final cold and regular scopes used this frozen image. Its consumer,
shared helper and numeric vectors match the submitted files byte for byte.
Subsequent commits add documentation and the displayed Git revision.
Both numeric-fixture commits precede the consumer and build, including on
the rebased main.

| Default row | Checks per visit | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---|
| 2630 | 25,926 | 57.606 | 124.417, 96.604 |
| 2631 | 25,926 | 57.581 | 82.444, 93.378 |
| 2632 | 25,926 | 59.055 | 83.421, 94.474 |
| 2633 | 25,926 | 58.425 | 86.304, 93.497 |
| 2634 | 25,926 | 58.194 | 98.988, 93.828 |
| 2635 | 25,926 | 58.424 | 82.602, 94.432 |
| 2636 | 25,926 | 57.985 | 98.854, 133.738 |

Every row runs 192 arms. All seven final independent cold scopes and all
fourteen regular visits passed every check. The regular sequence was
2630 through 2636, controls2620,2627,2600,1100,2004, then2636 through2630.
All controls passed; timing1100 reported20,824 Count ticks within its
unchanged19,200–24,000 bounds. Dispatch includes overlay loading, setup,
rendering, scoring and cleanup; raw export follows the measured interval.
Every new row is therefore safe for Default below200ms without a parameter.
No acceptance bound was widened.

The retained first image
`6a55ec7966b49835fda09af5d2f665f645074595f7aa9728d3ddc0b27e4a1a64`,
based on the previous main, passed rounding2630. Its clamping2631 scope
failed1,056 pixel checks in66 arms. Every mismatching arm selected RGB
subtract-B6 as if it were literalONE. That slot is KEYCENTER; literalONE
is available there only in the separate alpha mux. Another18 arms with
that unsupported reference happened to match. All84 unsupported arms were
replaced, including those coincidental matches, and the entire row was
requalified. Final RGB boundary references use supported sources, with
-254 as the minimum first-cycle RGB result; alpha retains its valid-255 case.
The failure and the stopped runner are preserved, rather than counted as
passing retries. Completion, guards and restoration passed in that image.

The alpha check was strengthened before its first hardware execution:
`(PRIM-ENV)*COMBINED_ALPHA+ENV` distinguishes premature alpha clamping,
whereas an identity operation followed by the final clamp would not.
The generated matrix has120 alpha arms that distinguish this alternative.
RGB intermediate A/B/C/D rows have72/77/131/89 such distinguishing arms,
respectively. Every arm remains independently scored; these counts are
coverage observations, not an M-of-N acceptance rule.

The host suite completed230 tests with ten optional skips. Fixture
reproduction, generated index and whitespace checks passed, and fixture,
consumer and documentation commit boundaries build. No new binary checker,
resident test state or custom ROM configuration was added.

Durable archive `rdp-combiner-precision-0b227d6c8808` retains both ROM
versions, selected images, complete USB transcripts, raw packets and
numeric decodes, regular timing receipts, source archive/bundle, host/build
logs, the early-clamp coverage calculation and verified SHA-256 manifest.
## Full-suite landing and screenshots

The landing ROM built from `7661f32e7e2213577dd4fe251d0b299101b521ba`
on `0dc98cdfdc740b9a7cdef4a59f3d0346efc080e1` with pinned RDK
`db6698d2dcf744353053bdfde152761b6e0e3275` and no build-time exclusions.
Its SHA-256 is `3f6648c1b0935086ae6b935def763d7777f1b524ffee0b8879eeca9ddb4b1129`.
On the original TAS-Mini console, cold Default and same-boot warm ALL
each finished 1,567 rows with 258 expected skips and zero failures.
New rows 2630–2636 passed both runs. The per-ID comparison found no
regressions, including #2443 and the earlier RDP texture rows. RDP rows
2482 and 2486 matched their reported phase.

The summary and multicolor results pages 28–41 came from warm batch 2.
The timing detail shows test 24 in batch 3 from the same boot and lease.
Every native 320×240 image and its nearest-neighbor 640×480 replacement
decoded to results matching its USB generation. The scaled images were
visually inspected and replace the three tracked screenshots.
The validation archive under the landing ROM digest retains both full
reports, the exact ROM, all original images and their verification data.

[Construction and arithmetic references](../rdp-combiner-precision.md)
