# Seeded full-width MULT qualification

Base `ea9a41a665d6eb72b3667126d636a955780fba94`, implementation `947bf96d`.
Exact qualified unselected ROM SHA-256:
`bca84886dd45ddad667c651b50c305fc4d9a5b3e4001453b2792b6bd21403a3e`.
It displays the base revision; frozen source inputs identify the implementation.
Later changes affect documentation and the displayed revision only.

Three completed qualification boots used the original NTSC N64 with Expansion
Pak, SummerCart64 direct boot, isolated EEPROM seed and standard neutral fixture.
JF:V 1 / JY:V 1 and waits 900 on all four ports were authenticated. Every lease
completed power-off and controller restoration.

| Profile | Pairs per visit | Exact checks | Regular-ROM dispatch |
| --- | ---: | ---: | --- |
| Default | 2,064 | 4,274 | 32.980 / 37.037 / 38.631 ms |
| Full | 2,000,016 | 4,000,142 | 7,430.264 / 7,423.069 ms |

Both cold scopes and all five regular-ROM profile visits passed every check.
The regular sequence was Default, existing MULT 1615, Full, existing DIV 1616,
Default, Full, Default; both controls matched. Guest execution was 10.267 ms
for Default and 7,394.018 ms for Full. Full dispatch includes overlay loading,
setup, execution, scoring and cleanup, excluding raw export. Default is below
200 ms; the complete profile is explicitly selectable with
`RUN 1681 00000001` or the controller parameter menu.

Two earlier repeat attempts stopped after host command-format errors: one
sent an explicit zero parameter, the other sent a short nonzero parameter.
The ROM requires omitted parameters for Default and eight hexadecimal digits
for a nonzero value. Both were interrupted normally and restored the console;
their transcripts, scripts and completed passing Default observations remain
in the archive. Neither attempt produced a failing hardware comparison. No
valid sample was discarded and the ROM was unchanged for the completed replay.

The Default subset covers four distributed 256-pair windows and eight operand
boundaries in each KX mode. Full covers the complete original million-pair
sequence and those boundaries in each mode. Every full-width HI and LO result
is checked using independent shift/add arithmetic; every comparison counts,
even following a mismatch. Final RNG states, exact counts, completion, KX and
restored Status all match. No digest or statistical acceptance is used. Count
is diagnostic and does not decide the functional verdict.

Host tests compare affine skip-ahead to sequential generation, shift/add to
Python's integer product and published hardware tuples, and generated seeds
to their source. The suite passes 210 tests with ten optional skips. All three
commit boundaries build and the generated index passes. The complete copied
assembly image warms after entry and contains the loop, oracle, checks, RNG
and return. No binary code-shape validator was added.

Durable archive `malformed-mult-stress-bca84886dd45` retains tested ROM/ELF,
selected profiles, all five boot transcripts, completed receipts and raw blocks,
the interrupted host attempts, frozen/committed source and bundle, seed,
build/host logs, upstream workload provenance/license and reread checksums.
The raw viewer uses the existing optical export hooks; no new optical capture
comparison was made. Full-suite qualification after rebasing and merging
remain the queue worker's gate.

[Construction, source attribution and reproduction](../mult-stress.md)
