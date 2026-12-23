# LoadTLUT packing qualification

Original NTSC N64 with Expansion Pak and SC64 direct boot. Each independent
cold scope used the shared console queue, the standard ≥5.02-second off
interval, neutral four-port receiver (`JF:V 1`, `JY:V 1`,
`JY:STATE 900 900 900 900`) and isolated EEPROM seed
`7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c`.
Every lease includes power-off and controller restoration.

The branch starts at main `2492debf1a0a66bf17316596db65bf38a8fdee63`. The qualified unselected ROM SHA-256 is
`8be88789d64c5a92cd0fdc88f312aefcdd5ae926851aa0b5fae2d8d76ee0324d`. Its consumer and numeric include match the submitted files exactly;
subsequent commits change documentation and the displayed Git revision.
The standard ROM configuration and pinned RDKdb6698d2, GCC16.2.0,
binutils2.45 and Newlib4.4.0 are unchanged. Every commit boundary builds.

| Default ID | Arms | Checks | Cold guest ms | Regular dispatch ms |
|---|---:|---:|---:|---|
| 2800 | 12 | 31,914 | 70.412 | 124.838, 101.619 |
| 2801 | 12 | 31,914 | 70.510 | 101.115, 109.724 |
| 2802 | 8 | 21,278 | 51.928 | 82.973, 110.680 |

All three final independent cold scopes and six regular visits pass every
check. One visit to all new rows covers32 arms and85,106 checks. The regular
sequence is2800,2801,2802, controls2600,2655,1100,2004, then2802,2801,2800.
Every control passes. Full dispatch spans82.973–124.838ms including overlay
load, setup, all five command submissions, full-frame/source/guard grading,
and restoration; raw export follows the measured interval. All rows run in
Default with no parameter. There are no calibrated timing bands.

The initial image is retained, including its failing boundary cold capture
and a regular visit that had already been queued before the failure was
available. Both exhibit the same earliest divergence: source8/S=4 writes one
additional four-halfword group at TMEM byte0x900. The original reference
rounded only the pixel count; the corrected model accounts for source
endpoint sectors. The extra write equals source bytes132/133, not stale
TMEM. Source16/S=4, source32/S=4 and wrapping controls matched exactly.

The initial fixture also tried odd image pointers beyond the requested
upstream profiles. The first odd-pointer arm corrupted the dump; the next
stalled at DPstatus0xf0. Those pointers violate Programming Manual13.11's
8-byte image-pointer alignment requirement. Final cases replace them with
aligned offsets8/16/24 and enforce alignment before submission. No verdict
is claimed for illegal pointers. This corrects setup by construction rather
than accepting those observations or retrying them. All original failed
packets, commands, complete USB/controller logs and the original predictor
are retained. The final image is independently qualified above.

All4KiB of TMEM, destination guards, seed/source backing and guards,
completion/cursor/IRQ paths, and ownership restoration are graded in-ROM.
Host tests pass259 cases (15 optional skips); reference reproduction,
index and whitespace checks pass. No binary-inspection checker was added.

Durable archive `rdp-tlut-load-8be88789d64c` holds both frozen images, all
successful and failing scopes, regular sequences, decoded footprints,
source archive/bundle, build/host logs, EEPROM seed and a verified SHA-256
manifest. The merge worker must rebase onto latest main, run full cold
Default and same-boot warm ALL, and refresh normal USB README screenshots
per the landing runbook. Optional physical output captures are not gates.

[Construction and references](../rdp-tlut-load.md)

## Rebased full suite and USB screenshots

The integration ROM at `162d58ed12528c99a323ae46a65050a1b25f7f23` on
`d9ff9a286861589bb46560dbcbc2f53d6f834aab` had SHA-256
`2ab0089cd235d45d501af24bee219e1575e50d15ffec891430b6e9a8a4ae8546`. Cold Default and same-boot warm ALL each
completed 1,628 rows with 1,369 passes, 259 expected
skips and zero failures. All three LoadTLUT rows and the extended RGC1 row passed. The comparison by test ID found no inherited regression.

The original-console USB summary and pages 28–41
of results matched warm generation 2. The #24 timing detail matched
generation 3 from the same boot. The published 640×480 images preserve
the decoded result packets with 2× nearest-neighbor scaling. Rebuilding
the screenshot commit with the tested display revision reproduced
the capture ROM byte for byte.
