# PI instruction-cache publication scopes

Base `0e9c8cc0103293d569db3d52f4b64568815e7d57`, harness `6b069844`,
implementation `962ae1e3`. Exact qualified unselected ROM SHA-256:
`270d278eafc3cddc979ef6763691c7aa2c27bbe17b8742efe7ace302b9f8f57e`.
It displays the harness revision. Frozen source identifies the test;
subsequent changes affect documentation and displayed revision only.

The original NTSC N64 with Expansion Pak used SummerCart64 direct boot,
isolated EEPROM and the standard neutral fixture. Receiver JF:V 1 / JY:V 1
and waits 900 on all four ports were authenticated. All four leases,
including the retained failing fixture, completed power-off/restoration.

The corrected cold scope and all five regular/replay executions of row 2004
passed: 20 arms and 10,818 exact checks each. Four individual regular-ROM
visits measured full dispatch at 37.447, 42.673, 42.715 and 46.524 ms.
The final replay also passed. Guest execution was 14.935–14.961 ms in the
regular runs. Full dispatch includes overlay loading, setup, scoring and
cleanup, excluding raw export. The safe new row runs in Default.

Every arm checks original cached execution, stale execution after DMA, and
execution after its selected invalidation. Matching hit or same-index
invalidation exposes the new NOPs; no invalidation, wrong tag and wrong index
retain the old marker. Two instruction lines and two marker/preset pairs
all match. RAM witnesses, exact DMA cursors, PI interrupt/acknowledgement,
image/return/outer guards and restored Status/registers all pass.

The initial v1 fixture failed: the DMA advanced both cursors but left no PI
interrupt for the poll, which timed out at the unchanged 30 ms budget.
Source inspection found that the guarded runner restores the caller's
interrupt policy before invoking a test, while the SDK PI handler acknowledges
completion. V2 explicitly saves/disables/restores interrupt delivery, owning
both completion and the warmed path. The complete v1 ROM/ELF, source, failing
packet and transcript remain in the archive. No timing bound was widened.

One v2 host runner stopped after correctly receiving the requested runtime
skip, because its assertion expected SKIP rather than the protocol's SKIPPED.
That run already passed three new-row visits, existing SMC 2341 and PI 2000
controls, and loading all 1,545 active IDs into the replay list. The corrected
host assertion completed a new independent boot without changing the ROM.
The earlier transcript, script and passing observations are retained.

The required harness fix moves growing skip/replay arrays from resident BSS
into main's existing stack lifetime, allocating whole 8 KiB units. It saves
about 6 KiB in the resident fixture window without shrinking the guarded test
stack. The new test keeps all working state in packet scratch. Scoped controls
loaded all 1,545 active IDs, ran REPLAY with row 2004 intentionally skipped as
0x08000000, cleared that setting and replayed an independent schedule. ORDER
matched both schedules exactly. Boot holdouts 1350–1359, SMC 2340/2341 and
PI 2000 all matched; the intentional skip was the only skipped requested row.

Host suite: 210 tests, ten optional skips. All four commit boundaries build
and the generated source index passes. No binary code-shape validator was
added; runtime image comparisons check the hardware DMA payload and guards.
The existing optical raw viewer exports the same 1,552-byte PIP1 observations;
no new optical capture comparison was made.

Durable archive `pi-instruction-publication-270d278eafc3` retains both fixture
versions, all four boot transcripts/receipts where completed, raw/decoded
observations, runners, seed, build/host logs, upstream workload provenance,
committed source/bundle and reread checksums. Rebased full cold Default and
warm ALL qualification remain the merge worker's gate, including the common
stack-storage change and all tests outside this subsystem.

[Construction, references and packet format](../pi-instruction-publication.md)
