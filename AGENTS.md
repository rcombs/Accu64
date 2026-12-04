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

## Original-console calibration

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
