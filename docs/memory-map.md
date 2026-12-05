# CPU and DMA memory-map probes

The CPU probes use aligned 32-bit accesses through the uncached KSEG1
alias. Rows 1240, 1241, and 1254–1257 score preservation of documented
read-only registers. The other probes cover addresses
whose response may depend on address decoding, bus history, the installed
RDRAM, or the cartridge.

| ID | Access | Check or observation |
|---|---|---|
| 1240 | Write `DPC_CLOCK` | After FullSync, each store uses a tag far from the live 24-bit count. The counter must advance at most as far as a much longer no-write control. |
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
| 1265 | Access PIF RAM with byte, halfword and doubleword stores | Seed and drain each word write before each arm. Check offset-2 reads against the low part of the addressed word. Check the first word after each store and preservation of the adjacent word. |
| 1266 | Issue back-to-back posted SI writes | Witness SI I/O busy, read back the first write, and verify that the second PIF word was preserved. |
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
| 1289–1290 | Program SI DMA PIF address `0x1FC00000` in both directions | Use a completed PIF RAM transfer as a control. Compare the RAM and PIF RAM contents and record completion and interrupt state at the PIF ROM address. |
| 1291 | Store to post-lockout PIF ROM | Compare the addressed and adjacent ROM words and the first PIF RAM word after the posted store drains. |
| 1292 | Store to cartridge ROM padding | Require zero readback at `0x101FFF00` after the store. If the cartridge accepts the store, restore the initial word and report a difference. Check the adjacent word and ROM header. |
| 1293–1294 | Sweep the rest of the first 1 KiB RDRAM register aperture | Read all word offsets `0x40`–`0x3FC`. Write only the six reserved slots in each 64-byte block, with a zero-read preflight and register and RAM sentinels. |
| 1295 | Broadcast writes to the RDRAM refresh-row register | On identified NEC devices, suspend refresh for a bounded sequence, drive one row bit both ways through the broadcast window, read each device separately, and restore the saved row words and refresh setting. |
| 1296–1297 | Read or write farther into unpopulated RDRAM | Sample offsets in the 16, 32 and 56 MiB regions that would hit the same installed scratch word if the address wrapped at 8 MiB. Record load responses and require stores to preserve the scratch word. |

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
and 1294–1295 with reason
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
A failed installed-memory DMA
control is a difference.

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
SP memory mirror bits. Active BIST and span diagnostics and PIF ROM
access before boot lockout remain open. [N64brew memory map](https://n64brew.dev/wiki/Memory_map)
