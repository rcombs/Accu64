# SP IMEM self-test

Rows 2900–2902 use the CPU port at `0xA4080004` while the RSP is
halted. See [N64brew, SP_IBIST](https://n64brew.dev/wiki/Reality_Signal_Processor/Interface?oldid=5955#IMEM_BIST)
and [Snapper64](https://github.com/HailToDodongo/snapper64/blob/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests/RSPTestMode.cpp).
These are destructive tests of IMEM. Cleanup waits out any pending
operation, forces a successful GO with CLEAR, clears status and restores
both banks. Every restored word is checked. No RSP program runs during BIST.

* **2900** writes commands 0–7 from idle. Fields 0–3 record immediate
  readback, settled result, immediate clear and delayed clear. Commands
  0–3 get a zero write, 4–7 get CLEAR. CHECK wins over GO. Zero preserves
  DONE. Clearing a failed CHECK with bit 2 briefly reads zero, then
  `0x7c` returns. An emulator treating CLEAR as an unconditional reset
  will miss this.
* **2901** runs CHECK, GO, GO→GO, GO→CHECK, CHECK→CHECK and CHECK→GO.
  A second command arrives about 4608 Count into the zero phase.
  Repeating the selector keeps the original deadline. Changing it
  restarts the short test in **both** directions at this cut. In
  particular CHECK→GO reads back 2, then completes with `0x7e`.
  This result need not generalize to switches later in the test.
  Fields 0–2 hold selector and final status. Fields 10–18 are the
  initial Count, readback, Count after read, corresponding three
  replacement values (Count, Count after read, readback), last busy
  poll opening, first done poll closing and final status.
  The warmed image uses only registers through the last timestamp.
  At 3 Count per 4 RCP clocks the expected time is 24576 or 184320
  Count. The row reports the upper measured duration bound and allows
  the predicted value plus the measured command and poll uncertainty.
  Equivalently the predicted duration must lie inside the measured
  interval. The timer cannot isolate the exact acceptance cycle.
* **2902** alternates CHECK and GO with reads alone and then intervening
  CPU and DMA writes. During the zero pass, fields 0–19 cover distant
  IMEM reads, DMA completion, elapsed Count and a guarded DMA export.
  During the pattern phase, fields 20–23 record live and terminal
  status, DMA completion and bus variation. CHECK already shows FAIL
  before DONE. Fields 32–95 and 160–191 retain CPU and DMA words.
  Checks start at 96 and 192 for mirrored halfwords and legal patterns,
  then 224 for equal words per DMA beat. The 16-beat burst spans
  multiple steps even if individual CPU reads alias one phase. The
  test does not require observing every pattern. Fields 256–1279 and
  1280–2303 require all ones in IMEM and unchanged DMEM.

Use `python3 tools/decode_word_checks.py capture.bin --arm 0` with a RAW
packet, USB text or a scope mailbox. WCK1 contains four big-endian words
(magic, version, ID, record count), a 64-byte semantic log, then records
of four words (arm and field packed as two halfwords, actual, expected,
mask). Zero mask retains diagnostic data. Exact mismatches appear in the
ROM verdict and semantic log. The timing verdict is in the result row.
