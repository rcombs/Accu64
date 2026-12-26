# Hardware test changes

The test table is the sole interface between common code and individual
test IDs. Put test-specific metadata and behavior in the owning test or
test-group file and reference it through `struct accu_test`. Do not add
separate ID lists, registries, ranges or switches to common code. See
[One registration point](docs/development.md#one-registration-point).

Read [Adding hardware tests](docs/development.md#adding-hardware-tests)
and [Add a test](docs/development.md#add-a-test) before writing or changing
a test. Score console-visible behavior in the ROM's result row. A test
whose advertised check can fail only in a host decoder is incomplete.
Keep capture comparisons and external fixture checks on the host.

Give live timing state and preloaded code verifiable placement. During
implementation, trace the path from final setup through warming, launch,
every observation, and return. Include work between polls and check that
stack, sample, and schedule accesses preserve the live cache lines. Read
SDK and other unpinned data symbols before warming, including reads hidden
in macros and inline functions. Use the
[measurement path review](docs/development.md#review-the-measurement-path)
and the shared scratch installer.

Adding or extending binary-inspection validation passes for code shape, call
graphs, symbols or timing/cache placement requires explicit human authorization.
This includes object/ELF, disassembly, call-graph, symbol-pattern and instruction-
matching checkers, whether run before linking, after linking or during
packaging. These checks are brittle and incomplete substitutes for controlling
the complete measurement path by construction.
Use copied assembly images, complete routines in dedicated fixed sections,
and inline operations or assembler macros for small helpers. General
authorization to add or repair a test does not authorize a new binary checker.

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

## Flaky tests

Tests must never be probabilistic. Every test must be guaranteed to pass
on correctly functioning original hardware in its documented supported
configuration, on every run. A high observed pass rate is not sufficient.
Do not score a mean or median across repeated trials, accept M of N
successes, use majority voting, or retry until a passing sample appears.
Repeated measurements must each satisfy their applicable checks; aggregates
may be reported for diagnostics only. Control or account for all valid
hardware phases and starting states in the fixture and its checks. If a
finding cannot yet support a guaranteed verdict, keep it observational.
Existing statistical scorers are violations to repair, not precedents or
exceptions. See [Deterministic verdicts](docs/development.md#deterministic-verdicts).

Flaky tests are prohibited. Any agent that encounters a flaky test must
diagnose and fix it as part of the current task, including tests outside
the subsystem being changed. This applies to flakes already present on
main. Keep the failing evidence and verify the repair under the conditions
that exposed the flake. A passing retry does not resolve a flaky test.
Apply the documented controller-fixture exception only when the evidence
supports that defect and a matched replay cannot reproduce the failure.
Keep the original verdict and the existing check.

When a failing packet exists, compare it with the closest passing control
and locate the earliest observed divergence before using another console
lease for unchanged repeats. Use the next run to distinguish plausible
causes of the divergence.

For a same-order shuffle replay, use the original ROM, test selection and
shuffle mode. Skip cross-build shuffle replays when the test order changes.
Verify the order before queuing a cross-build shuffle as a matched control.
See [console repeatability checks](docs/development.md#check-a-console-run).

## Original-console calibration

Before landing, rebase onto current `main`, then run the full default suite
on original hardware for the rebased candidate, even if new tests passed
scoped or standalone qualification. Investigate every failure and
unexpected skip. Compare verdicts by test ID against a passing `main`
receipt for an equivalent ROM and matching relevant setup. Reuse receipts
across changes limited to documentation, screenshots, or the displayed
Git revision when execution is equivalent. Rerun `main` only to answer a
specific question the receipt leaves open. Use the smallest matched
control that answers it and retain the evidence. Any regression on original
console blocks merging, including in tests outside the changed subsystem.
A failure adequately explained by the known controller-fixture defect
does not block qualification when a matched replay cannot reproduce it.
Record the evidence and disposition using the
[controller-fixture exception](docs/development.md#known-controller-fixture-defect).

After validation, rebuild and rerun the full suite for each ROM whose code or
build configuration changes, including changes from a rebase, applying the
same baseline rule. Reuse the existing runs for changes limited to
documentation, screenshots or the displayed Git revision.

An original console returning an out-of-range result always indicates a bug
somewhere in the test setup, including Accu64's test or calibration, the
launcher, the console hardware, or connected peripherals. Investigate even
small deviations. Check input state, region and timing phase.

During first qualification of a new timing check, its draft bounds are
provisional. The implementer may revise them from original-console evidence
after investigating valid outliers and trying to control the variance.
See [Calibrate a new timing check](docs/development.md#calibrate-a-new-timing-check).

Widen an established timing bound only after reproducing the miss on
original hardware with the pre-change code and the previous bounds.
A human maintainer can explicitly approve an exception. Without a
reproduction or that approval, identify and correct the cause of the miss.
Apply the same rule to established checks in a fixture you extend.

Emulator disagreement alone does not justify discarding an original-console
measurement. Preserve the original failure verdict for documented launcher
or fixture exceptions.

If a candidate exposes an existing test's dependence on incidental code or
data layout, diagnose and repair that test as part of qualifying the candidate,
even when it belongs to another subsystem. Confirm the cause with a matched
layout control and make the measurement path independent of unrelated layout
changes. Then requalify the repaired test and rerun the full suite on original
hardware with the existing timing bounds.

## Refresh observations during DMA

Place every automatic refresh disable inside a demonstrated quiet part
of the BANK interval. Prefer the shared refresh guard. For custom paths,
bound the actual store from a fresh BANK bracket, including setup and
cache misses, and reject a late opening before issuing it. Stopped VI and
entry alignment alone do not protect this write. Keep deliberate edge
challenges cold-only and on demand. See [refresh pauses](docs/development.md#place-the-refresh-disable).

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
