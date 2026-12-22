# CACHE issue and TagLo-use costs

Implementation `d12b4ae5` on base
`d67c5a82ed5a8724e084322a23307184785c03c2` adds Default rows 1668–1669.
The qualified unselected ROM has SHA-256
`cadd683a467cdb1822411523bc4797178a8eead601ca9096b5c9a7e1156d4980`;
the archive records its exact frozen inputs.
It displays the base revision because it was built before the implementation
commit. Later commits change documentation and the displayed revision only.

The original NTSC N64 with Expansion Pak used SummerCart64 direct boot,
the neutral fixture, an isolated EEPROM seed, and authenticated JF:V 1 /
JY:V 1 receiver with waits 900 on all ports. Two independent cold scopes and
a third regular-ROM boot completed normal cleanup in separate console leases.

| ID | Samples per visit | Regular-ROM complete dispatch, two visits |
| --- | --- | --- |
| 1668 | 180 | 74.603 / 76.932 ms |
| 1669 | 144 | 64.422 / 55.956 ms |

Every functional and timing check passed in both cold scopes and both visits
to each row. The regular-ROM sequence was 1668,1669,2423,2502,1669,1668;
all six rows reported TIMING_MATCH. Its four new-row visits retain complete
raw packets. Dispatch includes loading, setup, execution, grading and cleanup,
and excludes raw export. The two new cases together remain below 142 ms
using the sum of their maximum observed dispatches.

The copied image prefills its entire cached path after entry. A fresh Count
anchor and six relative phases, both traversal orders, same-PC NOP controls,
independent indices and separate producer/use schedules qualify each result.
VI crosses an empty field then stops; other memory requesters are idle and
refresh remains enabled. All timed operands are resident or deliberately
invalid without dirty victims. Tags, backing words, consumed TagLo values,
the phase scaffold and completed return are independently checked in ROM.

The 64-slot sham is exactly 65 CPU clocks. D/I Index Load Tag issue costs
are 6/7 clocks, matching dirty CDE costs 5, invalid I Hit Writeback costs 6,
and invalid-line CDE allocation costs 7. Thus 32/64 operations give brackets
225/385, 257/449, 193/321 and 225/385 respectively; 1/2 allocations give
71/77. TagLo producer/use schedules with 1, 2 and 4 independent slots give
70 clocks for D and 71 for I, against a 65-clock sham. Every individual
observation equals its prediction, without an aggregate acceptance rule.
The shortest legal TagLo read constrains the full producer/use path; these
measurements do not resolve availability earlier than that schedule.

## Retained exploratory scope

The original issue-cost ROM
`e89bc5b7672f9aa5867c6419c29f6da9aed724406c0e29fd5499d255c2c1a2ca`
retains its source and failing scope in the archive. Its backing words were
initialized once, so reciprocal visits inherited zeros written by the CDE
preparation and failed BAD_VALUE. It also predicted 7 clocks for matching
CDE; all 24 active matching-CDE observations instead showed a 5-clock issue
cost. Those CDE arms had valid functional controls. The corrected image
resets backing per arm and adds independently clean-then-invalid allocation
controls. Fresh qualification confirms both exact costs on every phase.
The decoder retains support for the original version-1 packet. No existing
timing interval was widened and no binary code-shape checker was added.

Every commit boundary builds, the generated index passes, and the host suite
passes 198 tests with ten optional skips. The durable shared archive
`cache-operation-costs-cadd683a467c` retains both ROM versions, ELF, source inputs and bundle,
selected ROMs, complete transcripts/receipts, raw and decoded observations,
repeat runner, build/host logs and reread checksums. Full-suite cold Default
and warm ALL qualification remain the merge worker's gate.

[Construction and processor references](../instruction-semantics.md#serialized-cache-issue-and-taglo-availability)
