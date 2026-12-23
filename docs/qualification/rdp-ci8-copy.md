# Eight-bit framebuffer COPY and internal palette qualification

Original NTSC N64 with Expansion Pak, SC64 direct boot, neutral four-port
receiver (`JF:V 1`, `JY:V 1`, `JY:STATE 900 900 900 900`). Each independent
cold scope used the shared console queue, the standard ≥5.02-second off
interval and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Every lease includes power-off and controller restoration.

Branch base `d9ff9a286861589bb46560dbcbc2f53d6f834aab`. Qualified unselected ROM SHA-256:
`6c2790f4f1dd290c21d081402cb41607d72f0184465453a83ada42aa282f99a3`. Its consumer and numeric include match the submitted files exactly;
later commits change documentation and the displayed Git revision.
Standard ROM settings, RDKdb6698d2, GCC16.2.0, binutils2.45 and Newlib4.4.0
are unchanged. Every commit boundary builds.

CI8 framebuffer COPY byte packing, all eight destination alignments, partial/full bursts and exact per-byte alpha thresholds with both TLUT interpretation bits.

| Default ID | Arms | Checks | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2820 | 48 | 17,238 | 33.356 | 113.902, 54.885 |
| 2821 | 64 | 22,982 | 44.344 | 76.388, 80.117 |
| 2822 | 48 | 17,238 | 33.178 | 60.281, 60.274 |
| 2823 | 48 | 17,238 | 33.269 | 72.193, 91.401 |

All 4 independent cold scopes and 8 regular visits pass.
The regular order is `2820,2821,2822,2823,2600,2655,1100,2004,2823,2822,2821,2820`. Every interleaved control passes. A complete
visit to the new rows covers 208 arms and
74,696 checks. Complete dispatch,
including overlay load, setup, rendering, grading and restoration, spans
54.885–113.902ms. Raw export follows the measured interval. Every row is
Default with no parameter, below200ms; no timing bounds were added or widened.

Exact output, untouched neighbors/guards, source backing, completion/cursor
and interrupt paths, and ownership restoration are graded in-ROM. Host
suite: 259 tests run with 15 optional skips. Numeric reproduction,
index and whitespace checks pass. The initial COPY16-derived predictor failed220 word checks in its first
geometry scope. All48 retained arms exactly match high-byte-per-index output
instead, including both rows, all alignments and partial tails. Completion,
source/palette backing and guards matched. The corrected model uses this
byte mapping and per-byte threshold admission, then passes all final cold
and regular scopes above. Source width was increased to32 texels so the
widest final partial burst stays within the initialized image. No failing
verdict was accepted or hidden by retries; the original ROM/ELF, predictor,
source archive/bundle, packet and analysis remain under initial-failure/. No new binary-inspection checker or resident state was added.

Durable archive `rdp-ci8-copy-6c2790f4f1dd` contains the frozen tested ROM/ELF,
all cold and regular packets, decoded numeric observations, complete USB and
controller transcripts, source archive/bundle, build/host logs, EEPROM seed,
and a verified SHA-256 manifest. The merge worker must rebase current main,
run full cold Default and same-boot warm ALL, and refresh normal USB README
screenshots per runbook. Physical-output screenshots are optional, not gates.

[Construction and references](../rdp-ci8-copy.md)

## Rebased full suite and USB screenshots

The integration ROM at `e182674c5d311fe12d840417b2cda7df0739b846` on
`53f1045eed42a7d152c65786849d45afc635456a` had SHA-256
`6c398245004c7151c1e1cc1608197078dfdd96c161dad4bd8ea31977351b7cd9`. Cold Default and same-boot warm ALL each
completed 1,635 rows with 1,376 passes, 259 expected
skips and zero failures. All four CI8 COPY tests and the repaired VPR1 #1575 passed. The comparison by test ID found no inherited regression.

The original-console USB summary and pages 28–41
of results matched warm generation 2. The #24 timing detail matched
generation 3 from the same boot. The published 640×480 images preserve
the decoded result packets with 2× nearest-neighbor scaling. Rebuilding
the screenshot commit with the tested display revision reproduced
the capture ROM byte for byte.
