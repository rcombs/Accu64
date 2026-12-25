# Terminal-readable USB captures

Implementation tested: `a2379a11ff8027748e27eefb91fbc0cd76367b96`.
Standard ROM SHA-256:
`da7869ee477b4f45a461d81236a138a2098aa7b1a5f2fdc1fa80d7e5bc645560`.
Cold 1809 selection SHA-256:
`ab234f55328d7a691061251c90918563c2049dbfb8e2bed873399c0313d68267`.

USB and ISViewer diagnostics now carry retained packets as framed ASCII
hex, including RAW replies, cold mailboxes and failure/archive exports.
The measurement paths and raw optical packet layouts are unchanged. The
multiplier's owning overlay also emits readable inputs, actual results
and exact expectations for all 1,068 arms. No binary-inspection pass was
added. [Protocol and extraction](../results.md#usb-raw-captures).

Original-console scopes used NTSC, PRId `00000B22`, 8 MiB, direct boot,
four neutral controller replies and an isolated standard EEPROM seed.
One cold scope and a separate six-visit warm qualification passed:

| Visit | Outcome | Checks | Guest time | Complete dispatch |
| --- | --- | ---: | ---: | ---: |
| Cold 1809 | MATCH | 5,350 | 88.596 ms | — |
| Warm 1809, first | MATCH | 5,350 | 88.118 ms | 129.462 ms |
| Warm 1800 | MATCH | — | — | 40.823 ms |
| Warm 1808 | MATCH_EXPECTED | — | — | 28.866 ms |
| Warm 1615 | MATCH | — | — | 31.865 ms |
| Warm 1801 | MATCH | — | — | 42.509 ms |
| Warm 1809, last | MATCH | 5,350 | 88.140 ms | 116.438 ms |

Every multiplier visit had zero failed checks and zero model mismatches.
Dispatch includes overlay loading through the test-end marker; diagnostic
formatting and transmission occur afterward. Both warm RUN reports contained
all 1,068 readable arm lines, with every LO, HI, expectation, FCSR and exception
count matching the recovered packet. TRACE replay reproduced those lines
exactly without another hardware measurement.

Both complete deployer logs contain ASCII text only, with no binary output
attachments or NUL padding. The cold text frame reconstructs the exact
mailbox, including its payload checksum. The standalone extractor and
multiplier checker accept the complete unmodified logs. The shared scope
reader was updated to accept text frames while retaining legacy binary-reply
support for older ROMs.

All 408 host tests completed successfully; 42 optical tests skipped because
their optional Pillow, NumPy or zxing dependencies were absent. Native C
tests exercise the actual text encoder and multiplier reporter. They cover
both CPU expectations, archived and incomplete captures, every byte value,
empty and partial chunks, packets over 64 KiB, CRLF logs, multiple frames,
lost/duplicated/corrupt lines, offset/length/CRC validation and preservation
of an earlier invalid frame even when a later frame passes. The ROM build
and generated test index check pass at each code commit boundary.

The independently supplied revision-1.0 packet remains the exact original
input: all 1,068 arms and 5,350 checks pass the corrected model, including
414 individually predicted nonstandard products. Its qualification is
[recorded separately](cop1-multiply.md).

## Rebased full suite and USB screenshots

The combined multiplier, USB text, PRD1 and PRF1 changes were tested at
`5fe9eb68a38064d0153bb6408917f3e417253dd6` with ROM SHA-256
`92024ab4dbc306e4acd7a6b0e625832a38b6b26cfba2f51af72d1f7b35d0496f`.
The original NTSC N64 used direct SummerCart64 boot, a revision-2.2
CPU, 8 MiB of RAM, four neutral controller replies and an isolated
4 Kbit EEPROM seed. Cold Default and same-boot warm ALL each reported
1,458 passes and 260 expected skips across 1,718 rows. Comparing both
reports by test ID against the passing main receipt found no regressions.
The host suite ran 410 tests with four optional optical skips.

The same boot supplied the summary and Hue pages 84–97 from
generation 2 and #24 timing detail from generation 3. All three
native 320×240 framebuffers and their 640×480 copies decoded to the
same checksummed packets, which matched the respective USB reports.
The native captures, ROM and transcripts are in the TAS-Mini
qualification archive. Rebuilding this documentation commit with the
tested build label produced the same ROM byte for byte.
