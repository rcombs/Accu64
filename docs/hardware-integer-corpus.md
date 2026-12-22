# Independent hardware integer corpus

Rows 1675–1680 use numeric reference results from
[Thar0's N64-CPU-Tests at fca9f406](https://github.com/Thar0/N64-CPU-Tests/tree/fca9f40600f3bad680235b55d5a6ada486094418).
The upstream README identifies its final memory images as results generated
on original hardware. Accu64 imports selected numeric inputs and outputs
unchanged, then runs independently encoded instructions in its shared semantic
scratch image. No arithmetic model supplies these expected answers.

| Default row | Families | Cases |
| --- | --- | --- |
| 1675 | ADDU, LUI, SLLV/SRLV/SRAV, DSLLV/DSRLV/DSRAV | 1,024 |
| 1676 | MULT/MULTU/DIV/DIVU and their doubleword forms | 512 |
| 1677 | SLL/SRL/SRA | 1,152 |
| 1678 | DSLL/DSRL/DSRA | 1,152 |
| 1679 | DSLL32/DSRL32/DSRA32 | 1,152 |
| 1680 | LWL/LWR/LDL/LDR | 384 |

The register families select 32 source records each and exercise separate,
aliased and zero destinations. LUI uses the same four destination locations.
Multiply/divide selects 64 records per operation and checks both full-width
HI/LO results. Fixed shifts select 32 records per operation and four encoded
fields per record: 0, 1, 31 and a rotating interior field. Thus every encoded
field appears in each family; upper forms add 32 to the reported amount.
Each fixed result uses separate, source-aliased and zero destinations.
Merge loads select 16 records per operation and every byte offset. Deterministic
first/last, spread and seeded record indices are retained in the provenance.
These are curated reference cases, not the complete upstream sweeps.

Normal and branch-slot execution vary with the source record, operand and
destination form. Every case checks the four guest GPRs, HI/LO, normal return
and absence of traps. Merge cases also check every backing/guard word.
Noncanonical inputs deliberately check VR4300 behavior beyond portable MIPS
source assumptions. The [VR4300 manual, chapter 16](https://hack64.net/docs/VR43XX.pdf)
describes the instruction families; Appendix D has no applicable integer
restriction. Existing flow cases cover linking, so the separate upstream
link program is not included in this numeric corpus.

The source files have a documented header and paired numeric memory sections.
The importer treats instruction chunks as opaque. It verifies the pinned
file identity and memory-section bounds, then reads these data records:

| Numeric family | Original memory record |
| --- | --- |
| ADDU, variable shifts | Two inputs, result |
| LUI | Immediate, unused zero, result |
| Multiply/divide | Two inputs, **LO, HI**; normalized to named HI/LO fields |
| Fixed shifts | Input, results for all 32 encoded fields |
| Word merges | Initial GPR, memory word in a doubleword's low half, four results, reserved fields |
| Doubleword merges | Initial GPR, memory doubleword, eight results, reserved fields |

Full 64-bit values are retained. This matters for word HI/LO sign extension,
noncanonical shift inputs and partial LWR results that preserve the source's
upper bits. Original numeric input fields remain unchanged in the final image;
reserved fields remain zero. Expected results are never recalculated or
rewritten to accommodate a different implementation.

Source Git blobs, SHA-256 hashes, record counts and selected indices are in
[`hardware_integer_sources.json`](../tools/data/hardware_integer_sources.json)
and [`hardware_integer_provenance.json`](../tools/data/hardware_integer_provenance.json).
Given an unchanged checkout at the pinned revision, reproduce the fixtures:

```sh
python3 tools/import_hardware_integer_corpus.py --source-dir ../N64-CPU-Tests --check
```

`RAW 1675` through `RAW 1680` and the optical raw viewer export HGC1. A
32-byte header and 64-byte semantic verdict precede 208-byte samples, each
containing source family/record, operand, destination/context, instruction,
inputs/reference values, every guest GPR, HI/LO, memory guards and trap frame.
Decode with `python3 tools/check_hardware_integer_corpus.py raw.bin --check`.

The imported data is by **Thar0**, licensed under
[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/); the full
[upstream license](../LICENSES/Thar0-N64-CPU-Tests.txt) is retained. Changes
are selection, numeric layout normalization and named HI/LO ordering; the
reference numeric values are unchanged. The generated data carries this
license and attribution. The original importer and test glue use Accu64's
MIT license.
