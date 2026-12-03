# CPU checks

The CPU suite checks three behaviors that have different failure signatures. IDs 1–2 exercise exception recovery, 10–13 check instruction-cache visibility after SP DMA, and 20–31 measure a CP0 producer-to-consumer delay. Use the stable IDs when comparing the screen, USB text, or binary report. [Result formats](results.md) · [CPU tests](../src/cpu.c)

## Breakpoint recovery

ID 1 deliberately executes `break 0`. It reports **EXPECTED** with the breakpoint exception, Cause.ExcCode 9. The SDK unwinds the exception frame and returns into the suite's recovery trampoline. ID 2 then checks that the cleanup callback wrote `AC640001`. Later tests should continue normally. [Exception handler](../src/fault.c) · [Recovery trampoline](../src/fault_entry.S)

When debugging a failure, run ID 1 followed by ID 2. If ID 1 reports a mismatch or never returns, trace exception dispatch, the saved EPC and Status, and the ERET target. If it reports a breakpoint but ID 2 fails, trace the restore path and cleanup callback. Record Cause and EPC together. The report includes BadVAddr, whose meaning depends on the exception class. [Result formats](results.md#binary-pages-and-screen-grid)

## Instruction cache after SP DMA

Each arm writes a two-instruction function into a private aligned cache line, writes back the data cache, and calls the function through KSEG0 to warm the instruction cache. The function returns 42. An eight-byte SP-to-RDRAM DMA updates the return delay slot so the same function returns 43 when fetched from memory. The test verifies the new instruction through the uncached alias before executing one `CACHE` operation and calling the cached function again. [Fixture setup and controls](../src/cpu.c)

| ID | Operation after DMA | Expected return |
| --- | --- | --- |
| 10 | Hit Invalidate I with a different index and tag | 42 |
| 11 | Hit Invalidate I with the same index and a different tag | 42 |
| 12 | Index Invalidate I with the same index and a different tag | 43 |
| 13 | Hit Invalidate I with the matching index and tag | 43 |

ID 11 isolates the tag comparison by holding the index constant. If 10 passes and 11 fetches 43, check whether Hit Invalidate invalidates a line solely by index. If 12 still returns 42 and 13 returns 43, check whether Index Invalidate is requiring a tag match. If both stale arms return 43, check the warmed cache line and whether the DMA path invalidates it before the `CACHE` instruction. If both fresh arms remain stale, compare the next interpreter fetch or recompiled block with the verified backing word. [Cache cases](../src/cpu.c)

A setup mismatch can report the initial return value or the backing instruction. The backing check expects `2402002B`. Skip reason 1 means the SP was active or DMA failed to become idle before the test. Reason 2 means the test's own DMA exceeded the polling bound. Check SP DMA completion before diagnosing a cache mismatch. [Setup guards](../src/cpu.c)

The earlier physical fixture `pif-icache-chip-n64-01` independently observed all four terminal returns, including the same-index, wrong-tag Hit Invalidate. Its guest SHA-256 is `278bcc0878511448d51170151c20d1f62120bf9413b58ffd2027210b07b6b560`, and its raw result packet SHA-256 is `d225bda1694f2954764913d92267151f5eca993e7187d99239a371b898063bda`. Accu64 recreates the test at its own private address. [Coverage and provenance](coverage.md)

## CP0 read-use timing

The timed assembly holds the instruction count constant. Each of 64 repetitions contains a producer, a consuming OR, and a NOP. The adjacent arm consumes the register on the next instruction. The spaced arm moves the NOP between producer and consumer. An ordinary integer producer controls for instruction rate. Each minimum or maximum is taken over 32 samples of the warmed body with CPU interrupts masked. The values are elapsed CP0 Count ticks between in-guest reads. [Timed assembly](../src/cpu_programs.S) · [Sampling wrapper](../src/cpu.c)

| Minimum and maximum IDs | Producer and use | Observed N64 range |
| --- | --- | --- |
| 20–21 | Integer, adjacent | 97–98 Count |
| 22–23 | Integer, spaced | 97–98 Count |
| 24–25 | `MFC0 PRId`, adjacent | 129–130 Count |
| 26–27 | `MFC0 PRId`, spaced | 97–98 Count |
| 28–29 | `MFC0 Count`, adjacent | 129–130 Count |
| 30–31 | `MFC0 Count`, spaced | 97–98 Count |

If an adjacent CP0 arm is fast while its spaced arm and the integer controls agree, trace readiness of the GPR destination at the dependent OR. If only one CP0 source differs, compare its read path with the other source. If the integer arms also move, compare Count cadence, instruction issue, and cache state before changing the CP0 timing model. An outlying maximum is a reason to inspect the run and its execution settings before changing a band. [Timed assembly](../src/cpu_programs.S)

The bands come from 32 samples per arm of `count-read-cost-n64-01`. The endpoints of the adjacent CP0 bands are 32 Count above the matching spaced bands over 64 dependent uses. The fixture constrains these warm instruction sequences. Its guest SHA-256 is `7009b4a5d0ff30b42b433b07bc753cbc4698fe8e466027f5e8fc073ec9112c45`, and its raw packet SHA-256 is `c641a9e7b18e46ba90299deab8f9f659845e66dac4316df1181d42205ee29a3a`. Include the ROM hash, execution engine and mode, and the full set of related rows when reporting a discrepancy. [Coverage and provenance](coverage.md)
