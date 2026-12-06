# Accu64 commit structure

Order commits in a group as follows, omitting categories with no changes.

1. Build-system changes.
2. General test harness changes.
3. Changes to existing tests, grouped by hardware subsystem.
4. New tests, grouped by hardware subsystem.
5. General documentation.
6. Validation records and console screenshots.

Each commit must build on top of the commits that precede it. Keep coupled
changes together when splitting them would leave a broken build or an
incomplete change. For example, include a required test modification with its
build-system change. Adjust the order when dependencies require it. Verify the
build at each commit boundary.

Commit large generated data files, including fixtures and logs, separately
from the code that relies on them. Put newly required data before its
consumers, adjusting the category order above as needed to keep each commit
buildable and testable.

## Original-console calibration

Before landing, rebase onto current `main`, then run the full default suite
on original hardware for both `main` and the candidate's final rebased
history with the same setup. After any further rebase, rerun the full suite
for both revisions and compare again. This comparison is required even when
new tests passed scoped or standalone qualification. Compare every test by
ID. Any regression on original console blocks merging, including in tests
outside the changed subsystem.

An original console returning an out-of-range result always indicates a bug
somewhere in the test setup: in Accu64's test or calibration, the launcher,
the console hardware, or connected peripherals. A small deviation is still
a bug to investigate. Check input state, region and timing phase before
changing a range; if a valid hardware result exceeds it, the calibration
must include that result. Emulator disagreement alone does not justify
discarding an original-console measurement.
Documented launcher or fixture exceptions remain bugs, not passing results.

## Refresh observations during DMA

Do not poll RI registers inside a scored SP/RDP completion loop. A matched
original-console control that added one RI read to that loop lost SP payload
blocks and RDP completion, including with refresh enabled. Sample RI before
launch and after completion; endpoint bank parity is not an event count.
Refresh recovery on a timeout or fault still takes precedence.

## Quiet VI preparation

Blanking H_START alone did not remove inherited VI-state effects in 396.
For a quiet VI fixture, cross a field with an empty vertical window, then
stop VI after any counter-based alignment and before the scored interval.
Preserve and restore the programmed VI state. See docs/imem-cursor.md for
matched cold/displayed controls; identical register readback alone was not
sufficient evidence of identical fetch behavior.
