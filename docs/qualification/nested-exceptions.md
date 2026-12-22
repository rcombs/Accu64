# ERET and nested synchronous exceptions

Implementation `4bfa1180` adds Default rows 2326 and 2327 on base
`f39f82d3c7b98b59a1ba036a123f90fef49720ed`. The console-tested ROM has SHA-256
`17a46567aa28c985f58f48133c5b9ba6cf33d7e6cca8a04cbfb1ba879781ad69`.
It was built before the implementation commit and displays the base revision;
the archive retains its exact source inputs. Later commits change documentation
and the displayed revision only.

The original NTSC N64 with Expansion Pak used SummerCart64 direct boot,
the standard neutral controller fixture, JF:V 1 / JY:V 1 receiver with waits
900 on all four ports, and an isolated EEPROM seed. Each of three boots
used the shared scope runner and its own console lease, authenticated boot
flags and receiver state, and completed power-off and controller restoration.

| ID | Cold scope | Checks on every visit | Regular-ROM dispatch, two visits |
| --- | --- | --- | --- |
| 2326 | All 16 ERET arms pass | 106 | 24.304 / 26.178 ms |
| 2327 | All 40 nested exception arms pass | 370 | 32.278 / 33.238 ms |

The third boot used the unselected ROM and ran
2326, 2327, 2303, 2320, 2322, 2327, 2326. All seven rows matched.
Both new rows retained every NEC1 observation on both visits; the two
independent cold scopes also retained every arm. No failing arm was discarded.
Dispatch includes overlay loading, setup, execution, grading and cleanup;
it excludes raw export. These measurements establish Default eligibility,
not a new ROM timing bound. The functional verdict uses exact per-arm checks
of the destination marker, EXL, guest link, and exception frame, plus shared
restoration checks. No binary code-shape validation pass was added.

The build and generated source index pass at each commit boundary. The host
suite passes 198 tests with ten optional skips. Full-suite cold Default and
warm ALL qualification remain the merge queue worker's gate.

Durable evidence: `cpu-nested-exceptions-17a46567aa28` in the shared validation
runs directory. It contains the tested ROM and ELF, selected ROMs, frozen
sources and source diff, complete scope transcripts, mailboxes, raw packets,
decoded arm observations, repeat runner, build/host logs, source bundle and
checksums. The [test description](../instruction-semantics.md#exception-return-and-nested-synchronous-faults)
documents the manual's ERET programming restriction and the silicon behavior
these tests intentionally exercise.
