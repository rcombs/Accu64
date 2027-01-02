# CPU and DMA memory-map probes

[Memory-map qualification](qualification/memory-map.md)

The CPU probes use aligned 32-bit accesses through the uncached KSEG1
alias. Rows 1240, 1241, and 1254–1257 score preservation of documented
read-only registers. The other probes cover addresses
whose response may depend on address decoding, bus history, the installed
RDRAM, or the cartridge.

| ID | Access | Check or observation |
|---|---|---|
| 1240 | Write `DPC_CLOCK` | With the command cursor parked by the guarded FullSync, each store uses a tag far from the live 24-bit count. The counter must advance within the CPU Count bracket for that read/write/read sequence, rounded up to RCP cycles. |
| 1241 | Write complementary words to `MI_VERSION`, `SP_DMA_FULL`, and `SP_DMA_BUSY` | The SP must be halted with DMA idle. Each readback and SP status must stay unchanged. |
| 1242 | Read SI offset `0x08`, three write-only AI register addresses, and the first word past PIF RAM | Read each target immediately after loading each of two complementary words from installed RAM. Score zero for each target sample. Repeat with an installed-RAM control. |
| 1243 | Write the unused RCP block at `0xA4900020` | Require a synchronized store to complete and leave the installed-RAM sentinel intact. |
| 1244 | Read defined RDRAM register offsets `0xA3F00000`–`0xA3F00024` | Read every aligned word in the first addressed device's defined range. |
| 1245 | Read reserved RDRAM register offsets `0xA3F00028`–`0xA3F0003C` | Read every aligned word in the rest of the first 64-byte register window. |
| 1246 | Write reserved RDRAM register offsets `0xA3F00028`–`0xA3F0003C` | Compare two no-write readings of the defined configuration, then store a tag and compare again. Score the installed-RAM sentinel and the configuration with the `MODE` drive-current code and refresh row counter excluded. |
| 1247 | Read CPU address above installed RDRAM | Read the corresponding address above the reported 4 or 8 MiB capacity after loading a tagged word from the matching installed scratch address. |
| 1248 | Write CPU address above installed RDRAM | Store a different tagged word to the high address, synchronize, and require the matching installed scratch word to remain intact. |
| 1249 | SP DMEM-to-RDRAM DMA above 8 MiB | A matched eight-byte DMA to installed scratch must copy both words. Require the high-address transfer to complete with the low-RAM alias intact. Record DMA status and its cursor. |
| 1250 | PI cart-ROM-to-RDRAM DMA above 8 MiB | A matched 64-byte transfer to installed scratch must copy all 16 words. Require the high-address transfer to complete without PI error or changes at the low-RAM alias. |
| 1251 | SI PIF-to-RDRAM DMA above 8 MiB | An empty Joybus packet and matched transfer to installed scratch establish the control. The high-address arm stalled on the console. A returning probe reports a difference and records DMA, interrupt and alias state. |
| 1252–1253 | Read or write RDRAM register offsets `0xA3F7FC00`–`0xA3F7FC3C` | Sweep the first 16 word offsets at device selector 511, which is outside the ordinary installed selectors and below the broadcast window. The write sweep checks the same RAM sentinel as 1246. |
| 1254 | Write `DPC_CURRENT` | The command cursor must retain its value after FullSync. |
| 1255 | Write `DPC_BUFBUSY` | The command buffer busy counter must retain its value after FullSync. |
| 1256 | Write `DPC_PIPEBUSY` | The pipe busy counter must retain its value after FullSync. |
| 1257 | Write `DPC_TMEM` | The TMEM load counter must retain its value after FullSync. |
| 1258 | Read the unused RCP block at `0xA4900020` | The hardware run stalled. A returning load reports `DIFFERENT` and records the value. |
| 1259 | Read four PI cartridge addresses in the 64DD register and IPL windows | On a setup with no drive and a cartridge that leaves these addresses undriven, both reads at each address must echo the low 16 address bits in both halfwords. Read the mapped ROM header before and after as a control. |
| 1260 | Access installed RDRAM with byte, halfword, word and doubleword instructions | Check byte lanes, adjacent data and the full 64-bit pair. |
| 1261 | Read and write SP DMEM and IMEM mirrors | Exercise each documented mirror bit and their combination in both directions against a tagged canonical word. |
| 1262 | Access SP DMEM with byte, halfword and doubleword stores | Check the full shifted word from smaller stores and the upper word from a doubleword store. Check byte and halfword reads separately. |
| 1263 | Read register mirrors in the SP, DPC, MI, VI, AI, PI, RI and SI blocks | Compare canonical and alias values. For AI status the score uses the documented DMA flags. With scanout parked, write a VI origin alias, check canonical readback and restore the origin. |
| 1264 | Read cartridge ROM at halfword offsets 0 and 2 | Check each against two word controls. The offset-2 read must yield the high half of the following word. |
| 4167 | Read each cartridge ROM lane and merge two partial-word forms | Check the signed and unsigned result, retained GPR bytes, and the drained PI cart-address cursor against the [original-console matrix](qualification/memory-map.md#pi-cpu-rom-read-starting-halfword). |
| 1265 | Access PIF RAM with byte, halfword and doubleword stores | Seed and drain each word write before each arm. Check offset-2 reads against the low part of the addressed word. Check the first word after each store and preservation of the adjacent word. |
| 1266 | Issue back-to-back posted SI writes | Witness SI I/O busy, read back the first write, and verify that the second PIF word was preserved. [ID 559](si.md#direct-pif-write-completion-ownership) follows the pair through WR64B and checks for a late duplicate IRQ. |
| 1267 | Issue back-to-back posted PI writes in the unused high PI range | Stretch Domain 1 timings. Check which store's latch a busy ROM read exposes, witness the error from the second store, and check recovery and ROM readback after drain. |
| 1268 | Load a word from the unused SP aperture at `0xA40C0020` | A returning load is a difference. |
| 1269–1271 | Uncached doubleword read of MI, PIF RAM, or cartridge ROM | The RCP does not supply the second word. A returning load is a difference. |
| 1272–1274 | Cached word load of an MI register, PIF RAM, or cartridge ROM | A returning cache fill is a difference. |
| 1275 | Uncached load at physical `0x80000020` through XKPHYS | A returning load in the external SysAD area is a difference. |
| 1276 | Read unused PI address space below and above the KSEG1 limit | Probe physical `0x1FD00124` through KSEG1 and `0x20000124` through XKPHYS. Report each response and echo match. |
| 1277 | Read and write a private RDRAM word through KUSEG, KSSEG and KSEG3 | Temporarily install an uncached TLB entry for each segment, check the mapping in both directions and restore the entry and CP0 state. |
| 1278–1279 | Access RDRAM `DEVICE_TYPE` through the broadcast window | A tagged broadcast write must preserve the first device's read-only type. The broadcast read's response remains an observation. |
| 1280 | Read the SP IMEM BIST and RDP span control registers | Record the dormant register values without starting diagnostics. |
| 1281 | Load a cached RDRAM device register | Invalidate the cache line, enable MI register mode, and require the fill to return the same device type as the uncached control. |
| 1282 | Store a word into the unused SP aperture | Require the synchronized store to complete and preserve seeded words at the corresponding DMEM and IMEM offsets. |
| 1283 | Store to physical `0x80000020` through XKPHYS | Record whether a synchronized store completes and whether the installed-RAM sentinel survives. |
| 1284 | Issue posted PI byte, halfword and doubleword stores | Sample the PI latch while I/O is busy. The two smaller stores expose the shifted source word, and the doubleword store exposes its high word. |
| 1285 | Read the PI save-memory window at `0xA8000124` | Record two reads and whether both echo the address. Installed save hardware can respond. |
| 1286 | Read the first and last words of PIF boot ROM after startup | Require two zero reads at each address after the normal boot lockout. |
| 1287–1288 | Program PI DMA cartridge address `0x04000000` in both directions | Check a cartridge-ROM read control, then test whether the PI transfer can access CPU-visible SP DMEM at that numeric address. Preserve and restore the two tagged DMEM words. |
| 2524 | Time an uncached RDRAM load following a guarded PI DMA offer | Compare the #1288 sink, a read-only cartridge-ROM source, and a no-DMA sham at the same instruction addresses. Observe raw MI.PI in separate visits. |
| 1289–1290 | Program SI DMA PIF address `0x1FC00000` in both directions | Use a completed PIF RAM transfer as a control. Compare the RAM and PIF RAM contents and record completion and interrupt state at the PIF ROM address. |
| 1291 | Store to post-lockout PIF ROM | Compare the addressed and adjacent ROM words and the first PIF RAM word after the posted store drains. |
| 1292 | Store to a reserved cartridge ROM word | Require zero readback at `0x10100F00` after the store. If the cartridge accepts the store, restore the initial word and report a difference. Check the adjacent word and ROM header. |
| 1293–1294 | Sweep the rest of the first 1 KiB RDRAM register aperture | Read all word offsets `0x40`–`0x3FC`. Write only the six reserved slots in each 64-byte block, with a zero-read preflight and register and RAM sentinels. |
| 1295 | Broadcast writes to the RDRAM refresh-row register | On identified NEC devices, [gate the pause inside a fresh BANK interval](development.md#place-the-refresh-disable), drive one row bit both ways through the broadcast window, read each device separately, and restore the saved row words before re-enabling refresh. |
| 1296–1297 | Read or write farther into unpopulated RDRAM | Sample offsets in the 16, 32 and 56 MiB regions that would hit the same installed scratch word if the address wrapped at 8 MiB. Record load responses and require stores to preserve the scratch word. |
| 1298 | Aligned uncached doubleword load from canonical SP IMEM at `0xA4001240` | With the RSP halted and DMA idle, publish the armed marker and attempt LD. A return or recoverable exception is a difference. |
| 1299 | SYSCALL at the shared CPU instruction slot | Require the guarded general exception to report ExcCode 8, BD clear, and EPC at the access slot. Verify a returning IMEM LW and RDRAM LD first. |
| 1300 | Aligned uncached doubleword load from canonical SP DMEM at `0xA4000240` | Verify a returning DMEM LW and RDRAM LD with the RSP halted and DMA idle. Publish the armed marker and attempt the DMEM LD. |

The DPC checks also verify START, END, STATUS and the acknowledged
DP interrupt. Row 1242 reads SI offset `0x08`, `AI_CONTROL`,
`AI_DACRATE`, `AI_BITRATE`, and `0xBFC00800`. An observed value
can come from register decoding or a responding device. Comparison
between the two seed patterns helps distinguish those responses from
retained bus data. The RDRAM register tests set MI RDRAM-register mode
for each access and restore the caller's mode immediately. The defined
and reserved sweeps cover the first 64 bytes of the addressed window.
[SGI RSP Programmer's Guide](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=92) ·
[NEC RDRAM register definition](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

## Run the manual probes

Startup, `ALL`, `FAST`, and `SHUFFLE` run rows 1240–1250,
1252–1257, 1260–1267, 1276–1288, 1291–1293, and 1296–1297.
They skip 1251, 1258–1259, 1268–1275, 1289–1290,
1294–1295, and 1298–1300 with reason
`0x00040000`. To run one
individually, select it and press A or send `RUN <id>`.
A bus access that never completes can stop the CPU before exception
recovery runs. Run these probes after collecting the rest of the report
and power-cycle after a hang. For stall probes, a hang appears as an
attempt marker without a subsequent report. The ROM reports a failure
if an expected stall returns or raises a recoverable exception.

For open-bus reads and RDRAM register sweeps, use
`RUN <id> <8-digit hex address>` to select one address in that row's set.
`RUN 1242 A4500008` probes just `AI_CONTROL`, and `RUN 1245 A3F0002C`
reads the second reserved word. USB and ISViewer emit `MEMMAPTRY` with
the target address before each attempt. A `MEMMAPTRY` line without a
complete report records the last probe reached.
For 1296–1297, pass `A1000000`, `A2000000`, or `A3800000` to select
one of the three region bases. The attempt marker includes the scratch offset.

### Canonical SP IMEM doubleword load

Run `RUN 1299` first to verify the synchronous exception path, then
`RUN 1298` on the same ROM. Both rows seed two canonical IMEM words
with the RSP halted, verify a returning IMEM LW and RDRAM LD, and
run the selected instruction at the same patched CPU instruction
slot. They leave SP DMA idle and CPU interrupt delivery disabled.
The fixture restores the saved IMEM words if the probe returns or
traps through the guard.

#1299 uses SYSCALL code `0x10000` so the unclaimed application code
reaches the RDK's general exception handler. The ROM requires ExcCode
8, EPC at the patched instruction and Cause.BD clear.
[VR4300 User's Manual §6.4.10](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=191)

Cold selection #1299/0
publishes an SLX1 packet with the SP status, the two IMEM words, the
RDRAM LD result, opcode, slot PC, Cause and EPC.

`MEMMAPARM` precedes the usual `MEMMAPTRY` line. It contains the
test ID, target address, CPU access PC, instruction, SP_STATUS, IMEM
LW result and the two RDRAM LD halves in that order. A qualified
stalled arm has both markers and no completion or guarded fault
report for the eight-second host observation. This claim covers the
canonical IMEM word pair and the observed idle state. [Console qualification](qualification/memory-map.md#canonical-sp-imem-doubleword-load)

### Canonical SP DMEM doubleword load

Use `RUN 1299` for the shared exception control, then `RUN 1300`
to test canonical DMEM on a boot reserved for that load. The DMEM
row seeds its own word pair and verifies a DMEM LW and RDRAM LD at
the shared CPU slot. For this row the word in `MEMMAPARM` is the
returning DMEM LW. A return or recoverable exception from the
DMEM LD is a difference. The eight-second observation covers the
aligned canonical KSEG1 address with the RSP halted and DMA idle.
[Console qualification](qualification/memory-map.md#canonical-sp-dmem-doubleword-load)

## PIF boot ROM read timing after startup

Select #1286 parameter 1 for PRR1 on NTSC. The fixture drains SI, masks
interrupts, and crosses a blank VI field. It runs the horizontal clock
with both VI windows empty for the measurement.
It compares aligned uncached `LW` from `0xbfc00000` and `0xbfc007bc`
with ALU slots, SI_STATUS and the final PIF RAM word. The ordinary #1286
row still requires two zero reads at each address. PRR1 also checks the
zero return after each scoped read, SI idle and stable raw MI state.

The relocated, warmed RDRAM sampler leaves 8,192 Count after its
SI_STATUS preflight before reading the PIF RAM reference. That return
defines the 48-Count service grid. A register-only delay then places the
opening at each of twelve Count residues over one grid period. Both
traversals interleave every arm at each residue. Three Count stamps on
each side recover the CPU half tick. Single loads leave an ALU second
slot. The pair arms place the second `LW` immediately after the first
dependent consumer, with no timestamp or intervening store. The mixed
ROM/RAM orders distinguish how long the ROM read takes from whether it
blocks a later RAM service opportunity.

Parameter 1 scores phase-specific ROM-only and SI_STATUS timings, the
RAM service cadence and the first eligible return. The first three
SI_STATUS single reads independently identify its slower RCP residue
for the boot. A fresh VI_CURRENT transition places each visit away
from the horizontal boundary, where a PIF return can shift by one
or three CPU clocks. The packet records the line bracket and the ROM
checks the realized aperture before applying the exact grid score.
Extra whole serial periods in RAM-containing arms remain visible in
the raw brackets.

Parameter 2 repeats the sequence in matched rising RI BANK windows
with refresh enabled, paused, paused and enabled. Both refresh modes
cover both traversal orders. The fixture restores refresh and VI at
exit. The same data, idle-state and realized-issue checks apply in
these windows. The return timings remain observations because the
PIF reference can shift by a few CPU clocks under this launch setup.
The measurement constrains normal post-startup behavior.
[VR4300 User's Manual §§4.6.7, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf) ·
[#559 RAM recovery reference](si.md#direct-pif-read-recovery-edge-sweep)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-rom-timing.z64 1286 1
python3 -B tools/scope_mailbox.py select accu64.z64 pif-rom-refresh.z64 1286 2
python3 -B tools/check_pif_rom_read.py mailbox.bin
```

Use `--json` to retain each bracket, issue residue, SI/MI snapshots
and the return's offset from the RAM reference grid. ROM values in
the scoped packet are zero/nonzero witnesses.
[Original-console qualification](qualification/memory-map.md#post-boot-pif-rom-read-service)

### Locked PIF word-chain cadence

#4087 runs PCH1 after ordinary boot. It reuses the PRR1 cached
worker's settling and Count taps. The final PIF RAM word supplies
the 48-Count serial reference. A register-only gap and a one-clock
runway choice place the same first LW at all six CPU/RCP opening
phases relative to that reference. The ROM checks the realized opening
and that every reference belongs to the same grid. Automatic refresh
stays enabled. Blank VI windows and a fresh VI_CURRENT bracket keep
the timing observations clear of the horizontal boundary.

The worker has four adjacent LW/use pairs and one independent ALU
instruction. It reads one through four words and fills the other
pairs with ALU shams at the same cadence. It repeats the same aligned
address at either end of the locked window and also alternates the
first and last aligned addresses. The independent instruction sits
after the first active use or after the last. The first LW and the
closing Count triplet keep their addresses. The no-load control has
the same nine cached instructions.

The packet keeps the absolute closing offset from the PIF RAM
reference and the response phase after removal of the authored
register-only tail. The tail is two clocks per unused pair plus
one clock when the independent instruction follows the last LW
use. Each slot exports its own zero/nonzero value and consumer
witness, together with the original SI/MI state and the line
bracket. The experiment leaves the PIF RAM command word and the
refresh setting unchanged.

| Independent instruction | Enclosing CPU clocks at phase zero for 1, 2, 3, 4 reads | Tail-corrected clocks at phase zero |
| --- | --- | --- |
| After last use | 367, 719, 1071, 1423 | 360, 714, 1068, 1422 |
| After first use | 367, 724, 1076, 1428 | 360, 720, 1074, 1428 |

Each successive opening phase shortens the enclosing interval by
one clock and hits the same closing offset relative to the anchor.
The ten-clock sham is fixed. The exact late-placement increment is
352 enclosing clocks for each added read. The early placement adds
six clocks to the second response after tail correction, and that
offset stays constant for three and four reads. The ROM grades the
absolute brackets, the first contrast against the sham, every
adjacent length increment, and the corrected response phase.
Default runs the same 150 visits as the forward selector. The
opposite order uses selector `02`.

[VR4300 User's Manual §§4.6.7, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf) ·
[Original-console qualification](qualification/memory-map.md#pch1-locked-pif-word-chain)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-chain-forward.z64 4087 01
python3 -B tools/scope_mailbox.py select accu64.z64 pif-chain-reverse.z64 4087 02
python3 -B tools/check_pif_word_chain.py --check forward/mailbox.bin reverse/mailbox.bin
```

### Returning register reads between two PIF data reads

PRX1 (#4171) uses PCH1's warmed, cached sampler and ordinary post-boot
zero-return words at `0xbfc00000` and `0xbfc007bc`. The two PIF load PCs
and their adjacent dependent consumers are fixed. One of six independent
slots can read halted SP_STATUS, idle SP_DMA_BUSY, local MI_VERSION or
idle DPC_STATUS. Moving the read leaves zero through five independent
instructions before the second PIF load. Register-only and first-word
endings provide matched reference spans.

The first-word-plus-register and register-only endings consume the
register immediately after its load, with the remaining slots executing
register-only through the common close. Those endings expose the
register response independently of rounding at the later PIF return.
The reciprocal arm puts the register read after the second PIF
consumer and tests the first and last SI openings. The packet retains
the full register and consumed values, both PIF zero witnesses, the
unchanged PIF RAM anchor word, and the SI and MI state.

A warmed VI_CURRENT bracket and equal RI BANK samples keep the
measurement inside one empty NTSC scanline. The settled PIF RAM close
defines the six openings spaced one CPU clock apart. The guarded DPC
origin and Count triplet halves label the SI-to-RCP close class. The
class-0 and class-2 console rows check the absolute pair and
ending clocks. An external register adds 22 or 23 clocks to the truncated ending and
24 to the full pair. MI_VERSION adds 11 or 12 clocks to the ending
and 12 to the pair. The differential identifies a visible six-clock
closing lattice. Internal issue, overlap and grant remain observational.

Default covers both gap endpoints, all targets and six SI openings.
Selectors 1 and 2 sweep every gap and ending in reciprocal visit
orders. Selector 3 reverses the compact schedule.
[Original-console qualification](qualification/memory-map.md#prx1-pif-data-reads-through-a-returning-register)
[VR4300 User’s Manual §§4.6.7, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-register-read.z64 4171 1
python3 -B tools/check_pif_register_read.py mailbox.bin --rows
```

### Instruction fetch through the post-boot PIF zero window

Cold #1286 selectors `3` and `4` run PZF1 in opposite orders.
They use the ordinary post-boot state. The fixture first checks that
SI is idle and the PIF control byte is zero. It saves all sixteen
RAM words, writes a two-instruction marked return at `0xbfc007c0`,
and drains and acknowledges each posted store. The verified
RAM-only rehearsal must return before the first zero-window call.
Before each timed visit the fixture reads all 32 words preceding
the RAM boundary and checks the stub, guard words and control byte.
The packet retains a zero/nonzero mask for those ROM reads. Cleanup
restores the two touched RAM words and verifies the complete saved
image and SI state. The boot and lock state stay in the ordinary
post-startup configuration.

The warmed caller uses the same indirect call and RAM stub for
suffixes of 0, 1, 2, 4, 8, 16, 24 and 32 zero words. A rising RI
BANK bracket precedes the quiet interval and the PIF RAM
reference read. Both Count halves are measured at all 48 Count
positions within the 96-CPU-clock serial grid. The caller records
triplets around the reference and the call, with live timing
stamps in registers. Both VI windows are empty and the VI line
clock runs. After the quiet interval, the warmed caller brackets
a full-line VI_CURRENT transition. It places the PIF anchor 640
Count later for the 8- and 24-word arms and 1,152 Count later for
the other arms. The two leads move the measurement clear of
horizontal transitions while retaining every PIF opening residue.
The cached controls use the same caller with register-only,
single-`LW/use`, and paired-`LW/use` bodies.

The ROM checks that the anchor and call brackets each stay at
least 96 Count from a nominal horizontal boundary. PRR1 measured
one- and three-clock displacements near those boundaries, even
with pixel output disabled. In the verified apertures, every
fetch must meet its modeled minimum and close exactly on the
96-CPU-clock grid. Additional whole periods satisfy the grade.
The version 2 packet records the line bracket and selected lead.
The host decoder reports both timing references, the signed
same-phase length contrasts and the direct data-read controls.
The result characterizes post-boot fetch throughput. Pre-boot
fetch timing remains open.

[VR4300 User's Manual §§4.6.7 and 6.3.3](https://hack64.net/docs/VR43XX.pdf) ·
[RCP PIF address map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L120)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pzf1-forward.z64 1286 3
python3 -B tools/scope_mailbox.py select accu64.z64 pzf1-reverse.z64 1286 4
python3 -B tools/check_pif_zero_fetch.py forward/mailbox.bin reverse/mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#pzf1-post-boot-pif-zero-window-fetch)

### Count stamps inside a PIF RAM return

[#4178](test-index.md) starts in cached code and calls a checked stub in
PIF RAM with a register-held JALR target. PRS1 compares the original
two-word tagged return with a Count read in the JR delay slot and a
four-word arm that reads Count before JR. Matched cached stubs execute
the same instructions. Each stamped arm crosses cached landing gaps
of zero, one, and two independent instructions. The return address
and the cached stub addresses stay fixed.

The settled PIF RAM control-word read and its dependent consumer
establish the serial phase. Count triplets verify the actual opening
and resolve the first cached stamp after the landing gap. The interior
read has one Count tick of resolution. Its two possible CPU-clock
positions are paired with their respective remaining clocks to the
cached sample. The ROM checks the resulting pair along with the
exact closing phase. A fresh BANK bracket and a horizontal line
bracket guard the interval while refresh stays enabled.

Default runs four openings per arm. Select parameters `1` and `2`
for both orders of the complete 96-opening sweep or `3` for the
reverse compact schedule. The fixture restores PIF RAM and SI state,
including any inherited sticky DMA-error bit, and preserves pending
VI interrupts. The ROM uses ordinary
post-boot PIF RAM access and masks CPU interrupts during the timed call.
Use `tools/check_pif_return_stamp.py MAILBOX --check` to decode a scope.

[VR4300 User's Manual §§4.6.7 and 6.3.3 and chapter 19](https://hack64.net/docs/VR43XX.pdf) ·
[Original-console qualification](qualification/memory-map.md#prs1-pif-ram-return-stamps)

### Posted SP stores between PIF ROM reads

#1286 selectors `0x05` and `0x06` run PWS1 in opposite
orders. A warmed cached body reads two adjacent words in the
ordinary post-boot zero window. An optional SW to guarded halted
SP IMEM or DMEM occupies the same instruction slot as the NOP
control. The first result remains live through the second load.
The second load moves across six slots while the dependent
witness and closing taps stay at fixed PCs. The drain controls
put the SW after both reads and their witness.

The fixture opens both VI windows empty, waits after a sampled
horizontal edge, and brackets the interval with matching RI BANK
reads. It leaves automatic refresh enabled. A settled read of
the final PIF RAM word supplies the SI reference. Count triplets
check six one-clock opening offsets from that reference, covering
both Count halves. The ROM checks the paired clock differences,
the exact closing times, idle SI and halted SP, and both scratch
words and guards through restoration. The ROM word observations
are recorded as zero/nonzero witnesses.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pws-forward.z64 1286 5
python3 -B tools/scope_mailbox.py select accu64.z64 pws-reverse.z64 1286 6
python3 -B tools/check_pif_sp_store.py forward.bin reverse.bin --check --reciprocal
~~~

[VR4300 User's Manual, Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/memory-map.md#pws1-posted-sp-stores-between-pif-rom-reads)

#### Fixed-distance store-position sweep

#1286 selectors `0x0b` and `0x0c` use PWS1 v4 in reciprocal order.
Both locked-window LWs, their final dependent OR and the closing
Count taps stay at fixed scratch PCs. The first LW's result register
feeds only the final OR. The second LW uses its own address and
result register. Six single-instruction slots between the LWs
take NOPs or one SW, with additional slots immediately before
the first LW and after both loads and the OR. The latter bracket
includes the posted store instruction and subsequent Count taps.
Separate visits keep the whole body filled with NOPs at the
store positions.

The two SP targets are KSEG1 `0xa4000a00` in DMEM and `0xa4001a00`
in IMEM. The KSEG1 RDRAM word at `0xa020eba4` is exercised before
the first LW, at slots 0, 3, 4 and 5, and in the after control.
All three addresses have adjacent guards, with the values checked
after the timed aperture and the original words checked on exit.
The PIF ROM loads must both return zero in the ordinary post-boot
zero window. SI and SP stay idle with the same register state.

The assembly puts the opening triplet one instruction earlier
than in the short sweep to make room for the pre-first slot. The
last opening tap is 1151–1156 CPU clocks from the first anchor-close
tap. The NOP control reaches the original nominal first-LW opening
at all six phases. A live pre-first store may move the actual LW
issue and is part of that arm's measured interval. The uncached
write buffer can keep a store in flight after the issue slot.
The measurement retains the signed store-minus-NOP interval at
every matched opening, including the return and OR after the second
load. It estimates a lost service turn from the complete bracket.
The ROM checks the exact absolute interval and signed difference
for each qualified position and phase after the capture. It records
the phase-zero pre-first SP cut and the entire slot-2 SP row
alongside an independent DPC read-return reference acquired before
the timed setup. Those SP timing cells vary across cold boots with
the same SI opening and stay observational.
[VR4300 User's Manual, write buffer, §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pws-fixed-forward.z64 1286 b
python3 -B tools/scope_mailbox.py select accu64.z64 pws-fixed-reverse.z64 1286 c
python3 -B tools/check_pif_sp_store.py forward.bin reverse.bin --check --reciprocal
~~~

[Original-console qualification](qualification/memory-map.md#pws1-fixed-distance-store-positions)

#### SI-to-DPC residue crossover

#1286 selectors `0x09` and `0x0a` run the PWS1 v5 crossover in
reciprocal order. They reuse the fixed PIF RAM anchor, both
locked-window LW PCs and the closing triplet from v4. The DPC
read-return sampler runs independently before and after the
block with quiet video. The RI bracket for each visit retains the
beam half-line, BANK and time since the horizontal edge.

At each of two ages in a blank line, the scope takes all six SI
openings for the NOPs, SP slots 1–3 in both banks and the KSEG1
RDRAM controls at slots 0 and 3. It also takes the phase-zero
pre-first cut in each SP bank. The later age is 344 Count after
the early age. Both keep the full aperture between the observed
line bounds with refresh enabled and matching BANK samples.

Five short blocks vary the SI anchor's issue by 1–5 CPU clocks
from a separate rehearsal stamp. Count halves independently
identify the end of the rehearsal, the issue and close of the SI
anchor and the first opening. Moving the rehearsal changes an
instruction schedule. The closing residue and retained DPC origin
are the observations of the SI-to-RCP relationship. The decoder
exports the entire 14-cell vector for each full block and the
boundary subset for each rehearsal block. The ROM preserves
the v4 absolute and signed timing checks on the matched controls.
[VR4300 User's Manual, Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pws-residue-a.z64 1286 9
python3 -B tools/scope_mailbox.py select accu64.z64 pws-residue-b.z64 1286 a
python3 -B tools/check_pif_sp_store.py forward.bin reverse.bin --check --reciprocal
~~~

[Original-console qualification](qualification/memory-map.md#pws1-si-to-dpc-residue-crossover)

#### Default posted-store turn

#4010 runs 42 PWS1 v6 visits in Default on NTSC. It uses the early
blank-line window and ten-clock rehearsal from #1286's v5 crossover.
The settled PIF RAM close sets the 96-CPU-clock SI grid and each
arm covers all six opening offsets from that reference. The two
locked-window reads and closing Count triplet stay at fixed PCs.
The DPC read-return witnesses bracket the block and verify a stable
reference. The SI-to-DPC startup residue is recorded.

For opening index `p` from 0 through 5, the NOP interval is
`722 - p` CPU clocks.
Each store must match both its absolute interval and its signed
contrast with the same-offset NOP.

| Store target | Slot | Required contrast, CPU clocks |
| --- | ---: | ---: |
| SP DMEM and IMEM | 1 | 0 |
| SP DMEM and IMEM | 3 | +6 |
| KSEG1 RDRAM | 0 | +12 |
| KSEG1 RDRAM | 3 | +18 |

The ROM checks the returned zeros, store readback, guards, VI
window, BANK bracket and restored state. SI must be idle and
preserve its inherited DMA error latch throughout the check.
The 48 variable timing visits remain observations in #1286
selectors `0x09` and `0x0a`.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pws-default-forward.z64 4010 0
python3 -B tools/scope_mailbox.py select accu64.z64 pws-default-reverse.z64 4010 2
python3 -B tools/check_pif_sp_store.py forward.bin reverse.bin --check --reciprocal
~~~

[Original-console qualification](qualification/memory-map.md#pws1-default-posted-store-turn)

#### Moving a store across cached instructions

#1286 selectors `0x0d` and `0x0e` run 84 PWS1 v7 visits in
reciprocal order. In the three slots between the locked-window loads,
the same two independent ALU instructions move across the store.
Each schedule has its own NOP control. DMEM and IMEM use slots 1–3
and KSEG1 RDRAM uses slots 0–3. Slot zero shares the dry schedule
with slot three. These schedules cross all six SI openings.
A phase-zero prelude swaps a single ALU instruction and store across
two slots just before the first load. Its first LW keeps the same PC
and is nominally one clock later relative to the SI anchor than the
regular phase-zero schedule. Both prelude orders have their own
anchored NOP.

The two locked-window LW PCs and closing triplet serve every
schedule. Count triplets locate each opening from the PIF RAM close
on a 96-clock grid. The guarded DPC_STATUS and separate PI_STATUS
sweeps bracket the experiment outside the blank-line aperture.
Each sweep resolves six Count-half openings. The distinct longer
PI reply identifies the same rotation modulo three as the DPC
reference. The ROM checks both references before scoring.
[VR4300 User's Manual, write buffer and Count](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[RCP register map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

For opening index `p` the NOP interval is `722 - p` CPU clocks.
The ROM checks the absolute interval and the signed contrast with
that schedule's same-opening NOP.

| Store | SI close class 0 | SI close class 2 |
| --- | ---: | ---: |
| SP slot 1 | 0 | 0 |
| SP slot 2 | 0 | +6 |
| SP slot 3 | +6 | +6 |
| SP phase-zero prelude, earlier store | 0 | +6 |
| SP phase-zero prelude, later store | +6 | +6 |
| KSEG1 RDRAM slot 0 | +12 | +12 |
| KSEG1 RDRAM slots 1–3 | +18 | +18 |

Class 1 retains the new cuts as observations. Both prelude orders
and all slot changes check the returned zeros, destination guards,
VI, BANK, and restored state in every class.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pws-cut-forward.z64 1286 0x0d
python3 -B tools/scope_mailbox.py select accu64.z64 pws-cut-reverse.z64 1286 0x0e
python3 -B tools/check_pif_sp_store.py forward.bin reverse.bin --check --reciprocal
~~~

[Original-console qualification](qualification/memory-map.md#pws1-independent-store-cuts)

### Posted VI and SP register stores before PIF data reads

#1286 selectors `0x15` and `0x16` run the PWS1 register sweep in
opposite orders. Both use the same two locked-window load PCs and closing
Count triplet as the earlier PWS1 profiles. The experiment exchanges one
NOP for one uncached SW to VI_INTR, the halted SP_PC register, or a DMEM
scratch word. The tested store goes immediately before the first load,
before the second load with four, three, two, one, or zero independent
instructions remaining, or after the consumer of both results.

The fixture crosses an empty field before stopping VI and parks VI_INTR
outside the NTSC field. An RI BANK rising-edge bracket replaces the
VI_CURRENT poll at depth zero. Refresh stays enabled. The fixture checks
the measured span and equal BANK values before the SI anchor and after
the closing triplet. DPC_STATUS and an independent PI_STATUS sweep
identify the CPU/RCP phase at the SI close. Every arm uses all six
SI-relative openings and retains the opening and closing Count halves.
The sampler warms its complete copied image, including the BANK poll,
before acquiring any timed reference.

The six openings use a NOP interval of `722 - p` CPU clocks. Each
resolved store interval is checked both absolutely and against its
same-opening NOP. With four independent instructions left, the expected
excess is zero. With two, one, or zero left, it is six clocks. With
three left, the excess is zero in SI close class 0 and six in class 2.
An immediately preceding store at the first load has the same
phase-dependent result at opening zero and adds six at openings 1–5.
The store after the consumer adds zero. Class 1 leaves the two
phase-dependent cuts observational.

Timed register arms write the existing value. Separate same-PC marker
visits change the parked VI compare between two out-of-field values or
flip bit 2 of the halted SP's PC. The ROM checks both register readbacks,
the interrupt and DMA state, both zero results, the scratch guards and
restoration. These selectors measure the data path. The opcode-fetch
fixture has its own phase and return controls.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pws-register-forward.z64 1286 0x15
python3 -B tools/scope_mailbox.py select accu64.z64 pws-register-reverse.z64 1286 0x16
python3 -B tools/check_pif_sp_store.py forward.bin reverse.bin --check --reciprocal
~~~

[Original-console qualification](qualification/memory-map.md#pws1-register-store-turn)

### RDRAM row priming before a PIF ROM read

#1286 selectors `0x0f` and `0x10` run PWR1 in reciprocal order.
The locked-window loads stay at `0x8020f188` and `0x8020f1a4`.
The sampler retains PWS1's PIF RAM anchor, six openings, quiet
VI windows, RI BANK exclusion, and PI_STATUS and DPC references.

It reads a guard in the target row, then issues the selected
uncached prime. The final operation reads within the target
row, reads or writes the next 2 KiB row of the same bank, or
reads in the adjacent 1 MiB bank. The sampler uses an ordered
register-only path through the PIF RAM anchor and the timed
loads after the prime. Separate visits issue a single RDRAM
read at the first LW PC to measure the target row's latency.

Each lock-window pair has a matched NOP with the same prime
and schedule. A single posted store can issue before the first
LW or at any of the six intervening positions. The slot-zero
sweep adds 2 to 16 CPU clocks in two-clock steps, then 32,
64 or 128 clocks. Separate visits replace the second locked
LW with a distinct RDRAM guard read at the same PC to measure
an independent RAM reply. The guest verifies both
locked-window zero witnesses, SI state, the prime and target
words and their guards, and restoration of scratch memory.
[VR4300 User's Manual, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pwr-forward.z64 1286 0x0f
python3 -B tools/scope_mailbox.py select accu64.z64 pwr-reverse.z64 1286 0x10
python3 -B tools/check_pif_store_row.py forward.bin reverse.bin --check --reciprocal
~~~

[Original-console qualification](qualification/memory-map.md#pwr1-rdram-row-priming)

#### Anchor spacing and short store gaps

Selectors `0x11` and `0x12` run the 1,320-visit PWR1 v6
matrix in reciprocal order. A slot-3 store and its dry control
use six NOP spacings between the ordered row prime and the PIF
RAM anchor. The decoder records both the actual anchor opening
phase and the close residue relative to the DPC reference. The
six timed openings are measured from each visit's own anchor
return. Each boot is scored using the close residues it observes.

Independent visits give the slot-zero store 1, 3 or 5 extra CPU
clocks before the second load, with a matched dry schedule. The
follower also covers gaps 4, 10 and 14 in both measured close
classes. The locked PIF loads, RAM follower and Count close
retain their original addresses. Both treatments collect the
same word guards and VI, RI and SI observations.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pwr-dense-forward.z64 1286 0x11
python3 -B tools/scope_mailbox.py select accu64.z64 pwr-dense-reverse.z64 1286 0x12
python3 -B tools/check_pif_store_row.py forward.bin reverse.bin --check --reciprocal
~~~

### Timer EPC before the PIF RAM return

#1286 selectors `0x07` and `0x08` run PZT1 on direct cold
boots in opposite orders. The scope borrows the timer only
when IP7 is clear and the saved Compare is outside its run
budget. It verifies the locked zero suffix and rehearses
the marked RAM return before executing a suffix with IP7
enabled. The vector and its handler are cached. The vector's
first Count tap precedes the handler's Cause and EPC reads.
The handler acknowledges Compare and resumes with the
interrupted EPC. A resident return or absent interrupt is
recorded separately from an interior EPC.

The timed launch uses JR with a fixed delay slot for NOP,
a guarded SP store, or a register-only sham. A separate
IMEM store follows the resident return and checks the
middle transition. The settled PIF RAM anchor sets six
one-clock launch cuts, and two cached Count taps retain the
actual half before the redirect. At each cut, eight Compare
deadlines bracket each of three adjacent interior EPC
transitions. The scored observations require a clear BD
bit and equal RI BANK samples, with the launch and handler
entry inside the same blank line. Warm cached and halted
SP streams check the timer-to-EPC convention.

Cleanup restores the original vector, timer and interrupt
mask, the PIF RAM stub words and controls, and the SP
contents. The NOP suffix is observed only through its
zero witness and the architectural EPC. Instruction
positions and time intervals describe exception delivery.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pzt-forward.z64 1286 7
python3 -B tools/scope_mailbox.py select accu64.z64 pzt-reverse.z64 1286 8
python3 -B tools/check_pif_zero_timer.py forward.bin reverse.bin --check
~~~

[VR4300 User's Manual, Count and Compare, §§6.3.3–6.3.4](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/memory-map.md#pzt1-timer-epc-before-the-pif-ram-return)

### Locked-window data read before instruction fetch

#1286 selectors `0x13` and `0x14` extend PZT1 in reciprocal
orders. The cached JR and the guarded post-boot zero suffix
are fixed for all arms. One ordinary locked-window LW occupies
either of the two cached slots before JR or its delay slot.
Matching register operations fill the remaining slots. The
packet retains a zero/nonzero data witness, the marked RAM
return, and the guarded SP words and PIF RAM state.

The last PIF RAM read again anchors the six precise launch
cuts. The late RI tap moves earlier by sixteen SI periods
to leave room for the word 9→10 transition. Read-only RI
and blank-line brackets protect the timer observations.
The cached launch taps resolve both Count halves across the
six cuts. Six consecutive Compare offsets cover each data
and register transition at zero-based words 2→3, 3→4,
4→5 and 9→10. The guarded IMEM and DMEM stores keep the middle
transition control, and the cached and halted-SP streams
check exception delivery separately.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pzt-data-forward.z64 1286 0x13
python3 -B tools/scope_mailbox.py select accu64.z64 pzt-data-reverse.z64 1286 0x14
python3 -B tools/check_pif_zero_timer.py forward.bin reverse.bin --check
~~~

[Original-console qualification](qualification/memory-map.md#pzt1-data-read-to-instruction-fetch)

### Posted register stores before instruction fetch

#1286 selectors `0x17` and `0x18` run the PZT1 register-store sweep in
opposite orders. The same cached JR reaches the verified post-boot
zero suffix and marked RAM return. Each arm replaces one register
operation with a SW to VI_INTR, halted SP_PC or the guarded DMEM word.
The SW goes in the JR delay slot or two instructions before JR.
The register-only arm uses the same JR and target.

The fixture crosses an empty field, stops VI, and parks the compare
outside the NTSC field. A fresh RI BANK rising-edge bracket places
the anchor, opening and first handler tap inside one refresh interval.
The last PIF RAM read anchors the same six SI-relative openings.
The cached taps retain both Count halves, and separate DPC and PI
reads identify the CPU/RCP phase of the SI close. The complete
sampler, vector and handler are warmed before the aperture.

Fifteen adjacent Compare offsets bracket the middle EPC transition.
Each resolved visit checks the absolute EPC and the first handler
Count. The ROM also checks the matched transition displacement
against the register-only arm. A delay-slot SW adds six CPU clocks
at all six openings. A SW two slots before JR adds six at openings
1–3 and zero at openings 4–5. At opening zero it adds zero in SI
close class 0 and six in class 2. The earlier cut remains
observational in class 1.

Separate marker visits write a second parked VI compare value or
change bit 2 of the halted SP's PC with the same SW. The ROM
checks register and scratch delivery, the interrupt and DMA state,
the marked RAM return, and restoration. The decoder retains raw
observations after an absolute EPC or launch timing failure.
It reports displacement only when both arms expose a comparable
adjacent EPC transition at the same realized opening.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 pzt-reg-forward.z64 1286 0x17
python3 -B tools/scope_mailbox.py select accu64.z64 pzt-reg-reverse.z64 1286 0x18
python3 -B tools/check_pif_zero_timer.py forward.bin reverse.bin --check
~~~

[Original-console qualification](qualification/memory-map.md#pzt1-register-store-to-instruction-fetch)

## CPU opcode fetches and dependent loads in idle SP memory

ID 1491 runs after the RDK loader
handoff on a cold NTSC boot. The RSP remains halted and its DMA stays
idle. The fixture checks the inherited VI, AI, DPC, PI and SI states
and records SP status, PC, DMA BUSY/FULL and raw MI around each call.

The same authored VR4300 opcodes run from cached and uncached aliases
of one RDRAM image and from canonical KSEG1 DMEM and IMEM. Each
location gets identical 67- and 195-opcode bodies, including the
entry, return and delay slot. A fixed cached Count/JALR wrapper keeps
the call overhead matched. Long minus short gives the cost of 128
added opcodes. Each call returns a computed signature.

The separate load arm keeps all CPU instruction fetches in warm
cached RDRAM. It follows 32 or 96 dependent word loads from the
selected region. The matched control advances the same offsets
with integer arithmetic in place of the load. The decoder keeps
the load-minus-arithmetic bracket and its slope independently of
the opcode samples. Both arms check the endpoint. The fixture also
hashes the authored code, data chain and guards in all three banks
before and after execution. Eight visits alternate measurement order.
Each opening follows a sampled RI BANK rise with refresh enabled.
The shared guarded DPC origin and Count triplets verify the CPU/RCP
phase at the last opening stamp. The visits exercise all six start
phases and repeat two in the opposite order. The guest grades the
long-minus-short contrast on each visit. It also checks the execution
signature and matching halted SP state.

```sh
# USB commands on accu64.z64: RUN 1491, then RAW 1491
python3 -B tools/check_sp_cpu_timing.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin
```

The reference comparison retains signed Count differences and
observed spread. Add `--check-timing` to check each visit against
reference measurements at the same phase on version 2 packets.
This fixture measures the idle CPU apertures. The retail
IPL3 calibration pass and any active RSP or DMA arbitration
have separate timing boundaries.
[Console qualification](qualification/memory-map.md#cpu-opcode-fetches-and-dependent-loads-in-idle-sp-memory)

### Halted SP mixed instruction and data cadence

`RUN 1491 1` and `RUN 1491 2` select the reciprocal local-code sweep.
Parameter 1 stages the ALU bodies first and parameter 2 stages the
dependent LW bodies first. Parameter 3 selects the Default comparison.
For the local sweep, both bodies run from the same offsets in DMEM or
IMEM, with the data chain at `0xa00` either in that bank or in the other
bank. Long and short entries stay at `0x200` and `0x600`. Each body is
installed and checked with the data and guards before the next cohort.

The warmed Count wrapper is at `0x801a1000`. A fixed prime reads both
SP banks before the read-only RI rising-edge gate. No RI sample or
trace store runs inside the body. Three Count reads on each side of
the JALR resolve CPU clocks, and the packet retains the actual edge,
opening phase and close for every launch. The guest checks the short
and long spans and the additional LW cost over the matching ALU ramp.
The host also reports opposite-bank minus same-bank timing within
each phase. The ramp measures dependent load-use and fetch cadence
through a straight-line stream.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

### Halted SP byte, halfword and word load timing

ID 4008 runs identical VR4300 bodies from uncached DMEM, uncached IMEM
and warmed cached RDRAM. The CPU code starts at offset `0x800` within
each bank or cached image. The data stays in DMEM at `0xa00`. The fixture
claims SP and video, empties a field and stops scanout, and checks the
halted SP state and idle DMA before and after the sweep.

The isolated arm compares LB, LBU, LH, LHU and LW to a register move.
The four-load arm issues pairs with a register consumer and a gap
between them. It walks all four byte lanes, both aligned halfword
lanes in each of two words, or four aligned words. The signatures
distinguish signed and unsigned results. Two more comparisons replace
a NOP with SB to the following LBUs' address. One uses an isolated LBU.
The other runs eight iterations of three LBUs with the two dependent
branches, an AND and a shift in a branch delay slot. A register-only
loop keeps the branch outcomes and instruction positions matched.
The ROM checks the full shifted store word, as in #1262, along with
the adjacent words and unchanged instruction images.

The shared #1491 wrapper fills its own cache lines and the cached body
before acquiring a read-only BANK bracket. It waits into the quiet
part of the interval and gates the opening using the guarded DPC
origin. The two Count triplets measure the full call and return in
CPU clocks, resolving each Count half. The sample stays in registers
until the closing tap. All six phases are included in Default.
Selector `2` reverses the body, code location and phase order.
The ROM grades each absolute duration at its observed phase, so a
matching difference cannot hide errors in both the register control
and the memory arm. The decoder reports load and store contrasts
from the same launch phase as well as the absolute timings.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-loads.z64 4008 1
python3 -B tools/check_sp_narrow_loads.py mailbox.bin --check
~~~

[VR4300 load formats and alignment](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=289) ·
[SGI RSP Programmer's Guide, CPU mapping](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=95)
[Original-console qualification](qualification/memory-map.md#halted-sp-narrow-load-timing)

Selectors `4` and `5` use the same sampler and halted DMEM entry to
separate the #4008 posted store from the following fetch and load. At
the first instruction, NOP, SB and SW are paired with a register-only
control, an LBU to the written word, or an LBU to the untouched next
word. The second gap moves two NOPs from after the LBU and its consumer
to before the pair. The ROM checks the full stored word, neighboring
data and unchanged instruction images.

The same selectors compare a short LBU/ANDI/BNEL loop with ADD.S or NOP
in the likely branch delay slot. The input byte selects an always-taken
or always-annulled path, both to the same following instruction. The
result includes the independent integer count and exact FP sum. Both
selectors check each duration and its signed, same-phase control
contrast in CPU clocks. Selector `5` reverses the case and phase order.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-stores.z64 4008 4
python3 -B tools/check_sp_narrow_store_fetch.py forward.bin --reciprocal reverse.bin --check
~~~

[Store and branch qualification](qualification/memory-map.md#halted-sp-store-and-following-fetch)

Selectors `6` and `7` keep the same #1491 sampler and DMEM entry.
For a DMEM SW, they move an LBU, LW, or register follower and its
immediate consumer across zero, one, or two intervening NOPs. The
load reads the stored word, the neighboring word, or the corresponding
word in the other SP bank. The zero-gap group repeats with an IMEM
SW. Each store has a corresponding NOP at the same instruction
address, with the same follower and return.

The return group places one SW directly before JR, one or two slots
earlier, or in the JR delay slot. The JR targets the warmed cached
caller or an uncached DMEM stub that jumps back to the same caller.
The body and stub start at `0xa4000800` and `0xa4000840`.
The store targets `0xa4000a00` or `0xa4001a00`, disjoint from
both instruction ranges. The ROM verifies the two words and guards
in both banks after the closing triplet. The check measures the call
and post-return contents. The public packet retains both Count
halves, the guarded DPC phase, the raw BANK bracket, and the signed
store-minus-NOP call contrast.

The exact phase grade applies to the complete call and its paired
contrast. Default runs the same sweep after the SNL1 load checks
while SP, video, and the Count phase reference remain under the
same claim. Its SNL1 packet retains the PSDT captures after the
original load rows.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-distance-a.z64 4008 6
python3 -B tools/scope_mailbox.py select accu64.z64 sp-distance-b.z64 4008 7
python3 -B tools/check_sp_posted_store_distance.py forward.bin reverse.bin --reciprocal --check
~~~

[VR4300 Count and JR delay slot](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[JR](https://hack64.net/docs/VR43XX.pdf#page=438) ·
[Original-console qualification](qualification/memory-map.md#halted-sp-posted-store-distance)

### CPU store lanes in halted SP memory

**#4071 (SLL1)** runs one store at a fixed cached instruction address
against halted DMEM, halted IMEM, or matched uncached RDRAM. The
compact Default row checks SB, SH, SW and SD at all three destinations.
Selectors `1` and `2` traverse the full matrix in reciprocal order.
They cover every byte offset, both aligned halfword offsets in each
word, aligned SW and SD, all masks of SWL/SWR and SDL/SDR, and an
aligned FPU SDC1. Two distinct payloads keep all source lanes visible.

The reciprocal scopes also write through a temporary uncached TLB
mapping of each physical page. Reads always use the canonical uncached
addresses. With the SP halted and DMA idle, two independent LW
snapshots after synchronization check every seeded word, including
the other SP bank and the guards on both sides of the destination
doubleword. The fixture then restores and verifies the original
contents and TLB state. The result scores exact data values.

Both SP banks latch a whole shifted 32-bit word from SB and SH. SWL
shifts the full register before the port takes its word, so high-word
source bits can enter the result. SDR offsets 4–6 and SDL offsets 1–3
update both words with a partial doubleword mask. SD, SDC1, and the
full-mask cases SDL at offset 0 and SDR at offset 7 leave the trailing
word intact. RDRAM obeys the ordinary byte masks and writes both words
for a full doubleword store. The mapped and direct addresses give
the same data results for each physical destination.
[VR4300 User's Manual Chapter 16](https://hack64.net/docs/VR43XX.pdf#page=495)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lanes.z64 4071 1
python3 -B tools/check_sp_local_store_lanes.py --check lanes/mailbox.bin
```

### Cross-bank SP store timing

Selectors `8` and `9` use the same #1491 sampler and run identical
instruction images from offset `0x800` in halted DMEM and IMEM.
The single-store group moves SW or its matching NOP while the register
or LW follower, its consumer, and the closing drain stay fixed. The LW
targets the touched word or its unchanged neighbor in either bank.
The train group ends one, two, or four consecutive IMEM stores at the
same instruction slot. The loop group executes eight trips from IMEM,
with a store or NOP and a register or LW follower that reads from IMEM.

Each selector checks all 184 cases at six realized phases. Selector
`9` reverses the case and phase order. The ROM checks the exact call
duration and its signed contrast with the same-phase NOP control, the
value consumed by the body, and both data windows and their guards.
STT1 retains both Count triplets, the DPC phase and the RI BANK bracket.
Run these selectors explicitly for the cross-bank sweep.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-trains-a.z64 4008 8
python3 -B tools/scope_mailbox.py select accu64.z64 sp-trains-b.z64 4008 9
python3 -B tools/check_sp_imem_store_stream.py forward.bin reverse.bin --reciprocal --check
~~~

[Original-console qualification](qualification/memory-map.md#cross-bank-sp-store-timing)

#### SP load consumer spacing

#4008 selectors `0x0a` and `0x0b` run SPU1 in opposite orders
from halted DMEM and IMEM. Each 96-byte body puts the store slot
at bank offset `0x810` and the follower at `0x814`. The first
slot selects SW or NOP. The follower selects a register copy
or an aligned LW from the same or opposite data bank.

The next two slots contain a dependent XOR and an independent
SLL on different registers. Swapping those two words puts the
XOR immediately after the follower or one instruction later.
The final XOR accumulates both results. The straight-line body
runs the pair once. Two eight-trip bodies land their back edges
on the SW slot or on the NOP immediately before it. The latter
moves the back edge one instruction earlier and retains the
same number of executed instructions between successive offers.
All forms use the same closing drain and guarded data windows.

The existing #1491 sampler warms the cached caller before polling
the rising BANK edge. Its DPC-derived phase gate and Count triplets
verify all six opening phases. The ROM checks intersecting BANK
apertures within each comparison, the loaded-value signature,
all data words and guards, the exact enclosing CPU clocks, and the
signed store-minus-NOP contrast. The decoder also reports the
load/store interaction and the effect of moving the back edge.

Default includes 96 visits from IMEM covering both store banks,
register and same-bank LW followers, all three bodies, both
consumer distances, and opening phases 0 and 3. The SNL1
version 4 packet appends these SPU1 rows after PSDT.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-use-forward.z64 4008 a
python3 -B tools/scope_mailbox.py select accu64.z64 sp-use-reverse.z64 4008 b
python3 -B tools/check_sp_consumer_spacing.py forward.bin reverse.bin --reciprocal --check
~~~

[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/memory-map.md#sp-load-consumer-spacing)

#### SP store timing after MULTU

#4008 selectors `0x0c` and `0x0d` run STP1 in opposite orders.
The VR4300 executes from SP IMEM at `0xa4001800` with the RSP
halted. A six-instruction group contains two multiply slots,
then an independent integer operation, a store slot, another
independent integer operation, and a second store slot. NOPs
replace zero, one or both multiply or store instructions at
their original addresses. The one-MULTU arm uses the later
multiply slot. The dependent control uses that MULTU and puts
MFLO and MFHI in the integer slots so each store receives the
same product word as in the independent arm.

The two SWs target distinct words at offsets `0xa00` and
`0xa04` in the selected bank. Each bank has guarded data
separate from the instructions. The group runs once or eight
times unrolled, with the same register drain and return. A
separate arm moves the lone MULTU into the JR delay slot after
the drain to test the boundary from IMEM to the cached sampler. The
copied #1491 sampler gates all six openings from the guarded
DPC origin and encloses the call in Count triplets. The
post-close readback checks HI, LO and the BANK interval. There
are no timing taps or peripheral observers inside the train.

For each realized phase, compare the store-free multiply arm
with its all-NOP control. Compare each SW and the pair with
the store-free arm for the same multiply placement, and the
pair with the first SW alone to isolate the second store's
marginal cost. The ROM checks the absolute call totals along
with the same-phase store contrasts, body image, both data
windows and guards.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-phase-a.z64 4008 c
python3 -B tools/scope_mailbox.py select accu64.z64 sp-phase-b.z64 4008 d
python3 -B tools/check_sp_store_phase.py forward.bin reverse.bin --reciprocal --check
~~~

[VR4300 MULTU and HI/LO hazards](https://hack64.net/docs/VR43XX.pdf#page=481) ·
[Original-console qualification](qualification/memory-map.md#sp-store-timing-after-multu)

#### Paired CPU reads from halted SP memory

#4008 selectors `0x0e` and `0x0f` run SRP1 in opposite orders.
The CPU issues instructions from SP IMEM at `0xa4001800`
with the RSP halted, DMA idle, and scanout closed. Each group
has a first LW slot and two possible second LW slots. NOP
fills every unused slot. The two loads have independent
destination registers and read either the same word or adjacent
words at bank-relative offsets `0xa00` and `0xa04`. The
destination registers feed a running witness after a fixed
sequence of non-consuming slots. HI and LO retain the last
two values, including seed values for omitted loads.

The copied #1491 sampler brackets the call with Count triplets
and gates all six openings using the guarded DPC origin. It
waits for an RI BANK rise before opening, and the post-close
BANK and Count readback checks that the call stayed inside the
same refresh interval. Each cell uses a single group or eight
unrolled groups with the same operations per group. The ROM
checks exact clocks, the returned values, and both banks'
data and guards. It also checks the interaction between the
reads at each measured phase, using both loads minus each
single load plus the NOP control.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-read-pairs-a.z64 4008 e
python3 -B tools/scope_mailbox.py select accu64.z64 sp-read-pairs-b.z64 4008 f
python3 -B tools/check_sp_read_pairs.py forward.bin reverse.bin --check --reciprocal
~~~

[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/memory-map.md#paired-cpu-reads-from-halted-sp-memory)

#### SP store turnaround across a CPU branch

#4008 selectors `0x10` and `0x11` run SRTD in opposite orders.
An IMEM-resident VR4300 body executes a straight line, a BEQ
taken to the next instruction after the delay slot, an ordinary
not-taken BEQ, or a BEQ taken 72 bytes forward from the branch.
The target blocks start on 32-byte boundaries. Both paths
execute the same number of instructions and contribute distinct
target markers to the returned value.

Two fixed slots hold register shams, with one optionally
replaced by SW to a guarded word in DMEM or IMEM. One slot
immediately precedes the branch and the other occupies its
delay-slot position. The first follower is register-only or an
aligned LW from the same offset in either bank. The fixture
places zero or one NOP before that follower. A load's consumer
follows immediately or after one independent NOP. A three-group
train repeats representative paths to check the timing slope.

The #1491 sampler warms its cached instructions before the RI
BANK bracket. The guarded DPC origin selects six measured
openings, with triplets resolving both Count halves. The closing
triplet precedes the final BANK read. The ROM scores absolute
CPU clocks, the SW-minus-sham contrast, its signed difference
from the straight-line contrast, and the train slope. It also
checks the path and value witness, the written word and untouched
neighbors, and restoration of the modified SP memory.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-redirect-a.z64 4008 10
python3 -B tools/scope_mailbox.py select accu64.z64 sp-redirect-b.z64 4008 11
python3 -B tools/check_sp_redirect_store.py --check forward.bin reverse.bin
~~~

[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/memory-map.md#sp-store-turnaround-across-a-cpu-branch)

#### Paired CPU stores followed by paired reads in halted IMEM

#4008 selectors `0x12` and `0x13` run SRI1 in opposite orders.
The VR4300 issues from `0xa4001800` with the SP halted, DMA idle,
and scanout stopped. At fixed PCs, SW or NOP occupies two slots
separated by one integer slot. Two independent slots follow the
second store, then two adjacent slots hold LW or NOP. Both accesses
target aligned guarded IMEM words outside the executable image.
The loads read either the pair at the store destination or a distinct
pair that keeps its original values.

The next slot consumes the second load with XOR or uses an independent
register already seeded to the expected word. The multiply arms use
MULTU in that slot, with both operands coming from either the two load
registers or the equivalent independent seeds. They put MFLO and MFHI
in separate slots, with each result followed by an SW to its own
guarded word. The body compares both load registers with their
independent seeds on every group, and also compares the scalar
consumer result in the XOR arms. An OR accumulator retains every
mismatch. HI and LO expose both final load words after the timed call.
The ROM checks that accumulator, the store destinations, the product
words, the old cells and all guards.

The #1491 sampler brackets one group and four unrolled groups at all six
DPC-referenced opening phases. Both Count halves are resolved by the
cached opening and closing triplets. The sampler warms before acquiring
the rising RI BANK bracket. Its post-close BANK and Count readback
places the whole call within the first quiet interval. The ROM scores
absolute clocks, the store-by-read interaction and the matched consumer
contrast at each phase. The isolated STP1 and SRP1 costs predict 18
extra clocks for the store pair, 54 for the load pair and 72 for both
per group. The decoder retains each signed difference from that model.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-store-read-a.z64 4008 12
python3 -B tools/scope_mailbox.py select accu64.z64 sp-store-read-b.z64 4008 13
python3 -B tools/check_sp_store_read.py --check forward.bin reverse.bin
~~~

[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[MULTU and HI/LO hazards](https://hack64.net/docs/VR43XX.pdf#page=481) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#### Local CPU load followed by a store in halted IMEM

#4008 selectors `0x14` and `0x15` run LRW1 in opposite orders.
The VR4300 issues from `0xa4001800` with SP halted, DMA idle,
and scanout stopped. At fixed PCs within each layout, the
primary LW and the SW have zero or one intervening instruction.
Both target aligned IMEM words outside the code. The SW writes
either a separate destination word or the word the LW just read.
The main LW/SW factorial compares ALU, LW-only, SW-only and both.
An optional preceding LW targets a third guarded word and issues
immediately before the primary LW.

The store in the factorial writes a distinct new word, so the
same-address arm verifies that the LW returned the old word and
that the SW published the new word. Two further combined arms
store the LW's old word, one from the actual LW register and
one from an independent register containing the same word.
The dependent SW uses the returned word at the selected gap.
Each unrolled group starts with its own guarded operands. An
OR accumulator checks both load registers on every group,
and the final register values are exposed through HI and LO.
The ROM checks the code, all guards, and every data word.

The warmed #1491 sampler measures one or four groups against
the guarded DPC origin and rising BANK bracket. Both Count
triplets resolve the realized halves and enclosing CPU clocks.
A post-close RI sample must land within 2,048 Count of the
lower launch bracket with BANK still high at the standard
horizontal total. Matched arms must share a BANK age interval.
The ROM grades each absolute duration, the signed LW/SW
interaction, and the matched dependency cost.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-local-forward.z64 4008 14
python3 -B tools/scope_mailbox.py select accu64.z64 sp-local-reverse.z64 4008 15
python3 -B tools/check_sp_local_read_write.py forward/mailbox.bin --reverse reverse/mailbox.bin --check
~~~

[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#### Integer multiply on the first SP fetch after a branch

#4008 selectors `0x16` and `0x17` run SRM1 in opposite orders.
The VR4300 issues from `0xa4001800` with the RSP halted, DMA idle,
and scanout stopped. The fixed slots take a straight line, a BEQ
taken to the sequential successor, an ordinary untaken BEQ, or a
BEQ taken across two IMEM lines. Each route executes the same
number of instructions. The independent delay-slot instruction
updates a route marker before the first instruction of the selected
successor leg.

An aligned IMEM SW or ALU sham occupies the slot immediately before
the branch. The successor starts with MULTU and MFLO or the
matched ALU instructions. The immediate XOR reads either the MFLO
destination or an independent register with the same low product.
The high product is checked after MFHI. The two legs use matching
instruction offsets, and each route runs both the arithmetic and
ALU arms. Both multiply operands are retained in HI and LO on
return. Each group accumulates product and consumer
mismatches and the branch marker. The ROM checks the written word,
both guards, and restoration of the original IMEM contents.

The shared #1491 sampler warms its cached code before bracketing
a rising RI BANK edge. The guarded DPC origin gates all six
openings, and the cached Count triplets resolve both CPU halves.
The post-close RI tap checks that the call stayed inside the quiet
BANK interval. A single group and a two-group repeat score absolute
clocks, the MULTU-minus-ALU excess and its signed change from the
matched straight-line arm.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 srm-forward.z64 4008 16
python3 -B tools/scope_mailbox.py select accu64.z64 srm-reverse.z64 4008 17
python3 -B tools/check_sp_redirect_multiply.py --check forward.bin reverse.bin
~~~

[VR4300 BEQ and delay slots](https://hack64.net/docs/VR43XX.pdf#page=385) ·
[MULTU and HI/LO hazards](https://hack64.net/docs/VR43XX.pdf#page=481) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#### Sustained mixed groups from halted IMEM

#4008 selectors `0x18` and `0x19` run SMX1 on independent
cold boots. A hot CPU launcher dispatches to fixed IMEM code
while SP is halted and DMA and VI are idle. The base group
uses ALU operations. The mixed group substitutes two local
word loads and two independent stores. The product group
adds MULTU and consumes and checks both results. All three
keep the same slot count and operand addresses. Guarded data
at `0xa4001f00` is separate from the instruction image.

The repeated back edge runs 1, 4, 16, 64 and 128 groups.
The 1-, 4- and 16-group unrolled arms use the same slots
and a branch to the sequential successor. Each branch has
an ordinary NOP or a trip-counter increment in its delay
slot. The guest checks the trip count, both product halves,
every group's input and product checks, the data footprint
and restoration of the original IMEM words.

Both refresh arms use the same fixed sampler and stock
horizontal timing. The shared interior guard admits a brief
pause in one arm and keeps refresh enabled in the other.
Independent idle BANK cuts bound the next falling edge.
The guarded DPC origin selects all six opening residues, and
the two hot Count triplets give CPU clocks and both halves.
The guest checks that the window spans the projected BANK
edge and restores RI before ordinary I/O. The IMEM body
records landing, terminal and drain Count in registers.
The ROM grades the exact launch-to-IMEM-entry Count at each phase.
It records the nominal body timing as a diagnostic. The decoder
fits the slope from the 4-to-16 difference and retains exact signed
departures at the other lengths.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 smx-forward.z64 4008 18
python3 -B tools/check_sp_sustained_mixed.py --check --json smx.json mailbox.bin
~~~

[VR4300 MULTU and HI/LO](https://hack64.net/docs/VR43XX.pdf#page=481) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

## Dependent SP-local CPU accesses by instruction issuer

ID 1492 runs the same VR4300 body
from warm cached RDRAM, canonical KSEG1 DMEM and canonical KSEG1
IMEM. Each code location uses the same offsets and identical
instruction words. The data address independently selects DMEM
or IMEM. It is outside the code area even when both accesses
use the same bank.

The 32- and 96-step bodies have the same three instruction slots
per step in the register-only, dependent LW and dependent SW
arms. A load supplies the offset for the next step. A store
consumes the newly computed offset and writes a distinct word.
The register-only sham advances the same offset without touching
the target. All arms check the final offset signature, the full
data window, its untouched tail, and the code replicas and guards.
Four visits alternate order.

A cached wrapper fills the RDRAM issuer's instruction lines after
the setup reads and before Count. The wrapper and its return path
use different cache indices from the filled body. It reads Count
before the call, immediately after its return, and after SYNC. The packet retains raw SP
status, PC, BUSY/FULL, MI and DPC registers on both sides, including
the inherited quiet DPC status. VI format and AI are off. Timing
results retain absolute elapsed Count, the post-return SYNC
aperture, access minus sham, and the difference of that matched
contrast between issuers.
The ROM grades access minus sham for each issuer and bank. It checks
whether the range of matched visits overlaps the calibrated band for
that access and for the SP-minus-cached issuer contrast.

```sh
# USB commands on accu64.z64: RUN 1492, then RAW 1492
python3 -B tools/check_sp_cpu_issuer.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-timing
```

The optional timing check compares the access and issuer contrast
ranges to the supplied console captures. Absolute opcode and SYNC
apertures remain available as independent observations. The
[original opcode and cached-issuer load test](#cpu-opcode-fetches-and-dependent-loads-in-idle-sp-memory)
is retained.
[Console qualification](qualification/memory-map.md#dependent-sp-local-cpu-accesses-by-instruction-issuer)

### CPU branch-likely annulment in SP memory

**#2500** runs identical VR4300 instruction words from warm cached
RDRAM and from the canonical uncached DMEM and IMEM windows. SCI1's
Count wrapper warms the cached body immediately before the call. The
RSP stays halted, DMA stays idle, VI fetch is stopped after an empty
field, and automatic refresh remains enabled. The packet preserves the
entry PCs, both RI values, and the SP and DPC state around each call.

| Arm | Predicate and target | Slot witness per pair |
| --- | --- | ---: |
| Single | One ADDIU | 1 |
| Straight | NOP and ADDIU | 1 |
| BNE | Never taken, PC+8 | 1 |
| BNEL annul | Never taken, PC+8 | 0 |
| BNEL taken | Always taken, PC+8 | 1 |
| BEQL far | Never taken, return after the body | 0 |
| BNEL back | Never taken, return before the entry | 0 |

The branch register is fixed independently of the ADDIU witness.
The far and backward targets return an explicit failure value if
reached. The CPU verifies each copied instruction and guard before
and after the timed call.

Default runs all seven treatments at 1, 32 and 64 pairs once.
Profiles 1 and 2 run the same matrix in both reciprocal orders,
with opposite starting orders.
The signed 64-minus-32 difference isolates the incremental pair
cost. Single-pair differences keep entry and return overhead matched
and expose a separate one-branch observation. The measurements time
CPU-visible progress. They leave individual SP bus requests
unobserved.

[VR4300 User's Manual, Chapter 16 branch instructions](https://hack64.net/docs/VR43XX.pdf#page=400) ·
[CP0 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB: RUN 2500 00000001, then RAW 2500
python3 -B tools/scope_mailbox.py select accu64.z64 sal1.z64 2500 1
python3 -B tools/check_sp_issuer_annulled_slot.py cold-a/raw.bin cold-b/raw.bin
```

[Console qualification](qualification/memory-map.md#cpu-branch-likely-annulment-in-sp-memory)

### Posted SP word-store bursts

`RUN 1492 00000002` selects SWB1. The scope halts the SP, checks
idle DMA, and stops scanout after an empty vertical window. It
prefills a common cached RDRAM image at `0x801a0200` from within
the image. Each store and sham uses the same PCs, loop branch
and address advance in the delay slot. The sham replaces the SW
with a NOP. The original 32- and 96-step issuer profiles keep
their existing selector and packet.

Four reciprocal visits cover dense bursts of 1–10, 16 and 32
words. Each runs at one repeated address and on sequential words
starting at `0xa4000a00` in DMEM or `0xa4001a00` in IMEM. Two
canary words bound the destination and settled readback verifies
every written and untouched word in the scratch span.

The gap arms run 4–9 stores with 0, 2, 4, 8 or 16 extra NOPs
before the final SW. Each retains the fixed branch overhead and
stamps both sides of the added delay. Separate readback arms
execute one dependent LW from the final destination at lengths
1, 5, 6, 8, 10 and 32. The first Count tap after the loop comes
before that read. The next tap captures read and consume time
and the last captures through SYNC. The readback proves what
the CPU can observe at that address. For the repeated address,
any prior store of the same value can account for its value.

```sh
# RUN 1492 00000002
# RAW 1492
python3 -B tools/check_sp_store_burst.py --check --summary report.bin
```

The decoder retains signed issue, read and SYNC comparisons
within each visit, plus the half-Count witnesses needed to
express the through-SYNC interval in CPU clocks. The gap and
readback interactions use their respective zero-gap and no-read
controls. The guest grades the cold timing envelope, readback
hold and gap effect. The measured onset is specific to the
issuer cadence in this test.


### Posted SP words from cached and cartridge opcode issuers

**#2471 CPW1** runs the same authored VR4300 body from warmed KSEG0
RDRAM and the KSEG1 ROM address of its owning overlay. It checks
the cartridge bytes against the loaded copy before executing either
issuer. Each length has a fixed SW body and its same-length NOP
sham. The six entries are spaced by 1 KiB in ROM, and the copied
entry uses the same offset within a 32-byte line. The CPU issues
one, five or eight adjacent SW to a guarded window in halted SP
DMEM or IMEM. Every body reads the final word with a dependent
uncached LW and returns an execution marker. Payload and neighboring
guards are checked after the timing window, then the scratch data
is restored.

A common cached caller sets the launch phase relative to a rising
RI bracket, with normal refresh and closed scanout. The timed
block contains the opening Count, the store or NOP slots, the
post-slot Count, the dependent LW, and its closing Count. It also
records the next Count read and the return to the caller. The
Count-only openings preserve the CPU half-phase of the caller.
The in-body intervals retain half-rate Count precision because the
cartridge fetch timing is itself under measurement.
[VR4300 User's Manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.6.3, processor write requests](https://hack64.net/docs/VR43XX.pdf#page=309)

The scope uses an already loaded overlay, idle PI, and the
inherited PI timing registers. It issues no DMA or cartridge
writes. The packet records both PI domain settings, raw PI_STATUS
and MI, cartridge signature and firmware, ROM header, exact
ROM offsets, and actual issuer PCs. The write and NOP bodies keep
the same dependence and destination. The NOP length sweep measures
opcode fetch cadence separately from store issue.

The ROM scores the cached intervals, settled state, and matched
contrasts. It also scores the qualified cartridge timing when the
SummerCart64 firmware, PI Domain 1 settings, and ROM page alignment
match the original-console configuration. Other cartridges retain
absolute NOP slopes and signed timing as diagnostics. Default
uses two launch phases. `RUN 2471 1` uses all six, with reciprocal
order in both modes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cpw1.z64 2471 1
python3 -B tools/check_cart_issuer_posting.py cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/timing-state.md#cpw1-posting-from-cartridge-opcode-fetches)

### Cartridge opcode fetch with a cartridge data read and IMEM store

**#2471 CDS1** runs at selectors `0x02` and `0x03` in reciprocal
order. Each treatment uses a 512-byte-aligned cartridge image
at the same offset within its physical 4 KiB page. An uncached
TLB alias puts the substituted LW, SW and ALU instructions at
the same CPU PCs in each layout. Direct KSEG1 entry to the same
physical bytes controls for translation. A two-instruction stub
either primes the same alias or runs through KSEG1 after a TLB
write, giving separate warm and cold instruction translations.
The original TLB entry and PI domain registers are restored.

The LW reads a guarded word from a separate cartridge page.
The SW writes that word to halted IMEM from either the load
register or an equal independent operand. There are controls
for each operation alone and for both ALU substitutions. SW
can immediately follow LW or follow one intervening slot. The
single and three-group unrolled runs share their final group
at the same PCs. A two-trip loop uses a taken BNEZ with an
executed delay slot and the adjacent independent arms. An
accumulator makes the load result live on every trip. The
ROM checks its value, an execution marker, the store words
and both guards.

The warm caller gates six DPC-referenced Count openings just
after a rising RI BANK bracket. Both Count triplets recover
enclosing CPU clocks. Three in-body registers retain entry,
last-group and terminal Count stamps. The short entry doubles
as its last-group tap. The post-close BANK sample checks that
the complete window fit the quiet interval. Timing grades
use the actual `40/12/07/03` PI Domain 1 tuple and the identified
SummerCart64 2.20.2 firmware. They cover the absolute spans,
signed interaction, dependency contrast, length growth and
cold entry cost at each phase. Other cartridges retain the
functional and fixture checks and report the raw timing.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cds-forward.z64 2471 2
python3 -B tools/scope_mailbox.py select accu64.z64 cds-reverse.z64 2471 3
python3 -B tools/check_cart_data_store.py forward/mailbox.bin --reverse reverse/mailbox.bin --check
```

[VR4300 User's Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

### Cartridge-issued VI read followed by a local store

**#2471 CVS1** uses selectors `0x04` and `0x05` for forward and reverse
traversal. Each visit executes four two-instruction slots. A register
move and NOP form the sham. Active slots use a VI or PI register LW,
followed by a NOP, an SW with a preloaded value, or an SW with the LW
result. Both SW operands produce the same word at the same halted IMEM
address. The one-pair case keeps three sham slots, preserving the
opening, closing, and return instruction offsets of the four-pair
case. The mixed case reads CONTROL, V_SYNC, H_SYNC and LEAP in that
order. Repeated WIDTH and parked PI_STATUS reads serve as controls.

Each body starts at offset zero of a 512-byte PI page. All demands and the
return fit within that page. The cached control executes an identical
copy at a fixed I-cache address. Domain 1 is `40/12/07/03`. The fixture
settles an empty vertical window and stops VI before measuring. The
DPC-referenced CPU phase gate follows a bracketed RI BANK edge with
refresh enabled. Both exterior Count triplets recover CPU clocks across
the complete call. The inner Count stamps separate cartridge entry and
return from the measured slots without interrupting any LW/SW pair.

The signed comparisons are LW minus sham, independent SW minus elapsed
LW alone, and dependent minus independent SW. Additional inspection of
the one- and four-pair runs identifies accumulation over repeated slots.
Use the common RI age and phase in each comparison. Compare cartridge
and cached contrasts to test for interaction with cartridge fetch
restart. The paired interval includes issuing the load, any consumer
interlock, and subsequent opcode fetches.

The ROM checks the load values, destination words and guards, idle
device state, and BANK and Count apertures. It scores phase-specific
absolute intervals, entry and return taps, and signed increments for
the warmed issuer. The cartridge timing checks also require the
identified SummerCart64 2.20.2 firmware. The transition from cached
to cartridge issue removes the measured dependency increment, while
the cost of adding the store changes with both the issuer and the
length of the train.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cvs-forward.z64 2471 4
python3 -B tools/scope_mailbox.py select accu64.z64 cvs-reverse.z64 2471 5
python3 -B tools/check_cart_vi_store.py forward/mailbox.bin reverse/mailbox.bin --json
```

[VR4300 User's Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console and native qualification](qualification/timing-state.md#cvs1-vi-read-and-immediate-imem-store)

### Cartridge-issued local store position and following demand

**#2471 CWM1** extends the CVS1 sampler at selectors `0x06` and
`0x07` in reciprocal order. It holds four LW/SW slots between the
same in-body Count reads in a twelve-instruction image. Each cartridge
variant starts at offset zero in its 512-byte PI page. The warmed
RDRAM control runs at the same cached address across variants.

The main set reads VI_CONTROL into four registers and independently
writes to halted IMEM at `0xa4001a00` through `0xa4001a0c`. The
store mask selects the first, middle (second), or last slot, the
first two, three, or four, the last two, or alternating slots.
With all four loads replaced by register moves, every following
opcode still comes from the same issuer. A separate pair omits
only the second LW, with and without the preceding first SW.
Three arms repeat each endpoint control with halted DMEM as the
store target or idle PI_STATUS as the load source.
[VR4300 User's Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)

The warmed caller uses the CVS1 DPC origin and six Count/CPU launch
phases inside a checked rising RI BANK interval. Scanout is stopped
after an empty vertical window. Both Count triplets retain exact
enclosing CPU clocks. The entry, body, and return taps retain Count
resolution. The ROM checks all payloads and neighboring guards,
halt and IRQ state, restoration, and aperture matching. With the
qualified SummerCart64 timing tuple it also checks the inherited
sham, four-LW and four-pair timing controls and the entry/return
scaffold. The new mask costs are reported as signed differences
within each phase and placement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cwm1.z64 2471 6
python3 -B tools/check_cart_word_store_masks.py cold-a/raw.bin cold-b/raw.bin --json
```

### Cartridge-issued SP store with a following load

**#2471 CGT1** uses reciprocal selectors `0x08` and `0x09`. It runs
a twelve-instruction cartridge image from offset zero of a 512-byte
PI page. One optional independent SW to halted IMEM at `0xa4001a00`
stays at the same instruction offset. A following LW or equivalent
register move occupies either the next instruction or the slot after
one NOP. The LW selects VI_CONTROL, disjoint halted DMEM at
`0xa4000f6c`, or MI_VERSION. The store value and destination stay
fixed across all three sources. A separate tail pair moves the SW
between the two slots immediately before the closing MFC0 and
uses matching NOP visits.
[VR4300 User’s Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)

The warmed CWM1 caller uses the DPC Count origin and a bracketed
rising RI BANK edge to cover all six opening phases with VI stopped.
The two outer Count triplets give exact enclosure in CPU clocks.
The entry, body and return taps retain raw Count resolution. Domain 1
LAT changes between `0x40`, `0x41`, and `0x42` from the cached
overlay. Pulse width, page size, release and Domain 2 stay fixed.
The ROM checks both domains before and after every block and after
restoration. It also scores the readback, guarded store, aperture
and settled state. Timing contrasts are diagnostic.

For each source, LAT and opening phase, subtract the standalone SW
and LW costs from their joint timing. Repeat with the intervening NOP
at the same opening. The matched sham retains its cartridge opcode
fetches in both cases. The tail contrast compares SW-to-MFC0 with
SW-to-NOP-to-MFC0 without another data request.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cgt1.z64 2471 8
python3 -B tools/check_cart_sp_turn_gap.py cold-a/mailbox.bin cold-b/mailbox.bin --json
```

### Persistence of the cartridge-issued SP store interaction

**#2471 CTP1** uses reciprocal selectors `0x0a` and `0x0b`. The
CGT1 caller runs a twelve-instruction page-local body with zero
through four intervening NOPs between a fixed, independent IMEM SW
and a LW or matched register move. The body keeps the entry and
closing Count stamps, JR and its delay slot at the same offsets. An
independent integer operation remains after every LW, including
the four-NOP case. The store target and value and the VI_CONTROL,
MI_VERSION and disjoint DMEM sources are the same as in CGT1.
[VR4300 User’s Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)

The main SW occupies word 2 of the cartridge body and the LW or
move occupies word 3 through 7. The MI_VERSION gap-one crossover
moves both instructions one word later. Its no-store visitors
reuse the main gap-two bodies at the corresponding read or move
offset within the page. Each variant starts at offset zero of a
512-byte PI page.

The scope crosses LAT `0x40` and `0x41` with the same six actual
DPC-referenced phase openings and quiet rising RI BANK bracket.
The guest scores each read, store and guard, PI tuple and
restoration, stopped VI, and matched aperture. The host decoder
retains the four raw arms and their joint-minus-singles contrast
in enclosing CPU clocks and the entry, body and return Count
intervals.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ctp1.z64 2471 0a
python3 -B tools/check_cart_sp_turn_gap.py cold-a/mailbox.bin cold-b/mailbox.bin --json
```

### Odd PI LAT load sampling and return

**#2471 CLO1** uses selectors `0x0c` and `0x0d` for the no-store
arms in reciprocal order. MI_VERSION, VI_CONTROL, a seeded word in
halted SP DMEM, and the advancing DPC_CLOCK each have a register
sham. The store slot is a NOP. The LW or sham moves from
word 3 to word 4, either followed immediately by a use of the result
or by an independent register move with the same destination. Cached
bodies at LAT `0x40` supply the instruction-delivery control. Selectors
`0x0e` and `0x0f` repeat the independent arms at LAT `0x40` and `0x41`
with and without the IMEM SW, across gaps of zero, one or two NOPs.
[VR4300 User’s Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

Each cartridge body begins at offset zero in its 512-byte PI page.
The two inside Count taps and the return stay at the same offsets.
The copied caller warms the full instruction path and live reference
lines before acquiring a rising RI BANK bracket with refresh enabled,
VI stopped and SP halted. It takes both DPC_CLOCK references at the
same cached PC and Count half at phase four relative to the calibrated
DPC Count origin. The first reference finishes before the separate six-phase
opening gate. The second follows the closing triplet and RI check.
The packet retains both references, the Count half witnesses and the
body result and consumer registers. The references normalize a body
CLOCK sample into half CPU clocks and bracket it with the reference
read duration and tick quantization. Keep that aperture when
interpreting close sample projections.

The timing grade covers NTSC with Expansion Pak, direct SummerCart64
boot and firmware `00020014` revision 2. On this setup the independent
cartridge LW costs 21/24 CPU clocks on VI and CLOCK, 27/30 on DMEM,
and 9/12 on MI for even/odd LAT. The neighboring LW position preserves
these totals. A dependent consumer adds three clocks to even-LAT
cartridge MI and one clock to every cached load.

The guest checks the reference progression and aperture, readback,
consumer, neighboring IMEM guards, BANK intersection, stopped beam,
PI tuples and restoration. It scores the enclosing call duration,
matched load costs and normalized CLOCK projections at each realized
phase. The decoder reports paired differences in
CPU clocks and the CLOCK projections and apertures in half CPU clocks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 clo-forward.z64 2471 0c
python3 -B tools/check_cart_load_odd.py cold-forward/mailbox.bin cold-reverse/mailbox.bin --json
```

### Cartridge load at the cached return

**#2471 CLO1** selectors `0x10` and `0x11` move the return around
the same word-3 LW or register sham. Each body starts at offset zero
in its PI page. The controls run the original stream, put LW in the
JR delay slot, place it immediately before JR, or put one independent
instruction between LW and JR. A fifth arm repeats the delay-slot
case with JR aimed at two more instructions in the same cartridge
page before returning to RAM. VI_CONTROL, DMEM, MI_VERSION and
DPC_CLOCK use the same matrix at LAT `0x40` through `0x43`. The cached
cohort covers the original stream and the three direct return forms.

The shortened bodies jump to a warmed RAM pad. Its first Count
stamp records the landing, and independent padding holds the
executed body and pad length at twelve instructions. The wrapper
warms the pads and fixes the independent consumer before launch.
The guarded DPC origin, both exterior CLOCK reads, and the six
opening phases use the same sampler as the original scope. A
fresh rising RI BANK bracket bounds the full enclosing window
with empty scanout and a halted RSP. The grade checks each
enclosing duration, matched load cost, CLOCK projection and cached
pad duration. A failed reference, including a cached reference,
is a setup failure. [VR4300 User’s Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

The decoder keeps the normalized CLOCK sample and its aperture
separate from completion. Its signed comparisons use the
register sham at the same return placement to account for the
changed instruction path.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 clo-edge.z64 2471 10
python3 -B tools/check_cart_load_odd.py edge-forward/mailbox.bin edge-reverse/mailbox.bin --json
```

### FST1 store width and cartridge fetch handoff

**#2511 FST1** uses CPW1's warmed cached caller and RI opening.
Cartridge bodies issue one or eight NOP, SW or aligned SD slots
to halted SP DMEM and a guarded 64-byte uncached RDRAM control.
All stores start at the upper word of an aligned doubleword and the
ordered LW always reads the upper word of the last slot. SP DMEM
keeps the low word unchanged on SD, as checked by PSW1 (#2470).
The RDRAM control checks both SD words.

The CPU interface sends an address and one data cycle for SW, and
an address and two data words for aligned SD. A two-SClock SW
request at the NTSC clock ratio would add about 1.5 Count per slot
if interface occupancy limited the exchange. EOK, store-buffer
overlap and target service can change the observed CPU time.
[VR4300 User's Manual §§12.6.3–4 and 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=309)

The ingress arms move a single cached SW between the JALR delay
slot and PCs two, four or eight instructions before JALR. They
keep the same JALR, ROM NOP entry, ordered LW and return PCs.
The all-NOP caller opens the same comparison. The ROM offers
page-aligned entries for every pack offset and checks the selected
cartridge code against the loaded overlay before executing it.
The sampler warms the full cached caller, including its return,
and makes no stack or sample writes between the opening and return
stamps.

The packet retains the caller opening triplet, the first internal
stamp, the end of the store slots, the dependent read and both
sides of the ROM return. The decoder reports each interval and
the signed differences within each visit and phase. The ROM
checks the absolute and signed timing windows on SummerCart64
firmware `00020014`, revision 2, with Domain 1 `40/12/07/03`.
Both PI domain tuples are inherited and checked after restoration.
A completed USB transfer can leave an idle PI interrupt pending.
The sampler preserves the latch with CPU interrupts masked.
The sampler issues no DMA and leaves the cartridge timing registers
untouched. Default runs all six CPU phases in both reciprocal orders.
Parameter 1 starts with the reverse order.

Parameters 2 and 3 run those same bodies with the shared DPC origin
in forward-first and reverse-first order. Each visit still brackets
the rising RI BANK edge and pairs with the same-length idle body.
The origin, observed Count half, and realized phase are available
on each supported cartridge and on native replays. Exact cartridge
timing uses the same identity and Domain 1 gate.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 fst1.z64 2511 1
python3 -B tools/check_cart_fetch_turnaround.py --json mailbox.bin
```

[Original-console qualification](qualification/timing-state.md#fst1-store-width-and-cartridge-fetch-handoff)

### FSP1 store position during cartridge fetch

**#2514 FSP1** extends the eight-slot RDRAM arm of
[FST1](#fst1-store-width-and-cartridge-fetch-handoff). The cartridge
copies share a 512-byte page offset and a 64-byte instruction footprint.
They use FST1's fixed warmed caller, RI BANK opening, six CPU phases,
ordered LW at body offset +40, and JR at +56. Both orders retain the
full guarded range, saved and restored VI state, and PI/MI status.

For SW and aligned SD, the isolated store occupies either slot 0 or
slot 7 and targets the same address, physical `0x1b0a38`. The two-store
arms place it at slots 0 and 7 or slots 6 and 7 and use the same two
addresses in the same order, `0x1b0a30` then `0x1b0a38`. The full SW
and SD controls retain FST1's eight different addresses. Every visit
checks both halves of each doubleword and the surrounding guard. The
LW remains an ordered dependency on the upper word of the last address.

The second NOP control swaps the first Count stamp with the next
instruction. Its other Count stamps, ordered LW and return offsets
stay fixed. This measures how one uncached opcode fetch divides the
entry and issue intervals. The intervals include opcode fetches and
the CPU-visible cost of the stores. SysAD uses one SW data cycle and
two aligned SD data cycles after the address phase.
[VR4300 User's Manual §§12.6.3–4 and 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=309)

Default runs both reciprocal orders for all six phases. Parameter 1
starts in reverse. On the same qualified SummerCart64 configuration
as FST1 the ROM scores absolute entry, issue, ordered-load and full
call spans, as well as signed comparisons to the matched NOP control
and between positions and widths.

Parameters 4 and 5 use the same DPC-referenced launch as #2511
parameters 2 and 3. NOP8 and its shifted-stamp peer preserve the
equal-length caller and internal timing controls.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 fsp1.z64 2514 1
python3 -B tools/check_cart_fetch_turnaround.py --json mailbox.bin
```

[Original-console qualification](qualification/timing-state.md#fsp1-store-position-during-cartridge-fetch)

### FPR1 row priming during cartridge fetch

Parameters 2 and 3 of **#2514** select the FPR1 scope. It uses FSP1's
NOP8, first-only SW and first-only SD cartridge bodies with the same
warmed call, RAM sink, and final dependent LW. Both orders cover all
six Count phases. The fixture crosses an empty vertical window and
stops VI. After the +512 Count rising-BANK gate it opens known reset
rows at `0x1b1a80` and `0x221a80`, then primes one guarded word.

| Treatment | Physical address |
| --- | --- |
| Sink row | `0x1b0a80` |
| Another row of the sink bank | `0x1b1280` |
| Another bank | `0x221280` |
| Sham | Register instruction at the same read slot |

The prime starts at the common BANK-relative gate of +576 Count.
A second register-only gate equalizes the time to the warmed caller
across the different read latencies. The packet records the actual
prime bracket and opening stamp, the read and reset words, the caller
and cartridge brackets, and the last RI sample. The wrapper keeps the
prime stamps and data in registers through the call. The guest checks
the launch phase, that the path ends before the expected refresh
opportunity, and that BANK and the peripheral state match. It verifies
the store words and guards and scores issue, ordered-load and caller
contrasts against the matched NOP8 and sham.
[Original-console qualification](qualification/timing-state.md#fpr1-row-priming-during-cartridge-fetch)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 fpr1.z64 2514 2
python3 -B tools/check_cart_fetch_turnaround.py --json mailbox.bin
```

### PFC1 PI cursor during cartridge opcode fetch

**#2515 PFC1** uses a warmed cached caller and 64-byte uncached
cartridge bodies with the same page offset. The body reads
`PI_CART_ADDR` once at +24, immediately before JR at +52,
or in the JR delay slot at +60. The taken-branch pair skips
two words and places its optional cursor load in the branch's
delay slot at +44. The marker checks that control reaches the
taken target. Both branch arms return through the
same JR offset as the straight-line bodies.

A same-length ROM NOP sham records the final cursor. The two
cached controls read the cursor at the same offset in cached code.
Only one of those controls executes a cartridge data LW. Its
returned data word has a literal check. In the ROM arms the
reported reference is the physical opcode address, or the JR
delay-slot address for each sham. In the cached arms the reference
is the physical cartridge data address.

The cached return path takes a Count triplet, then reads PI_CART_ADDR,
PI_STATUS, and PI_CART_ADDR again before publishing any samples. The ROM checks
that the two cursor values agree, PI remains idle and error-free,
and the PI interrupt latch is preserved. It also checks the same
PI domain tuple and MI mask after cleanup. The test accesses PI
through reads of registers and cartridge data.

Count transfers execute in the cached caller to set the launch
phase. The raw packet retains the RI
opening, each cursor value and each physical reference. The cursor
can establish that a following opcode address was reached by the
time of the LW. The fixtures sample register readback, with fetch
ordering between those observations left open. See the pipeline
and system interface descriptions.
[VR4300 User's Manual §§4.1–4.2](https://hack64.net/docs/VR43XX.pdf#page=60) ·
[§§12.7.2–4](https://hack64.net/docs/VR43XX.pdf#page=322)

Default uses all six CPU phases in both reciprocal orders.
Parameter 1 starts in reverse. The pinned SummerCart64 firmware
and Domain 1 settings also enable exact cursor checks in the
guest result row.

Parameter 2 brackets the early LW and the taken branch with register-only
Count taps. Each visit replaces at most one existing NOP, and the
taken branch's last tap occupies the JR delay slot. The cursor load,
branch target, 64-byte body size and opcode offsets in the cartridge
page stay the same. The untapped body provides a matched control for the
whole-window time. Every tap visit launches from its measured DPC
origin. The opening Count triplet records the actual phase and Count
half for comparison across machines. The exact cursor and timing
grades still use the qualified cartridge and PI domain settings.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pfc1.z64 2515 1
python3 -B tools/check_cart_fetch_cursor.py --check --json mailbox.bin
```

[Original-console qualification](qualification/timing-state.md#pfc1-pi-cursor-during-cartridge-opcode-fetch)

### PBA1 cartridge word service during PI busy

**#4145** issues a single posted write to the unused high PI address
used by #1267. A warmed caller crosses the delay from the store to
the successor across the busy interval. Its jump enters the end of a
cached TLB page and the return delay slot executes the first word of
the adjacent uncached cartridge page. The ROM word and the posted
latch are both independent `ORI v0,zero,imm` instructions with
different immediates. A fresh data LW of the same cartridge word is
required to return one of those two encodings before the opcode arm.

The matching hot and data arms use the same cached even page and
a warmed RDRAM odd page. A separate redirect places both JR and its
delay slot in the even page. It retains the cursor at the same
boundary without using the cartridge word architecturally.
The posted-write row uses the qualified SummerCart64 firmware and
stretches Domain 1 latency and pulse width as in #1267.
[VR4300 User's Manual §4.2](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=94)

**#4146** uses the independent read-only DMA control. It transfers
64 bytes from a disjoint cartridge page to a private guarded RDRAM
sink, with the original Domain 1 tuple. The data, cached and redirect
arms run with the same launch and sampling path.

The guarded DPC origin sets six launch phases following a fresh
RI BANK bracket. Count triplets surround the launch, runway and
return. A separate hot arm observes busy and the DMA cursor without
reading the cartridge in the aperture. The result retains the
post-return status bracket, cursor, tag and raw MI.PI, followed by
an independently collected settled state and payload checks.
The test restores the TLB slot, PI cursors, PI timing and VI state.

Argument 0 runs the compact controls. Arguments 1 and 2 run the
expanded schedule in opposite cohort order.

## I-cache collision at a helper return

Run ID 1513 on NTSC with `RUN 1513`. The body uses the same 96
register-only steps as #1492. A scratch-resident wrapper explicitly
warms it before every visit and brackets the call with Count triplets.
An initial rewarm visit exercises the helper and the wrapper’s
return path before scoring. Two register-only Count reads replace NOPs
at `0x801a03ec` and `0x801a03f8`, beyond the indices the helper can
displace. The three-clock spacing resolves the checkpoint's Count half.

The helper visits eight lines whose I-cache indices overlap the
body. It returns from word six of its last 32-byte line, and the
NOP delay slot is word seven. The next sequential line has a
different tag at the index of another warm body line. This tests
whether the return incurs an extra body refill. A second arm
rewarms after the colliding helper. A third runs identical helper
bytes at disjoint indices. The wrapper and its return path use a
separate group of indices. The ROM checks the helper path count,
the body signature, installed instructions, quiet device state,
and elapsed CPU clocks at the checkpoint and at return in each arm.

The wrapper waits past a bracketed RI BANK transition after running
the helper, primes the body page with one uncached read, and gates all
six CPU/RCP opening phases. Rewarm and relocated both take 296 clocks.
The collision takes 641, 640 or 642 by opening residue modulo three.
All three arms take 168 clocks from the checkpoint to the timed return.
Use `RAW 1513` to save the phase, RI bracket, raw Count witnesses,
addresses, signatures and device state. Decode with
`python3 tools/check_icache_redirect_collision.py packet.bin`.
Supply `--reference` for each console packet to compare absolute
durations and signed collision-minus-control intervals.
[Console qualification](qualification/memory-map.md#phase-conditioned-i-cache-return-collision)

## Installed RDRAM store-to-load turnaround

#2503 (SRT1) runs an authored CPU loop from halted SP DMEM
at `0xa4000200` and repeats it from IMEM at `0xa4001200`.
The data is installed KSEG1 scratch at `0xa01caa40`. The
first store targets +4. The LW targets +4 or +8 within the
same 2 KiB physical page. The last two stores target +0 with
distinct payloads. Register shams occupy the memory slots in
the isolated controls.

The six arms are all-register, LW, first SW, SW→LW, all
three SWs, and the full SW/LW/SW/SW group. Zero, one or
four independent ALU instructions precede the LW slot.
The remaining ALU instructions follow the final store slot.
The branch and instruction count of the register stream remain
fixed across the gap treatments. One group brackets
isolated cost, and 32 groups measure the repeated stream.
The operation order reverses on the second visit.

The test inherits ordinary AUTO and writes no RI registers.
It blanks scanout before staging either issuer. The shared SAM1
rising RI BANK launcher uses a 381-Count lead for the isolated
one-instruction gap and 384 Count for the other ordinary groups.
All 32-round groups with zero or one intervening instruction
and the 32-round four-gap DMEM peer group bracket nine BANK
changes. They count skipped horizontal opportunities when
projecting the brackets onto the launch opportunity. All six arms
use the same lead from the center of the intersected bracket.
The refined zero-gap groups use 399 Count. The one- and four-gap
refined groups use 396 Count. Each visit primes the copied
launch path. The deadline poll and jump to the SP body fit in one
instruction-cache line.
The packet retains the observed BANK brackets, launch-gate releases
and Count openings.
The bounded fallback records a missing edge in models with a
static bank bit.

The raw packet retains the closing loop Count, a separate
post-SYNC Count, and the Count after a same-address uncached
read and dependent use. Every group checks its loaded word.
The test also checks the drain word, settled destinations,
untouched guards and installed instruction words, then
restores the staged SP and RDRAM contents. The manual
describes uncached stores as buffered and gives the ordering
role of a subsequent uncached read. The scope keeps the SYNC
marker and the read-completion witness separate.
[VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Uncached read before a clock transition](https://hack64.net/docs/VR43XX.pdf#page=254) ·
[Chapter 16, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

The pair interaction is pair minus SW minus LW plus sham.
The full interaction uses quartet minus the three-SW arm
minus LW plus sham. Subtracting those interactions isolates
the change attributable to adding the two final SWs to the
pair. The decoder gives signed differences for the elapsed,
through-SYNC and ordered readback windows.
The ROM grades the paired and full interaction for the
32-group train at overlapping refresh-relative openings.
It also scores the isolated load and store costs, register
controls and ordered readback tail.

```sh
# RUN 2503, then RAW 2503
python3 -B tools/check_sp_ram_turnaround.py --summary report.bin
```

## Absent RDRAM loads from halted SP DMEM

ID 1493 places an authored CPU
body at `A4000A00`. It runs 120 groups with the same branch
decisions and instruction count in both arms. At one fixed
opcode slot, the LW reads `A0BB0804`, or the sham writes zero
to the same register with ADDU. The returned checksum depends
on the zero result and the final branch path. Four visits
alternate which arm runs first.

The guest requires 8 MiB, the measured MI version and enabled
refresh. It retains raw SP, MI, DPC and RI state immediately
outside each timed body. Three installed words around
`A03B0804` are checked before and after each arm and restored
at the end. The code and adjacent DMEM guards are also checked.
The absent address is read-only. The cached wrapper retains
separate raw Count samples for entry, return and post-SYNC.

```sh
# USB commands on accu64.z64: RUN 1493, then RAW 1493
python3 -B tools/check_sp_absent_load.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-timing
```

The optional timing check keeps the paired LW-minus-sham
Count by visit order and compares it with distinct console
captures. The opcode and SP-local data controls retain their
own cartridges.
[Console qualification](qualification/memory-map.md#absent-rdram-loads-from-halted-sp-dmem)


## Absent RDRAM load-use spacing from SP DMEM

The companion `sp-rdram-absent-spacing.z64` executes all four
arms at `A4000A00`. The LW from `A0BB0804` always occupies
`A4000A04`. Two integer updates and a NOP move from after
the dependent branch and its delay slot to before them.
Both schedules use eight issue slots per group, the same
register-only zero-producing sham in the LW slot, and
the same zero-path checksum. The four visits reciprocate
schedule and LW/sham order. Each arm exports raw
`MI_INIT_MODE` and `MI_INTR` in addition to the original
idle and installed canary context. Access to absent memory
remains read-only.

Use ID 1494. Use `tools/check_sp_absent_load.py`
with two cold packets from the spacing cartridge for its
own paired and signed timing comparison.

[Console qualification](qualification/memory-map.md#absent-rdram-load-use-spacing-from-sp-dmem)

### Cold absent-load spacing with refresh paused

#4011 runs a standalone matrix from the same halted-SP DMEM entry at
`0xa4000a00`. An uncached word load addresses `0xa0be0804`. The three
arms use zero, one, or two loads at fixed PCs, replacing unused turn
slots with register-only zero producers. The ALU routes move the
first use from the next instruction to the fourth and keep the same
not-taken branch and delay slot. A separate branch pair uses the
immediate loaded register or register zero at the same branch PC.
Both LW results and the checksum survive to the cached caller. The
nearby installed data and its two canaries use the same offset in
base RDRAM. The absent target is read-only. The manual describes a
one-clock load-use interlock on a cache hit and a longer interlock
when data is still being fetched. The absent uncached service and the
overlap with SP instruction fetch are hardware measurements.
[VR4300 User's Manual §§4.6.5–4.6.7](https://hack64.net/docs/VR43XX.pdf#page=110)

The original #1494 branch-spacing fixture remains the refresh-enabled
holdout. #4011 crosses each arm with refresh enabled and briefly
paused. It uses the shared refresh recovery and waits for the same
rising RI BANK edge before each window. An independently acquired
DPC reference gates the actual pre-call Count triplet to one of six
CPU/RCP phases. The launcher warms its cache lines before the gate
and leaves all timed samples in registers until after the DMEM
worker returns. Readback of RI and MI, the edge and pause brackets,
the full Count taps, the installed canaries and the checksum are
retained. Cleanup restores refresh and the installed words before
publishing the packet.

The scored sham takes 368, 367, or 369 CPU clocks by opening phase
modulo three. Each absent read adds 30 CPU clocks, and a real first
read adds a further three when its result feeds the immediately
following ALU operation or branch. The second read adds 30 in either
route. The model predicts every individual arm in both refresh states.
These are complete fixed-body interval differences. The scope does
not locate a separate absolute load-return edge inside the SP fetch
sequence.

Select `1` for forward order or `2` for reverse order on separate
direct cold NTSC boots with the Expansion Pak. The pause scope
requires a cartridge selection. It stays out of automatic and warm
runs. The decoder retains CPU-clock intervals and signed adjacent
and fourth-slot contrasts at each phase.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 alp1.z64 4011 1
python3 -B tools/check_absent_load_pause.py mailbox.bin --check
```

### Absent RDRAM load and MODE timing from SP DMEM

`RUN 1494 00000001` through `00000008` select the SAM1 timing
cohorts. CPU code runs at `A4000A00` with the RSP halted, or from
a self-prefilled cached image at `801AA000`. All ordinary data
stores target DMEM. Four arms independently redirect the data LW
to `A0BE0804` and the MODE slot SW to `A3F7FC0C`. The MODE store
and its DMEM sham use the same timed instruction slots
and MI upper-mode gate sequence.

Before the first MODE write, the guest checks 8 MiB and confirms
zero masked MODE and device type at both absent selectors. It
also checks the four installed selectors and zero readback at
the absent data addresses. The same selector and data checks
run after the cohort. RI and refresh settings remain inherited.
The guest restores its canaries, programmed video state, and
the exact SP DMEM words it changed.

The interleaved and grouped schedules move the local stack SW
while retaining the operation and branch counts. Parameters 1–4
use the SP DMEM issuer. Parameters 5–8 use the cached issuer.
Each set orders its cohorts as 64 interleaved, 64 grouped, 256
interleaved and 256 grouped. The packet retains nested Count
brackets for loop execution and ordered completion. The decoder
reports signed load and MODE contrasts and their interaction.

Repeated stores to the absent data range are a separate discovery
case. Their closing selector reads changed even with the MODE
write suppressed. The all-DMEM control retained the starting
readbacks. The failed guards and measured prefixes are retained
in the discovery archive indexed by ROM SHA-256
`e6b542b6fa721e4f3012e3288436cdd28174cd7e5920f900e20a554ddc721147`.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sam1.z64 1494 1
python3 -B tools/check_sp_absent_mix.py capture.bin --check
```

#### MI gate controls

`RUN 1494 00000009` compares three variants of the 64-group
interleaved loop from each of the existing DMEM and cached issuer
addresses. The two gate slots issue the original MI_INIT_MODE set
and clear commands, write those same words to two private DMEM
destinations, or execute register-only instructions. The center
SW and the ordinary data and stack accesses target DMEM in every
variant. The loop PCs, branches and all three SYNC slots are
fixed. Each issuer runs the three variants in both orders with
launch leads of 384 and 1,792 Count from the upper bracket on a
rising RI BANK edge. The launcher
warms the cached image before taking the edge bracket, then
launches without polling RI inside the Count interval.

The packet retains Count for the loop and through its trailing
SYNC, with the installed canaries, both DMEM store witnesses,
and device state before and after each arm. It also retains the
edge bracket and actual opening Count. MI readback must
match the original state. The selector preflight and closing
sweep verify the RDRAM configuration. The fixture keeps VI
stopped and RI refresh enabled. The VR4300 manual defines SYNC as
a NOP. The through-SYNC stamp defines an observation point in
this fixed stream. [VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf#page=524)

The repeated absent-data-write holdout stays outside this
scope because its earlier console control changed installed
RDRAM selector readback even with the MODE store suppressed.

[Console and emulator qualification](qualification/memory-map.md#sam1-mi-gate-and-local-store-timing)

#### SP-local store and load order

`RUN 1494 0000000a` replaces the two gate slots with register
operations and holds them there in every arm. The interleaved
64-group loop keeps its first LW, later stores, SYNC slots and
branch positions. The independent slots at entry `+0x64` and
`+0x68` select SW and LW, SW alone, LW alone, or two register
operations.
The LW and its register substitute deliver the same marker to
the subsequent consumers. The SW has its own sink, which the ROM
checks for the final store value or the untouched canary.

The loop runs from DMEM and from a warmed cached image, with
all data in DMEM or all data in IMEM. Each combination exercises
both visit orders at the two RI-bank-relative launches used for
the gate scope. The fixture keeps the RSP halted and checks its
PC and status, RI state, MI readbacks, the stack witness and
the retained data sinks. It uses no MI writes or RDRAM register
transactions. The decoder records the SW and LW excesses and their
interaction in Count, both for the loop and through the trailing
SYNC.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 local-order.z64 1494 0000000a
python3 -B tools/check_sp_absent_mix.py capture.bin --check
```

[Console and emulator qualification](qualification/memory-map.md#sp-local-store-and-load-order)

#### Continuing SP fetch after a posted write

SFH1 (#1494 selectors `0x0b` and `0x0c`) uses the qualified SAM1 MI
gate pair and one inner SW. The inner slot writes the far absent MODE
selector at `0xa3f7fc0c`, writes a guarded DMEM or IMEM word, or runs a
register-only sham. The code executes from fixed DMEM, IMEM and
warmed KSEG0 addresses. The active slot is either straight-line or
in a branch delay slot, with a redirect to an equivalent suffix. The
suffix inserts 0, 1, 2 or 4 independent slots after the MI clear.

The 576-visit matrix sweeps all six CPU/RCP phases from a guarded DPC
origin. Each visit starts inside the same rising RI BANK interval.
The ROM checks that each four-way comparison shares a BANK age and
scores the full Count tuple for each opening phase, including the
Count half at the body return. It records the inner body, through-SYNC
close and a separate dependent DMEM load and return. Writes to the
packet follow the dependent load. Installed and absent selector
readbacks, both local sink and code guards, the original MI gate
state and restoration are checked.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sfh1.z64 1494 0b
python3 -B tools/check_sp_absent_fetch_handoff.py capture.bin --check
```

[Original-console qualification](qualification/memory-map.md#sfh1-continuing-sp-fetch)

#### Store train during SP fetch

STL1 (#1494 selectors `0x0d` and `0x0e`) uses SFH1's guarded
DPC origin and rising RI BANK opening. The halted SP DMEM issuer
runs one fixed-width group. The leading and two final SW slots use
disjoint guarded DMEM words, with NOP shams for the absent stores.
The intervening LW reads DMEM, an installed uncached RDRAM canary,
or the qualified SAM1 absent address. The fixture checks selector
readbacks before and after each visit. Only the LW may address
absent memory.

The group follows straight-line fetch or the matched destination of
a resolved branch. The two later store slots are adjacent to the LW
or preceded by an ALU slot, which can consume the LW result or use an
independent register holding the same value. Every cut is timed in
its own visit with the same executed prefix. The five cuts include
the first point after the LW, the first point after each later SW,
and downstream closure. The outer Count halves resolve the exact
CPU-clock difference. A separate dependent DMEM read follows the
ordered tap. The ROM grades the phase, each complete timing tuple,
read and ALU values, stores, code image, and restored state.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 stl1.z64 1494 0d
python3 -B tools/check_sp_absent_store_train.py capture.bin --check
```

[Original-console qualification](qualification/memory-map.md#stl1-store-train-during-sp-fetch)

#### Mapped read with a store prefix

RIP1 (#1494 selectors `0x0f` and `0x10`) extends STL1 with the
initialized SRT1 scratch at `0xa01caa40`. The halted DMEM issuer
primes the physical page with a consumed read at `+12` and
measures a fixed LW at `+4`. The leading SW targets DMEM, the
same mapped word, the other half of its 64-bit beat, or `+8` in
another beat on the same page. The two later stores share either
DMEM or mapped `+0` and carry distinct values. Sham, first-only
and both-store arms retain the same slots. Independent visits
cut before the leading SW, after each memory operation, and
downstream. The post-SYNC tap precedes a separate dependent
read of mapped `+0`.

In the consumer subset, three fixed OR slots precede both
mapped tail stores. The selected OR consumes the LW result
immediately or after one or two independent slots. The
independent control uses no result from the LW.

The ROM checks the guarded DPC origin, realized Count half and
rising BANK age. It grades the complete timing tuple per visit,
including the ordered post-read, and verifies which mapped
write changes the LW result and which tail marker is present at
each prefix. It also checks the priming read, code image and
restored words. Refresh stays enabled.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rip1.z64 1494 0f
python3 -B tools/check_sp_absent_ri_prefix.py capture.bin --check
```

[Original-console qualification](qualification/memory-map.md#rip1-store-placement-and-load-use)

#### External load-use and instruction supply

LCS1 (#1494 selectors `0x11` and `0x12`) compares identical
LW and consumer slots from halted SP DMEM, KSEG1 RDRAM, hot KSEG0
and KSEG0 with a cold next line. The cached and uncached
RDRAM bodies are aliases on the same physical page as the
mapped data. A consumed mapped read primes the page in every
arm. The demand at entry `+0x3c` reads mapped `+4` or
the matching SP DMEM word. The ordinary arm runs straight-line
lead slots with no CP0 instruction or store near the demand.
The second arm inserts a disjoint mapped SW to `+0` just
before the demand. In the cold arm, the caller warms the body
and invalidates only the line starting at `+0x40` before
acquiring the RI BANK bracket.

The ALU takes the loaded register or an independently prepared
register containing the same word. Immediate and one-slot
spaced consumers occupy fixed positions. The branch arm uses
the same direction and delay slot with the loaded operand or
its independent equivalent. Independent visits cut before and
after the demand and around the consumer. After the closing
triplet, the caller stamps the ordered point and consumes a
separate mapped read of the store word. The guarded DPC origin,
both Count halves and the rising RI BANK bracket remain in the
packet with the read, consumer, primer and store values.
[VR4300 User's Manual §4.6.5, load interlock](https://hack64.net/docs/VR43XX.pdf#page=110)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 lcs1.z64 1494 11
python3 -B tools/check_sp_absent_lw_supply.py capture.bin --check
```

[Original-console qualification](qualification/memory-map.md#lcs1-external-load-use-and-instruction-supply)

### MI repeat commands and active memory transfers

MIC1 (#2679) is the installed-map companion to SAM1 (#1494 parameter
9). It uses the same direct-console packet workflow and a separate
overlay. The compact Default case visits the register sham and repeat
counts 15 and 127 with the SP dry and live. The ROM checks the terminal
cursor and SP payload, the latch, the full guarded fill region, RI
alignment, and IRQ delivery and acknowledgement. The signed timing
comparisons are scope observations.

| RUN parameter | Visit |
| --- | --- |
| `0` | Compact Default coverage |
| `1` | One CPU command versus SP completion, with independent MI readback visits |
| `2` | 128-byte PI DMA and mapped RDP NOP/FullSync controls |
| `3` | Fixed consuming-store slot with earlier MODE writes, setup-only and ordinary stores, and independent tail-word reads |
| `4` | MI latch calibration after the observation window |
| `5` | Eight fixed command slots with the guarded sink after completion |
| `80`–`85` | Corresponding cohorts in reciprocal order |

The assembly runs at a fixed cached address in the probe scratch arena.
It warms every line before matching an RI bank edge, takes no stack
or data accesses within the primary aperture, and holds the raw Cause
brackets in registers until the guarded sink. The RSP worker observes
DMA_BUSY locally and marks completion with BREAK and raw SP IP2. VI
scanout is stopped and the other MI inputs are masked. Separate visits
bracket the dependent MI_MODE readback, which can itself change the
measured window. The Count marks around the instruction delimit CPU
issue. A positive latch read supplies a later observation of MI state.
SP, PI, and DP completion have separate witnesses. See the VR4300
manual on [store posting](https://hack64.net/docs/VR43XX.pdf#page=120)
and [CP0 Count](https://hack64.net/docs/VR43XX.pdf#page=164).

The command controls use no write, a zero-action MI_MASK write, a
same-count inert MI_MODE write, or an unchanged VI_WIDTH write. The
repeat command supplies count fields 0, 7, 15, 63 and 127, starting
from the same primed count. The fixture consumes any remaining repeat with an aligned RDRAM
doubleword store to a guarded region after the endpoint. The consumer
visits instead use a separate guarded doubleword at the selected
Count gate. The packet keeps the actual changed bytes, the final
latch and physical addresses. The separate consuming-read visits
bracket a CPU read of the last affected word. These reads can contend
with the requester, so their IRQ brackets remain separate from the
register-only visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mic1.z64 2679 1
python3 -B tools/check_sp_mi_command.py raw.bin --check
python3 -B tools/check_sp_mi_command.py raw.bin --json
```

### SP word returns at six cached-issuer phases

Send `RUN 1492 00000001` and then `RAW 1492`. The six openings
cover both Count halves and all three RCP-clock residues. The ROM
checks isolated reads of SP_STATUS, SP_DMA_BUSY, DMEM and IMEM,
dependent two-load and 32-load sequences in both memory banks, and
matched register-only shams. SPR1 version 2 measures the opening
relative to the independent DPC origin and a fresh rising RI BANK
bracket. The original short-arm timing limits apply to every visit.
The ROM checks the train floor per visit and retains each elapsed
sample in the packet.

`tools/check_sp_read_phase.py` decodes the opening and closing
witnesses, returned values and matched pairs from both SPR1
packet versions. Plain `RUN 1492` selects the repeated LW and SW
issuer test.

#### SP read residue and the adjacent consumer

The #1492 SPR2 selectors `0x3` and `0x4` sweep the six
CPU/RCP opening phases in reciprocal visit orders. A settled
DPC read reference defines the phase independently of the
tested SP addresses. The cached sampler fills its whole
instruction image before bracketing a rising RI BANK edge.
The phase gate runs after a short dwell with refresh enabled,
halted and DMA-idle SP, and VI stopped after an empty field.

The opening and closing Count triplets surround the same
instruction addresses in every arm. The first LW reads DMEM,
IMEM, SP_STATUS, SP_DMA_BUSY or SP_DMA_FULL. Its XOR uses the
result immediately or after a NOP, or uses a preloaded value.
The pair arms put a NOP and two address operations between
the LWs. Bit 2 from the first word selects either the same
address or the preceding word. The independent pair derives
the same address from a preloaded copy. Each sham replaces
the corresponding LW with a register copy at the same slot.

The ROM uses both Count halves to score the exact elapsed
CPU clocks for every visit. It checks the measured phase,
RI bracket, both returned words, the XOR result, and the
prepared SP memory and guards. It preserves the raw stamps
and values in the SPR2 packet. The Count rate and adjacent
load-use interlock are described in the VR4300 manual.
[Load interlock, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-read-residue.z64 1492 3
python3 -B tools/check_sp_read_residue.py mailbox.bin --check
```

[Console qualification](qualification/memory-map.md#sp-read-residue-and-the-adjacent-consumer)

### First and sustained SP-local CPU word reads

#4012 WRT1 compares one, 16 and 96 aligned reads of guarded DMEM
from fixed warm cached RDRAM and canonical uncached IMEM. The fixed
address arm reads the first word throughout. The dependent arm uses
bit 2 of each returned word as the next byte offset in a two-word
chain. Both arms check a rolling full-word signature and the two
backing words and guards. A register-only arm produces the same
values from the same instruction slots. Two and three intervening
slots separate each LW from the address consumer.

The halted RSP has an empty DMA queue. The fixture crosses an empty
VI field and stops scanout, checks that the other devices are quiet,
and verifies that the SP and DPC state is preserved. The cached
sampler warms its fixed span and the selected cached body before
waiting on a rising RI BANK edge. A guarded DPC origin and the outer
Count triplets select and check both halves of all three CPU/RCP
residues. No RI sampling or data writes take place inside the train.
The instruction spans stay fixed through the return.

The first-return arm brackets the first word with in-register Count
stamps before the address and after the selected consumer. It also
taps Count after the final checksum. The matched control uses
ordinary instructions at those slots. The enclosing triplets resolve
full CPU clocks, including closing half and residue. The packet
retains signed differences in Count and CPU clocks against the
corresponding register arm. Subtracting the one-word difference
from each longer difference isolates the sustained contribution.

Selectors `0x1` and `0x2` exercise the matrix in reciprocal order.
Selector `0x3` changes VI H_SYNC from 3093 to 2047 with scanout
still stopped, so earlier refresh opportunities cross the IMEM
train. Each opportunity admitted by the opening BANK bracket can
add a three-CPU-clock increment to this path. The ROM grades the
discrete outcomes and the signed contrast using the maximum number
of opportunities in each measured window. First-return grades
remain exact in both geometries.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrt-forward.z64 4012 1
python3 -B tools/check_sp_word_read_train.py mailbox.bin --check
```

[VR4300 load interlock, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console qualification](qualification/memory-map.md#first-and-sustained-sp-local-cpu-word-reads)

## Uncached RDRAM opcode timing within a VI line

ID 1457 executes a generated
four-iteration, four-instruction loop from one Expansion Pak RDRAM
page. The inner MFC0 Count instructions and three taken backedges
have the same instruction spacing in every launch. The controls use
an equal-slot untaken body, the same tight body through a prewarmed
cached alias, and a Count-only body at the same address. Each returns
a signature and the final iteration count. The instruction page and
its guard words are checked after execution.

The cached caller fills the warm tight body just before the cached
wait and reads Count around the full call. Assembler bounds keep the
preloader, wait and return instructions in cache indices disjoint
from the warm body. The caller also brackets VI_CURRENT immediately
before and after the call. The packet preserves
both raw Count pairs and the observed previous/new VI line reads.
Blank and visible AA0 use the same 320-wide RGBA16 geometry and beam
at lines 114 and 192. Reciprocal visits sweep requested ages. The
reference check uses actual inner openings with intersecting age
brackets and requires both beam readings to stay on the launch line.
It grades the inner and outer durations separately in the +550…+850
Count focus. Branch, warm and Count-only controls retain signed pairs
throughout the sweep.

A separate 64-NOP uncached body deliberately crosses one line at
later openings with H_START zero. It varies the passing vertical
window and automatic refresh independently, with an early same-line
control under each configuration. The crossing launcher warms its
complete cached path before the VI line anchor. Both arms wait for
a fresh BANK bracket and use the same deadline while scanout stays
active. The last old BANK read bounds the refresh-disable store to
the first 512 Count ticks of the interval. The existing opening
limit of 256 Count ticks is checked in the ROM as well as the decoder.
Refresh is restored with the live BANK bit before every recovery
interval and on a guest exception. The report retains the actual
gate words and pause length. The 6,000-Count maximum and 45 ms
recovery match the previously qualified refresh pause protocol.

```sh
# USB commands on accu64.z64: RUN 1457, then RAW 1457
python3 -B tools/check_ifetch_uncached.py report.bin \
    --reference cold-a/report.bin cold-b/report.bin
```

Use two independent cold console packets from the exact same ROM.
The decoder reports within-line and crossing timing outcomes
separately. Add `--report-only` when collecting measurements from a
failing engine. [Console qualification](qualification/memory-map.md#uncached-rdram-opcode-timing-within-a-vi-line)

### Reciprocal VI_ORIGIN controls

The same ROM also runs the tight loop at baseline origin `0038FA80`
and at `0038FC00` on line 114 or `0038F900` on line 192. Each origin
uses identical opaque RGBA16 pixels, scanout geometry and a settled
vblank write. Both the visible and H_START-zero controls retain the
passing vertical window. The test checks origin readback, the entire
union of the framebuffer contents, and the unchanged generated code.

Six reciprocal visits exercise three requested ages at each line.
Consecutive cached Count reads before the call recover its half-Count
phase without changing the timed loop. Within a boot, the decoder
pairs origins at the same line, horizontal window, requested delay
and six-slot phase with intersecting actual inner opening brackets.
Visible shifted-minus-baseline must be negative at 114 and positive
at 192 for both Count brackets. The closed inner result must stay
zero. The closed outer spread must include zero and, with two console
references, stay within the spread of phase-matched same-origin
repeats. The signed measurements and pair indices are retained.
The origin grade is independent of the within-line and crossing
grades. Version 1 captures still decode against their original
references. [Origin qualification](qualification/memory-map.md#reciprocal-vi-origin-during-uncached-rdram-fetch)

### Vertical service around a line transition

`RUN 1457 00000004` sweeps the transitions from 114 to 116 and
192 to 194 in the same NTSC geometry. H_START stays closed, SP, DP,
AI, PI and SI stay idle, and automatic refresh is paused and restored
for each visit. Two reciprocal passes cross passing and closed
V_START, short Count-only and long crossing bodies, and nine
programmed offsets from −32 to +32 Count at eight-Count spacing.

The deadline comes from intersecting eight observed preceding-edge
brackets, projected using 2,978–2,979 Count per line. A separate sample
of the following line checks that projection after the timed call.
The warmed cached wrapper uses Count alone to launch the original
uncached short and long bodies at `A0764000`. The packet retains the
raw beam witnesses, both Count halves at the cached call boundaries,
the inner Count pair, and the instruction, framebuffer, device and
refresh guards. The cached opening brackets bound launch relative to
the edge. The first inner stamp includes instruction fetch and
execution before Count is sampled.

The ROM checks that the passing-minus-closed short-call penalty falls
by at least four Count from before to after each transition in a
reciprocal visit with intersecting launches. The decoder retains signed
timings at all cuts, including the long control and the interval from
cached launch to the first inner stamp. The existing plain `RUN 1457`
still selects UIF1.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vertical.z64 1457 00000004
python3 -B tools/check_ifetch_vertical.py report.bin --reference cold-a/raw.bin --reference cold-b/raw.bin
```

[Console qualification](qualification/memory-map.md#vertical-service-around-a-line-transition)

### Count publication across instruction fetch

`RUN 1457 00000008` selects UCP1. It settles an empty vertical window
with H_START zero, brackets the edge into NTSC halfline 114 and stops
VI before the measurement. The warmed launcher starts at a +1,024
Count deadline and crosses six one-instruction launch offsets.
RI refresh is paused for the sample, restored before the report is
written, and followed by at least 45 ms of recovery.

The first MFC0 Count occupies the last word of its I-cache line.
An ADDU copies it at the first, second or fourth word of the successor
line. A later ADDU copies the same register after a second MFC0 Count.
Only the first ADDU's slot changes. The body, return branch, delay slot,
and warm cached launcher keep their scratch addresses. The guest pairs
an uncached body with a warmed cached alias and a cached alias with only
its successor line invalidated. TagLo records both lines before and after
the call.

Each visit exports the original Count values, both consumer values,
two cached Count triples, beam and RI brackets, and the code and
device checks. The triples give the start and end Count halves and
elapsed CPU clocks for the outer interval. The ROM grades the signed
early-minus-late value independently of the second inner stamp's
distance from the outer closing stamp. The decoder retains signed
entry, inner, return and outer differences with their opening and
half-Count matches. The UIF2 vertical scope retains its original
selection and packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 count-publication.z64 1457 00000008
python3 -B tools/check_ifetch_count.py count-publication.bin --check --json count-publication.json
```

[Console qualification](qualification/memory-map.md#count-publication-across-instruction-fetch)

### Count write visibility during uncached SP fetch

Cold #1457 selectors `0x0c` and `0x10` select SCR1 in opposite
initial visit orders. The scope runs the same straight-line body in
warmed KSEG0 RAM, its KSEG1 alias, halted SP DMEM and halted SP IMEM.
It compares a NOP, a write of zero and a write of a fixed nonzero
Count value. At each gap of 0, 1, 2, 3, 5 or 8 NOPs, MFC0 Count
feeds an immediate SW to a saved SP ledger. A later register copy
samples the same GPR before returning to the warmed caller.

The runner samples the idle DPC origin after reseeding Count outside
the measured window. It warms the caller and cached body, brackets
an RI BANK rise, primes the RAM body page and gates the launch at
all six CPU/RCP phases with VI stopped. A warmed closing triplet
retains the post-write Count and its half. The ROM checks the
instruction body, ledger guards, tags carried by execution, matched
BANK brackets, and timer and device restoration. SCR1 uses a
terminal cold selection because it installs fixed Count epochs.

| Fetch path | No-write CPU clocks | 0 NOPs | 1 NOP | 2 NOPs |
| --- | ---: | --- | --- | --- |
| Warm RAM | 24 | 0 / 0 | 0 / 0 | 0 / 1 |
| Uncached RAM | 640–642 | 0 / 0 | 0 / 16 | 17 / 34 |
| SP DMEM or IMEM | 575–577 | 0 / 0 | 0 / 14 | 15 / 29 |

Each pair gives the immediate SW and delayed GPR in Count ticks
relative to the written value. Zero and nonzero writes agree.
In the SP no-write control at gap zero, the immediate and delayed
samples are 45–46 and 59–61 Count ticks after the caller opening.
The write closes with Count 227 and half zero relative to the seed.
Comparison with the no-write aperture places the effective reset
near the later sample, about one uncached fetch after the position
of the bypass sample. The experiment measures these observations
at the CPU, with individual bus events unresolved.

The immediate MTC0-to-MFC0 case probes a documented CP0 hazard.
The bounds describe the measured hardware sequence.
[VR4300 User's Manual §§6.3.3–4](https://hack64.net/docs/VR43XX.pdf#page=164)
· [Chapter 19](https://hack64.net/docs/VR43XX.pdf#page=622)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-count.z64 1457 0000000c
python3 -B tools/check_ifetch_count_reset.py mailbox.bin --check
```

#### Consecutive Count acquisitions from halted SP memory

Cold #1457 selectors `0x152` and `0x153` run CCR1 in opposite orders
after the ordinary boot. The fixture uses the SCR1 caller, SP and
refresh cleanup, and a fresh idle DPC reference after each off-path
Count seed. Three entry alignments in halted DMEM and three in IMEM
visit all six CPU/RCP phase and Count-half combinations. The quiet
launch uses a rising BANK bracket at unchanged H_SYNC and LEAP.
The adjacent one-prior-read control also launches from a second age
inside that quiet interval.

The first measurement has three prelude slots like the BFH1 short
body. The prelude can carry zero, one or two independent prior Count
reads. The next slot holds MTC0 Count, MTC0 Compare or a NOP. The
Count and NOP arms use zero, one, two or eight gaps before returning
three Count samples in separate registers. A same-slot NOP can
replace the middle read. A second control replaces the third read,
while retaining the later tap and the warmed closing triplet after
the SP return. The timed SP body uses registers throughout.
[VR4300 User's Manual §§6.3.3–4](https://hack64.net/docs/VR43XX.pdf#page=164)

The consecutive values after a Count write are `0/14/29` at gap zero,
`14/29/44` at gap one, `29/44/59` at gap two and `119/134/149` at gap
eight. The third acquisition adds no resolved dwell relative to the
same-slot NOP. The guest separately checks the later Count and the
closing half. Compare and NOP retain the old Count epoch. SCR1's
immediate store and later copy both consume the same single Count
result, so that scope does not cover a wrong third acquisition with
the other samples intact.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ccr-forward.z64 1457 0x152
python3 -B tools/scope_mailbox.py select accu64.z64 ccr-reverse.z64 1457 0x153
python3 -B tools/check_ifetch_count_consecutive.py mailbox.bin --check
```

### Count publication and the immediate consumer

Cold #1457 selectors `0x1c` and `0x20` run SCT1 in reciprocal
starting orders. Each runs the same 128-byte SCR1 body through its
warmed KSEG0 and uncached KSEG1 RAM aliases. At gaps 1, 2 and 8, MFC0
is followed by a dependent SW, an independent SW to the same SP
ledger, a dependent register copy, or a NOP. The independent SW uses
the page primer value already in a register. The post-close ledger
read verifies both store arms and the untouched sentinel in the
copy and NOP arms. The register-only arm saves its early copy after
the closing triplet.

Each consumer has a nonzero MTC0 arm and a retained-Count control.
All six CPU/RCP opening phases use the SCR1 idle DPC reference,
reacquired after each off-path reseed, and matched RI BANK brackets
with VI stopped. The code image fits in one page. At fixed gap,
phase and epoch, each variant exchanges the immediate consumer. The delayed
GPR copy, caller instructions and opening and closing triplets
retain their addresses. The ROM grades the early dependent values,
delayed values and outer closing clocks at the realized phase.
The packet carries the raw stamps and both Count halves.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[MFC0](https://hack64.net/docs/VR43XX.pdf#page=469) ·
[CP0 hazards](https://hack64.net/docs/VR43XX.pdf#page=622)

In KSEG1 the register copy and dependent store see the same early
and delayed Count values. The independent SW and NOP close three
CPU clocks earlier than their dependent counterparts in the
retained-Count controls and the gap-2 and gap-8 write arms. The
gap-1 write arms share a close within each store condition. An
SW adds six CPU clocks relative to the matching copy or NOP arm
in each KSEG1 control. The KSEG0 aliases show the one-clock
dependency and equal closes for the two dependent arms.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 count-consumer.z64 1457 0000001c
python3 -B tools/check_ifetch_count_reset.py mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#count-publication-and-the-immediate-consumer)

#### Halted SP memory

Cold #1457 selectors `0x24` and `0x28` run SCT1 in halted SP
DMEM and IMEM in reciprocal starting orders. Both use the SCR1
runner, ledger and code addresses. The body exchanges the same four
consumers at gaps 0, 1 and 2. Gap zero places MFC0 immediately after
MTC0 and keeps the subsequent consumer at its original slot.
Each mapping covers six checked DPC-relative phases, retained and
nonzero Count epochs, and two visit orders. Quiet VI, RI BANK
brackets and SP, Count and timer recovery are shared with SCR1.

| NOPs after MTC0 | Early Count, dependent SW or copy | Delayed Count, all arms | Dependent SW close | Independent SW close | Copy close | NOP close |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 0 | 0 | 454 | 455 | 451 | 452 |
| 1 | 0 | 14 | 455 | 455 | 452 | 452 |
| 2 | 15 | 29 | 455 | 455 | 452 | 452 |

The table uses Count ticks for the GPR samples and CPU clocks from
the written seed for the closes. With Count retained, each store
takes 575–577 CPU clocks by phase, and each register-only arm takes
572–574. The difference stays at three clocks for matching
dependency. The one-clock close difference between dependent and
independent arms occurs only at seeded gap zero. SCT1 grades the
opening-relative or seed-relative samples and the closing Count half
on every visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-count-consumer.z64 1457 00000024
python3 -B tools/check_ifetch_count_reset.py mailbox.bin --check
```

#### Count epoch placement and independent elapsed time

#1457 SCE1 brackets the SCT1 consumers with an idle DPC_CLOCK read
on each side of the existing fixed caller and target PCs. The two
reads execute the same LW instruction. The first follows a rising
RI BANK bracket and uses a fresh DPC Count origin at phase zero.
The warmed caller then primes the original scratch page and gates
the SCT1 opening at each of six CPU/RCP and Count-half combinations.
The second DPC read follows the closing Count triplet, a drained
return, and zero through five additional warmed instructions.

| Selectors | Workload |
| --- | --- |
| `154/155` | Four consumers in halted DMEM at gaps 0, 1 and 2 |
| `156/157` | The same grid in halted IMEM |
| `158/159` | Uncached RDRAM gap 1 and CCR1's three consecutive Count reads at gaps 0, 1 and 2 |

Each pair reverses the order of all visits. The NOP, Count and Compare
arms share the consumer sequence at each gap. Scanout is stopped,
and the raw packet retains the two DPC values, both Count triplets at
each read, the subject triplets, early store or copy, later Count
values, BANK bracket and final device state.

The idle clock advances two ticks per three CPU clocks. An even
DPC delta from phase zero permits residues zero and one. The
same-PC read occupies 26 CPU clocks at residue zero and 25 at
residue one, distinguishing the plateau. Odd deltas identify
residue two and require a 25-clock read. The NOP and Compare
controls check this projection against their continuous Count
interval. The Count arm subtracts the lead-in and return durations
within their respective unchanged Count epochs. Its difference
between the independently timed close and the seed-relative close
locates the effective written epoch.

For halted SP, the dependent and independent stores take the same
physical time at gap zero, and the copy and register NOP take the
same physical time. Each store costs three CPU clocks over its
register control. The reset Count closes one clock earlier for the
dependent consumer because its effective epoch is one clock later.
The early Compare dependency affects the interior Count taps at gap
zero while the elapsed close stays fixed. Uncached RDRAM supplies a
separate positive control where the same-slot CP0 write adds three
physical clocks to the independent arm at gap one. CCR1's early
consecutive returns and later tap are checked individually.

```sh
python3 -B tools/check_ifetch_count_epoch_edge.py --check --rows mailbox.bin
```

#### Uncached instruction-word replacement

Cold #1457 selectors `180/181` run SIL1 in opposite orders. One
aligned SW in an uncached RDRAM body replaces the immediate of a
later `ORI v0, zero, tag`. The target is one through five instructions
after the store. Both tag directions and both store placements
within an 8-byte pair use the same fixed-length body and return.
The store and its target stay on the same RDRAM row.

The first control writes the replacement to a disjoint word at the
same alignment on that row. The second uses the disjoint store with
the new tag preinstalled in the instruction stream. The controls
give independent old-tag and new-tag readouts. The ROM keeps the
executed tag and verifies the entire instruction image and disjoint
region after the store drains. It checks both neighbors of each
destination as part of those images.

SIL1 uses the fixed SCE1 caller, its rising RI BANK bracket, and a
same-row uncached prime after warming the caller and scratch state.
It sweeps all six DPC-relative Count opening residues and captures
the independent idle DPC and Count closure around the unchanged
return. The preparation installs the code and invalidates the cached
alias before the shot. The store executes inside the uncached body
and the caller drains it after closing the timed interval.

In both store placements the patched body executes the old tag for
distances one and two and the replacement for distances three through
five. The uncached backing word contains the replacement at every
distance. Each control and patch takes exactly 645 CPU clocks minus
the opening phase modulo three.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 latch.z64 1457 180
python3 -B tools/check_ifetch_instruction_latch.py --check --rows mailbox.bin
```

#### Instruction replacement during halted SP fetch

Cold #1457 selectors `182/183`, `184/185` and `186/187` run SIL2
from uncached RDRAM, halted SP DMEM and halted SP IMEM, respectively.
Each target has forward and reverse visit orders. One aligned SW
replaces the immediate of a later ORI at executed distances one
through four. The disjoint and preinstalled controls use a store in
the same bank and the same slot as the patch.

The straight path and the taken branch delay-slot path have the
same number of executed words. The branch jumps to a separate,
resolved address at the matching word parity. An ORI in the skipped
fall-through would overwrite a register marker. The older-store
control substitutes a disjoint SW for an ALU at the second instruction
before the patch. Both write destinations and their neighbors are
checked after drain, along with the rest of both staged windows.

The patch executes the old immediate at distances one and two and
the replacement at distances three and four. The patched word
contains the replacement after drain at every distance. Both
alignments, both directions, the redirect and the older-store
control reproduce the cutoff. The extra older store adds 12 CPU
clocks in RDRAM, 3 in DMEM and 9 in IMEM at the same launch phase.
The ORI value and backing memory are exact checks independent of
the elapsed and interior Count grades. The fixed SCE1 caller verifies
the opening with the guarded DPC origin and RI BANK interval.
[VR4300 User's Manual, Chapter 16](https://hack64.net/docs/VR43XX.pdf#page=385)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-replacement.z64 1457 184
python3 -B tools/check_ifetch_instruction_replacement.py --check mailbox.bin
```

#### Halted SP opcode fetch with idle VI and DPC state

Cold #1457 selectors `0x188` and `0x189` run SPO1 in reciprocal
order. The CPU executes cuts of 8 and 24 independent ALU instructions
from the same KSEG1 address in halted DMEM or IMEM. Both cuts use the
same prefix, return instruction and delay slot. Replacing one ALU
slot with a store to disjoint DMEM supplies a separate control.

The fixture compares stopped VI with zero or programmed `H_START`,
active VI in the initial vertical blank, and stopped VI with a
frozen, mapped DPC list. All visits drain the same `FullSync` prefix.
The frozen visit then queues NOPs and a final `FullSync` and requires
`CURRENT` to settle inside the pending range before launch. The
two snapshots verify it stayed at that address through the cut.
The active VI visit brackets the cut in beam positions 8 through 32,
before the visible window starts at 68. The DPC clock supplies the
opening phase and a rising RI BANK bracket bounds each launch.

The ROM checks the register and return signatures, code and store
guards, endpoint state and exact CPU clocks at each launch phase.
Every sham has a 480-clock difference between the two cuts, or 30
clocks per added ALU instruction. The local store adds 4 clocks to
the short cut and 3 to the long cut. These checks cover the witnessed
blanking and frozen states with SP halted and other DMA drained.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-owner.z64 1457 188
python3 -B tools/check_ifetch_sp_owner.py --check mailbox.bin
```

#### Halted SP instruction fetch during DMA

SDF1 (#1457 selectors `0x18a` and `0x18b`) enters an 8- or
24-instruction prefix in halted SP DMEM or IMEM from a fixed hot
KSEG0 caller. A single 320- or 1,536-byte DMA runs into or out of a
guarded region in either SP bank. The code and the independent local
LW target are outside both transfer spans. An idle arm issues a
same-value `SP_MEM_ADDR` store in the same slot as the length write.
The other controls execute a hot cached sequence with or without an
uncached SP-local LW.

The guarded DPC origin and rising RI BANK bracket anchor the offer.
The separate-offer path varies a register-only lead before the jump.
Another visit puts the length write in the entry jump's delay slot.
The packet keeps the actual entry and return Count triplets, a Count
tap from the first fetched instruction, and a bracket around the
first post-return read of `SP_DMA_BUSY`. The caller leaves RI alone
until the transfer drains. The ROM checks the return marker, full
payload and guards, terminal DMA cursors, and restoration.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-dma-fetch.z64 1457 18a
python3 -B tools/check_ifetch_sp_dma_port.py mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#sdf1-sp-instruction-fetch-during-dma)

#### Uncached control writes and dependent Count consumers

SCE1 version 2 extends cold #1457 with four reciprocal pairs.
All share the fixed SCE1 caller, two same-PC DPC reads, opening
and closing Count triplets, and guarded RI BANK interval.
The final uncached primer opens the row used by the subject.

| Selectors | RDRAM instruction address |
| --- | --- |
| `166/167` | `0xa01ea800`, the original uncached placement |
| `168/169` | `0xa01ea81c`, with the control write at the end of a 32-byte line |
| `16a/16b` | `0xa020a800`, at the original row offset in a different bank and device |
| `16c/16d` | `0x801ea800`, the warmed cached alias of the first placement |

Each scope crosses six opening residues, `v0` and `a2` destinations,
and NOP, MTC0 Count and MTC0 Compare control arms. The source slots
between the control and MFC0 sweep 0, 1, 2 and 4. A second sweep
holds the first gap at one and inserts 0, 1, 2 or 4 slots after
MFC0. The dependent SW, independent SW, dependent OR and register
NOP keep the corresponding consumer PC. The uncached dependent
consumer can see a Count value earlier than the later held GPR.
A second MFC0 at a fixed suffix PC samples the running Count.
The ROM grades both read values, the immediate forwarded value,
the exact elapsed duration, and either the written Count epoch
or the continuous Count close.

In uncached RAM, one three-clock elapsed cost covers the control
write and immediate dependent consumer at gaps zero and one.
At gaps two and four, the immediate dependency adds three clocks
to the control-write arm. In the gap-one sequence, a slot after
MFC0 lets the consumer see the settled register. The write's
three-clock cost remains relative to the matched NOP control.
The warmed alias retains a separate one-clock immediate dependency.
The Count epoch and publication measurements locate visible
effects of the write and read. Internal grant and execution
boundaries below the available timing resolution remain open.
[VR4300 User's Manual §§6.3.3–4 and Chapter 19](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cp0-control.z64 1457 166
python3 -B tools/check_ifetch_count_epoch_edge.py --check --rows mailbox.bin
```

#### Posted store placement in an uncached instruction stream

#1457 SOA1 uses the fixed SCE1 caller and the same RDRAM body
through uncached and warmed aliases. One independent SW moves
through slots 0–8. The control slot contains a register copy, MFC0
Count, MFC0 PRId, or NOP. Slot 2 remains the control for the main
sweep. The complementary store at slot 2 puts its control at slot
1 in both the store and sham arms. All full bodies execute the
same number of instructions.

| Selectors | Scope |
| --- | --- |
| `16e/16f` | Nine store positions and four control instructions, executed uncached |
| `170/171` | The same grid in the warmed alias |
| `172/173` | Guarded DMEM, IMEM, same-row uncached RDRAM and halted SP PC destinations |
| `174/175` | Separate equal-prefix returns before and after selected DMEM stores |

Each scope visits all six DPC-relative opening phases in reciprocal
orders. The guarded rising BANK bracket and final same-row prime
keep the instruction train within a quiet enabled-refresh interval.
Same-PC DPC_CLOCK reads and read service resolve independent elapsed
time. Continuous Count checks the same interval. The Count arm also
grades the interior sample before the late register copy.

At the uncached alias, a single SW adds six CPU clocks for DMEM,
IMEM and SP PC, or twelve for same-row uncached RDRAM. Two stores
add twice that cost at the tested positions. An aligned SD takes
the same time as SW at each tested memory sink. SD writes both
words to RDRAM and the leading word to SP memory. The halted SP PC
arm uses only word stores, with distinct first and second values,
and restores the original PC. Guard and payload checks apply to
both stores and the register-only shams.

The full DMEM cost stays fixed from slot 0 through slot 8 for all
four control instructions. At the warmed alias each visit takes
23 clocks through the closing triplet. A separate prefix cut
changes only its return instruction and delay slot. Its first
surviving instruction after the store exposes five extra clocks,
and a second exposes six. The cut ending directly after the store
has a visible data write and the same duration as its sham. These
checks locate where the delay appears in the prefix and return.
Bus grant placement within that interval remains observational.

```sh
python3 -B tools/check_ifetch_posted_opcode.py --check --rows mailbox.bin
```

#### Free-running Count branch interval

Cold #1457 selectors `0x2c` and `0x30` run CBI1 in forward and
reverse order. The measured path is the short CPU sequence from
the #1355 DMEM wait. It runs after ordinary initialization with
Count free-running. The opening MFC0 precedes an independent BEQZ
with ADDU in its delay slot. A positive target falls through into
the MFC0, SUBU, BLTZ and NOP loop. An opening SW, the final MFC0,
and a final SW follow the join.

The body runs from halted, DMA-idle DMEM and IMEM. Both fetch
mappings write the same two DMEM words. For either mapping, the
opening MFC0 sits at offset `0x14` or `0x04` within a 32-byte line.
One control tests both initial branch outcomes with a common
successor and four straight-line NOPs. The first SW can use the
opening Count value, use an independent fixed operand, or be
replaced with an ALU instruction. The second SW still consumes
the final MFC0. The guest checks the first word and the DMEM
guards, then scores the second SW and the late GPR individually.

The fixed SCR1 runner primes the RAM row and brackets the SP
call with independent warm Count triplets. It observes RI BANK
before and after the call, with VI stopped after an empty field.
The last spin's Count is recovered from the live subtraction
result after both stores. The packet records both stamps, the raw
loop witness, the bracket, and the SP status and placement.
Each further trip advances the spin read by 120 CPU clocks.
The ROM computes the first read at or beyond the requested
target and checks the exit read, both final intervals and the
enclosing clocks against that same trip count. At 930 and 931
Count the six launch phases distinguish the inclusive exit
boundary. Runs also sample 899, 900 and 901 in the cold
handoff's neighborhood.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-count-branch.z64 1457 2c
python3 -B tools/check_ifetch_count_branch.py mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#free-running-count-branch-interval)

#### Store spacing after a free-running SP Count read

Cold #1457 selectors `0x34` and `0x38` run CSS1 in reciprocal order.
Both use CBI1's no-spin prefix, fixed SCR1 caller and ledger, and the
aligned DMEM and IMEM placements. Each of six DPC-relative opening
phases crosses the first SW with independent ALU, and the final SW
with a dependent register copy. The zero-gap block is shared across
the three sweeps. Each nonzero arm inserts one to three independent
instructions after the first SW slot, after the final MFC0, or after
the final consumer. The two DMEM word addresses remain `0xa4000c00`
and `0xa4000bf8`.

The timed path keeps the closing triplet, late GPR and register-only
consumer in registers. After the close, the wrapper synchronizes and
reads the ledger. The guest checks both words, the guards, the
installed instructions and identical halted DMA-idle SP status.
RI refresh stays enabled, and the rising BANK bracket constrains
the pre-launch history. The raw packet keeps the consumer word,
register copy, late GPR and six triplet reads separately.

The decoder subtracts 30 CPU clocks per inserted instruction from
the outer span. It subtracts 15 Count per inserted instruction from
the two observation intervals only when the final MFC0 moves.
The signed first-SW effect uses the ALU arm from the same bank,
launch phase, gap and final consumer.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[MFC0](https://hack64.net/docs/VR43XX.pdf#page=469)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-count-store.z64 1457 34
python3 -B tools/check_ifetch_count_store.py mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#store-spacing-after-a-free-running-sp-count-read)

#### SP store before a warmed return target

#4038 SHR1 replaces one ALU slot with SW in a fixed window of
four slots before `JR`. The empty delay slot stays fixed. The
SW writes the preloaded word to guarded DMEM at `0xa4000c00`.
Each schedule runs from halted DMEM and halted IMEM at all six
SCR1 launch phases. The same eight-instruction suffix runs in
warmed cached RDRAM or in the same SP bank as the body. Each
route and store position has its own ALU control.

The unchanged CSS1 wrapper warms its own image and the cached
suffix before the rising BANK bracket. It then loads the store
operand, waits for the guarded age, and uses the measured DPC
origin to gate JALR. VI is stopped and SP is halted with DMA
idle. The suffix samples Count at its first instruction and
three slots later. The cached taps recover the first Count half.
The SP taps bound arrival to two CPU clocks, and the closing
triplet gives an exact enclosing duration in either route.

The Count control puts MFC0 immediately before the movable
window and crosses independent and dependent SW with their
matching ALU slots. The returned register copy and stored word
distinguish the early Count aperture from the later GPR value.
The ROM checks the absolute durations, paired differences,
returned path marker, words and guards, and saved SP and RI
state. The final SP word check follows the closing stamps and
does not timestamp retirement of the store.
[VR4300 User's Manual §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[JR delay slot](https://hack64.net/docs/VR43XX.pdf#page=438)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-hot-return-forward.z64 4038 1
python3 -B tools/scope_mailbox.py select accu64.z64 sp-hot-return-reverse.z64 4038 2
```

[Original-console qualification](qualification/memory-map.md#shr1-sp-store-before-a-warmed-return-target)

#### Two stores before a free-running SP Count read

Cold #1457 selectors `0x3c` and `0x40` run C2S1 in reciprocal orders.
The CSS1 no-spin opening and fixed warmed SCR1 caller feed the same six
DPC-relative phases into halted, DMA-idle SP DMEM and IMEM. At each
placement and phase, two independent slots select ALU/ALU, SW/ALU,
ALU/SW or SW/SW. The stores use preloaded values and write distinct
guarded DMEM words. The schedule inserts zero, one or two slots between
the treatments and zero or two between the second treatment and the
final MFC0. Spare slots follow the immediate register consumer, which
keeps the return PC and the executed instruction count fixed.

The unchanged caller retains the opening and closing triplets, the
pre-treatment Count, the immediate register copy and the late GPR
value. The ROM checks the six realized phases, overlapping RI BANK
brackets within each four-arm group, the stores, guards, installed
instructions, and SP state. Each row scores the joint opening, immediate
and late Count stamps and the enclosing CPU-clock interval. The decoder
reports both minus first minus second plus neither at each observed edge
for each bank, phase and spacing.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[MFC0](https://hack64.net/docs/VR43XX.pdf#page=469)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-count-two-stores.z64 1457 0x3c
python3 -B tools/check_ifetch_count_two_stores.py mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#two-stores-before-a-free-running-sp-count-read)

#### Load and store slopes with instruction issue from halted SP

Cold #1457 selectors `0x44` and `0x48` run SCS1 in opposite
visit orders. The fixed SCR1 caller at `0x801ea000` gates the
opening against the independently measured DPC origin. The
caller checks all six CPU Count half and RCP phase combinations,
and the RI read bracket records the preceding rising BANK edge.
VI output is stopped and SP is halted and DMA-idle.

The same image runs at `0xa4000800` in DMEM and `0xa4001800`
in IMEM. A seven-instruction loop at entry + `0x20` makes
1, 4, 16 or 64 visits. Two slots choose ALU-only, LW, independent
SW, LW plus independent SW, or LW followed by a copy of the
loaded word. The source increment immediately after LW is
independent, and the destination increment occupies the counted
branch's delay slot. Every arm accumulates the load slot result
and uses the same address and control-flow instructions.

The DMEM source begins at `0xa4000200` and the destination at
`0xa4000400`. The cartridge treatment reads generated constants
from a 512-byte aligned read-only span, with Domain 1 programmed
to LAT/PWD/PGS/RLS `0x40/0x12/7/3`. Even the 64-word read stays
in the same PI page. The destination remains in DMEM. The ROM
checks the checksum, each destination and source word, the
guards, installed code, and restored PI timing.

The caller retains outer Count triplets with exact CPU-clock
resolution. The body supplies single Count taps at entry
and at offsets `0x3c` and `0x64`, respectively after the loop
and after identical padding for every arm. The post-pad tap
observes the same delayed return path in controls and stores.
The decoder reports Count ticks for the inner differences and
CPU clocks for the complete interval. It retains launch
apertures with all trip-count increments, slopes and intercepts
for the 4–16 and 16–64 intervals, and the 64-word residual from
the shorter fit. It reports the signed load/store interaction
at every cut.

The ROM scores entry and post-pad timing at all lengths. At
1, 4 and 16 words it checks the measured enclosing CPU clocks
and interior Count differences at each phase. The cartridge
load timings are graded on SummerCart64 firmware 2.20.2 with
the programmed PI tuple. The 64-word loop timing remains an
observation because it can acquire additional clocks even in
the ALU control.
[VR4300 User's Manual §§3.1, 3.2.1, 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-copy-forward.z64 1457 44
python3 -B tools/scope_mailbox.py select accu64.z64 sp-copy-reverse.z64 1457 48
python3 -B tools/check_ifetch_sp_copy.py forward/mailbox.bin --reverse reverse/mailbox.bin --check
```

#### Runtime PI word slopes

PWL1 (#4054) runs the SCS1 seven-instruction loop at the same
halted DMEM and IMEM addresses and at cached RDRAM `0x801ea800`.
The caller, cartridge source and DMEM destination stay fixed
across the treatments. It uses the normal ROM header and
programs PI Domain 1 LAT/PWD to `40/12`, `50/12`, `40/1a`
and `50/1a` (hex), at PGS/RLS `7/3`. Each tuple is read back
while PI is idle. Cleanup restores all four original settings.

Default runs 96 visits at one guarded opening. It crosses
each PI tuple and execution site with 4 and 16 trips of ALU
only, cart LW, local SW or dependent LW followed by SW. The
ROM grades enclosing CPU clocks at each length, including
the fixed cost. Cart-load timing is scored on SummerCart64
firmware 2.20.2, the calibrated cartridge path. Payload,
destination guards, drain, the opening and the local controls
are checked independently of the cartridge timing.

Cold selectors `0x01` and `0x02` run the 1,350 visits in
opposite orders. They add all six DPC-origin launch phases,
independent LW and SW, LAT `41`, and 1- and 64-trip cuts at
opposite halves of Count. The crossing run starts 128 bytes
before a 512-byte PI page boundary and has a same-length
aligned control. Refresh stays enabled. The RI bracket places
the opening relative to the same rising BANK transition, and
the caller records Count triplets around the body. The decoder
reports first-trip cost, intercepts, 4–16 and 16–64 slopes,
and signed single-factor and combined contrasts. Timing at
one and 64 trips, at the page boundary and with the odd LAT
remains observational.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pi-words-a.z64 4054 1
python3 -B tools/scope_mailbox.py select accu64.z64 pi-words-b.z64 4054 2
python3 -B tools/check_pi_word_slopes.py forward/mailbox.bin --check --compare reverse/mailbox.bin
```

#### Adjacent SP store and cartridge word read

Cold #1457 selectors `0x74` and `0x78` run SAC1 in reciprocal
order. A halted IMEM issuer places an independent DMEM SW zero,
one or two instructions before an aligned cartridge LW. The taken
branch arm places the SW in the delay slot and the LW at the
nonsequential target, with no intervening executed instruction.
Each layout uses four controls at fixed instruction PCs, with ALU
substitutes for each of the data slots. The cartridge LW stays at
offset `0x30`. The reverse-order DMEM issuer places an independent
or dependent SW zero or one instruction after the LW.

Each visit runs one or four trips with the SCS1 read-only cartridge
page, PI Domain 1 tuple and guarded DMEM destination. The warm
caller gates all six openings against a measured DPC phase origin.
Three preceding BANK brackets and the caller's rising BANK bracket
fit the local refresh cadence. A withheld edge after the close tests
the fit. The ROM requires the complete closing triplet before the
earliest next opportunity. Diagnostic device-state reads and memory
verification take place outside the timed bracket.

The opening and closing triplets give enclosing CPU clocks.
Two Count taps bracket the data slots and checksum addition in the
final iteration. The ROM grades their offsets with the correct
Count half for that trip. It checks every destination word and
guard, uses every LW value in the checksum, and verifies the
installed SP instruction image. Exact load timing applies to the
verified SummerCart64 2.20.2 identity. Other cartridges still
exercise the data and aperture checks and the exact ALU and SW
controls.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sac1-forward.z64 1457 74
python3 -B tools/scope_mailbox.py select accu64.z64 sac1-reverse.z64 1457 78
python3 -B tools/check_ifetch_sp_adjacent_cart.py forward/mailbox.bin --reverse reverse/mailbox.bin --check
```

#### Odd PI latency and the next SP-resident instruction

SOR1 (#4055) uses the SAC1 caller, loop, page-aligned cartridge
data and DMEM destination. The stock-header ROM changes only
Domain 1 LAT between `0x40`, `0x41`, `0x42` and `0x43`. PWD,
PGS and RLS stay at `0x12`, `7` and `3`. PI must be idle
before programming and after the visit. The ROM reads back each
tuple and verifies that cleanup restored all four settings.

The load stays at entry + `0x30` in halted SP memory at
`0xa4000800` or `0xa4001800`. A DMEM store can lead it
directly, including from the taken branch's delay slot.
After the load, the fixture compares independent and
load-dependent DMEM stores, each with zero or one intervening
instruction. The isolated integer-use arms swap the accumulator
and an independent instruction between fixed slots. ALU and
store-only shams preserve the corresponding layouts without
issuing the cart load.

Selectors `0x01` and `0x02` take the 1,408 visits in opposite
orders. Each primary geometry runs all six DPC-origin launch
phases at one and four trips. The same code runs in the
opposite bank at phases 0 and 1, the two Count halves of the
same RCP residue. The 88-visit compact Default treatment uses
one trip at phase zero for each primary geometry and tuple.
Both paths verify the realized Count triplets, fit the quiet
refresh window from RI BANK reads, and retain the final
trip's pre- and post-pair Count taps.

The ROM grades absolute clocks and both odd-step differences
at matched phase. An immediate dependent store or integer
consumer adds three CPU clocks per trip at each odd step.
The other treatments defer that increase to the next even
LAT. PI-load timing is calibrated for SummerCart64 firmware
2.20.2. The elapsed bracket contains instruction fetch and
the consumer as well as the PI access, and the paired shams
keep that software overhead fixed.
[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=89) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sor-forward.z64 4055 1
python3 -B tools/scope_mailbox.py select accu64.z64 sor-reverse.z64 4055 2
python3 -B tools/check_sp_cart_odd_return.py forward/mailbox.bin --check --compare reverse/mailbox.bin
```

#### Cartridge-issued SP loads and the redirect to SP memory

CSJ1 uses #4055 selectors `0x04` and `0x05` for the six-phase
forward and reverse sweeps, and `0x06` for a two-phase compact
crosscheck. After ordinary RDRAM training it programs PI Domain 1
to `40/12/07/03` and executes a 12-word body from cartridge ROM.
An uncached 4 KiB TLB mapping places the sham, one-LW and
four-LW bodies at the same CPU PCs and within one 512-byte PI
page. Four load slots use the same registers and independent
operands. Each visit uses the same staged words at
`0xa4000f6c…0xa4000f60` in halted DMEM and
`0xa4001f6c…0xa4001f60` in halted IMEM. A separate control adds an
IMEM store at `0xa4001a00` in the preceding slot.

The primary body takes a Count sample after its load slots
and jumps to identical return code at offset `0x40` in the
cartridge page or CPU address `0xa4000140` in DMEM. The first
instruction there independently stamps the arrival. A direct
cartridge holdout replaces its middle stamp with a stamp before
four IMEM stores so that the four descending stack-word loads
flow directly into the JR. The first restored word supplies the
jump target in the holdout. The immediate-use pair puts a
single DMEM LW directly before JR, with only the JR operand
changing across the independent and dependent cases.

All visits retain the DPC-referenced opening phase, rising
RI BANK bracket, and Count triplets on either side of the call.
The triplets recover CPU clocks for the enclosing span.
The interior windows retain Count precision, and no tap
elapses between the immediate LW and JR. The quiet fixture
stops VI after an empty field and keeps refresh enabled. It
checks the SP words, store guards, JR delay-slot marker,
quiet device state and restoration of the TLB, PI and SP
state.

The in-ROM timing grade uses the verified SummerCart64 2.20.2
identity and Domain 1 tuple. It scores absolute PClocks and
Count taps, plus signed load, leading-store and redirect
differences. A single load costs 27 CPU clocks above its
sham. The store-only cost is three clocks, and preceding a
load adds a further six clocks once. The holdout and
immediate-use pair have separate reference intervals.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 csj-forward.z64 4055 4
python3 -B tools/scope_mailbox.py select accu64.z64 csj-reverse.z64 4055 5
python3 -B tools/check_cart_sp_stack_reload.py forward/mailbox.bin --reverse reverse/mailbox.bin
```

[VR4300 User's Manual §§4.2–4.3](https://hack64.net/docs/VR43XX.pdf#page=94) ·
[§6.3.3, Count and §6.3.8, EntryLo](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html) ·
[Console and native qualification](qualification/memory-map.md#cartridge-issued-sp-loads-and-the-redirect-to-sp-memory)

#### IMEM loop prefixes across refresh cadences

Cold #1457 selectors `0x4c` and `0x50` run SCA1 in reciprocal order.
The experiment reuses the SCS1 seven-instruction body at
`0xa4001800`, with the original entry, terminal and post-padding
Count taps. The ALU series uses 16, 17, 20, 24, 28, 31, 32, 48, 56,
60, 63 and 64 iterations. The independent SW control uses 16 and
64 iterations with the same nominal source and destination as SCS1.

The same warmed caller chooses six DPC-relative opening phases.
A second runway enters the original opening from up to 18 additional
NOPs in three-CPU-clock steps. Three clocks preserve the RCP phase
and alternate the Count half. The recorded Count triplets identify the
realized opening and closing halves. The original SCS1 selectors
continue to use the original runway.

Both cadences use automatic refresh, halted SP, quiet DMA and stopped
VI. The original 3,093 horizontal total is paired with 4,095 and the
same value in both leap fields. Each visit brackets three BANK
transitions before the warmed caller's own rising edge. Those four
brackets fit a local period. A separate BANK transition after the
timing window tests the fit through the body. Elapsed Count identifies
opportunity positions. The packet preserves the raw BANK bits and gaps
in the observed transitions. BANK reads stay outside the timed body. The runner records raw MI, Cause,
SP and PI state and checks restoration of the inherited VI timing.

The ROM grades the exact SCS1 entry interval at every length and the
exact 16-iteration timing at each phase. It also grades the exact
post-padding interval when the entire live prefix through that tap
precedes the earliest fitted opportunity. A refresh during the body
can shift the terminal and padding split. Crossing splits and longer
loop residuals stay observational. The guest checks the body, source,
destination and guards throughout. The decoder pairs reciprocal visits
by arm, length, cadence and phase within overlapping opening brackets.
Prefix contrasts show the earliest tested length with an excess and
its closest measured shorter control.

[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[RCP VI horizontal timing registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L531) ·
[BANK observer control](refresh.md#isolated-bank-observer)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sca1-forward.z64 1457 4c
python3 -B tools/scope_mailbox.py select accu64.z64 sca1-reverse.z64 1457 50
python3 -B tools/check_ifetch_sp_strobe.py forward/raw.bin reverse/raw.bin --check --json
```

#### Count publication after a halted-SP store

SCP2 (#4056) holds the target `MFC0 Count` at
`0xa4000840` or `0xa4001840`. A single DMEM `SW` or
matched OR is zero, one or two independent instructions
earlier. The last intervening instruction is the same checksum
`ADDU` used by SOR1 when the gap is nonzero. The next slot
either copies Count, copies an unrelated register with the
same opcode, or begins the two independent ADDIUs from SOR1.
The caller saves the immediate consumer result and the eventual
MFC0 destination separately after the closing Count triplet.

The branch crossover moves the untaken BNE from the third
slot after MFC0 to the fifth. It keeps the same total length
and positions of the surrounding data operations. The original
SOR1 store-only loop keeps its branch and one- and four-trip
durations. A control replaces the earlier interior MFC0 with
an ALU instruction at the same PC. All arms use the ordinary
ROM header and no timed cartridge access.

Selectors `0x01` and `0x02` run 528 visits in opposite
orders. The 192-visit Default subset retains both SP banks,
all six DPC-origin phases, the immediate Count copy at all
three store gaps, and each one-slot-gap successor. It also
retains the late-branch ADDIU pair and both one-trip SOR1
lead-in controls. Each SW/OR pair shares a feasible rising
RI BANK aperture. An independent post-body BANK sample
checks that the complete closing triplet is inside the quiet
refresh window. VI is stopped, DMA is idle, and code,
destination guards and restoration are checked.

The ROM grades the enclosing CPU clocks, the eventual Count
destination, the immediate Count copy and the other taps
at every realized phase. Count measurements contribute two
CPU clocks per tick to the verdict.
[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=89)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scp2-forward.z64 4056 1
python3 -B tools/scope_mailbox.py select accu64.z64 scp2-reverse.z64 4056 2
python3 -B tools/check_sp_count_publication.py forward/mailbox.bin --check --compare reverse/mailbox.bin
```

#### SP copy against an independent local refresh clock

Cold #1457 selectors `0x54` and `0x58` run SCL1 in reciprocal order.
Each fixed horizontal total gets an independent local clock. The
sampler sweeps 0–36 CPU clocks in steps of three, keeping the DPC-relative
RCP phase fixed and alternating the Count half. It retains the original
SCS1 landing, terminal, post-padding and closing taps.

At horizontal total 4,095 the primary body runs for 31 trips, with 32
as a holdout. At 3,093 the corresponding controls use 24 and 25 trips.
Both groups include a 16-trip quiet prefix, the main body at the same
offset in parked DMEM, and the independent SW substitution in IMEM.
The same guard checks cover the body and both data buffers.

Separate ROS1 register visits train the refresh clock at each horizontal
total. Every fifth marker is held out and checked against the fit.
Elapsed Count labels the opportunities across missing visible BANK
toggles. The timed body uses the original BANK-relative launch and
retains its original RI-free measurement interval. The projection
dates the next opportunity relative to the realized opening. The
decoder also places it modulo 30 CPU clocks from the landing Count,
retaining both possible landing halves and each intersected RCP slot.

The ROM scores the quiet prefix and entry interval. The exact terminal
or padding split applies when its entire prefix precedes the earliest
fitted opportunity. The 32-trip IMEM ALU arm at horizontal total 4,095
also shares SLE1's exact slot-4678 grade. Other crossing durations and
overlapping reciprocal outcomes remain observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scl1-forward.z64 1457 54
python3 -B tools/scope_mailbox.py select accu64.z64 scl1-reverse.z64 1457 58
python3 -B tools/check_ifetch_sp_local_strobe.py forward/mailbox.bin reverse/mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#scl1-local-refresh-clock-at-sp-fetch)

#### Boot-shaped CPU copy loops in halted DMEM

#1457 selectors `0x84` and `0x88` run DCC1 in opposite orders after
the standard cold loader. The four-slot body at `0xa4000840` executes an
aligned LW, an immediately dependent SW, a branch, and the pointer
increment in its delay slot. ALU, LW-only, and SW-only controls retain
the instruction addresses. Each runs 1, 2, 4, 8 and 10 trips. The
five-slot body uses the same address and adds a separate source
increment for the local and cartridge walks.

The normal loader's live DMEM range overlaps the scope's code and
buffers, so this cold scope measures after RDRAM training. It records
the original first IPL3 stamp and reset bracket. The code, source
`0xa4000100`, and destination `0xa4000a80` occupy disjoint DMEM ranges.
The cartridge walk starts at offset `0x40` in its 512-byte PI page.
Three guarded 336-word visits cover the 1,008-word source range. The
short prefixes straddle the first page boundary, and the `0x1f8` source
control moves it to the third trip. Domain 1 uses the SCS1 timing tuple.

The warmed SCR caller launches from rising BANK at two ages with
H_SYNC and both leap values at 4,095. VI crosses an empty field and
stays stopped. Six DPC-relative phases give both Count halves. Three
earlier BANK brackets and the launch bracket bound the active refresh
period, with a held-out BANK transition after the loop. RI sampling
stays outside the timed body. The cached opening and closing triplets
resolve the outer interval in CPU clocks. The single DMEM entry,
terminal and post-SYNC taps retain both possible halves and separate
the enclosing observer and drain costs from the loop slope.

The ROM grades the short four-slot slopes within each opening phase
when the complete measured window precedes the earliest next BANK
edge. It checks 120, 147, 123 and 150 CPU clocks per added trip for
ALU, LW-only, SW-only and dependent copy respectively. The quiet
short cartridge prefixes also grade 366 CPU clocks per added word,
including the first 1→2 step and the shifted seam. The longer walk
and horizontal-turn effects remain observations. Each visit
checks the loaded or synthesized word, the entire source and
destination ranges, the surrounding canaries, and the installed
instruction image.

[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dcc-forward.z64 1457 84
python3 -B tools/scope_mailbox.py select accu64.z64 dcc-reverse.z64 1457 88
python3 -B tools/check_ifetch_dmem_copy.py forward/mailbox.bin reverse/mailbox.bin --check
```

#### First cartridge word and the preceding Count read

#1457 selectors `0x8c` and `0x90` run DCC2 in reciprocal order.
The five-slot body, cached caller, DMEM buffers and quiet BANK
aperture come from DCC1. The opening `MFC0 Count` swaps with a NOP
one or two slots earlier. The LW, SW, loop backedge and terminal
and post-SYNC taps stay at the same addresses.

One-, two- and four-trip prefixes cross a register-only sham, a
DMEM load with dependent store, and cartridge loads with independent
and dependent stores. The independent store writes a fixed zero.
The sentinels check the untouched words and the observed last LW
value. All six cached opening phases run the standard Domain 1
tuple with LAT `0x40` and the same tuple with LAT `0x42`. The source
address and its page offset are identical across the matrix.
Independent BANK brackets bound the complete measured interval
before the next horizontal opportunity.

The qualified enclosing duration is `713 + phase_bias + n * step`
CPU clocks. Phase bias repeats 0, 2, 1 across the two Count halves.
The register and local steps are 150 and 180. The cartridge step
is 366 at LAT `0x40` and 369 at LAT `0x42` with either SW.
Moving the tap advances its own reading by 15 Count per slot
while the enclosing duration remains constant. The terminal to
post-SYNC stamp is 30 Count. The guest grades those exact limits
after collection. The decoder retains both exact outer halves,
the individual inner stamps and signed phase-matched differences.

[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dcc2-forward.z64 1457 8c
python3 -B tools/scope_mailbox.py select accu64.z64 dcc2-reverse.z64 1457 90
python3 -B tools/check_ifetch_dmem_copy.py forward/mailbox.bin reverse/mailbox.bin --check
python3 -B tools/check_ifetch_dmem_copy.py native.bin --reference forward/mailbox.bin --reference reverse/mailbox.bin
```

#### Odd LAT with a queued store

#1457 selectors `0x94` and `0x98` run DCC3 in reciprocal order.
The DCC2 caller and five-slot body cross the adjacent Count tap and
the tap one instruction earlier with LAT `0x40`–`0x43`. Both
controls and both cartridge store dependencies run 1, 2 and 4 trips
at all six DPC phases. PWD, PGS and RLS stay fixed. The quiet BANK
window, Count halves, installed instructions, source, canaries
and terminal-to-post-SYNC bracket use the same checks as DCC2.

In CPU clocks per trip, the cartridge steps at the four LATs are
366, 366, 369 and 369 with the independent SW, and 366, 369, 369
and 372 with the dependent SW. The first trip follows the same
increment as subsequent trips. For either tap, switching from the
preceding even LAT to the odd LAT adds zero with the independent
store and 3, 6 or 12 enclosing clocks with the dependent store.
The ROM grades exact phase-specific enclosing durations and inner
tap offsets. The decoder reports signed odd-minus-even contrasts
at each length and for each additional prefix.

[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[N64 Programming Manual §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dcc3-forward.z64 1457 94
python3 -B tools/scope_mailbox.py select accu64.z64 dcc3-reverse.z64 1457 98
python3 -B tools/check_ifetch_dmem_copy.py --check forward/mailbox.bin reverse/mailbox.bin
```

#### Local SP walk across a taken branch

SLW1 runs from halted DMEM in #4084 and halted IMEM in #4085 after
ordinary boot. Both rows use the same DMEM source and destination
addresses and give each execution bank its own ROM verdict. There
are no timed cartridge reads or cartridge identity checks.

Each five- or six-slot body starts at the same LW address. It
crosses a local LW or register operation with a local SW or register
operation. The taken branch targets the next iteration's LW. The
store swaps its branch-delay position with the independent ALU at
the preceding instruction. The branch PC and store source stay
fixed. Each written word comes from the advanced source pointer,
independently of the load. Within each shape and placement, the
register and memory arms have identical instruction addresses.
The extra six-slot ALU is independent. The five-slot body executes
one padding instruction on its final fall-through to share the
terminal Count, SYNC and return PCs.

Both rows run 1, 2 and 4 trips per cell at six realized DPC-relative
phases in selectors `01` and `02`, in opposite orders. Default
and selector `03` retain all trip lengths and operand and branch
placements at phases 0–2. The warm scratch caller acquires a fresh
rising BANK bracket, launches in the quiet window with refresh
enabled, and takes the exact closing Count halves. VI crosses an
empty field and remains stopped at horizontal total 4095. The
inner opening Count has two independent slots before the LW.

The ROM separately grades the enclosing time, 1→2 and 2→4
increments, and the entry, terminal-to-drain and return Count
intervals. The stores write distinct words and both ends of
each payload are guarded. The row also checks the final loaded
word or register value, final pointer, unchanged source and
installed image.

| Local operands | Five-slot step | Six-slot step |
| --- | ---: | ---: |
| Register control | 150 | 180 |
| LW only | 177 | 207 |
| SW only | 153 | 183 |
| LW with pre-branch SW | 180 | 210 |
| LW with delay-slot SW | 183 | 213 |

The steps are CPU clocks per additional trip. A single trip with
both operands costs 30 clocks more than its register control in
either placement. The three-clock delay-slot excess starts at
the transition to the next iteration. The inner Count taps
leave a one-CPU-clock endpoint ambiguity. The enclosing stamps
resolve elapsed CPU clocks, including the first trip.

[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[Original-console qualification](qualification/memory-map.md#slw1-local-sp-load-and-store-at-a-branch)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 slw1-dmem.z64 4084 01
python3 -B tools/scope_mailbox.py select accu64.z64 slw1-imem.z64 4085 02
python3 -B tools/check_ifetch_sp_local_walk.py --check dmem/mailbox.bin imem/mailbox.bin
```

#### Immediate SP-local store slot and Count tap

**#4086 SLI1** installs the DCC2 five-instruction loop in halted DMEM
after ordinary boot. It keeps the three configuration loads, LW PC
at `0xa4000840`, branch and delay-slot destination increment, and
terminal Count, SYNC, and return instructions. The SW trades places
with the source-pointer increment in slots two and three. Either slot
can hold an SW of the loaded register, an SW of zero, or the DCC2
register sham. The first slot holds a local LW or a register operation.
All data operands are in DMEM.

The opening Count read sits directly before the first slot or moves
two instructions back into the existing padding. The warm SCR caller
uses the DPC origin and a fresh rising RI BANK bracket to verify the
opening phase. VI stays stopped and refresh stays enabled. The
enclosing Count triplets resolve CPU clocks. The fixed interior entry,
run, drain, and return intervals are checked at Count precision.
The individual inner timestamp halves and local transfer grants are
unresolved. The caller retains both final pointers after the closing
triplet. The final register value, destination, guards, source, and
installed code are checked.

Selectors `01` and `02` run 576 visits in opposite orders across all
six phases and 1, 2, 4, and 8 trips. Default and `03` retain both
Count halves at one DPC residue and 1, 2, and 4 trips. The earlier
Count tap moves 30 Count in both SW placements. Every trip adds
27 CPU clocks for the LW and 3 for either store over the 150-clock
register control. See the [VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sli-forward.z64 4086 01
python3 -B tools/scope_mailbox.py select accu64.z64 sli-reverse.z64 4086 02
python3 -B tools/check_ifetch_sp_immediate.py --contrasts forward/mailbox.bin reverse/mailbox.bin
```

#### Local SP store before a branch

**#4088 SBD1** keeps a single SW at SLI1's slot-two address
`0xa4000844` in halted DMEM. Its register sham uses the same PC
and the disjoint DMEM destination keeps the instruction image
unchanged. The store uses a fixed register value. Independent ALU
slots place the branch one, two, three or four executed words
after the store.

Each distance crosses four continuations. A register operation
keeps the sequential instruction stream. An untaken branch and
a taken branch to its own fallthrough execute the same successors.
The separate taken target skips sixteen words to a suffix with the
same alignment and executed length. All four paths execute the same
marked ALU delay slot. The successor marker verifies that the
separate target skipped the natural continuation. The original
store destination and its neighbors, input register, and installed
image are checked.

The cached caller gates the actual opening against the shared
DPC origin following a fresh rising RI BANK bracket. Refresh
remains enabled and VI stays stopped after an empty field. The
closing triplet measures the exact enclosing CPU clocks and phase.
The terminal and drain taps retain Count precision. The second
closing cut adds one independent SP instruction before the common
terminal sequence.

Selectors `01` and `02` traverse both cuts and all six phases
in opposite orders. Default and selector `03` keep the first cut
at phases 0–2 with every branch distance, branch mode and store
control. The same-position two-trip recurrence is checked by the
existing [SLI1](#immediate-sp-local-store-slot-and-count-tap) scope.

The first cut takes 962 CPU clocks at phase zero in every
register control. The other launch phases add 2, 1, 0, 2 and 1
clocks. Each real store adds exactly three clocks across all
four distances and all four branch modes. Redirecting to the
separate suffix leaves the exact enclosing clocks and closing
phase equal to the fallthrough control. The later cut adds 30
clocks. The guest grades each absolute interval, the signed
store-minus-sham and branch-minus-ALU differences, and the later
cut against its matched earlier cut.

[VR4300 User's Manual, Count and BEQ/BNE](https://hack64.net/docs/VR43XX.pdf) ·
[Original-console qualification](qualification/memory-map.md#sbd1-sp-store-branch-distance)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbd-forward.z64 4088 01
python3 -B tools/scope_mailbox.py select accu64.z64 sbd-reverse.z64 4088 02
python3 -B tools/check_ifetch_sp_branch_distance.py --check forward/mailbox.bin reverse/mailbox.bin
```

#### Fitted refresh slots near the end of the IMEM loop

Cold #1457 selectors `0x6c` and `0x70` run SLE1 in reciprocal order.
Horizontal total 4095, the halted IMEM entry at `0xa4001800`, the
SCS1 ALU body, and all Count taps are the same as in SCL1. The two
loop lengths are 31 and 32 repeats. Ten programmed BANK dwells from
372 to 399 Count in steps of three sweep the fitted edge across the
original terminal region. Every dwell runs both DPC-relative phases
0 and 3, which select the two Count halves at the same RCP residue.
The fixed schedule traverses the matrix ten times. The quiet arms
include the original 16-repeat control and both longer bodies with
an earlier opening. VI crosses an empty field and stays stopped.

Separate ROS1 visits fit the local refresh clock. The decoder assigns
slot `k` only if both endpoints of the closed fitted interval in half
CPU clocks lie inside `[3k, 3(k+1))` relative to the opening triplet.
It retains the complete interval and the raw and normalized entry,
body, padding and return stamps. Straddles and slots left unsampled
are diagnostic. The ROM scores the launch, fit and guarded state,
the exact no-crossing controls, and the unaffected return interval.
For the 32-repeat ALU loop, a fit wholly inside slot 4678 requires
7,352 CPU clocks with the exact phase-specific Count split. Phase zero
requires `(44, 3481, 149, 2)` from entry through return. Phase three
requires `(45, 3480, 150, 1)`. The guest tests the slot boundaries
against the training constraints before rounding the edge for export.
It retains straddles and the other crossing splits as observations.

[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RCP VI horizontal timing registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L531)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sle1-forward.z64 1457 6c
python3 -B tools/scope_mailbox.py select accu64.z64 sle1-reverse.z64 1457 70
python3 -B tools/check_ifetch_sp_loop_edge.py forward/mailbox.bin reverse/mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#sle1-fitted-refresh-slots-at-the-imem-loop-edge)

#### One SP-local store across the fitted refresh edge

Cold #1457 selectors `0x5c` and `0x60` run SFI1 in reciprocal order
at horizontal total 3093. The original SCL1 BANK-relative opening,
guarded DPC reference, 0–36 CPU-clock grid and separate ROS1 markers
carry over. VI crosses an empty field and stays stopped. Refresh is
enabled throughout.

The CPU runs one unrolled body at `0xa4001800` in halted SP IMEM.
Its terminal Count tap is at `0xa4001ab4`, followed by the original
ten-instruction interval to the post-padding tap. The ALU-only arm
and every store arm have the same length and addresses. Store arms
substitute one `SW` for an independent ALU instruction at slot 8,
162–168 or 171, counting the landing tap as slot zero. The destination
is either `0xa4000400` (DMEM) or `0xa4001400` (IMEM). Both have the
same bank-relative offset and checked guards. Both no-crossing
opening halves use the identical body and slots, with the BANK dwell
shortened to put the next fitted edge after the close.

The in-ROM grade checks landing, padding and return, the no-crossing
timing, the body and both guarded destinations. The host decoder
projects the complete edge interval from the opening triplet.
It retains the single Count taps and their CPU half candidates. For
the landing and quiet suffix it infers a single half when consistent
with the measured stamp and the qualified instruction interval.
Window overlaps and normalized refresh residuals remain observations.
The slot's predicted time follows the quiet 30-clock instruction
cadence. The raw data do not timestamp SW issue inside that slot.

[VR4300 User's Manual §§4.3 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[RCP VI horizontal timing registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L531)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sfi1-forward.z64 1457 5c
python3 -B tools/scope_mailbox.py select accu64.z64 sfi1-reverse.z64 1457 60
python3 -B tools/check_ifetch_sp_fetch_isolation.py forward/mailbox.bin reverse/mailbox.bin --check
```

[Original-console qualification](qualification/memory-map.md#sfi1-one-sp-local-store-across-refresh)

Cold selectors `0x64` and `0x68` run the focused SFI1 version 2 in
reciprocal order. Each uses one store at slot 166 on 176 IMEM and 88
DMEM crossing visits, plus six no-crossing visits for the ALU, DMEM and
IMEM arms on both halves. The crossing plan rotates leads of 0–21 CPU
clocks in increments of three. It keeps the same launch phase, measured
endpoints, VI geometry and interleaved ROS1 clock.

For a fitted edge interval in CPU clocks from the opening triplet,
subtract `90 + 30 × slot` from both bounds. The origin includes one
CPU clock after the nominal landing. The decoder resolves an interval to
RCP slot `k` only if it lies wholly in `[1.5 × k, 1.5 × (k + 1))`.
It retains the exact bounds, straddles and the duration minus the
measured quiet control on the same opening half. The slot summary
lists all observed excesses, including disagreements between visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sfi1-focus-forward.z64 1457 64
python3 -B tools/scope_mailbox.py select accu64.z64 sfi1-focus-reverse.z64 1457 68
python3 -B tools/check_ifetch_sp_fetch_isolation.py focused-forward/mailbox.bin focused-reverse/mailbox.bin --check
```

### SP opcode service with automatic refresh paused

Cold #1457 selectors `0x7c` and `0x80` run SPA1 in reciprocal visit
and arm order. Each runs the SFI1 horizontal settings `3093` and
`0x0c150c15`, followed by `0x7ff` with matching LEAP `0x07ff07ff`.
SP stays halted, scanout stays stopped, and DMA engines stay idle.

The fixed SCL1/SFI1 caller takes both opening and closing Count
triplets around a short register-only IMEM image. The image stamps
entry, instruction slots 8 and 16, terminal slot 28, and the separate
drain. The two arms execute the same image at the same DPC-relative
CPU phase and Count half. The opening moves one CPU clock at a time
across 30 requested offsets from a predicted edge. Six quiet pairs
use the same six CPU phases with the opening advanced by 900 clocks.

An enabled ROS1 sweep fits the period and checks withheld markers.
Further enabled RI return cuts before and after each visit tighten
the projected edge interval. The caller waits with refresh enabled
until the selected opportunity approaches. A fresh rising BANK
bracket controls the shared refresh guard in both arms. The paused arm
clears RI_REFRESH bit 17 inside the guarded window, restores the saved
configuration after the closing triplet, and allows 45 ms for refresh
recovery. The packet retains the guard timestamps, RI readbacks,
projected phase bounds and independent witness stamps.

The ROM checks the phase, guard and restoration, the exact quiet
schedule, and the exact entry and drain intervals that lie clear of
the crossing. For a crossing, subtract twice the quiet launch
correction `(0, 2, 1)[phase % 3]` from its opening-relative edge
bounds in half CPU clocks. The SP return windows are `(-3, 3]` and
`(21, 24]`, repeated every 60 half clocks. A bound wholly inside a
window predicts exactly three extra CPU clocks in either arm. A
bound wholly clear of both windows predicts zero. If the bound admits
both outcomes, the excess remains observational. An exact grade checks
that any added clocks first appear between taps 8 and 16 and remain
in the terminal and closing times.

Version 2 retains the full sweep after an aperture timing mismatch.
The host decoder also accepts version 1 packets and narrows each
bound with the surrounding enabled RI witnesses. Its `--check`
mode emits the individual bounds, predictions and mismatches before
returning a nonzero exit status for a resolved timing mismatch. The
projection uses only the DPC origin and enabled RI observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spa1-forward.z64 1457 7c
python3 -B tools/scope_mailbox.py select accu64.z64 spa1-reverse.z64 1457 80
python3 -B tools/check_ifetch_sp_pause_aperture.py forward/mailbox.bin reverse/mailbox.bin --check
```

### One SP-local store across a paused horizontal edge

SPM1 keeps SPA1's H_SYNC `0x7ff`, matching LEAP, stopped VI, halted
SP and idle DMAs. The CPU executes the short image at `0xa4001800`.
Selectors `0x9c`–`0x9f` and `0xa0`–`0xa3` visit the same four store
positions in reciprocal order. Store positions 10–13 surround the
fetch at instruction index 12 (`0xa4001830`). Each selector compares
a register-only instruction against a single store to DMEM
`0xa4000400` or disjoint IMEM `0xa4001400`. All three prepare the
same address base and operand and share the caller, return and drain.
Each visit reads back both three-word guarded destinations and checks
the complete instruction image after the observation.

At DPC-relative phase 1, one-CPU-clock steps sweep one horizontal
opportunity between taps 8 and 16. Each body also runs at a quiet
opening with both RI restoration settings. The Count triplets check
the actual opening half and measure launch through return. SPA1's
enabled ROS1 training and the two enabled cuts on either side of the
pause fit the horizontal edge independently of these timings. The
guard uses a fresh rising BANK bracket. The launcher records RI and
VI just after closing, and the guest restores refresh before the
destination readback and the closing ROS1 witnesses. Count runs at
half CPU rate.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM grades setup, data and code guards, quiet timing, and the
ordinary register-only window when the edge bound gives one answer.
Mixed-store crossing costs remain observations. The decoder subtracts
each body's own quiet duration and reports signed contrasts for
overlapping enclosures that fit wholly inside the same opening-relative
RCP slot. The raw samples include boundaries that admit multiple
slots. Instruction indices identify architectural positions. The
Count taps bound the effects and leave the exact SP bus acquisition
unobserved.

Selectors `0xa4` and `0xa5` keep the common prefix with the store at
slot 12 and extend the body past the following opportunity. Slots
140 and 148 bracket that second edge. The decoder compares the
ordinary return-window prediction for the second edge with and
without carrying forward the first delay, enumerating the possible
Count halves. This holdout uses the qualified short quiet schedule
extended at 30 CPU clocks per additional instruction. The second-edge
comparison is observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spm1-forward.z64 1457 9c
python3 -B tools/scope_mailbox.py select accu64.z64 spm1-reverse.z64 1457 a0
python3 -B tools/check_ifetch_sp_pause_mixed.py --check forward/mailbox.bin reverse/mailbox.bin
```

### Paired SP-local stores at one horizontal opportunity

SPP1 #1457 keeps the SPM1 image at `0xa4001800` and fixed fetch at
slot 12, with the RSP halted and H_SYNC and LEAP set to `0x7ff`.
Two selected ALU slots can become independent SWs using the
prepared base and operand. Arms use neither, first only, second only,
or both stores. The two words and their outside guards are checked
after refresh is restored. Destinations are `0xa4001400` and
`0xa4001404` in IMEM or `0xa4000400` and `0xa4000404` in DMEM.

| Selectors, forward and reverse | Destination | Store separation | First slots |
| --- | --- | --- | --- |
| `a6/a7` | IMEM | Adjacent | 10, 11 |
| `a8/a9` | IMEM | Adjacent | 12, 13 |
| `aa/ab` | IMEM | One intervening ALU | 10, 11 |
| `ac/ad` | IMEM | One intervening ALU | 12, 13 |
| `ae/af` | DMEM | Adjacent | 11, 12 |
| `b0/b1` | DMEM | One intervening ALU | 11, 12 |

Each placement sweeps 30 consecutive requested edge ages one CPU
clock apart. The DPC-relative opening phase rotates through all six
phase/half combinations in each sweep. Separate quiet ages cover
all six phases for every body and refresh setting. The existing
ROS1 training and enabled RI reads bracket each edge independently
of the timed body. The ROM verifies the quiet schedule, the
register-only fetch model where resolved, destination and code
guards, and the pause and restore brackets. The subtractions for
the mixed bodies use each body's own quiet total at the realized
phase. The decoder retains comparisons with multi-slot or disjoint
edge bounds in addition to closed-slot results. Instruction
placement and CPU return timing leave the bus grant instant
unobserved. [VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spp1-forward.z64 1457 a6
python3 -B tools/scope_mailbox.py select accu64.z64 spp1-reverse.z64 1457 a7
python3 -B tools/check_ifetch_sp_pause_pair.py --check forward/mailbox.bin reverse/mailbox.bin
```

### SP-local loads at one horizontal opportunity

SPL1 extends #1457's one-edge fixture. The CPU executes from halted
IMEM at `0xa4001800`, with H_SYNC and both LEAP fields at `0x7ff`,
scanout stopped and other RCP traffic quiet. Slot 11 at `0xa400182c`
can read `0xa4001400` in IMEM or `0xa4000400` in DMEM. Slot 12
at `0xa4001830` can read `0xa4001404` in IMEM. The five arms
are ALU-only, first IMEM LW, second IMEM LW, both IMEM LWs, and
first DMEM LW. Omitting a read leaves an independent ALU instruction
at the same PC. Both words are aligned and the two IMEM words occupy
one eight-byte block. The load results remain unused until after the
closing Count triplet. The ROM checks both register results, both data
banks and their canaries, and the complete IMEM instruction image.

| Selectors, forward and reverse | Requested edge age from the opening in CPU clocks |
| --- | ---: |
| `b2/b3` | 392–443 |
| `b4/b5` | 440–491 |
| `b6/b7` | 488–539 |
| `11a/11b` | 416–467 with the requested DPC phase rotated by one |

Each range crosses every body with restoration enabled and paused.
The four-age overlaps retain the same requested DPC phase and the
same instruction and data placement. Landing and closing triplets
retain both Count halves. The independent ROS1 training and enabled
RI witnesses enclose each edge, separate from the access under test.
The established BANK guard bounds the pause. Every body also runs
edge-free at each of the six phases under each restoration setting.
Subtract the quiet timing of that body and phase before comparing
extra clocks. The interior stamps enclose both load slots. They
observe the net effect on the straight-line body, including subsequent
fetches, and leave the individual bus grant and data return unresolved.
The ROM scores the quiet cost of exactly 27 CPU clocks for either
single load and 54 for both. For a crossing it maps the full closed
BANK enclosure to possible RCP slots. Each slot predicts an added
cost of zero or three CPU clocks. The test grades the measured cost
against the union of those possibilities, including the turns after
each of the two adjacent LWs. The rotated holdout keeps the same
load PCs and target words.

The reply model places the data check two RCP clocks after the
shifted turn and the subsequent instruction check one clock after
its turn. The decoder also reports the counterfactual that moves
only the data check six clocks earlier. When both costs fit the
independent enclosure, the choice stays diagnostic. Version 2
packets retain the version 1 measurement fields and score all five
arms.
[VR4300 Load Interlock §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spl-forward.z64 1457 b4
python3 -B tools/scope_mailbox.py select accu64.z64 spl-reverse.z64 1457 b5
python3 -B tools/check_ifetch_sp_pause_load.py --check forward/mailbox.bin reverse/mailbox.bin
```

[Console qualification](qualification/memory-map.md#spl1-sp-loads-at-a-horizontal-opportunity)

### Cached CPU read at one horizontal opportunity

CHR1 follows SPL1 with a fixed KSEG0 CPU image at `0x801ea000`.
The timed instruction at `0x801ea2d0` is either an independent OR
or one aligned LW. The targets are halted IMEM `0xa4001400`,
DMEM `0xa4000400`, SP_STATUS `0xa4040010` and MI_VERSION
`0xa4300004`. The caller prepares the same base register before the
opening in every arm. It consumes the resulting register only after
the closing triplet. The SP-local words and adjacent canaries are
checked with the scope's ordinary device restoration in force.

The launcher fills every I-cache line of the installed image and
compares each physical tag and valid bit before the absolute Count
gate and after the full timed body. The packet retains both aggregate
tag differences. All instructions from the pre-check through the
post-check use those lines. Code and stack accesses outside the
sampler precede the warming or follow the closing aperture.
[VR4300 TagLo and TagHi, §5.4.8](https://hack64.net/docs/VR43XX.pdf#page=154) ·
[VR4300 CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

Each schedule samples 52 successive requested edge ages, with an
edge-free 1,900-clock control for each phase, target and refresh setting.
Count stamps before and after the LW and the quiet suffix stay clear
of the edge. As in SPL1, H_SYNC and LEAP are 2047, scanout
and other RCP traffic are off, and independent enabled ROS1/BANK
visits enclose the edge during both restoration treatments. The
decoder subtracts the same arm's quiet cost at the realized phase
and keeps the fitted interval for every visit, including zeros.
[VR4300 Load Interlock §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

| Selectors, forward and reverse | DPC phase rotation | Requested edge ages in CPU clocks | Demand PC | Demand clock |
| --- | ---: | ---: | --- | ---: |
| `b8/b9` | 0 | 24–75 | `0x801ea2d0` | 44 |
| `ba/bb` | 3 | 24–75 | `0x801ea2d0` | 44 |
| `c6/c7` | 2 | 25–76 | `0x801ea2d0` | 44 |
| `c8/c9` | 1 | 23–74 | `0x801ea2d0` | 44 |
| `ca/cb` | 2 | 34–85 | `0x801ea2f4` | 53 |

The two new fixed-PC schedules change the realized phase group at a
matched requested edge age. The translated schedule moves the demand
and requested edge nine CPU clocks later. The opcode it displaces
fills the original slot, leaving the instruction count, cache checks
and timestamp PCs fixed.

Let `p` be the remainder of the DPC-relative phase divided by three,
`r` be one for `p = 1` and zero otherwise, and `e` be the BANK edge in
half CPU clocks after opening. For a demand at clock `L`, CHR1 uses
`floor((2*L + p - 1 - e) / 3)` as the candidate relative slot.

| Target | Relative slot | Excess CPU clocks |
| --- | --- | ---: |
| IMEM, DMEM, SP_STATUS | 0, 1, 2 respectively | `4+r`, `3`, `1+r` |
| SP_STATUS | −3 through −1 | 3 |
| IMEM, DMEM | −7, −6 respectively | `3`, `1+r` |
| All arms | Other cases | 0 |

The ROM forms the set of exact costs from every relative slot intersected
by the independent BANK bracket, then compares against the absolute
quiet timing for the same arm and phase. A bracket spanning a slot
boundary admits only the resulting costs. The decoder reports the ROM
set and the set from the tighter fractional witness fit. These are
elapsed costs of the cached sampler around one access.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 chr-forward.z64 1457 b8
python3 -B tools/scope_mailbox.py select accu64.z64 chr-reverse.z64 1457 b9
python3 -B tools/check_ifetch_sp_cached_horizontal.py --check forward/mailbox.bin reverse/mailbox.bin
```

[Console qualification](qualification/memory-map.md#chr1-cached-cpu-read-at-a-horizontal-opportunity)

### Posted SP stores followed by reads at one horizontal opportunity

SMT1 #1457 combines [the SRI1 order](#paired-cpu-stores-followed-by-paired-reads-in-halted-imem)
with SPL1's halted IMEM caller at `0xa4001800`. The SWs occupy
slots 10 and 12, and the original LWs occupy slots 15 and 16.
The shifted layout moves both LWs one slot later and fills slot 15
with the displaced ALU instruction. The address registers stay fixed.
The two stores target
`0xa4001400/0xa4001404`, and the two loads read
`0xa4001600/0xa4001604`. All arms use the same executable placement
and staged values. The store and load pairs are enabled independently.
The load results remain in registers through the closing triplet.
The guest checks both results, both aligned pairs and their canaries,
and the entire CPU image after restoration.

| Selectors, forward and reverse | Requested edge age in CPU clocks from opening | LW slots |
| --- | ---: | --- |
| `bc/bd` | 416–481 | 15, 16 |
| `be/bf` | 476–541 | 15, 16 |
| `c0/c1` | 536–601 | 15, 16 |
| `c2/c3` | 596–661 | 15, 16 |
| `c4/c5` | 656–721 | 15, 16 |
| `cc/cd` | 492–557 | 16, 17 |
| `ce/cf` | 552–617 | 16, 17 |
| `d0/d1` | 612–677 | 16, 17 |

The interior Count taps at slots 8 and 24 straddle the sweep.
H_SYNC and both LEAP fields are 2047. Scanout and the other RCP
requesters stay quiet. The DPC reference and Count triplets verify
the opening phase. The independent ROS1 training and per-visit BANK
witnesses enclose one edge. Both restoration settings use the same
guard, and every arm measures an edge-free control at each phase.
The ROM checks the 18-clock store, 54-clock read and 72-clock
combined quiet increments. For the active grade, each BANK endpoint
`e` in half CPU clocks from opening maps to
`ceil((e - 2*bias) / 3) - 260`, where `bias` is 0, 2 or 1 for the
DPC phase modulo three. Every slot between those endpoints participates.

The ordinary ALU sequence has a three-clock stall at offsets 0, 1 and
8 from successive 20-slot origins beginning at 20. Stores replace
the first two groups with slots 26, 27, 34, 45, 46 and 60, then
translate later origins by twelve slots. The original LW pair
introduces 19-slot turns beginning at 60 and returns to 20-slot turns
at 136. The shifted pair starts its 19-slot turns at 80 and returns
at 156. The same store translation applies in both read layouts.
Other slots predict zero excess. A candidate cost must satisfy both
the full duration and the post-group Count tap for the measured half.

The decoder subtracts the exact quiet cost of each arm. It compares
equal openings and independently fitted intervals translated by the
quiet costs accumulated at different points in the group. Each signed
closed-slot comparison requires an overlapping translated interval.
The raw and translated intervals also retain sub-slot ambiguity.
The translations are control hypotheses for instruction and data
service, and the sampler observes the entire body through closure.
[VR4300 Write Buffer §4.9](https://hack64.net/docs/VR43XX.pdf#page=119) ·
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 smt-forward.z64 1457 be
python3 -B tools/scope_mailbox.py select accu64.z64 smt-reverse.z64 1457 bf
python3 -B tools/check_ifetch_sp_pause_turn.py --check forward/mailbox.bin reverse/mailbox.bin
python3 -B tools/check_ifetch_sp_pause_turn.py --compare forward/mailbox.bin reverse/mailbox.bin
```

#### Sustained SP instruction and data trains

#1457 SML1 executes an original repeated CPU loop at `0xa4001800`
with RSP halted and display closed. H_SYNC and both LEAP fields are
3093, V_SYNC is 525, and automatic refresh stays enabled. It runs
after ordinary startup. Selectors `120/121` run the SMT1-shaped
schedule in opposite orders. Selectors `122/123` move the second
SW and both LWs one slot later at the same loop length.

The 16-instruction trip includes the branch and its delay slot.
The mixed arm has SWs at trip slots 0 and 2 and LWs at slots 5 and 6.
The shifted arm uses 0, 3, 6 and 7. Independent fixed-register ALUs
occupy the unused slots. The fetch-only arm uses ALUs at all four
data slots, and the paired-load arm enables the original LWs.
The two guarded data pairs sit at `0xa4001400` and `0xa4001600`.
The final load results, store data, guards, loop counter, instruction
image and saved device settings are checked by the guest.

The guarded DPC reference and Count triplets resolve the CPU opening
and closing clocks. A separate BANK bracket controls the launch age.
Four ROS1 markers before and four after each visit constrain its
opportunity ranks and local rate independently of the measured
duration. Rank labels use Count gaps so a missed public BANK toggle
can skip a rank without changing the inferred cadence. The loop has
no interior timing or RI reads.

One- and two-trip quiet controls check the exact 480, 534 and
552 CPU clocks per trip. Those spans include the backedge. The
enclosing cost is 482 clocks plus 0, 2 or 1 clock at DPC phase
0, 1 or 2 modulo three. There are active trains for roughly 8, 64
and 256 horizontal opportunities, plus short independent closes at
the late launch. Each inferred opportunity applies the SMT1 service
windows at the current instruction position. A possible three-clock
stall shifts the position used at the next opportunity.

The ROM grades exact quiet durations and the fetch-only and
paired-load conditional sets. It propagates all independently
projected per-rank outcomes. The host decoder can also hold one
compatible epoch and rate fixed throughout each trajectory. It
retains both paths at timing boundaries and reports all admitted
durations before comparing them with the observed duration.
The mixed compositions remain observations where the repeated
schedule exceeds these predictions.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RCP VI horizontal timing registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L531)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sml-forward.z64 1457 120
```

[Original-console qualification](qualification/memory-map.md#sml1-sustained-sp-instruction-and-data-trains)

#### First-store rotation and branch seam

SML1 selectors `124/125` move the entire SW/SW/LW/LW group zero,
one or two ordinary instructions later in each original 16-instruction
trip. Selectors `126/127` apply the same rotations to the spaced group.
The branch, delay instruction, target and data addresses are fixed in
each loop. A 30-CPU-clock ordinary instruction moves the candidate
first-store opening by 20 RCP slots. Each pair traverses the same
coordinates in reciprocal order.

Selectors `128/129` unroll the original spacing. In the straight image
each branch executes as an ordinary ALU, followed by the original
delay-slot ALU. The matched image substitutes a taken branch that
targets the next sequential PC after the third trip's delay slot. The
instruction PCs, stores, loads and return stay fixed between these two
images. Selectors `12a/12b` target the first group's incoming aperture
and the transition from the final trip to the return.

Each active visit requires one rising BANK opportunity before the
closing Count triplet. The guarded DPC reference identifies the opening
phase, and four BANK markers on either side independently enclose the
edge. The ROM checks the code, data guards, load results, trip counter,
tag and device restoration. Quiet visits at all six phases must have
their exact four-trip duration. Each active visit must have either
that geometry's quiet cost or three additional CPU clocks. The version
4 packet retains both Count taps, the BANK brackets and conditional
cost bitset, with a four-byte layout record for each visit after the
rows. The finer per-slot interpretation uses the independent clock fit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sml-rotation.z64 1457 124
```

#### Single-store and single-load clusters

SML1 selectors `136/137`, `138/139` and `13a/13b` run reciprocal
one-opportunity sweeps with zero, one and two independent ALUs between
a single SW and LW. Three shams enable just SW, just LW, or only ALUs.
The SW and LW use the disjoint guarded IMEM words at `0xa4001400` and
`0xa4001600`. The instructions following LW first execute an
independent ALU and later accumulate the loaded value into a checksum.
The rotated cuts move the group one instruction later while leaving
the branch, delay slot, code base and data addresses fixed.

The short scopes use an absolute Count opening at the guarded DPC
phase. A warmed poll brackets an earlier rising BANK edge with refresh
enabled. Independent BANK markers
on both sides bound the edge at the selected SW shoulder or LW turn.
Quiet visits independently check one and two trips at all six phases.
The exact trip costs are 480, 489, 507 and 516 CPU clocks for the ALU,
store, load and mixed arms respectively.

Selectors `13c/13d`, `13e/13f` and `140/141` carry the same
four arms through exactly eight or 64 rising BANK opportunities.
Count taps enclose the loop. The ROM projects each slot
band from the surrounding markers, intersects it with the trajectory
already chosen, and carries each possible accumulated stall to the
next opportunity. A fitted edge can admit several slot bands. The ROM
accepts only the resulting possible durations. A single adjacent
SW/LW opportunity can cost six CPU clocks, two three-clock service
increments in the end-to-end interval.

SML1 packet version 5 retains the raw Count triplets, BANK observations,
rank and period bounds, code and payload checks, and possible cost bits.
Run these on demand. The decoder independently fits the clock and can
compare the coupled trajectory with independent service windows and a
model that omits the carry. [VR4300 User’s Manual §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=120)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sml-cluster.z64 1457 136
python3 -B tools/check_ifetch_sp_cluster.py --scored --compare forward/mailbox.bin reverse/mailbox.bin
```

#### Alternating SP trips across horizontal opportunities

SLP1 extends #1457 with selectors `0x142` and `0x143` for the short
and equal-prefix cuts, `0x144` and `0x145` for the stock 3,093
horizontal total, and `0x146` and `0x147` for the 3,101 total.
Each pair runs the same schedule in opposite orders after normal
boot. The short sweep with refresh-paused controls requires an
explicit cold scope. The sustained sweeps keep refresh enabled.

The VR4300 executes a synthetic short/long trip pair from uncached
SP IMEM with the RSP halted. The guarded DMEM source and destination
hold separate words. The three arms use a register-only control, an
LW with an independent successor, or an LW immediately consumed by
an XOR. The two mixed arms store and verify the loaded value, and
the runner checks the trip count and accumulating register result.
The equal-prefix visits place the first timestamp after the chosen
instruction boundary in a separately launched image. The normal
long train has no timestamp, poll or RDRAM access inside the trips.
The terminal and drain reads bound the return shoulder. The outer
Count triplets identify both Count halves. Each individual interior
Count read bounds its position to two adjacent CPU clocks.
See the [VR4300 User's Manual, §§4.3, 4.9, and 6.3.3](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/mips/1995_NEC_VR4300_MIPS_RISC_Microprocessor_Users_Manual.pdf).

The shared DPC-relative sampler and independent RI response markers
fit the local horizontal clock. The enabled markers before and after
each visit narrow the opening and ending edge brackets. A fresh
rising BANK bracket and separate SP status brackets record the
guard and halted fixture. Ordinal parity is scheduled explicitly.
The packet keeps the actual BANK readbacks and both Count halves.
The short refresh-paused visits use the shared guarded disable,
restore immediately after the call and allow 45 ms for recovery.
Scanout is closed in every arm.

The ROM grades edge-free timing and fetch-only trajectories that
admit one duration from the qualified SPA1 exposure windows. Each
lost opportunity shifts the next fetch aperture by three CPU clocks.
The ROM applies that shift before evaluating each independently
bracketed edge. A separate packet field records what the same model
predicts if it resets the displacement every line. The wider
trajectories and mixed-port timing near a load or store are retained
as observations. Functional data, phase, fixture and restoration
checks apply to all visits.

```sh
python3 -B tools/check_ifetch_sp_slip.py mailbox.bin --check --rows
```

#### Second-edge SP acquisition cuts

#1457 SLT1 uses the SLP1 entry and return code with alternating
twelve- and sixteen-instruction trips. The cut images copy successive
pairs at a fixed instruction alignment and preserve the long trip's
taken branch and delay slot. Each launch runs through a complete
prefix before the first Count read at its own cut. Complete copied and
original loop arms provide controls for the copied branch targets.

| Selectors | Scope |
| --- | --- |
| `148/149` | Stock cadence, cut before the long-trip load and after the load, XOR, store and following ALU |
| `14a/14b` | Same operation cuts at H_SYNC and LEAP 2047, a 2048-dot line with scanout closed |
| `14c/14d` | Four, 16 and 256 stock opportunities in the original loop, plus early fetch-only controls |
| `14e/14f` | Stock cadence, cuts around the second crossing before the redirect and long-trip load |

Each pair runs reciprocal visit order. Stock cuts sweep requested ages
1958 through 1962 CPU clocks at DPC-relative phase 5 with fixed edge
ordinal parity. The packet also retains the guard-relative BANK polarity.
Independent and dependent XOR arms share the dependent
prefix and perform the same number of DMEM accesses. The displaced arm
moves the load, XOR and store one instruction later. The sham replaces
the store with a register operation. The subject trip's store uses a
second guarded word, making it visible independently of all earlier
stores. Separate one-edge visits hold the opening schedule and terminate
before the second edge. The short paused/enabled control uses the same
bounded RI guard and recovery as SLP1.

The ROM checks data, instruction image, trip counter, checksum, SP and
RI state, independently witnessed openings and restoration. It grades
quiet cuts and fetch-only visits where the entire edge bracket selects
one qualified timing. The decoder compares observed mixed results at
the same guard-relative polarity where both edge brackets overlap, preserving both durations
when the same cell yields multiple outcomes. It also applies the
short-window fetch model to 4, 16 and 256 opportunities using the
independently measured period and carries each possible displacement
into the next edge. A second prediction seeds the trajectory with
measured two-edge mixed runs whose brackets overlap the holdout's
first two edges. Both predictions test the transfer of the fetch
rule to later mixed accesses.

```sh
python3 -B tools/check_ifetch_sp_two_edge.py --check --rows forward/mailbox.bin reverse/mailbox.bin
```

#### Mixed SP return cuts and quiet continuations

SLT1 version 2 adds reciprocal cold selectors `160/161` for the
stock two-edge window, `162/163` for the translated single edge,
and `164/165` for H_SYNC and LEAP 2047. Each captures 184
visits at the guarded DPC opening phase 5. The stock launch
requests half-clock BANK ages 3911, 3917, 3919, 3921 and 3926.
The report saves independent bounds for the first and subject edges,
the guard-relative BANK polarity and the opening and closing Count
halves. The single-edge control moves the subject from pair 8 to pair 2
and shifts the edge forecast by the quiet pair stride. Additional
single-edge visits isolate the first opportunity of the two-edge train.

Each arm preserves the load prefix through the selected cut, then takes
the original Count tail, continues through twelve register-only
instructions, or reads Count at the original cut and continues through
the same suffix. The continuation keeps a quiet tail Count sample and a
separate terminal and return stamp. The store sham and displaced load
have separate DMEM and checksum expectations. Paused visits retain the
divider opportunity under the bounded RI guard.

The exact mixed delay checks require the enabled stock cadence and
an independently enclosed launch. At the slot 15 quiet continuation,
the stationary load arms, including the store sham, require three
extra CPU clocks. The displaced load requires the quiet duration.
The dependent arm's quiet continuation also requires the delay at
the later slot 17 cut. The ROM grades the exact elapsed duration,
the terminal Count and the first quiet-suffix Count where applicable.
Other cases include graded quiet plateaus and observations of
intervals where the bounds can admit different outcomes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mixed-forward.z64 1457 160
python3 -B tools/scope_mailbox.py select accu64.z64 mixed-reverse.z64 1457 161
python3 -B tools/check_ifetch_sp_two_edge.py --check forward/mailbox.bin reverse/mailbox.bin
```

#### Paired horizontal opportunities and RAM restoration

SLT1 version 3 fixes shape 2, slot 15 and DPC-relative opening phase 5.
The dependent, displaced and store-sham arms each take the same
twelve-instruction register-only continuation with restoration enabled
and with restoration paused. Both treatments keep the subject BANK
edge falling. The forward and reverse selectors reverse the whole
matrix, including the restoration order.

| H_SYNC and both LEAP halves | Edges at the subject cut | Selectors |
| --- | --- | --- |
| 3093 | Two | `176/177` |
| 3091 | Two | `178/179` |
| 3095 | Two | `17a/17b` |
| 3093 | One | `17c/17d` |

The two-edge scopes re-aim the launch using the observed line period.
Separate stopped-prefix visits measure the first opportunity with the
same phase and rising BANK polarity. The translated subject moves
from pair 8 to pair 2, keeping the position within the pair and the
falling subject polarity. Its normalized coordinate subtracts six
quiet pair strides relative to the two-edge subject.

Each visit constrains its clock from three enabled RI witnesses before
launch and three after restoration. The prelaunch BANK state forecasts
a rise. The observed rising guard selects the launch that gives the
intended subject polarity, and the six witnesses enclose both edges.
The guard's quiet-write window and restoration budget apply in both
treatments. The timed train uses the fixed warmed caller and IMEM
program. The ROM checks elapsed clocks, the quiet-suffix and terminal
Count taps on enclosed timing plateaus, and SP data and restored state
on every visit. The raw captures retain the transition intervals.

#### SP instruction and data memory turnaround

#1457 SIP1 reuses the ten-trip straight instruction layout from
`128/129`. One optional SW and one independent LW replace ALUs
near the start of the fourth unrolled trip. The second rotation
moves both positions one ordinary instruction later. At every
rotation there are ALU-only, SW-only, LW-only and SW/LW arms.

| Restoration | CPU executes from IMEM | CPU executes from DMEM |
| --- | --- | --- |
| Enabled | `12c/12d` | `12e/12f` |
| Paused around the observation | `130/131` | `132/133` |

Each pair runs reciprocal orders. The paused scopes keep the
store PC fixed and also move the following LW one slot later.
The two executable placements are `0xa4001800` and `0xa4000800`.
The copied caller supplies a prepared DMEM or IMEM pointer.
The program, operand registers and instruction offsets agree
between the two data placements. The guarded store and load
words are at offsets `0x400` and `0x600` in the selected memory,
below either executable placement. RSP remains halted.

VI crosses an empty field and stays stopped. H_SYNC and both LEAP
halves are 3093. The guarded DPC origin identifies the CPU/RCP
phase from the opening Count triplet. Two enabled BANK witnesses
before and two after the timed interval enclose the opportunity.
The pause uses the shared quiet BANK guard and restores RI before
the after witnesses. Every arm has quiet controls for all six
opening phases. The active samples target the incoming and
ordinary fetch slots, +14 from the selected SW, and their
neighbors. A one-instruction rotation advances the reference
by 20 RCP slots.

The ROM checks the exact quiet durations, the Count-tap splits,
image, guards, load result and restoration. It also grades the
ALU and LW curves and qualified store outcomes at the opening
and at +14. At phases 1 and 4, the incoming slot −1 adds three CPU
clocks to an adjacent SW/LW to DMEM in either execution image and
restoration mode. An exact witness fit can resolve that slot when
the integer projection rounds beyond its boundary. When the BANK
bracket admits multiple slots the ROM accepts the union of their
applicable costs. The host
subtracts each arm's own quiet duration. It compares only
matching CPU/RCP phases with overlapping brackets in a common
resolved slot, and retains unresolved visits and their sets.
[VR4300 User’s Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sip-forward.z64 1457 12c
```

[Original-console qualification](qualification/memory-map.md#sip1-sp-instruction-and-data-memory-turnaround)

#### SP bank selection across a cached return

SRB1 (#4156 and #4157) runs the same warmed RDRAM JR and its
delay-slot SW or register sham. Three independent choices put the
target instructions, SW destination and LW source in IMEM or DMEM.
Both local target images start at bank offset +0x100. The load
and store words are at +0xf00 and +0xf08 in their chosen
banks. The cached-target control uses IMEM for both data words.

The target begins at line +0x00, either with the LW or with an
independent OR followed by the LW. The first form matches SRC1's
return instruction sequence. A register replacement for the LW
supplies a no-read control. Swapping the following independent
OR and dependent XOR supplies the delayed-use control. The
RSP stays halted. The installed code and both banks' data words
and guards are verified after every visit and restored at cleanup.
[VR4300 User's Manual §§4.2, 4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#4156 grades the register and delayed-use absolute clocks and the
signed SW × LW term. #4157 grades the two immediate-use increments
and the signed SW × use term. Default and parameters 1 and 2
run the same matrix across six phases from a guarded DPC origin,
with parameter 2 reversing the complete schedule. Each comparison
requires a shared rising RI BANK bracket. Refresh remains enabled.
[Console qualification](qualification/memory-map.md#srb1-sp-bank-selection-across-a-cached-return)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srb1.z64 4156 1
python3 -B tools/check_sp_local_return_bank.py mailbox.bin --check
```

#### SP store width through a cached return

SWT1 (#4162–#4164) keeps a warmed RDRAM JR and an IMEM target.
The predecessor delay slot runs SB, SH, SW, aligned SD or a register sham. SB and SH
use offset 2 of the aligned destination word. The destination can
be in IMEM or DMEM, with two identical seeded words and guards
in each bank. The independent LW reads a distinct, fixed IMEM word.

The target starts with zero through five independent OR slots,
then the LW or its register substitute. Swapping the following OR
and XOR supplies the immediate and delayed dependent uses. The
three rows check the store-only duration, the predecessor's effect
on the LW increment, and its effect on the immediate-use
increment. The ROM also checks the complete affected words and
guards, including the second word at the SD destination.
[VR4300 User's Manual §§4.6.5, 4.9 and 12.6.3](https://hack64.net/docs/VR43XX.pdf#page=309)

Default and parameters 1 and 2 measure gaps zero and one.
Parameters 3 and 4 measure gaps two and three. Parameters 5
and 6 measure gaps four and five. The even parameters reverse
their entire visit order. All scopes check six DPC-relative
opening phases and match rising RI BANK brackets. Refresh
stays enabled and the SP remains halted.

[Console qualification](qualification/memory-map.md#swt1-store-width-through-a-cached-return)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swt1.z64 4162 1
python3 -B tools/check_sp_store_width_turn.py mailbox.bin --check
```

#### Single store and load at short separation

SMT1 version 3 keeps the halted IMEM image at `0xa4001800` and the
LW at `0xa4001830`. The SW uses `0xa400182c`, `0xa4001828` or
`0xa4001824` for zero, one or two intervening ALUs. Each position
has register-only, SW-only, LW-only and combined arms. The replaced
instructions use the same independent ALU shams. The SW writes
`0xa4001400` and the LW reads `0xa4001600`. The loaded word stays
in a register through closure. The guest checks both data regions,
the unused load register's sentinel, and the complete IMEM image.

| Intervening ALUs | Early range, 392–457 CPU clocks | Late range, 452–517 CPU clocks |
| ---: | --- | --- |
| 0 | `ee/ef` | `f4/f5` |
| 1 | `f0/f1` | `f6/f7` |
| 2 | `f2/f3` | `f8/f9` |

The selector pairs run forward and reverse. The existing DPC origin
and Count triplets qualify six opening phases. The 2047 H_SYNC and
LEAP settings and both RI restoration conditions stay the same.
The interior and terminal markers remain at slots 8, 24 and 28.
Four enabled BANK witnesses per visit enclose the horizontal edge
outside the timed window. The quiet visit at each phase requires
exact increments of 9, 27 and 36 CPU clocks for SW, LW and both.
The ROM checks the raw tap and duration agreement and the qualified
register-only fetch crossings.

The decoder compares signed excess above each arm's own quiet
duration. One comparison holds the opening fixed. A second translates
the isolated LW and ALU control by the nine-clock quiet store cost
before composing the measured turns. This translation rotates the
Count half and preserves the CPU/RCP residue. It tests an independent
service hypothesis using observed controls. Comparisons spanning a
slot boundary or lacking a common interval retain their raw costs
as diagnostics.

[Console qualification](qualification/memory-map.md#smt1-short-store-to-load-separation)

#### Branch-delay store and target load

SMT1 selectors `100/101` and `102/103` put a taken `BEQ` at
`0xa4001824`, the optional SW in its delay slot at `0xa4001828`,
and the optional LW at the nonsequential target `0xa4001830`.
The bypassed instruction at `0xa400182c` would overwrite the
unused load-result sentinel. The guest checks that sentinel along
with both data regions and the entire instruction image. The SW
always targets `0xa4001400`. The LW uses `0xa4001600` in
`100/101`, or the separately seeded DMEM word `0xa4000600` in
`102/103`. Selectors `104/105` keep the DMEM load and use the
one-ALU straight body. The straight IMEM comparison is `f0/f1`.
All four bodies place the SW and LW at the same PCs.

Each selector sweeps the same 392–457 CPU-clock ages, in reciprocal
order, with the same four treatments and both RI settings. The
Count taps, DPC-relative opening phases and independent BANK
witnesses retain their original locations. The taken body removes
30 CPU clocks in the quiet interval. The quiet SW, LW and combined
increments above that body's sham are 9, 27 and 36 clocks in either
bank. The redirect and straight DMEM crossing costs are retained
for comparison with the straight IMEM curve.

Version 5 also adds straight IMEM leading selectors `fa/fb`,
`fc/fd` and `fe/ff` for zero, one and two intervening ALUs at
350–415 CPU clocks. The new straight IMEM score uses the original
closed BANK-to-slot transform on each legal edge. The ordinary
turns repeat every 20 slots. An isolated SW changes its turn and
shifts later origins six slots. The load alters the next two turns,
and the adjacent IMEM pair can require two service slots at phase
slots 20 and 46. The ROM scores a compound cost when the whole
bracket is at or above slot −18 and all admitted slots predict the
same cost. Earlier and mixed-cost brackets retain their timings.
The extant register-only and quiet checks still apply.

[Console qualification](qualification/memory-map.md#smt1-taken-redirect-and-straight-turn-grade)

#### Immediate SP load XOR

SMT1 versions 7 and 8 keep the LW at `0xa4001830` and place the XOR
at the following instruction, `0xa4001834`. The SW at
`0xa400182c` or `0xa4001828` writes `0xa4001400`. The LW
reads `0xa4001600` into `s4`. The independent XOR uses the
same word preloaded in `t1`, and the dependent XOR uses `s4`.
Both use the same second operand and write `s5`. The caller
retains both result registers without adding an observer inside
the measurement. The ROM checks those values, the complete body,
both data neighborhoods, and the halted-SP and RI guards.

| Edge age in CPU clocks | Adjacent SW/LW | One intervening ALU |
| --- | --- | --- |
| 386–427 | `106/107` | `108/109` |
| 426–467 | `10a/10b` | `10c/10d` |
| 466–507 | `10e/10f` | `110/111` |

Each selector has an ALU sham and a SW-only control, plus both XOR
operands with LW alone and with the mixed SW/LW pair. Reciprocal
visits use the original DPC-relative opening and Count triplets,
the same interior and end taps, all six quiet phases, and both
automatic and paused refresh. Four enabled BANK witnesses enclose
the edge independently of the SP-local accesses.

The exact quiet increase for the dependent XOR is three CPU clocks
in the adjacent mixed arm. The other quiet comparisons require
equal times. The independent XOR keeps the straight IMEM turn
grade. The dependent edge costs are measured against their own
quiet visits. Version 8 checks a dependent cost when every slot in
the guest's closed BANK bracket has the same calibrated cost for
that SW/LW spacing, arm, DPC Count phase, and refresh state. The
reference cells agree across independent direct console captures
and reciprocal visits. Other dependent apertures remain
observational. The decoder reports the guest bracket and the
independent host BANK fit, and checks the in-ROM verdict using the
guest bracket.

[Console qualification](qualification/memory-map.md#smt1-immediate-load-xor)

#### Focused SP load consumer turns

The cold-only #1457 parameters `112/113` traverse the same two target
windows in reciprocal order. The LW alone targets slot 20 at DPC Count
phase 5. The adjacent SW/LW pair targets slot 48 at phase 0. Each window
has seven one-clock requested ages (418–424 or 459–465), a visit placed
using the pre-launch BANK witnesses, and quiet visits at all six
Count phases. Every visit has separate automatic and paused refresh
treatments. The guarded DPC origin, fresh BANK pause guard, and Count
opening triplet still qualify the realized phase.

Each arm pairs immediate and delayed XORs with both the loaded and
preloaded operand. The LW stays at `0xa4001830`. The delayed visits
exchange the XOR at `0xa4001834` with the independent ALU at
`0xa4001838`. The instruction count, result and interior taps stay fixed.

Four enabled BANK observations around the measurement constrain one
affine clock. The focused certificate tests whether that clock can put
the edge at or before the lower slot boundary or past the upper
boundary. The target is certified when both possibilities are
excluded. The ROM checks the immediate dependent cost only for slot
20 with automatic refresh and slot 48 with refresh paused. The
independent and quiet timing checks also apply. The decoder's
`--compare` output records exact target observations and counts the
ungraded dependent visits.

[Console qualification](qualification/memory-map.md#smt1-focused-sp-load-consumer-turns)

#### SP load destination and consumer source ports

The cold-only #1457 parameters `114/115` traverse the LW-only SMT1
geometry in reciprocal order. At the fixed LW at `0xa4001830` and
consumer at `0xa4001834`, the matrix crosses the LW's destination
(`s4` or `t1`) with the XOR's data source (`s4` or `t1`). Each XOR is
tested with that data source in both the `rs` and `rt` instruction
fields. The two ADDU controls use `s4` as the LW destination and put
the data source in `rs`. The other operand is the same primed word
in `s6` in every arm.

The LW target starts with a poison value. The alternate GPR is
preloaded with the same word the LW returns. Both GPRs and the
consumer result are saved and checked after the Count closing triplet.
The absolute caller saves `t1` in its unused pre-guard result word
only for these selectors. The IMEM source, disjoint data guards,
fixed tap positions, and complete instruction image are checked
on every visit.

The seven fixed opening ages and the independently centered visits
cover normalized slots 18–21 at DPC Count phase 5 with refresh enabled
and paused. Each treatment also has quiet visits for every Count
phase and both RI settings. The four enabled BANK witnesses bound
the slot independently of the LW and consumer timing. The ROM scores
only a certified slot with a calibrated cost for the exact encoding
and refresh state. The decoder reports measured quiet costs, signed
excess clocks, exact and fitted slot brackets, and ungraded coverage.

[Console qualification](qualification/memory-map.md#smt1-sp-load-destination-and-consumer-source-ports)

#### Redirected SP load consumers

Cold-only #1457 parameters `116/117` cross the straight and taken
instruction paths, IMEM and DMEM load data, and independent and immediate
dependent XOR operands. Each combination runs with the adjacent IMEM
store and with its ALU sham. Both load banks are seeded with the same
word and guarded neighbors. The opcode stream stays in IMEM, the LW stays
at `0xa4001830`, and the XOR stays at `0xa4001834`. The straight SW is
at `0xa400182c`. The taken path uses the branch at `0xa4001824` and its
SW delay slot at `0xa4001828`, skipping the return-tag sentinel at
`0xa400182c`. Both stores target `0xa4001400`.

Quiet visits run first in each order, covering every treatment,
Count phase, and refresh setting. The phase-0 active window has fixed
opening ages 461 and 462 beside normalized slots 46–49. Phase 2 has
fixed ages 430 and 431 beside slots 25–28. Each window also has
visits centered on the four slots after translating the opening by the
treatment's measured quiet-cost difference. The phase-0 reference
is the straight IMEM independent arm. The phase-2 reference is the
taken IMEM independent arm. Each reference uses the same store/sham
state, Count phase, and refresh setting as the tested arm.

The code verifies the guarded opening and Count taps, the skipped
sentinel, the result registers, and the staged data in both banks.
The four enabled BANK witnesses certify a single slot before any
measured excess can enter the grade. The decoder reports the
dependent-minus-independent excess for each certified route and bank
at matched phase and refresh state, with equal-opening and translated
visits recorded separately.

[Console qualification](qualification/memory-map.md#smt1-redirected-sp-load-consumers)

[Console qualification](qualification/memory-map.md#smt1-posted-sp-write-to-read-turnaround)

#### SP refresh guard readback

Cold-only #1457 parameters `118/119` traverse six DPC-origin Count
phases in reciprocal order. Each phase crosses a guarded RI refresh
disable with an automatic sham. The hot RI_REFRESH loads sweep five
gaps from zero through four Count. Additional zero-gap hot visits read
RI_SELECT or VI_WIDTH or execute a write-only timing witness. RI_REFRESH
also has cold controls at gaps zero and four. The write PC and installed
cache footprint are fixed. The same load encoding moves by two instruction
slots per gap. The invalidation runs before the Count gate, with the
store's line already warmed.

The warmed sampler brackets rising BANK with consecutive full-word reads
and confirms the enabled word in the quiet interior. The original
armed restore hook covers the visit. An aligned 512-Count deadline
still precedes the store. The sampler holds the first
value and Count stamps in registers until it also reads RI at least 64
Count after the write bracket. It then runs the original quiet IMEM
register body and its closing RI guard if the second word confirms the
expected state. The packet retains the raw Count halves, both RI words,
Cause and MI before and after the visit, enabled BANK witnesses, and
the restore bracket.

The opening and first return Count triplets resolve both CPU halves.
The write-only witness confirms the fixed hot timing through the write
stamp. After collecting the reciprocal window, the ROM scores the
absolute automatic duration and the paused-minus-automatic duration
at each matched hot phase. It also checks the readbacks, context,
quiet body timing and recovery. Cold durations remain observations.
Count runs at half PClock speed, and SYNC occupies its original
instruction slot.
[VR4300 User's Manual §§3.1 and 6.3.3 and the SYNC entry](https://hack64.net/docs/VR43XX.pdf#page=524)

### Six-slot cartridge copy at a horizontal opportunity

CWH1 selects a synthetic CPU loop in halted SP IMEM at `0xa4001800`.
From the cartridge LW at `0xa400181c`, three independent instructions
advance the source, advance the destination and decrement the trip
counter. The fourth independent slot is the branch at `0xa400182c`.
Its delay slot at `0xa4001830` stores the load result to the previous
DMEM destination word. The branch targets the LW. Each data operation
has a register-only replacement in its own slot. With the LW replaced,
the store uses the prepared prime word. The ROM checks the last loaded
word, ending source address, every destination word and its guards,
and the complete IMEM image.

The scoped PI tuple is `40/12/07/03` in hexadecimal. The quiet selectors
take 2-, 4- and 6-trip same-page controls and separate six-trip controls
at page offsets 468 and 500. The latter crosses a 512-byte page after
the third word. The source is the immutable overlay pattern used by
SAC1. The captures retain the exact physical cartridge placement and PI
readbacks. The active sweep uses the aligned same-page source, six
trips, and quiet controls at two and six trips for each phase.

| Selectors, forward and reverse | Requested BANK edge ages in CPU clocks |
| --- | --- |
| `d4/d5` | 3,680, after the body |
| `e0/e1` | 636–723 |
| `d6/d7` | 720–807 |
| `d8/d9` | 804–891 |
| `da/db` | 888–975 |
| `dc/dd` | 972–1,059 |
| `de/df` | 1,056–1,143 |

The shared DPC gate verifies the actual Count opening and half. Full
opening and closing triplets, loop entry and exit stamps, and
independent enabled ROS1/BANK witnesses retain the interval of one
horizontal opportunity. The sweep has alternating two- and one-clock
steps, with H_SYNC and LEAP at 2047 and scanout stopped. Both refresh
restoration settings use the same guarded aperture. Each active
contrast uses the six-trip quiet observation of the same arm,
realized phase and restoration setting.

The quiet ROM score uses 180, 393, 183 and 399 CPU clocks per trip for
the ALU, cartridge-LW, DMEM-SW and copy arms, respectively. The
post-loop and return stamps also account for the fall-through trip.
For a crossing, the BANK endpoints in half CPU clocks map to slots
using `ceil((edge - 2*bias) / 3)`. The launch bias is 0, 2 or 1 for the
DPC phase modulo three. The loop starts at slot 180. Each arm uses a
quiet trip of `2*trip_clocks/3` slots to fold the relative position.

Ordinary SP fetches expose offsets 0, 1 and 8 from their 20-slot
origins. The cartridge shifts subsequent fetch origins by 142 slots
and exposes an additional three-clock cost at relative slot 150.
The active ROM score covers ALU, relative slots 20–99 for DMEM-SW,
and relative slots 148–241 for cartridge-LW and copy. The targeted
handoff comparisons below qualify additional slots. Within a scored
bracket the ROM accepts the exact costs represented by its included
slots and checks the complete time and interior Count stamps.
[VR4300 Load Interlock §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[VR4300 Write Buffer §4.9](https://hack64.net/docs/VR43XX.pdf#page=119)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cwh-quiet.z64 1457 d4
python3 -B tools/scope_mailbox.py select accu64.z64 cwh-forward.z64 1457 da
python3 -B tools/check_ifetch_sp_cart_horizontal.py --check quiet/mailbox.bin forward/mailbox.bin
```

[Console qualification](qualification/memory-map.md#cwh1-six-slot-cartridge-copy)

#### Cartridge and delay-slot handoff cuts

| Selectors, forward and reverse | Loop | Sweep |
| --- | --- | --- |
| `e2/e3` | Adjacent SW and LW | Last ordinary fetch and back edge |
| `e4/e5` | Adjacent SW and LW | Cartridge interval and return |
| `e6/e7` | One ALU between SW and LW | Last ordinary fetch and back edge |
| `e8/e9` | One ALU between SW and LW | Cartridge interval and return |

The gap variant branches to a register operation one instruction
before the LW. The SW stays in the branch delay slot. Source and
destination advance once per trip, and the setup and return taps and
data guards have the same roles. Its quiet slopes are 210, 423, 213
and 426 CPU clocks per trip. The handoff sweeps target the end of
each arm's second trip, with phase and restore controls retained.
If the forecast cannot reach the requested Count phase at the
nominal BANK age, the planner tries one CPU clock later before
launch. The decoder reconstructs the scheduled age from the opening
and projection. The score still uses the observed BANK bracket.

In the adjacent layout, the copy stalls three clocks at folded slots
−5 through 0, and slots 1–12 are quiet. Cartridge-LW stalls at −1
and 0, with quiet at −2 and 1. Both read arms add three-clock costs
at ordinary fetch slots 242, 243 and 250. Their return score covers
120–131 and 138–161, with three extra clocks at 131, 142, 143 and 150.
The DMEM-SW handoff adds three clocks at −4 through 2 and at 8 and 9,
with six clocks at −2 and 2. With the gap, that DMEM handoff rule
also applies to the copy. The gap cartridge-return observations and
brackets that reach an unresolved slot remain diagnostic.

#### Dense cartridge launch and return cuts

Selectors `ea/eb` repeat the one-ALU layout with denser samples around
the cartridge LW and its return. Selectors `ec/ed` insert a second
independent ALU before the same LW. All four arms retain the same
instruction addresses within each layout. The store stays in the
branch delay slot and still uses the preceding load's result.
The CPU write buffer can hold the uncached store while independent
instructions run. [VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§4.9](https://hack64.net/docs/VR43XX.pdf#page=120)

The cases remain on demand. Each uses independently bracketed BANK
samples across the second trip, with reciprocal traversal, both
restore modes and all six Count phases. Two- and six-trip quiet
controls measure and check 240, 453, 243 and 456 CPU clocks per trip
with two ALUs, in ALU, cart-LW, DMEM-SW and copy order. Each
arm uses its own quiet trip to fold the observed BANK edge from
slot 180. The two-ALU PI cuts are 20 folded slots later than the
one-ALU cuts.

| Gap and arm | Launch slots at +3 | Return slots at +3 | Slots at +6 |
| --- | --- | --- | --- |
| One ALU, cart-LW | 19, 20 | 151, 162, 163, 170 | |
| One ALU, copy | 19, 20 | 151, 152, 162, 163, 170, 171 | 21 at launch, 164 at return |
| Two ALUs, cart-LW and copy | 39, 40 | 171, 182, 183, 190 | |

The remaining slots within scored launch windows 18–23 and 38–41,
and return windows 148–175 and 168–195, have zero additional clocks.
The score compares every admitted BANK slot with the complete elapsed
time and all interior Count taps. A bracket touching a slot outside
the measured rule remains diagnostic. The older `e8/e9` schedules keep
their original scores and raw PI observations. Unknown cartridge
identities retain the matched quiet and active PI timings, launch
phases, and data witnesses for host comparison.

[Console qualification](qualification/memory-map.md#cwh1-dense-cartridge-launch-and-return)


### Halted-IMEM cartridge copy duration and equal prefixes

CPD1 uses #1457 selectors `150` and `151` after a standard boot.
Both worker layouts enter halted IMEM at `0xa4001800` and use the
same final return PC. One puts the DMEM SW in the branch delay
slot and redirects to the second trip with zero, one or two
independent fetch slots before its cartridge LW. The other uses
six consecutive instruction slots per word and puts the SW in
one of its last three slots. It has no redirect between words.
The PI LW stays at the same PC within each matched group. At
each SW position, the loaded operand, independent prime,
same-slot NOP and register-operation arms keep the rest of
the instruction sequence fixed.

The caller blanks scanout across an empty field, parks VI, and
uses H_SYNC and LEAP 4095 with automatic refresh enabled. It
measures the rising BANK bracket before launch and uses the
guarded DPC Count reference for the six launch residues. Both
Count triplets, the worker entry and terminal taps, and the
cached return's two SYNC taps survive in the packet. The
specified interval spans the last opening tap through the
first cached return tap. The ROM grades the worker terminal
and the SYNC taps independently. It verifies fixed PI timing
`40/12/07/03`, both ending addresses, the loaded value, all
destination words and guards, and the entire IMEM image.

The matrix covers 1, 2, 4, 8 and 16 words. First and repeated
two- and sixteen-word copies use the same worker image and
PI source, a new BANK alignment, and separately guarded
destinations with the same alignment. The short-to-long
difference is checked for both calls. The open-to-return
score also checks each copy against its own absolute duration,
so drift shared by both calls still fails. The reference uses
30 CPU clocks per IMEM slot, 213 added by the same-page PI LW,
and three for the DMEM SW. An adjacent SW-to-PI-LW adds
another three per handoff. A gap removes this handoff cost.
The taken loop pays another 30 CPU clocks for each inserted
slot. The last word has no following LW.

Separate launches replace the first instruction fetched after
the SW, the following cartridge LW, or its successor with a
Count-and-return suffix. Each cut preserves its preceding
instructions. The first-fetch comparison includes a
four-clock increase from opening to return with a store.
With a gap, the cut before the second load shows a three-clock
shift. The cut after the second LW includes six
clocks for the adjacent case and three with a gap. The
independent prime and loaded operands give the same quiet
timing. These are CPU-visible timings at the cut and return.
The internal address offer and cartridge reply edges remain
unresolved at this resolution.

A sweep at later BANK ages and the 64-word copies with and
without an IMEM caller retain brackets and data checks. Their
crossing durations are observational. Quiet eligibility is
computed from the opening bracket and predicted timing so
an unexpectedly long visit cannot remove its own score.
Absolute PI timing is tied to the known direct SummerCart64
configuration. The ROM still grades data on other cartridge
configurations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cpd-forward.z64 1457 150
python3 -B tools/scope_mailbox.py select accu64.z64 cpd-reverse.z64 1457 151
python3 -B tools/check_ifetch_sp_cart_pipeline.py forward/mailbox.bin
```

[Console qualification](qualification/memory-map.md#cpd1-halted-imem-cartridge-copy)

The checker reports the guest verdict and coverage separately. If
the cartridge identity is unrecognized, the guest still checks
data and register-only timing. The checker reports how many
cartridge-dependent checks the guest omitted. Use
`--require-complete-coverage` when a partial guest result should
fail the command. A raw CPD1 payload needs its guest verdict via
`--result receipt.json`. The mailbox carries that verdict itself.

To compare an emulator capture with a qualified console run,
provide both the reference mailbox and its cold capture receipt.
The checker verifies the receipt's mailbox and payload identities,
the original cartridge, selector, clock settings, cartridge source,
and active PI tuple. The console's opening phase and quiet BANK
limits determine which candidate visits can be compared. The
host checks the entry, terminal, exact return and both drain
taps, plus the repeat and word-count differences. Missing
openings are reported separately from timing mismatches. The
276 later BANK-age and long holdout visits per selector remain
observational.

```sh
python3 -B tools/check_ifetch_sp_cart_pipeline.py emulator/mailbox.bin \
    --reference forward/mailbox.bin --reference-receipt forward/receipt.json
```

An explicit comparison returns a failure status for missing or
different timings. The output retains the original guest verdict
and identifies the reference ROM.

### UWR1 Count before a warm redirect

**#2516 UWR1** follows the uncached wrapper in #1528 and the
straight-line publication arms in [UCP1](#count-publication-across-instruction-fetch).
A fixed warmed KSEG0 caller opens a single physical 32-byte body at
its KSEG0 or KSEG1 address. One MFC0 Count moves among the four NOP
slots immediately before JALR or occupies its delay slot. Gap zero
means the MFC0 immediately precedes JALR. A NOP sham and a separate
gap-zero arm with a harmless delay-slot marker use the same layout.

JALR lands at the warmed KSEG0 target through zero to five NOPs.
The target stamps Count and returns directly to the cached caller.
The caller brackets the whole path with Count triples and reads
the inner stamp only after taking the outer close. The guest checks
the JALR link, landing address, target and delay-slot markers, and
the source and two target I-cache tags before and after the call.
Backing checks cover the installed source, target and caller.

VI is stopped after an empty field, and other memory requesters
stay quiet. The caller observes a rising RI BANK transition, then
launches after a fixed 512-Count wait with refresh enabled. A
post-return RI read checks that the sample stays within that
opportunity. The raw packet retains the edge, all timestamps and
both Count halves. The decoder reports the outer CPU-clock span
separately from opening-to-inner and inner-to-warm-target Count.
The pipeline, branch delay and half-rate Count define the
measurement path.
[VR4300 User's Manual §§4.1–4.2](https://hack64.net/docs/VR43XX.pdf#page=90) ·
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM scores the exact cached caller duration, the warm return
span, and absolute and signed inner-to-target apertures. It retains
the uncached outer duration for analysis of service before the inner
stamp. Default runs both visit orders and all six target alignments.
Parameter 1 starts in reverse.

Parameters 2 and 3 repeat the uncached gap-three visit with the
five-slot runway. They vary the preceding call's mirror and runway,
and whether the source line is reinstalled between calls. Parameter 2
uses the next packet row as the live record. Parameter 3 assigns one
fixed scratch record to the sampler and copies it after the close.
Both capture the CPU/RCP opening phase and BANK-relative age for
matched comparisons. They score the inner-to-close span at 112 CPU
clocks. The uncached outer interval remains diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 uwr1.z64 2516 1
python3 -B tools/check_count_warm_redirect.py --check --json mailbox.bin
```

[Original-console qualification](qualification/memory-map.md#uwr1-count-before-a-warm-redirect)

### Count write across one younger instruction refill

Cold #1457 selectors `0x14` and `0x18` run YRF1 in opposite
initial orders. A warmed KSEG0 caller runs a straight-line body
at `0x801ea800`. The first instruction in the controlled line is
at `0x801ea840`. A single NOP or MTC0 Count occupies a slot
zero, one through five, or twelve instructions before that line.
Offset zero puts the write at the start of the displaced line.
The zero and fixed nonzero write arms use the same instruction PC.

The worker fills the target and its same-index alias in reciprocal
order to choose which tag remains resident. It verifies the four
body tags on both sides of the interval. A fresh idle DPC reference
sets the launch phase after each off-path Count reseed. The worker
brackets an RI BANK rise, primes the target page and waits in
registers with VI stopped. The next Count reads are the warmed
caller’s closing triplet after the body returns. The timed body has
no data access and keeps a fixed return and instruction count.

The NOP control takes 36 CPU clocks with the target warm. The
displaced line adds 44, 43 and 43 CPU clocks by phase modulo three
at every placement.

| Refill offset from MTC0 | Cold minus warm after the Count write |
| --- | --- |
| 0 through +3 | 0, 0, 0 |
| +4, +5 and +12 | +43, +43, +44 |

Times are in CPU-clock units. The write at offset zero and the
first three younger fetches absorb the refill into the interval
before the new Count epoch. At +4 the full distant-refill pattern
appears, and +5 gives the same pattern. The no-write and write
apertures use different Count halves. The data resolve a transition
between +3 and +4, with any smaller split within the measured
phase-rounding difference.

YRF1 checks the instruction image, realized opening, BANK bracket
overlap and both absolute and signed timing results. The fixed
Count writes run in a terminal cold scope. Cleanup restores the
startup Count epoch, timer state and video. The manual describes
the half-rate Count and external instruction-fill request.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
· [§12.5.1](https://hack64.net/docs/VR43XX.pdf#page=304)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 younger-refill.z64 1457 00000014
python3 -B tools/check_ifetch_younger_refill.py mailbox.bin --check
```

### Exact 48-byte row 13 at matched launch phase

ID 1458 reuses the authored one-repeat
48-byte loop at `A0764000`. The 19-word generated function
includes the original inner MFC0 instructions and both
following uncached NOPs. The caller times the full call
from prewarmed cached code. Separate Count reads bracket
VI_CURRENT through the 112-to-114 transition and after
the call. The maintained two-age profile uses `0020FA80` in
the shared arena with NTSC 320-wide RGBA16 AA0. Both modes
keep that geometry and differ in
H_START. SP, DPC, AI, PI and SI stay idle.

A cached NOP sled places the outer opening in each of six
CPU-cycle phases. The 3/5-cycle opening and 3/3-cycle closing
Count stamps recover the actual cached Count halves and an
outer CPU-cycle duration. Two reciprocal visits sweep short
grids around the +596 and +666.5 Count targets. The decoder
keeps the requested schedule, actual VI edge bracket and
raw inner and outer stamps separate. An age match uses the
reported inner opening and the observed edge bracket. The
measured halves belong to the cached caller. The two halves
at the same local CPU-cycle residue modulo three share the
same relative CPU/RCP issue phase within a boot.

```sh
# USB commands on accu64.z64: RUN 1458, then RAW 1458
python3 -B tools/check_ifetch_row13.py report.bin --check-phase --json decoded.json
```

The decoder reports signed half, age and visibility contrasts
for the unchanged body. It grades the phase coverage separately
from the duration observations. The four-repeat, 16-byte loop
and the original row 13 timing tolerance remain independent.
[Console qualification](qualification/memory-map.md#exact-48-byte-row-13-at-matched-launch-phase)


The extended profile restores the original `0038FA80` origin
and keeps the +596 and +666.5 Count controls. It adds the +749
Count age at halfline 114 in both scanout states. Seven deadline
offsets from 640 through 700 Count after the high edge stamp
give the edge bracket several chances to intersect the exact age.
The normal phase selector still chooses each of the six cached
launch combinations. Both visits reverse the same complete sweep.
The profile checks that the SDK heap ends below the historical
framebuffer before using that address.

```sh
# USB commands: RUN 1458 00000004, then RAW 1458
python3 tools/scope_mailbox.py select accu64.z64 row13-749.z64 1458 00000004
python3 tools/check_ifetch_row13.py report.bin --check-phase --json decoded.json
python3 tools/check_ifetch_row13.py native.bin --reference report.bin --json compared.json
```

The version 2 packet retains all 504 rows. The guest requires the
exact launch phase and an intersecting measured bracket for every
visit, scanout, age, and launch combination. Timing observations
include the original inner Count, the independent cached outer
Count and outer CPU cycles. The original two-age export remains
readable. [Extended qualification](qualification/memory-map.md#row-13-at-749-count)

### Exact openings for title-raster comparisons

The qualified row 13 late profile and the archived row 48
cartridge retain the original `0038FA80` scanout origin. Their
raw edge brackets also cover the following legacy openings,
expressed in master clocks at four master clocks per Count.

| Row | Earlier opening | Later opening |
| --- | ---: | ---: |
| 13 | 2972 | 2996 |
| 48 | 2563 | 2721 |

Pass `--age-master` once per opening to select every sample
whose actual VI-edge bracket contains that opening. A matching
nominal request delay is unnecessary. With `--check-phase`,
the decoder requires both reciprocal visits, both scanout
states and all six launch phases. With a reference packet it
checks the common origin and opcode words and reports signed
inner Count, outer Count and outer CPU-cycle differences for
each matching group. Omitting `--age-master` uses the preceding
nominal phase profiles.

```sh
python3 tools/check_ifetch_row13.py native13.bin --reference console13.bin --check-phase --age-master 2972 --age-master 2996 --json row13.json
python3 tools/check_ifetch_row13.py native48.bin --reference console48.bin --check-phase --age-master 2563 --age-master 2721 --json row48.json
```

[Title-raster opening qualification](qualification/memory-map.md#exact-openings-for-title-raster-comparisons)

### Exact four-repeat row 48 at matched launch phase

ID 1459 uses the row 13 caller and VI edge bracket with
the original four-repeat 16-byte loop from row 48. Its eleven-word routine
includes both uncached MFC0 Count reads and their following NOPs. The
instruction address is `A0764000`. Visible NTSC RGBA16 AA0 scanout starts
at the same halfline 114 transition and origin `0038FA80` as the closed
H_START control. Each mode sweeps the six combinations of cached launch
Count half and CPU/RCP residue around +674.25 and +704.25 Count after
the observed line transition. The two visits reverse the sweep.

```sh
# USB commands on accu64.z64: RUN 1459, then RAW 1459
python3 tools/check_ifetch_row13.py --row48 --check-phase report.bin --json decoded.json
python3 tools/check_ifetch_row13.py --row48 native.bin --reference report.bin --json compared.json
```

The decoder keeps the unchanged inner Count result, cached outer Count
and half-resolved outer CPU cycles. It matches by visit, visibility,
launch half and residue, and by actual opening brackets containing the
requested age. The signed comparison also records the subset using the
same scheduled delay. Setup checks authenticate the execution, VI and
idle devices, with guards around the copied opcodes and the framebuffer.
The row 13 cartridge, 168-arm phase sweep, origin controls and legacy row
48 limits retain their own qualification.

[Console qualification](qualification/memory-map.md#exact-four-repeat-row-48-at-matched-launch-phase)

## MI INIT_MODE command readback

ID 1438 records the post-loader mode,
checks that SP and the bus clients are parked, and drains and ACKs
one mapped DPC FullSync. Each arm primes low length 15 with the explicit INIT-clear
command `008F` and records the readback. The deselect arm first
selects the register window with `200F`. A length-carrying
`000F` supplies the matched prearm write in the other arms.

Four reciprocal visits compare bare `0000`, `0800`, `2000` and
`1000` with `000F`, `080F`, `200F` and `100F`. The CPU executes
the command sequence from halted SP IMEM and holds its readbacks
in registers. It confirms selector and INIT restoration after
`108F` before exporting to DMEM scratch or returning to cached
RDRAM. The report retains raw prearm, command and restoration
states, the command's Count bracket, and readbacks of MI and the
drained DPC across the matrix.

```sh
# USB commands on accu64.z64: RUN 1438, then RAW 1438
python3 -B tools/check_mi_init_mode.py report.bin --check
```

The test issues no RDRAM register or data transactions while
selected. IPL3 INIT consumption and RDRAM calibration use
different apertures. The optional score compares raw readbacks
to the qualified cold matrix separately from parked-state checks.
Supply two `--reference` packets to compare a new console matrix.
[Console qualification](qualification/memory-map.md#mi-init_mode-command-readback)

### INIT-clear length latch

The #1438 MIL1 matrix primes lengths 0, 7, 15 and 31 with the RDK
repeat fill in an aligned private buffer. Length 0 is the one-byte
tail of a 129-byte fill, which takes the same repeat path as the
other primes. Each visit records the resulting mode with INIT clear.
Bare commands and commands carrying a different length cover zero,
DP ACK, selector set and clear, combined DP ACK and selector set,
and explicit CLEAR_INIT. DP is idle with its interrupt clear.

Each command runs from halted SP IMEM. The next CPU instruction
reads MI, then a second read checks settled state. Both must retain
the primed length and report the commanded selector state. The
resident close must deselect and preserve the length. A private
repeat fill restores the incoming length if needed, and two ordinary
MI reads verify the restoration on every visit. The ordered uncached
read is the observation boundary. [VR4300 User's Manual §4.9 and SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

Use #1438 `0x05` for the forward matrix and `0x06` for the reverse
matrix. These selectors export the MIL1 packet, including both mode
reads and each visit's failure bits. Default scores both orders after
the legacy command matrix and retains the MIM1 packet, with bit 7 of
its failure word indicating a MIL1 mismatch.

### INIT-consuming uncached word store

#1438 selectors `0x01` and `0x02` run MIX1 in opposite orders. The
CPU runs the command, transfer and restoration from halted SP IMEM
after a drained and acknowledged FullSync. Each visit explicitly sets
INIT with `010F` and requires readback `08F`. An aligned KSEG1 SW to
installed RDRAM writes four consecutive words and leaves mode `00F`.
The SP DMEM store and the RDRAM data and CONFIG loads retain `08F`.
The explicit `008F` clear before an ordinary RDRAM SW leaves `00F` and
changes only the addressed word. The CONFIG load is compared with the
same register read in ordinary mode. The ROM checks every guarded word
and both local canaries before restoring the private RDRAM window and
the saved SP contents.

A read-only RI_REFRESH load uses the same instruction slot. A second
read-only arm waits for a BANK transition between the outer samples.
Both controls retain INIT and leave the guarded words intact. Bit 16
is qualified as BANK status. All other RI_REFRESH bits must match the
original configuration in every arm, and the edge control must witness
bit 16 changing. The packet retains both raw RI values, the MI readbacks,
and the independently graded footprints. All samples occur with idle DMA
and ordinary RDRAM I/O resumes after the local INIT-clear confirmation.
The local readbacks establish completion of the MI mode commands. The
VR4300 executes `SYNC` as a compatibility NOP.
[VR4300 User's Manual, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mi-init-consume.z64 1438 1
python3 -B tools/check_mi_init_consume.py mailbox.bin --check --json mix.json
```

[Console qualification](qualification/memory-map.md#mix1-init-consumption-and-ri-bank-controls)

### MI INIT and broadcast DELAY

`1438` parameter `03` compares one `SW` of `18082838` to `A3F80008`
against an annulled store at the same instruction slot. Both visits
require MI `08F` after command `010F`. The first sampled MI readback
must retain length `0F` in each visit and retain INIT only in the sham.
There is no intervening RDRAM register access before that MI sample.
The sham keeps the loader's DELAY profile and reads all four slots
before the same MI prime.

Parameter `04` visits the same offer and a read-only selector control
in a separate experiment.
It checks the unicast `LW` of `A3F00008` during `00F → 20F → 00F`
selection. The expected raw word after the store is `2B3B1A0B`.
The independently scored projection under `38381838` is `28381808`.
The read-only control samples the loader's DELAY word at the same
selector boundary. The active visit retains the staged words as a
witness that its starting DELAY differs from the final readback.
The packet retains the MI samples around the store, the three selector
states and the Count stamps around those observations and the DELAY load.
Count runs at half the CPU clock. These apertures give ordering and
diagnostic intervals. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The supported setup is the direct-boot NTSC 8 MiB fixture with four
addressed chips, active refresh and the RDK DELAY profile. The CPU runs
in halted SP DMEM while VI and the other DMA clients are parked and
interrupts are disabled. A read-only census checks all four unicast
profiles before a write. The active visit changes the write delay to 4 as
in the stock offer and preserves the other boot delay fields. At write
delay 4 the 16-byte repeat permits the RI write data to reach the chip
with the halfword order exchanged. The stock offer's wire word then
restores write delay 1 and the original timing fields. The fixture checks
all four chips together in SP and can recover a staged bus with a repeated
broadcast. The first ordinary data write then targets a guarded scratch
window. [NEC µPD488170L §§4, 7.1–7.2](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

These DELAY visits are on demand because they temporarily reprogram
live RDRAM timing and require a cold recovery if restoration fails.
The scope covers this single aligned broadcast word and selector
aperture. Choose `1438` without an argument for the bare command matrix.

```sh
python3 -B tools/check_mi_init_delay.py report.bin --check
```

[Console qualification](qualification/memory-map.md#mi-init-and-broadcast-delay)

## MI repeat and RDRAM device selection

#2678 is on demand. Use one direct-boot mailbox selection per high-address
scope on an NTSC console with four identified 2 MiB RDRAM devices. The
installed-map control uses physical `001B8900`. When the census verifies
individual selection, a high scope moves the spare at 4 MiB to device
ID `8*k` and uses physical
`001B8900 + 00800000*k`, for `k=1..7`. The offset puts all possible
installed-RAM truncation windows in owned scratch and leaves room on both
sides of each transfer in one RDRAM row.

| Parameter (hex) | Workload |
|---|---|
| `0` | Normal CPU access on the installed map |
| `10` | Read-only census of the installed device registers and adjacent selectors |
| `11–17` | Register-only move and restore, with no high data access |
| `21–27` | Move, normal uncached reads and writes, restore and read at the original address |
| `30–37` | Installed (`30`) or moved device, all 128 RepeatCount codes at all eight SB offsets plus SW and SD controls |
| `40–47` | Installed PI and SP controls (`40`), or PI cart-ROM-to-RDRAM to the moved device |
| `51–57` | SP DMEM-to-RDRAM to the moved device |

Collect the read-only census and the register round trip before the
corresponding CPU scope.
Proceed to repeat or DMA only on a mapping with successful normal CPU
access. Each high data scope independently checks the register round trip
and then the mapped CPU access before launching its workload. The console
sends an arm marker before probing the map. A stalled load requires a
physical cold restart of the disposable scope.

The fixture checks the individual register aperture and the chip geometry,
ID and manufacturer. It keeps RI refresh enabled and uses the device's
`RefRow` progress to admit the longer workloads. It parks VI, keeps the
other clients idle, and writes only to reserved scratch. It verifies the
transferred bytes after restoring the chip's original ID and compares the
spare's full data-byte checksum after restoring the scratch contents.
The register encoding and selector stride follow [the pinned IPL3
implementation](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/rdram.c).
See also the [NEC RDRAM specification, sections 4 and 5](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)
and the [VR4300 store instructions](https://hack64.net/docs/VR43XX.pdf#page=486).

### Read-only selector census

#2686 compares three MI upper-select schedules from the same halted-SP
IMEM image. It selects upper for odd word indices as IPL3 does, selects
it separately for every word as #2678 does, and holds it across a group
of five loads. The observer reads TYPE, DEVICE_ID, MODE, ADDRESS_SELECT
and manufacturer at word offsets `0x00/04/0c/20/24` in each selector window.
It captures the entire Count bracket and holds the data in registers
until MI upper select is clear. RI configuration, refresh and MI mode
are sampled outside the gated window.

Default visits the first four selectors with two settled reads in each
schedule and both visit orders. On an NTSC Expansion Pak, arguments 1
and 2 each cover selectors 0–7 with `0x400`, `0x800` and `0x1000` spacings,
reversing the initial order on the second cold boot. Distinguish the raw
selector index from the programmed device ID. The ROM compares the
stable registers over repeated reads and over the two upper schedules.
It retains MODE as data because the reported current bits can differ.

```sh
# RUN 2686 00000001, then RAW 2686. Repeat on a cold boot with parameter 2.
python3 -B tools/check_rdram_selector_census.py cold-a.bin --reference cold-b.bin
```

The census restricts peripheral writes to the MI gate. The reciprocal
MODE write and automatic-current sham below identify the physical
windows affected by each of the previously qualified MODE selectors.
Relocation still requires DEVICE_ID write selection and an independent
way to restore the original map. The #2678 preflight continues to gate
high-address access.

Each repeat arm retains the full destination image, MI readback and Count
bracket. Corresponding ordinary stores identify the byte lanes without
repeat. The installed map scores the complete byte image. The raw code
sets the last byte relative to the aligned doubleword, so a code below
the starting lane writes nothing. An SB trigger repeats the low 32-bit
store word after shifting it left into the addressed word lane. SW
repeats the low word and SD the full doubleword.

PI uses the built-in cartridge ROM payload at destination offsets
0, 2, 4 and 6, with lengths 126, 128 and 130 bytes. SP uses a distinct
aligned DMEM pattern and lengths 120, 128 and 136 bytes. DMA arms retain
both cursors, completion, the destination bytes and the scratch alias
windows. This distinguishes the destination near 49 MiB from the
candidate 24-bit truncation near 1 MiB. The arm near 9 MiB remains near
9 MiB under that truncation. #1249 and #1250 only exercise absent devices
above 8 MiB, and #2001 supplies the installed PI footprint controls.

Use `tools/check_mi_repeat_device.py report.bin` to group byte footprints
and inspect alias, register and DMA evidence. Count brackets are diagnostic.
They include the CPU's issue and observation work. The test places no
bound on wire width, RDRAM bus cycles, or where the fill expands.

## Automatic RDRAM MODE readback

Row #1357 uses the default ROM's instrumented RDK header to retain the final automatic MODE command for each mapped
device. The signed trampoline and the normal boot calibration stay
in use. The ledger keeps the submitted word, since the live current
field at readback does not identify the submitted seed.

The CPU runs the measurement code from halted SP IMEM and keeps the
whole plan and capture in DMEM. The guest checks a quiet blank boot,
keeps RI refresh enabled, and parks MI repeat for single writes. It
restores the incoming MI latch and each device's exact boot command.
It checks a private sentinel on every installed device and restores
all original words in those scratch ranges.

Each device has a read-only blank, ascending and descending seed
sweeps from 26 to 36, and a seed-31 holdout approached from 28 and
34. The sweeps keep two separately gated raw CPU MODE reads per
write. The history, blank and restoration rows keep a delayed third
sample. A read-only first absent address supplies a separate bus
control. Raw words, non-current bits, Count brackets, signed
code-minus-seed and inter-read changes are exported. The guest
measures automatic readback. The boot's manual data-survival
calibration stays outside the timed test.

```sh
python3 -B tools/check_rdram_mode_auto.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-readback
```

The ROM scores the qualified non-echo seeds 27–36. For each seed,
at least one read in the sweep must differ from the submitted seed.
Send `RAW 1357` after boot to retrieve the sweep packet. The decoder
can derive the qualified seeds from independent captures and report
individual matches, history and rare readings.
[Console qualification](qualification/memory-map.md#automatic-rdram-mode-readback)

### First access versus elapsed settling

Send `RAW 1358` for the settling packet.
The follow-up keeps the original two-read and delayed-third schedule
as a control. After a write of seed 31, three additional schedules
target a gated read at the same Count deadline from write completion.
They vary the earlier operation between no access, a gated MODE read,
and an MI gate set/clear with no MODE read. Both predecessor seeds
(28 and 34) run in reciprocal order on each device. The report retains
the actual gates and read apertures, including their signed overlap.

The ROM scores the write and gate schedule, Count brackets, output-enable
bit, and restored device and scratch state. The automatic current code
can change between consecutive reads. The decoder keeps the raw codes,
bit 28, and comparisons with the delayed control as diagnostics. With
`--reference`, it reports differences from archived captures without
adding them to the verdict.
[Console qualification](qualification/memory-map.md#rdram-mode-first-access-and-elapsed-settling)

Send `RAW 1359` for the version 3 access control.
Two more arms use the same early gated load, with its address selected
before the timed interval. They read DEVICE_TYPE at the same device
selector or a guarded ordinary uncached word on that device. The
decoder records these loads as their own raw values. Only MODE loads
contribute to the decoded current code and bit-28 observations.

For each matched selector, visit and predecessor, `against_late_first`
reports the signed code and Count difference from the delayed first
read. A Count interval that contains zero marks overlapping apertures.
The `late_predecessor_pairs` output gives the independent signed
34-minus-28 contrasts for each selector and visit. The ROM checks that
the ordinary uncached load returns its sentinel. The late MODE codes
after each alternate access remain available for diagnostic comparison.
[Access control qualification](qualification/memory-map.md#rdram-mode-read-address-control)


### Installed MODE reads from halted SP memory

**#2504 MRD1** measures a single read from the installed slot-0
MODE register while the RSP is halted. The ROM confirms the TYPE
and existing AUTO readback before and after the sweep. It leaves
RI refresh enabled, blanks and stops VI, and checks idle DMA.
The gate is restored after every arm. The original MI latch,
SP scratch and programmed video state are restored at exit.

One copied instruction image runs from DMEM and IMEM. The
tested load PC stays fixed. The opening MI command runs directly
before the load or six instruction slots earlier. Both openings
compare a MODE LW, a DMEM LW, and a register-only sham. Matched
local LW and sham arms omit the gate commands. The byte controls
use the six-slot gap between a DMEM SB and an LBU of the same
byte or a byte in another word. They check the full shifted word
written by SB as well as the two load values and the untouched
word.

The first Count interval ends after the load value is consumed.
The closing interval ends after a dependent MI_INIT_MODE
readback confirms restoration. The fixed SYNC slot is kept in
that path. [VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf#page=524)

`RUN 2504` runs both orders after the early RI-relative launch.
`RUN 2504 00000001` also runs both orders at the late launch.
The ROM scores both Count intervals and the matched contrasts.
The scoped capture and `RAW 2504` retain the Count stamps,
edge brackets and raw readbacks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mode-read.z64 2504 1
python3 -B tools/check_sp_mode_read.py capture.bin --check
```

[Console and emulator qualification](qualification/memory-map.md#installed-mode-read-and-mi-gate-timing)

#### Register classes and MI-to-load spacing

The MRG1 extension of #2504 runs paired CPU reads of installed chip
zero's MODE at `0xa3f0000c`, TYPE at `0xa3f00000`, and MANUFACTURER
at `0xa3f00024`. The CPU runs the same copied body in halted SP DMEM,
halted SP IMEM, or cached scratch. It measures gated and ungated
DMEM LW and register-only controls in the same load slots. The RDRAM
registers and inherited automatic refresh settings are read-only.
The observed MI upper gate is restored between the reads and after
the pair.

Each MI command moves across a seven-slot runway to leave 0, 1, 2
or 6 intervening instructions before the fixed LW. Both dependent
uses and the closing MI readback have separate Count cuts. The
shared launcher acquires the rising RI BANK bracket and waits 384
Count from its upper sample. A warmed cached landing then selects
each of the six release phases using the shared DPC reference. A
paired Count tap checks the selected half before dispatch to the
issuer. Separate body taps retain the realized aperture. Cached
body taps recover the opening half when their known spacings hold.
SP-body fetch adds stalls, so the decoder retains those tap spacings
and the separately witnessed cached release phase. The
[VR4300 manual](https://hack64.net/docs/VR43XX.pdf#page=164)
specifies the half-rate Count clock.

Selectors `02` and `03` run the reciprocal all-issuer sweep.
Default preserves MRD1's timing grade and appends the MRG1 data and
launch guards for the adjacent and one-slot gaps in both SP issuers.
Selector `01` remains the independent full MRD1 control.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 register-gaps.z64 2504 2
python3 -B tools/check_sp_dram_register_return.py capture.bin
```

#### Paired register spacing and word lane selection

MRP1 uses the same #2504 sampler, with a fixed adjacent MI command
before each load. It inserts either zero or six NOPs before the
second command. The dependent uses and both Count brackets move with
the second load. Within each schedule, the gated MODE and SP-local
quartets execute both loads, only the first, only the second, or two
register-only shams. The sham slots retain the same MI commands.
The packet reports signed intervals and the pair interaction
`both − first-only − second-only + sham` for each phase and spacing.

The installed TYPE word is measured with LW and LWU under the same
gate schedule and with the gate closed. The ROM grades the low word
and the separate 32-bit sign or zero extension. The zero-extended
byte reads use offsets 0 and 3 and the aligned halfword reads use
offsets 0 and 2 in that same word. They use the read-only gate and a
separately measured full-word reference. Matching SP-local loads
use a word with its sign bit set. All of these instructions use the
same dependent-consumer slot. The full sweep uses selectors `04`
and `05` in reciprocal order. Default also runs a compact MRP1
cohort and retains the original MRD1 and MRG1 captures.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 register-pairs.z64 2504 4
python3 -B tools/check_sp_dram_register_return.py mailbox.bin
```

#### Posted MI commands and operand use

MOP1 keeps both LW slots at offsets `0x54` and `0x8c` from the
installed entry. Each preceding slot train contains a gate-changing
MI_MODE write, a same-length MI_MODE write, a zero MI_MASK command,
a disjoint uncached RDRAM store, or an ALU control. The store can
precede the LW by zero, one or six intervening instructions. The
dependent use follows the LW immediately or after one independent
instruction. A no-LW control supplies the same payload from a register.
The halted SP word, MI_VERSION and idle PI_STATUS distinguish operand
paths. DMEM and cached RDRAM cover the main matrix, with IMEM and
uncached RDRAM controls at the adjacent and one-slot gaps. Uncached
RDRAM code runs with the register gate closed.

Each separate launch ends at the first consume, the pair, or the MI
restoration and readback. A cached exit records the terminal Count
triplet before the epilogue. The cached release resolves the opening
Count half and all six CPU phases against the shared DPC origin.
The launcher waits for the deadline after the code and exit are warm
and brackets the preceding rising RI BANK transition. Refresh stays
enabled. The three internal taps check that the treatment and ALU
control reached the same opening. With SP and uncached RDRAM fetches,
the internal checkpoints still report Count intervals.

The ROM grades each MI command's exact excess over its matching ALU
control. The decoder retains absolute CPU clocks, RAM-store contrasts,
and the excess after subtracting the matched no-LW command effect.
The fixture checks both words, the RAM sink, code and data guards,
MI_MASK, the readback at the restore cut and the inherited MI state.
Default runs 14 cached visits in #4079 and 14 SP visits in #4080.
Select #2504 `06` and `07` for reciprocal full sweeps.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 posted-operands.z64 2504 6
python3 -B tools/check_sp_mode_operand.py --check mailbox.bin
```

[Original-console qualification](qualification/memory-map.md#mop1-posted-mi-commands-and-operand-use)

##### Single load and first consumer

Selectors `08` and `09` retain MOP1's phase-locked release, BANK
bracket, and cached timing exit. They use one fixed LW of an SP
DMEM word or MI_VERSION, with a zero MI_MASK command or a matched
ALU slot at store gaps zero and one. At each gap, the store and LW
PCs remain fixed. The first use is an ALU operation after zero to
three independent instructions. The unused load is checked after
the timing triplet. The no-LW arm uses the same-sized window with
an ALU copy supplying the word. An address-use subset follows the
loaded SP address to a separately guarded word.

Separate launches record the first-load window and the ordered MI
restore window. The guest scores each exact MASK-minus-ALU contrast
at its observed release residue and checks the loaded value, used
result and device state. On the tested SP issuers, adjacent SP-local
loads show three extra clocks with immediate use and zero with any
independent slot or with the result unused. Cached first-load cuts
at phases 0 and 3 retain a cost even for an unused load, and the
MI_VERSION and address-use controls have distinct contrasts. The
observations distinguish a consumer-dependent component from time
that remains with an unused load. They bound the instruction windows
without assigning an internal bus grant or exact data-ready cycle.

Default scores the same 112 single-load visits across #4079 and #4080.
The warm cached row includes the SP-local controls at release phases 0
and 1. Selector #2504 `0A` exports the full subset. Each Default row
exports its paired-load and single-load visits with independent component
verdicts.

##### Posted MI store trains

Selectors `0B` and `0C` run MLW1 in reciprocal orders. They keep
MOP1's cached entry at `0x801a02c0`, its LW at `0x801a0314`, and
its cached timing exit. The final opening Count tap moves one
instruction earlier to make an eight-slot runway. Replacing ALU
slots puts one, two, or four adjacent no-action stores before the
LW with zero through four trailing slots. The console compares
`MI_INTR_MASK` with the MMD1 `MI_MODE` control, which carries the
current seven-bit length and leaves all action bits clear.

Independent visits read SP scratch or MI_VERSION with the result
unused until after the closing triplet. A no-LW control keeps the
same return path and a register-supplied word. A prefix visit
replaces the LW at its original PC with a Count tap and exits
through the same cached triplet. All four cuts keep both Count
halves, the realized DPC-relative phase, and the fresh RI BANK
bracket. The ROM checks the exact absolute ALU reference and the
store-minus-ALU contrast for each cut. The early raw Count tap
leaves up to one CPU clock of uncertainty at its endpoint.

#4078 includes the 64-visit discriminator at phases 0 and 1.
Selector #2504 `0D` exports these same groups on their own. Use the
expanded selectors for all six phases, both destinations, and
every trailing gap.

[`Count` half-rate clock in VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[MI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[Original-console qualification](qualification/memory-map.md#mlw1-posted-mi-store-trains)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mi-store-train.z64 2504 0b
python3 -B tools/check_mi_store_train.py forward/mailbox.bin reverse/mailbox.bin
```

##### MI write drain boundaries

Selectors `0E` and `0F` run MWD1 in reciprocal orders. MWD1 starts
nine instruction words earlier than MLW1 and adds nine ALU slots
before the fixed LW at `0x801a0314`. The extra slots preserve the
RCP residue of the original load. The cached exit, result
witnesses, DPC reference and rising RI BANK checks are shared.
All arms use the same runway. The load remains unused through
the exit stamps.

The scope sweeps three, four and five no-action writes through
gaps 3–10, with the original two-store edge and four-store gap 4
as controls. A split four-store train inserts one ALU slot after
store two while holding the last store in place. Both read
targets have a matching no-LW and a prefix cut at the LW PC.
The ROM scores the absolute ALU spans and exact excesses. Raw
Count stamps from inside the body retain their endpoint
uncertainty. They bracket CPU-visible work through the fifth
store without measuring the individual bus grants.

#4078 includes 72 MWD1 visits. Selector #2504 `10` exports the identical
subset on its own. It covers both sides of the three- and
four-store boundaries, the split-four control, and the fifth
store with both MI register destinations. Selectors `0B`–`0D`
still run MLW1.

MLW1 and MWD1 stay in one Default row because they measure the same
posted write train through its drain boundary. Varying the train length,
trailing gap, and split extends that boundary measurement. The loaded,
no-load, and prefix cuts provide its matched controls. Each packet
includes its own ROM component verdict. Both components must pass
#4078.

[Original-console qualification](qualification/memory-map.md#mwd1-mi-write-drain-boundaries)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mi-drain.z64 2504 0e
python3 -B tools/check_mi_store_train.py forward/mailbox.bin reverse/mailbox.bin
```

##### MI writes and instruction demand

Selectors `11` and `12` run MFD1 in reciprocal orders. The fixed
MOP1 body runs from DMEM, warm cached RDRAM or uncached RDRAM.
A no-action MI_MASK write or its ALU sham precedes an SP scratch
or MI_VERSION word load by zero, one or two instructions. Each
load is used immediately or retained untouched until the cached
tail records it. A no-LW arm fills the same slot with an ALU
instruction. The first cut closes after the consumer slots. The
restore cut also includes the ordered MI readback.

Separate cached placements use a one-instruction gap. One placement
puts the instruction immediately after the store at the start of an
I-cache line. The other puts the LW there. Each has a warm control at
the same address and a cold visit that invalidates only the selected
line after warming the runner, body and exit. Index Load Tag samples
check the initial and final line states outside the cached Count
triplets. The DPC phase gate releases inside a fresh rising RI BANK
interval with refresh enabled and VI quiet.

The held-pending Cause.IP2 aperture in [#2681](cpu.md#mode-and-mask-writes-within-mi)
supplies the independent CPU-visible publication control. MFD1's
first and restore cuts measure elapsed instruction, operand and
readback behavior. The separate Default rows below each calibrate their
own DPC origin and bracket a fresh BANK opening for every visit. The
matched absolute ALU duration and signed MASK excess are scored
independently within each visit pair.

| Default row | Scored coverage |
| --- | --- |
| #2504 Installed register access | MRD1 direct, MRG1 gap, and MRP1 paired returns and their register-control arms. |
| #4078 MI write train and drain | 64 MLW1 and 72 MWD1 visits with separate component verdicts. |
| #4079 Warm cached instruction supply | 14 paired-load and 52 single-load MOP1 visits, plus 144 MFD1 visits from cache. |
| #4080 SP instruction contention | 14 paired-load and 60 single-load MOP1 visits in SP DMEM and IMEM, plus 144 DMEM MFD1 visits. |
| #4081 Uncached RDRAM instruction supply | 144 MFD1 visits from uncached RDRAM. |
| #4082 Cold instruction refills | 24 MFD1 visits covering warm and cold versions of each I-cache placement at the same address. |

The normal MFD1 subsets cover release phases 0–2, gaps zero and one,
both load targets, immediate and unused results, the no-LW sham, and
both timing cuts. The refill subset covers phases 0–2 and keeps the
same-address warm controls beside the cold arms because the placement
changes which instruction can miss. Tag sampling verifies residency at
the selected line. The elapsed intervals leave the individual bus
grant and the exact endpoint of each interior Count bracket unresolved.

All explicit #2504 selectors keep their existing numbers and packet
formats. Selector `13` still exports the original 12 MFD1 visits,
including the adjacent DMEM and uncached unused MI_VERSION controls.
The #2504 Default MRD1 packet ends after the nested MRG1 and MRP1
reports. The former nested MOP1 paired-load reports now appear in the
per-issuer MIT1 packets. Request `RAW 4078` through `RAW 4082` after
running the corresponding row, or use a cold mailbox selection.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mi-instruction-demand.z64 2504 11
python3 -B tools/check_mi_instruction_demand.py forward/mailbox.bin reverse/mailbox.bin
python3 -B tools/scope_mailbox.py select accu64.z64 mi-uncached-supply.z64 4081
python3 -B tools/check_mi_timing_rows.py --check uncached/mailbox.bin
```

[Original-console qualification](qualification/memory-map.md#mfd1-mi-writes-and-instruction-demand)

## Manual RDRAM current and bit survival

#1504 is a separate on-demand, post-loader probe for NTSC Expansion Pak
systems with a recorded automatic restore command for selector 2.
Send `RUN 1504`, then `RAW 1504` before running another probe. The clocked
CPU code runs in halted SP IMEM and stores its plan and observations in
SP DMEM. Video and other DMA are parked, and RI refresh stays enabled.

The probe sweeps manual current codes 0–18 and 24, and repeats the
recorded automatic command as a control. Three distinct two-word patterns
are tested at physical `501080` and `501880` in reciprocal order, with a
common read anchor at `501040`. The two placements use the same offset in
adjacent 2 KiB address intervals on the selected device. Each visit
reads words seeded at normal current, writes an independent copy of the
pattern under the selected current and reads it immediately. After
restoring the recorded automatic command, it waits at least 4,096 Count
and reads both pairs again. A gated MODE read after that wait checks
restoration. The earlier MODE reads remain timing observations. The ROM
scores the Count bracket order, minimum settling and recovery intervals,
and maximum time before restoration. It also checks the automatic
control and restores and verifies the original scratch and device state.

```sh
python3 -B tools/check_rdram_mode_manual.py report.bin
```

The decoder retains raw MODE and bit 28, MI and RI state, the raw word
and per-word survival masks, and Count brackets for the MODE writes,
samples, and scratch stores. It reports signed far-minus-near bit counts
and whether the compared sample apertures overlap. For v3 packets it
reports the ROM's functional verdict. Weak readback, retained data after
restoration and placement contrasts are observations for the measured
device. The stock pre-refresh calibration uses a different aperture.
[Console qualification](qualification/memory-map.md#manual-rdram-current-and-bit-survival)


### Reciprocal manual-current routing

Send `RUN 1504 00000004` and then `RAW 1504` on an NTSC Expansion
Pak console with both expected RDRAM devices. The probe writes manual
current code zero to each chip in turn and reads tagged pairs in both
halves of both chips. The selected chip must return zero and the healthy
peer must retain both tags. It repeats the sweep in reverse order and
checks the peer's output enable and the restored data and MODE on each
visit. Both observers run from fixed disjoint ranges in halted SP IMEM.
The ROM checks the Count brackets and bounds the time spent at weak
current.

The same packet retains code 9 and 10 survival observations from the
lower and upper halves of selector 2. Decode it with
`python3 -B tools/check_rdram_mode_route.py report.bin`.

Parameter `00000007` uses the same reciprocal observer, MODE addresses,
tagged windows and restore sequence. It supplies each device's saved
automatic-current word in the initial write slot and checks all four
tagged windows for ordinary reads in every visit. Its `RMR1` packet
retains the same guard data and omits the separate weak-current
survival trials. Both profiles use the same decoder.

### Single-load widths under manual RDRAM current

Send `RUN 1504 00000005` and then `RAW 1504` to capture an `RMW1`
packet on an NTSC Expansion Pak console. With active refresh and
quiet peripherals, the probe reads one of two aligned word pairs
using signed and unsigned byte and halfword loads, word loads or
one doubleword load. A same-slot register-only instruction provides
the timing control. The SP-memory observer patches only that single
instruction at CPU address `A40018B0`.

Selector 2 uses scratch at physical `501080`. It tests codes 8–11
and AUTO, with every legal lane in a preseeded pair and a pair written
under manual current. A smaller selector 1 control at `335080` reads
representative lanes of the preseeded pair at codes 8, 10, 11 and AUTO.
Each visit reads both backing pairs twice after restoring AUTO.
The write-close and load-opening Count instructions are 12
instruction slots apart. Their timestamps remain in registers until
the timed load returns.
The guest checks both repeat readings and verifies the restored
original scratch and peer. The second traversal reverses the first. The guest checks instruction and
device state, Count brackets, automatic data and register extension.

```sh
python3 -B tools/check_rdram_mode_width.py --check report.bin
```

The decoder exports raw 64-bit CPU results, unsigned lane values,
command and MODE readbacks, MI/RI state, Count brackets and signed
read-minus-sham intervals. The LW comparison aligns the sampled lanes
from separate visits. Low-current bit values are observations and
can vary between those visits.
[Console qualification](qualification/memory-map.md#single-load-widths-under-manual-rdram-current)

### Weak-current word placement and access history

`RUN 1504 00000006` selects RMP1. Every measured load is a
signed LW at CPU address `A40018B0`. The same instruction
slot reads physical `501088…501094` and `501888…501894`.
Within each page, the first and second word pairs reproduce
the old RMM2 preseed and written positions. The probe seeds
both pairs with the same values, then leaves the sampled
pair alone or offers the same two words under manual current.

Each address crosses codes 9 and 10 with the three RMM2 data
patterns. AUTO runs the same controls with the alternating
pattern. A separate setup control either reads the RMM2 anchor
and preseed pair or substitutes padded register-only shams.
The fixed SP-memory sampler brackets MODE, the setup,
the stores or shams, and the LW independently at two ages.
The decoder joins corresponding visits by their actual MODE
and LW intervals. The second traversal reverses the first.

The sampler restores AUTO and reads both pairs twice before
restoring the original scratch and anchor. The ROM checks
the AUTO data, the preserved pair, signed load extension,
device state and restored data guards. Low-current read
values and the addressed pair's weak-store readbacks are
retained for analysis.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 manual-placement.z64 1504 00000006
python3 -B tools/check_rdram_mode_placement.py report.bin --check --json placement.json
```

## Interpret the report

`ACCU64/1 MEMMAP` lines contain the decimal test ID, then four
hexadecimal words. The first word is the CPU address, except where a row
specifies a physical or DMA address. The next three words have the
meanings below.

| ID | Second word | Third word | Fourth word |
|---|---|---|---|
| 1240–1241, 1254–1257 | Initial read | Store operand, or zero for a clock control | Final read |
| 1242 | Seeded target read | RAM seed | Same target read |
| 1243 | Initial scratch word | Store operand | Scratch after store |
| 1244–1245, 1252 | Zero | Zero | Register read |
| 1246, 1253 | Initial scratch word | Store operand | Scratch after store |
| 1246, mask line per offset | No-write change mask | Zero | Post-write change mask |
| 1246, raw `MODE` and any other changed register | First control value | Second control value | Post-write value |
| 1247 | RAM seed | RAM seed | High-address read |
| 1248 | Initial scratch word | Store operand | Scratch after store |
| 1258, if it returns | Zero | RAM seed | Returned value |
| 1259, 1285 | Address echo pattern | First load | Second load |
| 1260, 1262 | Initial or expected word | Subword read or store operand | Final word or read |
| 1265 | Subword read source or expected first word | Byte read or first word after store | Halfword read or adjacent word after store |
| 1261, 1277 | Canonical tag | Value through alias | Canonical value after inverse tag through alias |
| 1263 | Canonical value | Near alias | Far alias |
| 1263, final VI write | Saved origin | Store operand | Canonical origin after store |
| 1264 | Word control | First halfword or next word's expected upper half | Offset-2 halfword or post-control header |
| 1266–1267 | Sampled device status | Store operand | Readback observed around the store |
| 1267, PI recovery line | PI status before | PI status after | MI.PI before and after, one value per halfword |
| 1268–1275, if a load returns | Zero | Upper word (zero for a word load) | Returned low word |
| 1276 | Address echo pattern | Zero | Returned word |
| 1278–1279 | First device's type | Store operand or zero | Type after write or broadcast read value |
| 1280 | Zero | Zero | Register value |
| 1281 | Uncached device type | Zero | Cached device type |
| 1282 | Initial SP guard | Store operand | SP guard after store |
| 1283 | Initial scratch word | Store operand | Scratch after store |
| 1284 | PI status | Expected latch value | Value read while busy |
| 1286 | Zero | First load | Second load |
| 1287–1288, first line | PI status | First RAM word | Second RAM word |
| 1287–1288, second line | DMEM tag | First DMEM word | Second DMEM word |
| 1289–1290, first line | SI status | SI DRAM cursor | MI pending |
| 1289–1290, second line | PIF RAM control word | PIF RAM change mask | RDRAM change mask |
| 1291–1292 | Initial word | Store operand | Readback before restoration |
| 1293–1294, aggregate | Cumulative accesses | Nonzero read count in this block | Read digest or zero for writes |
| 1295 | Saved device row word | Readback after clearing bit | Readback after setting bit |
| 1296–1297 | Initial scratch word | Seed or store operand | Returned value or scratch after store |
| 1298 and 1300, if LD returns | Armed SP_STATUS | Returned high word | Returned low word |
| 1299, syscall record at exception EPC | Cause | BadVAddr | Armed CPU access PC |

For rows 1249–1251 the first word gives the KSEG1 address corresponding
to the programmed DMA endpoint. SP and PI emit two lines per transfer. SP emits
status, the DRAM cursor, and a completion flag, then the source tag and
the two low scratch words. PI emits PI status, the DRAM cursor, and a
completion flag, then raw MI pending bits, the copied-word mask, and the
changed-word mask. SI emits two lines for the high-address arm, with
pre-launch status, the DRAM cursor, and
post-wait status, then raw MI pending bits, the copied-word mask, and the
changed-word mask.

Row 1259 scores a mask of addresses whose two reads both echoed the
low half of the address. Bits 0–3 correspond to `0xA5000508`,
`0xA5000540`, `0xA6000004`, and `0xA6000124`, with all four
bits expected. The raw words capture
what the cartridge port returned with the installed hardware. A flashcart
or 64DD can drive these addresses. The SDK map places them in cartridge
domains, and the 64drive manual documents the repeated halfword pattern
for an undriven PI read in its standalone mode.
[Nintendo RCP memory map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[64drive hardware spec](https://64drive.retroactive.be/64drive_hardware_spec.pdf#page=20)

The DPC exact results use bit 0 for a failed FullSync setup, bit 1 for
the register comparison, and bit 2 for DPC or MI.DP state changes.
Bit 3 of 1240 indicates an invalid clock control or a write sequence
that lasted at least as long as the 4,096-Count control. For
1241, bits 0–2 correspond to the three listed registers, and bit 3
indicates a change to SP status.

The observations in 1244–1245 and 1252–1253 report the number of
targets. In 1242, each of the ten attempted target/seed combinations has
one failure bit and bit 31 indicates an installed-RAM control failure.
Row 1247 reports the fourth word above. For 1249–1250, bit 0
indicates failure to complete or a PI error and bit 1 indicates a changed
low-RAM alias. If row 1251 returns, bit 0 indicates that it returned,
bit 1 indicates DMA completion, and bits 2 and 3 indicate guard changes.
A failed installed-memory DMA control is a difference. The test uses the
fixed installed endpoint `0x0028EBA0` and absent endpoint `0x00A8EBA0`.
The original console completed the transfer at a different absent
address, so these endpoints are part of the stall fixture.


## Topology-qualified RDRAM TYPE

Select the `tas-mini-sc64-nec-expansion` profile for the measured
TAS-Mini NTSC SummerCart64 direct setup with 8 MiB and NEC
manufacturer word `00000500`, or for an emulator replay of that
setup. The exact TYPE expectation on this profile is `B4190010`.
Other boards need their own measurements and qualification.

The host checker uses the defined unicast read in #1244, the
before/after unicast controls around the broadcast store in #1278,
the broadcast read with its unicast control in #1279, and the cached
read with its uncached control in #1281. It checks all seven raw
words even if the paired values agree with each other. It verifies
the #160 memory size and #1244 device ID and manufacturer as
separate topology witnesses.

The same checker accepts a version-3 RAM1 packet from the gated
MODE companion. It checks all four reciprocal TYPE samples per
selector on the four-selector profile after validating the existing
schedule, MI mode and scratch restoration controls. #1295 separately
checks REF_ROW reads and writes.

```sh
python3 -B tools/check_rdram_type.py console.txt --profile tas-mini-sc64-nec-expansion
python3 -B tools/check_rdram_type.py report.bin --profile tas-mini-sc64-nec-expansion
```

The JSON includes each exact word and its XOR against the measured
value. The command exits with status 1 for a TYPE mismatch and status
2 for an unsupported or incomplete capture.
[Console qualification](qualification/memory-map.md#topology-qualified-rdram-type)

## Original-console observations

One cold NTSC N64 boot with an Expansion Pak and EverDrive X7 returned
a complete 717-row startup report with all 14 memory-map rows skipped.
Individual runs of 1240 and 1241 matched. The counter advanced by 105
and 25 cycles across the two direct stores. It advanced by 5,513 and
5,479 across the corresponding no-write controls. The ten allocated reads in
1244 completed, including device type `B4190010` and manufacturer
`00000500`. A subsequent open-bus read stopped returning USB data
after the attempt marker for `0xA4900020`. These observations came from
ROM SHA-256 `36d535f41588bfb01a944bb1fbf4d629b6929f9234e4d824ad0c5f34b0646e5a`.

Nintendo's map marks physical `0x04900020` unused, between SI and the
cartridge domains. One explanation is that the target never supplies
a read response and the console never signals a bus error. The capture
records CPU-visible behavior and leaves the bus signals unmeasured.
[Nintendo's RCP map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[NEC VR4300 exception manual](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=190)

A later cold boot passed the five separate DPC tests, the MI/SP test,
and the defined RDRAM reads in the 722-row startup batch. In individual
runs, all six reserved RDRAM stores completed. The RAM sentinel and all
nine checked configuration values stayed unchanged after each store.
All five other reads returned zero with both seed words. These were
`AI_CONTROL`, `AI_DACRATE`, `AI_BITRATE`, SI offset `0x08`, and the
word at `0xBFC00800`. Running 1258 again then stopped the USB replies
at the attempt marker, including a subsequent `REPORT` request.
CEN64 instead returned `0x04900490` and the test reported `DIFFERENT`.
The hardware ROM SHA-256 was
`15774cc71c8a3cfc02d50d196dfe071abef54ab2b78bf89c5c19afec99e52bbf`.

With all nine probes enabled, a cold boot matched seven exact results
and returned ten samples each from 1242 and 1244. The ten manual rows
were skipped. All open-bus samples and reserved-write change masks were
zero. The hardware ROM SHA-256 was
`b90c56e7abceaceb45efc95d147217d9f1128aef8029b89549b7c6fa3337ddd7`.
[D-cache timing observed during this boot](qualification/memory-map.md#d-cache-index-timing-during-memory-map-validation)

On a cold NTSC boot using the EverDrive X7 with no 64DD, row 1259
observed `05080508`, `05400540`, `00040004`, and `01240124` in
that order. Each repeat and the targeted rerun agreed. The earlier
observational ROM SHA-256 was
`7ba120fabc4754f26afe76e9dbbc8489cced248e31627ccbde9f22f0b27decae`.

An expanded run on the same setup matched the SP mirror and access-width
probes, the PI halfword-offset probe, SI posted writes, and the three
TLB mappings. Both high PI addresses in 1276 echoed `01240124`. The
save window at `0xA8000124` returned `FFFFFFFF`, and the two PIF boot
ROM locations returned zero after boot. The RDRAM broadcast read at
`0xA3F80000` returned the first device's type, `B4190010`. The SP
aperture load at `0xA40C0020` stalled.

In the same run, PI busy reads showed the first tag and then the second
tag, with PI error set after the second store. This describes the
CPU-visible latch. The external write strobes were unmeasured. The
reserved RDRAM store to `0xA3F00028` coincided with a change in the
defined MODE readback, while the installed-RAM sentinel stayed intact.
That finding temporarily moved the probe out of the default batch.
The expanded run's ROM SHA-256 was
`83dcd2d2a7a7926273a6df1f19fb7d52ef9fc7d4701b55d714f33b8582e9ffef`.

The follow-up ROM
`c128d3d57f1060fa418572f738a26f760fec6448eec165e7253327e0853d9b30`
completed all 750 startup rows with the newly enabled RAM, SP and PI
checks matching. Draining each PIF setup store restored the addressed
word's byte and halfword readback and preserved the adjacent word after
each width probe. The mirrored register values agreed, apart from
undocumented changing bits in AI status. The PI posted-width probe
matched before and after the overlapping-store probe. PI recovery
cleared its error and preserved the pending interrupt. The reserved
RDRAM no-write controls and post-write comparisons all agreed on this
boot. The uncached MI doubleword probe stalled after its attempt marker.

### RDRAM MODE readback in 1246

The original difference was the register bitmap `0x08`, which identifies
`MODE` at `0xA3F0000C`. That ROM did not report the two raw words, so
the changed bits are unknown. NEC's register map marks index 10
(`0xA3F00028`) undefined and assigns `MODE` to index 3.
[NEC µPD488170L data sheet, table 4-1](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0#:~:text=0000101x)

`MODE` includes a six-bit output-current code. The pinned RDK
IPL3 enables automatic current control and reads back the resulting code
during calibration. In the N64 CPU word, the code occupies mask
`0x00C0C0C0`. A difference confined to those bits could be a change in
current readback. The original bitmap cannot distinguish that from a
change elsewhere in the word.
[Rambus MODE register diagram](https://www.ic72.com/pdf_file/r/12406.pdf#page=20) ·
[Pinned RDK IPL3 readback](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/rdram.c) ·
[Final automatic-mode setup](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/rdram.c)

A diagnostic ROM ran 1246 in the cold startup batch and then ran
`RUN 1246 A3F00028` twice on the same NTSC console with the Expansion
Pak and EverDrive X7. The ordinary comparison matched in all three
runs. After each comparison, the diagnostic interleaved 4,096 pairs of
`MODE` reads per sequence. It varied the delay between pairs and
masked CPU interrupts within each pair. The writes used the original
tag `0x13579BE0`. All RAM sentinel checks agreed.

| Operation between the two `MODE` reads | Startup | First USB run | Second USB run |
|---|---:|---:|---:|
| Back-to-back reads | 4 | 4 | 18 |
| Write and read the installed-RAM sentinel | 3 | 10 | 21 |
| Same sentinel check with a `DEVICE_TYPE` read | 1 | 4 | 25 |
| Same sentinel check with a store to `0xA3F00028`, MI upper mode set | 1 | 5 | 26 |
| Same sentinel check with a store to `0xA3F00028`, MI upper mode clear | 4 | 10 | 35 |

Every changing pair differed only in bit 6. The recorded examples
were `0x060080C0` and `0x06008080`, decoded by libdragon's readback
logic as inverted current codes 25 and 24. The changes in the
back-to-back control show that the reserved write is unnecessary to
produce a `MODE` difference. Current-code variation is a likely
explanation for the original result. The missing raw words prevent
identifying the original changed bits.

The diagnostic ROM SHA-256 was
`7ac4ec7103e994685fa4ee0fa582bad541593256840f6588eefa5a56985a1bed`.
The startup report also recorded a difference in unrelated RSP row 393.

A later cold boot recorded `0x0600C080` and `0x060080C0` in the
no-write control. These decode to current codes 26 and 25. The two
words differ in bits 6 and 14 because the one-step change carries
across two bits of the code. The RAM sentinel still matched. That ROM
attempted to tolerate bit 6 alone and reported a difference. Its
SHA-256 was
`f1ad933ce8611f8e09602ffaeae03cc70d1c16c39edad1d09489ef6529bcf693`.

The ROM with a one-step tolerance completed all 750 rows on the NTSC console.
Row 1246 matched at all six offsets during startup and in a full USB
rerun. A targeted USB rerun of `0xA3F00028` also matched. The raw
`MODE` samples were all `0x060080C0` on this boot. Host-side replay
checked all 4,096 pairs of current codes and the single-bit changes
elsewhere in the word. The only startup difference was the known
EverDrive X7 video state at row 139. The revised ROM SHA-256 was
`b99ec934d1dfc111351192986f300e9242f52a16d705c260d86034deed769d39`.

The default probe now excludes the entire six-bit drive-current code
from both comparisons. It reports the three raw `MODE` values at
each offset and checks every other `MODE` bit, the other sampled
registers and the RAM sentinel.

### Expanded defaults and DMA routing

On the NTSC console with an Expansion Pak and EverDrive X7, the startup
batch matched the scored zero reads in 1242, the RCP mirror and PIF RAM
width checks, the posted SI check, and the TLB mapping test. The high
PI reads echoed both addresses. The RDRAM broadcast read returned
`B4190010`, the save window returned `FFFFFFFF`, and the PIF ROM
reads returned zero after lockout.

Manual runs on that boot returned zero at all six first-window
reserved RDRAM offsets. The broadcast write to read-only
`DEVICE_TYPE` preserved it. The BIST/span reads all completed,
and the external SysAD store completed with the RDRAM sentinel intact.
The CPU store above installed memory preserved the possible alias.
Both the SP and PI DMA writes above 8 MiB completed, advanced their
cursors, and preserved their low-RAM scratch words. The high SI DMA
test stopped producing a report. ROM SHA-256
`41b7e9dc8801a9a31efe922544f623e130d74a8208b6a778192d0d4c5fb88211`.

A later ROM confirmed that programming the CPU's DMEM address into
the PI cartridge cursor does not send either DMA direction to SP DMEM.
The read returned two zero words and the write left both DMEM tags
intact. The direct store to locked PIF ROM drained and preserved its
readback and the PIF RAM guard. The EverDrive accepted a direct write
into ROM-image padding, and restoration and both guards matched. The
SI DMA read addressed to PIF ROM completed with SI error, changed
15 previously nonzero destination words, and preserved PIF RAM. The
corresponding SI DMA write stopped producing a report after its
attempt marker. ROM SHA-256
`223ff7ebae1627f2be90fb98e22d606c975e7002de08b492a5af98fc11779357`.

The 761-row default ROM matched every scored row except the known
EverDrive video-state difference at 139. A manual REF_ROW broadcast
changed bit 25 on all four addressed devices, from `00080200` to
`02080200`. The wider read sweep completed all 240 accesses. The
initial wide write sweep stopped returning reports in its first block.
ROM SHA-256
`b0d8b5b393bd5cd7275628d73f59627544c9c3c03d0303f1a4bc627f573f3bc3`.

Targeted reads confirmed that `0x40`, `0x48`, and `0x4C` returned
the same device type, delay, and MODE as offsets `0x00`, `0x08`, and
`0x0C`. The wider write probe now excludes every defined slot in each
64-byte block and verifies a zero read before each attempted store.
Targets `0x68`, `0x228`, and `0x3FC` returned zero in the alias
controls. ROM SHA-256
`64935ae3580561abbd63ac21c3d34f10aa9300ea3d7cc224278e019a020e7074`.

Separate cold runs completed all 16 absent-device reads with zero
and all 16 stores with the sentinel intact. The CPU load just above
8 MiB and the loads in the 16, 32, and 56 MiB regions returned zero.
The three larger-region stores all completed and preserved the
corresponding low-RAM word.

The word store to `0xA4900020` also completed through SYNC and
preserved its RAM guard. The earlier test treated completion as a
difference. The default store probe now expects completion, while
the corresponding load remains a manual stall probe.

The cached RDRAM-register load returned `B4190010`, and the store
to the unused SP aperture completed through SYNC. The previous
expected-stall assertions for both were corrected. By contrast, on
isolated boots the doubleword loads from SI and PI, the cached loads
from MI, SI and PI, and the load from external SysAD all stopped
returning reports after their attempt markers. Isolated ROM SHA-256
`f4ca29a417c513aa336519469e343b40fb728c44dd851c24767aa4fefff99505`.

On an isolated boot, the SI DMA to unpopulated RAM reached the marker
for the high arm after passing the installed-RAM control and then
stopped returning reports. The SI DMA write addressed to PIF ROM did
complete when run by itself on another cold boot, with no source or
PIF RAM change. It remains manual because the earlier run after the
PIF ROM DMA read did not complete.

An SD persistence control booted a disposable copy through the X7's
ordinary **Start Game** menu. The diagnostic left `13579BE0` visible
in cartridge memory at file offset `0x1FFF00` until power-off. After
reboot the entire SD file matched the original byte for byte, including
the original zero word at that offset. Both file readings had SHA-256
`d5287a0a6ac15b56a03eb07eacad8e10e2800aee88c024e35b425e80b58a20e7`.
The temporary file was deleted and its absence verified.

With 1292 enabled by default, the X7 returned zero during startup.
A manual rerun in the same boot returned `13579BE0` and reported
`DIFFERENT` after successfully restoring the word. The X7 can
therefore fail the read-only check. SummerCart64 still needs the same
ROM write and SD file checks.

That 761-row boot also matched the cached RDRAM register read and
SP-aperture write in 1281–1282. The narrowed 1294 sweep completed
all 90 reserved-slot writes in a manual run. The startup report had
the known EverDrive video-state difference at 139 and a COP1 timing
difference at 797. ROM SHA-256
`f6dfe2775ee28505bd588a09092ef3e85ecb451362d25afdf1dee6aed02a8469`.

#### EverDrive USB initialization and ROM write readback

On a cold USB-loaded X7 boot, a diagnostic ROM repeated the same
guarded 1292 probe immediately after RDK's `usb_initialize()`
returned. The repeat ran before the first Accu64 USB report, display
and controller initialization, or any host command. The startup
store read back zero. The post-init repeat and two subsequent
`RUN 1292` commands read back `13579BE0` and restored the word to
zero each time. PI asserted I/O busy after the store and cleared
it before readback in all four attempts.

That diagnostic build ran the startup batch before USB initialization. The pinned
RDK X7 path unlocks the cartridge registers, writes zero to
`ED_REG_SYSCFG`, sets the USB mode, and sends a heartbeat. The
console test locates the change in writability at that call. It
leaves the effect of each individual register write unisolated.
[Pinned RDK USB code](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/usb.c#L508-L562)

The diagnostic ROM SHA-256 was
`01a69ee264a3d7dbb4057e911a416954108d9f05217138843a7abee6a0372c4d`.
Its startup batch also recorded a difference in RSP timing row 1025
and the known EverDrive video-state difference at 139.

#### EverDrive register relock

On a separate cold USB-loaded X7 boot, a diagnostic completed the
same guarded ROM store after USB initialization, after writing zero
to the EverDrive key register, and after calling `usb_initialize()`
again. The three arms all started with an idle PI, the same ROM
header, and zero words at the target and its adjacent guard.

| State | ROM store readback | X7 version register | USB status register |
|---|---:|---:|---:|
| USB initialized | `13579BE0` | `ED640013` | `00001400` |
| Registers locked | `00000000` | `00140014` | `00040004` |
| USB reinitialized | `13579BE0` | `ED640013` | `00001000` |

The lock restored ROM write protection and made the USB registers
return PI address echoes. The test checked the version before accessing
the USB FIFO. A host `REPORT` sent in the locked interval was serviced
after reinitialization. Both successful ROM stores were restored to
zero. The diagnostic used the same key write as libcart's X-series
exit routine. ROM SHA-256
`13122c83aa420dcf57cfaa775d41e9a070580e7c7e8f275de1dc93d268e0e1de`.
[Libcart X-series exit](https://github.com/devwizard64/libcart/blob/main/src/edx/edxexit.c)

The original relock was qualified on individual 1292 reruns with active
USB and an identified EverDrive X7. Current startup initializes USB
before running the suite. For an EverDrive V3 or X-series signature,
Accu64 confirms that the version register is still visible and locks
the cartridge around the guarded probe, including during startup and
with USB unplugged. After the probe, including after a recoverable
fault, it reinitializes an existing USB transport or restores the
register window with the cartridge key. Failure to restore the cart
records difference code 8.

On an NTSC X7 boot, both `RUN 1292` commands reported `MATCH` with
zero ROM readback. A separate `RUN 182` after the first rerun and
`RUN 1240` after the second each returned a complete USB report.
The 762-row startup batch also matched 1292 and recorded a P2 reset
timing difference in 541 before any relock. ROM SHA-256
`80ef0ea04b625f2d4e21d95858ed1f33dcebfe71cca08840c0430c351d0c3442`.

The 775-row ROM built from `bf9c457` completed a cold boot on the same
NTSC X7 setup. Every default-enabled memory-map probe met its expected
outcome. Both targeted `RUN 1292` commands again read back zero, and
the subsequent `RUN 182` and `RUN 1240` commands returned complete
reports. ID 182 identified the EverDrive.

The cold batch recorded the known X7 boot difference at 139 and two
timing-sensitive differences from the prior 716-row suite. In ID 398,
one matched polling pair measured a taken-minus-linear difference of
896 bytes against the 1,024-byte minimum. The other five pairs measured
1,896–2,536 bytes. In ID 1137, one first-extension read saw the early
`270028/1A8` pair. Its retry saw `270118/160` and missed the required
`270078/1E8` pair. The exact ROM, ELF and USB traces are archived under
ROM SHA-256
`1dd7eed3972c5a864141fb42bb553bb805abe2a98f67b15773f560a1621dd752`.

## Related coverage

- Installed RDRAM has CPU load/store and cache checks and an Expansion Pak
  alias check. [CPU and cache](cpu.md) · [ID 1130](memory.md)
- SP DMA reads from above 8 MiB are already paired with an installed
  control in 275–276. [SP DMA boundary](rsp.md#dma-source-above-installed-ram)
- Defined register writes are also exercised by the [SP DMA](rsp.md),
  [DPC](rdp.md#paired-status-commands), [VI](cpu.md#vi-setup-and-beam-witness),
  [AI](ai.md), [PI](boot.md#check-pi-readback-used-by-compressed-loading),
  [RI](refresh.md), and [SI](si.md) functional fixtures.

The mirror checks sample the documented register blocks and sweep the
SP memory mirror bits. [SP IMEM BIST](sp-ibist.md) has separate active tests. PIF ROM
access before boot lockout remains open.

### RDP span test port

Following [Snapper64's span tests](https://github.com/HailToDodongo/snapper64/tree/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests),
2903 writes all ones, indexed tags and their complements through
DPS_TEST_MODE, BUFTEST_ADDR and BUFTEST_DATA. Every 128-word page
aliases the last page written. Each group of four returns two full
words, the low byte and zero. [WCK1](sp-ibist.md) fields start at 32.

2904 primes the color pipeline, seeds the port with repeated 55 bytes
and draws eight sloping triangles, with heights 2–5 and right edges
starting at 12 or 18 in a 16-pixel target. Fields 32–159 score the port.
The short unclipped draw replaces entries 0–13. All others replace
0–15. The written entries contain two BA652DE0 words, CC and zero.
A primer prevents inherited data in the first entry on the short draw.
Fields 160–255 independently check all 96 pixels. An implementation
that only renders to RDRAM will miss the internal writes. Each visit
also checks guards, DPC completion and interrupt acknowledgement.
The fixture saves and restores the span contents and port selection.
 [N64brew memory map](https://n64brew.dev/wiki/Memory_map)

## Independent BANK, SP fetch and PI publication cuts

**#1457 RBS1** selectors `0x134` and `0x135` run reciprocal
cold-selected visits after ordinary boot. The RSP is halted,
scanout is closed, H_SYNC is 3093 and LEAP matches it. Automatic
refresh stays enabled. The original SPA1 short register-only
IMEM body retains its entry, slot 8, slot 16, terminal and drain
stamps. The shared scratch caller warms all code and primes RAM
before the PI offer. A 64-byte page-contained ROM-to-RDRAM
transfer is offered at eight ages. The same-slot ALU sham makes
no DMA offer.

Separate visits use one warmed, bracketed CPU load of RI_REFRESH
or a word near the end of the PI destination. The selected target
and issue delay are installed before launch. After the closing
triplet a register-only guard waits until 1,500 Count past the PI
offer before any PI polling or sample spill. The packet retains
the actual offer bracket, the sampled old/new payload or raw BANK
value, dependent close stamps, terminal PI and MI, and the full
payload and boundary guards. The destination at physical
`0x1a6800` is disjoint from both ROS1 primer addresses. The
independently gated no-edge twin advances the entire timed workload
by 1,200 CPU clocks, leaving the PI offer and observation apertures
matched relative to opening when the measured brackets agree.

Enabled ROS1 training and withheld rank checks fit the recurrence.
Uncontended markers before the offer and after PI drain enclose
each measured opportunity. After accounting for the BANK parity at
the fresh rising guard, the retained bit indicates the side of that
opportunity. On the no-edge twin, the projected opportunity lies
beyond the closing stamp. The raw read brackets include the same
four-clock tail in both geometries. Report the 14- and 15-Count
classes, longer responses and both admissible phase bounds without
using an active read as a clock-fit input. A delayed CPU return can
expose different data without any movement of the internal BANK
latch or of the first PI write. [VR4300 Count and uncached accesses, §§6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf) ·
[N64 Programming Manual, PI domain parameters §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

The ROM checks the safe guard and restoration, data and IRQ
integrity, and the resolved SPA1 fetch schedule for PI-off visits.
It also checks the PI-off BANK value if the complete read aperture
is before or after the independently fitted opportunity.

For PI-live fetches the checked excess over the phase-specific quiet
schedule is either zero or three CPU clocks. In DPC phase 1 the no-edge
lead 530 must take the three-clock step with the measured offer wholly
inside −1055 through −1051 CPU clocks. The preceding offer interval
from −1059 through −1055 takes the zero step. At crossing lead 414,
the phase-1 fetch must take the zero step when the independent edge
enclosure is within +420 through +424 and the offer is within −827
through −817. Its parked control retains the SPA1 schedule check.

At the same crossing, the live BANK load opening at +425 reads the old
side if its PI offer lies within −823 through −819. The observed
Count-stamp interval is 15 or 16 Count. The parked tap provides a
new-side control. The BANK result is a sampled value, and the read
aperture does not locate the latch. The 395-lead RAM marker and the
remaining live read apertures preserve their role as observations.

The RBS1 selectors stay on demand. Fitting the existing guarded
clock reference and reaching the first visit took 178–185 ms on
original hardware. The representative fetch, BANK, and RAM control
visits with that reference exceed the 200 ms Default budget.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rbs-forward.z64 1457 134
python3 -B tools/check_ifetch_ri_bus.py rbs-forward/mailbox.bin --check
```
