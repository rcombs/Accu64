# Serial Interface qualification

[Qualification overview](../qualification.md) · [Test documentation](../si.md)

## Four-port short Joybus replies

The authored standalone ROM SHA-256 is
`1027afaffcd1bad896dce08c68487141faf7069b0678025f0d58b5002a884a88`.
Four independent NTSC boots used direct SummerCart64 and an RX2
controller fixture with all four standard pads detected. The two
sequences used the same ROM, command list and literal reports. Each
started with a full seed and a shared P3-short exchange. The final
exchange shortened P1 through P3 and optionally P4. A separate
one-pad cold boot detected mask `01` and stopped after INFO.

The table gives conservative Count brackets from the RD64B write
to the target's first raw MI.SI. Deltas subtract interval endpoints.

| Capture | Three short | Four short | Four minus three |
| --- | ---: | ---: | ---: |
| N64 pair A | 63,624–63,674 | 66,166–66,215 | +2,492…+2,591 |
| N64 pair B | 63,631–63,680 | 66,143–66,194 | +2,463…+2,563 |
| Mupen64Plus, selected objects | 64,002–64,019 | 2,293–2,310 | −61,726…−61,692 |
| ares, selected objects with host width admission | 63,988–64,045 | 56,383–56,440 | −7,662…−7,548 |

Against the union of both hardware boots for each arm, the signed
MI.SI errors for Mupen are +322…+395 and −63,922…−63,833 Count.
For ares they are +308…+421 and −9,832…−9,703. The target BUSY
clear is retained independently. Its hardware envelopes were
63,624–63,680 and 66,166–66,225 Count, respectively.

The four-port replays all matched the complete PIF packets.
The first three ports retained fourth bytes `31/42/43`. In the
matched full-P4 arm, P4 received `D4` with flag `04`. In the
four-short arm, P4 retained `64` with flag `44`. The guarded RDRAM
buffers and SI acknowledgements passed. The board's width counters
and literal report receipts were verified separately from the
guest readback. The native manifests are `65cc6ff2` (Mupen64Plus)
and `07cf6be8` (ares). The ares four-short replay changes only
host admission of the width schedule.

The external same-ROM fixture measured 64,398–64,434 Count with
three short replies and 66,973–67,009 with four, for +2,539…+2,611.
An additional published four-short packet measured 67,039–67,075.
Those packets use a different input tape and timing observer.
Their native four-short brackets were 2,288–2,307 for Mupen
and 56,393–56,433 for ares. The tests observe SI and PIF directly.
Stock audio and graphics scheduling remains unobserved here.

The archive under
`Accu64Validation/runs/1027afaffcd1bad896dce08c68487141faf7069b0678025f0d58b5002a884a88/`
preserves the authored ROM, raw hardware and emulator records,
the external evidence, and absolute and signed timing results.

[Fixture and decoder](../si.md#short-joybus-read-replies)

### Mixed-width Joybus READ with a common final packet

The existing short-reply ROM `1027afaf…` ran the new tape in
four independent cold direct SummerCart64 NTSC boots, with two
reciprocal pairs. Each boot detected four standard controllers
and independently verified the RX2 counters and literal reports.
The compared middle READs are 4/4/3/4 and 4/4/3/3. The final
READ is 3/3/3/3 in both arms and produced the same 64 PIF bytes
in every capture. P4 retained the seed's fourth byte `54` in
mask `0xC`. The two middle packets differed only in its receive
flag, `04` or `44`.

| Capture | Mask `0x4`, raw MI.SI Count | Mask `0xC`, raw MI.SI Count | `0xC` minus `0x4` |
| --- | ---: | ---: | ---: |
| N64 pair A | 58,498–58,548 | 61,066–61,118 | +2,518…+2,620 |
| N64 pair B | 58,509–58,558 | 61,041–61,090 | +2,483…+2,581 |
| Mupen `4ed92d59` | 58,953–58,970 | 2,293–2,309 | −56,677…−56,644 |
| ares `7e095cd1`, host width admission | 58,926–58,985 | 56,391–56,450 | −2,594…−2,476 |

The checker uses the union of the direct-console brackets for
each mask and also scores their signed contrast. BUSY clear is
recorded independently. Both native pairs matched all PIF,
guard and ACK checks and missed the mixed-width timing grade.
An ordinary four-pad boot completed all six SI operations and
reported a shortened-width skip. The archived one-pad control
still passes its INFO checks and reports its detected mask.

The independent SC64 probe measured 59,334–59,370 Count for
mask `0x4` and 61,829–61,867 for `0xC`. It uses its own tape
and observer. The Accu64 archive supplement at
`Accu64Validation/runs/1027afaffcd1bad896dce08c68487141faf7069b0678025f0d58b5002a884a88/mixed-0c/`
preserves both sources of evidence, the raw RX2 and USB captures,
and the exact native comparison.
[Mixed-width fixture and decoder](../si.md#mixed-widths-with-a-common-final-four-short-read)

## EEPROM reply gap and packet shape

The updated #585 passed two independent full cold NTSC N64 boots
using an Expansion Pak, four neutral controllers, EverDrive-64 X7
and libdragon `e356bf3f56f7`. The exact EEPROM-enabled ROM SHA-256
is `a7dc3dae54d3b6cf1dc7f8dd12b96f857df59849d19d32866e222fc2a5b40485`.
[Fixture](../si.md#cartridge-eeprom-write-timing)

Each cold boot ran twelve single writes and the eight paced writes
after explicit `RUN 585` selection. The forward and reverse matrix
crosses three RD64B issue gaps with the original FE-trailer and
zero-padded reply-slot FE packets. The same scratch block and
replacement word were used throughout and the original word was
restored between visits. All 40 timed writes returned raw `00`.

| Requested gap, Count | Measured WR IRQ to RD issue | WR IRQ to RD IRQ | RD issue to RD IRQ | Padded minus trailer, RD issue to IRQ |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 59 to 85 | 40,800 to 40,854 | 40,736 to 40,774 | −38 to +26 |
| 8,192 | 8,221 to 8,247 | 40,802 to 40,855 | 32,576 to 32,613 | −37 to +26 |
| 49,152 | 49,180 to 49,209 | 77,475 to 77,525 | 28,287 to 28,325 | −30 to +33 |

The +8,192 Count delay changed the subsequent RD64B interval by
−8,198 to −8,123 Count. The paired WR IRQ to RD IRQ change was
−52 to +55 Count. The long wait still left about 28,300 Count between
RD64B issue and raw MI.SI. All three packet-shape contrasts overlap
zero at the sampling resolution. The measurements bracket the X7
transaction without identifying a programming-completion edge.

All 24 single writes received ready status on their first status
probe. The observed first-ready upper bounds were
33,856 to 33,906 Count from the write RD64B IRQ. The unpadded
status RD64B bracket was 29,804 to 29,962 Count. The paced
series from the first WR64B issue through the final guest delay
took 4,851,730 to 4,851,784 Count. Retail EEPROM remains
unmeasured.

The full 512 bytes of the dedicated save matched after reboot in both
full runs and in the focused run. The mismatched-marker run skipped
#585 and retained the full save. Every check used the appropriate
named save and verified whole-image restoration without repair.
Both full boots reproduced all 819 other results. All eight
diagnostic configurations compiled. The host suite ran 75 tests
with three skips and no failures.

| Evidence | SHA-256 |
| --- | --- |
| First full raw USB | `e745d8835948e890198584d67878021dcb0f913266843974c6f98fd694a13040` |
| Second full raw USB | `697fcedecae86f7bf021b174ac7f6f56643e3d659c06af39f7729922378dc0e5` |
| Focused ROM | `305c9a29851e36bc1a44daf26d15605130334b3789bf4d542aba08b268db313f` |
| Focused raw USB | `435c58ed399545fcede7c34e1bc7257c6ef57906b0face3eae2a74799cdf0793` |
| Mismatched-marker raw USB | `bef4c8714b7d3d1dc2aefcf758fe25b7dee2c2adf8de32b25d806c46c4aec4ba` |

The full and focused ROMs, raw brackets, signed contrasts and save
verification are archived by full ROM SHA-256 under
`Accu64Validation/runs`.

### Direct SummerCart64 4K EEPROM control

Two direct SummerCart64 cold boots of the exact X7-focused #585 ROM
`305c9a29851e36bc1a44daf26d15605130334b3789bf4d542aba08b268db313f`
passed the twelve single writes and the eight-write series. The
NTSC N64 used an Expansion Pak and four neutral controller ports.
The measured relay-off intervals were 5.030 and 5.025 s. Each run
uploaded the dedicated 4K test seed by USB and independently read
back all 512 bytes before boot and after the test. Both copies
matched without repair.

| Requested gap, Count | SC64 WR IRQ → RD issue | SC64 WR IRQ → RD IRQ | SC64 RD issue → IRQ | Same-ROM X7 RD issue → IRQ |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 59…85 | 41,040…41,094 | 40,976…41,014 | 40,736…40,774 |
| 8,192 | 8,221…8,247 | 41,042…41,131 | 32,816…32,889 | 32,568…32,614 |
| 49,152 | 49,180…49,209 | 77,715…77,806 | 28,527…28,606 | 28,292…28,317 |

The +8,192 gap shortened the SC64 RD interval by 8,099–8,197
Count across both shapes. The paired WR IRQ to RD IRQ change
spanned −51…+79 Count. Padded-minus-trailer differences included
zero at all three gaps. All writes returned `00`, and all first
status replies were ready `00 80 00` with no busy sample. The
ready upper bounds were +34,091…+34,150 Count from raw write RD
IRQ, compared with +33,856…+33,906 on the same-ROM X7 control.
The eight-write SC64 series ran +4,291,337…+4,291,420 Count
from first WR issue to last raw write IRQ, compared with
+4,289,217…+4,289,243 on X7. Through the final status IRQ it
took +4,887,160…+4,887,338 versus +4,884,800…+4,884,825.

A separate two-boot SC64 control used ROM
`4f896e196e0b225386e33447f27ea2a669fccafbf970d5a2a6ad164f025eb661`.
It sends the libultra-style `00000000ff010300fffffffffe` status prefix
and reply-slot FE on the paced writes. Single-write gaps still cross
both packet shapes. All writes and whole-save restoration passed.
The status WR IRQ→RD issue bracket was 59…171 Count and WR
IRQ→RD IRQ was 30,720…30,810. The RD issue→IRQ bracket was
30,572…30,730 versus 30,044…30,261 on the unpadded SC64 control.
The upper readiness bounds were +34,618…+34,680 Count. The paced
series took +4,291,323…+4,291,360 through the final write IRQ and
+4,888,155…+4,888,240 through the final status IRQ.

These flashcart observations bracket SI service and the latest
observed ready reply. The EEPROM programming-completion edge and
retail EEPROM timing remain open. Both ROMs, the four SC64 wire
captures, the same-ROM X7 evidence, and signed comparisons are
archived under the focused ROM SHA-256 in `Accu64Validation/runs`.

## Cartridge EEPROM write timing

ID 585 passed on three independent cold NTSC N64 boots with an
Expansion Pak, EverDrive-64 X7, four neutral controllers and libdragon
`e356bf3f56f7`. The exact EEPROM-enabled ROM SHA-256 is
`a16b67af95a1a84e89e3d99641e6d2bfee5cdbd92913cf68f2eb40c00090ffcb`.
[Fixture](../si.md#cartridge-eeprom-write-timing)

Each boot accepted three single 8-byte writes and an eight-block series.
All 33 timed writes returned raw `00`. The first status reply after
all nine single writes was `00 80 00` (4K, ready). The guest issued
that status command +757 to +808 Count after the raw write
RD64B IRQ. The first ready reply supplies upper bounds of
+33,854 to +33,904 Count from that IRQ. No reply showed busy.
The probe leaves readiness before the first sample unresolved.

| Interval | Physical bracket, CP0 Count |
| --- | ---: |
| Write WR64B issue to raw MI.SI | +2,300 to +2,938 |
| Write RD64B issue to raw MI.SI | +40,716 to +40,821 |
| Status WR64B issue to raw MI.SI | +2,317 to +3,129 |
| Status RD64B issue to raw MI.SI | +29,852 to +29,938 |
| Paced series first WR64B to last raw write IRQ | +4,289,197 to +4,289,234 |
| Paced series through final 12 ms delay | +4,851,864 to +4,851,878 |
| Paced series through final status IRQ | +4,884,882 to +4,884,931 |

All eight scratch blocks and both guards matched after restoration.
The host independently verified all 512 bytes of the named X7 save
before and after each cold boot, with no repair. A separate cold
control with a mismatched trailing marker skipped the write and kept
the full save unchanged. The regular batch skipped #585 and each
explicit `RUN 585` returned MATCH. Boots one and three preserved
all 818 prior outcomes. The second
cold batch also recorded a #1147 force-only color discrepancy
before any EEPROM writes. The returned word was `03810381`. The
qualified word is `0B830381`. That visit passed the RDP timing,
depth and guard checks. #1147 matched on a cold comparison boot
of the prior ROM and on its targeted rerun. All eight build
configurations compiled. The host suite ran 75 tests with three
skips and no failures.

These results characterize the X7 EEPROM backend. A retail EEPROM
cartridge was unavailable for qualification. The one-field SM64
save-path difference remains separate from these device measurements.

| Evidence | SHA-256 |
| --- | --- |
| First cold raw USB | `25b7a012346e3459d4ede6fed029e2416fc7f9ccfdfb68b67df58de766abb15c` |
| Second cold raw USB | `5f62dfd3a0efabb21828004a6bab1dc10beff6f4e7021b565086c4b9550c8200` |
| Third cold raw USB | `848d64536179bb5e7bc20b02bd2099b5db2cf0134ec55122153a00eea3ffb502` |
| Prior ROM #1147 cold comparison and rerun | `aab6c115c32c32ad1b063f5fde761c283bf5a7a4b3bf44461de258d5303857d5` |
| Mismatched-marker raw USB | `3704c9f349476bc68958cd26e1718274f7fbd1fbca111a30c29c33cc50c64464` |
| 512-byte seed and restored save | `7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c` |

The exact ROM, raw captures and verification scripts are archived
by ROM SHA-256 under `Accu64Validation/runs`.

## SI publication after RSP BREAK

ID 1042 matched all 48 trials on two independent cold NTSC N64
boots and their targeted USB reruns. The console used an
Expansion Pak, an EverDrive-64 X7 and libdragon `e356bf3f56f7`.
One boot detected four neutral controllers and the other detected
none. The exact ROM SHA-256 is
`d0d63d73ee463837e4abcbcc03e18d990f1ee5c4696703ea360dff9fe60dc944`.
[Fixture](../si.md#si-publication-after-rsp-break)

The halted arm asserted raw MI.SP with HALT, BROKE and DMA_BUSY set.
Early SI publication and raw MI.SI then occurred while those three
SP status bits were still set. Both modes copied the exact new
packet, including marker `34026282` and P1 word `00000000` for
four neutral controllers or `FFFFFFFF` for the no-wire packet.
Late SI publication updated backing RAM after DMA drain. Both
modes retained marker `34023141` and P1 sentinel `6C334812` in
IMEM. The disjoint control retained the old packet in both places.
Final IMEM, SI guards, terminal PC and raw interrupt ACK matched.

The signed intervals include the CPU observation aperture. The
fixture samples SP_STATUS during the transfer and reads IMEM and
SP_PC after drain.

| Controllers | RSP | SI schedule | DMA drain minus raw MI.SP, Count | New backing word minus DMA drain, Count |
| --- | --- | --- | ---: | ---: |
| Four | Running | early | −144 to +144 | −35,060 to −34,721 |
| Four | Running | after-drain | −155 to +155 | +87,319 to +87,710 |
| Four | Halted | early | +69,972 to +70,282 | −35,791 to −35,398 |
| Four | Halted | after-drain | +68,545 to +68,850 | +87,325 to +87,707 |
| None | Running | early | −145 to +145 | −34,165 to −33,654 |
| None | Running | after-drain | −143 to +143 | +38,546 to +38,891 |
| None | Halted | early | +70,134 to +70,430 | −34,631 to −34,253 |
| None | Halted | after-drain | +68,535 to +68,881 | +38,549 to +38,891 |

The cold and targeted batches retained #1041 and the prior
815 test outcomes for the corresponding controller profiles.
The calibration build placed #1042's trace allocation before the
fixed RDRAM reservation for #1036. The final build allocates the
trace after those reservations. An intermediate cold boot exposed
a #394 initial FULL reading that the confirming SP_STATUS read did
not reproduce. The observer now continues until both reads agree.
A #1137 later retry sampled CURRENT `270118` and STATUS `170`.
Its retry check admits the observed TMEM_BUSY bit and preserves the
exact fast-pair check. Both earlier rows matched on the final ROM.

All eight diagnostic build combinations compiled. The host suite
ran 75 tests with three skips and no failures. Qualification used
raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Four-controller raw USB | `ef0901eccc36221aeff127a643ad7747d7db9c4f0928c554d1d637c1516cc4e7` |
| No-controller raw USB | `de1a9923f76ba0947ace98439ea6d2595cbf2e8fd86f37da0f62a463a29ff4cc` |
| Offline progressive Mupen game receipt | `f89f9c6fcfbaf600661cd6a531bb3d8ebb3c40148f2a7909fcf8361b6238978c` |

The exact ROM, captures and all signed intervals are archived by ROM
SHA-256 under `Accu64Validation/runs`.

## SI publication at a later SP source row

ID 1041 matched all 48 trials on two independent cold
NTSC N64 boots and their targeted USB reruns. One boot
detected four neutral controllers. The other detected
none and issued real SI writes and reads with a no-wire
PIF packet. The exact ROM SHA-256 is
`efb0469de3c3846c97d5a9950252fe0f9912a9e9f3c7112bb1c2017c18a3dc8a`.
The console used libdragon `e356bf3f56f7`, Expansion Pak
and EverDrive-64 X7. The independent #388 control also
matched in all cold and targeted runs. An intermediate
cartridge captured 72 more passing #1041 trials on three
cold boots and their reruns. Its loadable segments differ
only in the revision label and one #1155 scoring immediate.
The table combines all these passing #1041 trials.
[Fixture](../si.md#si-publication-at-a-later-sp-source-row)

The guest schedules fresh WR64B upload and RD64B read
as one transaction. An intermediate no-controller build
staged WR64B before the intended late schedule. The new
backing word appeared 4,012–7,051 Count before the intended
crossing despite a later RD64B. The final guest records
the fresh upload and both completion observations.

The selected 64-byte packet occupies row 64 of an authored
120-row wrapping read. The CPU separately brackets the
first new marker in backing RAM, raw MI.SI and the SP
cursor moving past the marker parcel. All three SP samples
show DMA busy and matching source/local progress. The
signed intervals include the CPU observation apertures.

| Controllers | Bank | SI schedule | New word minus crossing, Count | Raw MI.SI minus crossing, Count | SP row at publication |
| --- | --- | --- | ---: | ---: | ---: |
| Four | DMEM | disjoint | −27,908 to −27,101 | −27,772 to −26,875 | 14 |
| Four | DMEM | early | −18,610 to −17,826 | −18,475 to −17,614 | 31 |
| Four | DMEM | late | +14,617 to +15,294 | +14,735 to +15,525 | 91 |
| Four | IMEM | disjoint | −27,938 to −27,084 | −27,810 to −26,882 | 14 |
| Four | IMEM | early | −18,474 to −17,592 | −18,345 to −17,362 | 31 |
| Four | IMEM | late | +12,385 to +15,357 | +12,576 to +15,558 | 85 to 91 |
| None | DMEM | disjoint | −27,924 to −27,078 | −27,794 to −26,823 | 13 to 14 |
| None | DMEM | early | −18,487 to −17,726 | −18,357 to −17,516 | 31 |
| None | DMEM | late | +15,269 to +15,988 | +15,396 to +16,192 | 92 |
| None | IMEM | disjoint | −27,798 to −27,043 | −27,669 to −26,840 | 14 |
| None | IMEM | early | −18,397 to −17,709 | −18,270 to −17,512 | 31 |
| None | IMEM | late | +13,424 to +16,182 | +13,609 to +16,372 | 87 to 93 |

The DMEM resident word was `34021947`. The early DMEM
runs read the published marker `34026282` and the exact P1 word
from that packet. P1 returned `00000000` with four neutral
controllers and `FFFFFFFF` in the no-wire packet. Late
and disjoint arms read `34023141` and the original sentinel
`6C334812`. On the instruction path the same resident,
new and old instructions yielded `1947`, `6282` and `3141`
when executed. The terminal-bank checks account for the
DMEM witness stores. Banks, cursors, packet guards and
acknowledgements all passed.

The initial calibration read the row marker close to
the cursor crossing. It could still observe the preceding
row. The scored fixture samples after another 1,024 bytes
of cursor advance and brackets the read or call before the
corresponding slot in the next row. Timing uses the authored
transfer and measured SI schedule. The separate Mupen v27
game receipt motivates the two orders.

On the intermediate ROM, #1155 observed two otherwise
valid successor raw-DP brackets at +169 to +196 and
+162 to +207 Count. The final ROM admits +88 to +224
Count. #1155 matched in both cold batches and the
dedicated no-controller rerun. The four-controller third
USB selection timed out during transcript export. The
#1041 and #388 selections had already completed.

The four-controller batch reproduced all prior outcomes. The
no-controller batch used the established absent-port timing ranges
and skips, with the known X7 #139 difference in both.
All eight diagnostic build combinations compiled.
The host suite ran 75 tests with three skips and no
failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Four-controller boot A and USB selections | `50ffff8afb0b0ee69f749239d23f2df5d5f6f3407afbe5196bf912a76cd2cea9` |
| No-controller boot and USB selections | `14386cfee18dc5e92a9987dc2ef33737110c1d474765d173ec3d9e8fb585275a` |
| Prior-equivalent four-controller boot A | `f29de4898ee919f88a5132eb402c4060c0ea65c84fa7ee4e66f3fe580dd07f79` |
| Prior-equivalent four-controller boot B | `13ba5831974720f16ccdbf3af9d706bd7ea8be7f027314aa99df01509f6f3305` |
| Prior-equivalent no-controller boot | `44fb459fc9400cbfba7c7360987792fe8780db20a07053b7af251e96e5b0ffeb` |
| Initial calibration, including preceding-row captures | `d5a25e716290c48e624ed7269a512406fcb638eeefdf0af3a7a5cdff71f54ffa` |
| No-controller staged-upload calibration | `d595cbb95ba1721baee26214b8b4f1f63db7ce502863f7ee8173db635b22a292` |
| Exact offline Mupen game receipt | `e162f0748a30004676e27f279650d070c3c6d5bdbcd15cc9c3bf498d68ecb105` |

The exact ROM, raw captures and verified signed brackets
are archived by ROM SHA-256 under `Accu64Validation/runs`.

## SI completion ownership

ID 559 passed all 12 direct-store and restore trials in targeted
USB selections after two independent cold NTSC N64 boots. The
scored ROM SHA-256 is `099a774b8ea0107fb1e5c925f3c2fab83f5d82d9c6bb544808f9a4a22508a482`.
The console used libdragon `e356bf3f56f7`, Expansion Pak, EverDrive
X7 and four neutral controllers. The on-demand sequence stays
outside the cold batch. [Fixture](../si.md#direct-pif-write-completion-ownership)

The adjacent write preserved `5AC2B83D` in word one, like the
single-store control. The separated store wrote `A53D47C2`.
Both immediate busy rejection and later ownership have separate
checks. All arms observed the hardware WR64B raw IRQ and restored
all 16 words. There were zero extra IRQs in the 131,072-Count
masked window after final ACK.

The signed brackets below use each WR64B write as origin. Each
difference pairs two arms in the same reciprocal order.

| Arm | WR64B idle | First raw MI.SI | Idle minus single | IRQ minus single |
| --- | ---: | ---: | ---: | ---: |
| Single | +2,645 to +2,907 | +2,645 to +2,907 | Reference | Reference |
| Adjacent | +2,735 to +2,844 | +2,735 to +2,844 | −149 to +177 | −149 to +177 |
| Idle and ACK | +2,758 to +2,907 | +2,758 to +2,907 | −149 to +199 | −149 to +199 |

The motivating Mupen v27 receipt uses `8C0C36C4…`. Its
instrumented base path accepted overlapping direct writes,
then retired a later restore and delivered a stale IRQ with
Joybus idle. The busy-rejection trial rejected the later
`A53D47C2` store and finished without the late-handler crash.
The new #559 qualification uses its own ROM and timings.

### WR64B restore after recent and settled PIF reads

The updated #559 Default row passed on two independent NTSC
Expansion Pak boots through direct SummerCart64 and on both
compact dispatches in a third boot. Each dispatch completed all
12 seeded, reciprocal arms. Compact dispatches took 86.468 and
63.258 ms between the test progress markers. The intervening
#1266 and #2529 holdouts passed. Every arm restored all 16 words
and cleared its IRQ, with zero extra IRQs in the tail.

| Direct-store arm | History | WR64B to idle (Count) | WR64B to raw MI.SI (Count) |
| --- | --- | ---: | ---: |
| Single | Recent | 2,592–2,636 | 2,577–2,641 |
| Adjacent | Recent | 2,592–2,664 | 2,577–2,671 |
| Idle and ACK | Recent | 2,592–2,664 | 2,577–2,671 |
| Single | Settled | 2,308–2,351 | 2,292–2,329 |
| Adjacent | Settled | 2,308–2,378 | 2,292–2,384 |
| Idle and ACK | Settled | 2,308–2,351 | 2,292–2,329 |

The Count stamp after the dependent PIF guard read established
the 48-Count serial phase. The +192 and +8,400 Count gates both
opened three Count after their targets. The offer bracket was
two Count in every arm. The separate terminal brackets include
the offer and polling uncertainty. Even the closest ends of a
matched recent and settled pair left 241 Count at idle and 248
at raw MI.SI. The ROM requires at least four serial periods
and checks both absolute service windows. The settled arm
includes a faster hardware restore, which the recent-arm
window would reject.

All four first restores used the prefilled detector line at
`0x8020f0e0`. Their initial DMA-busy poll closed at +23 Count,
idle was +2,592–2,634, and raw MI.SI was +2,604–2,641. On the
unchanged SC64 control, the first poll after the offer opened
at +40 Count and the later polls at +17. The reported Mupen
`c27651f4` Default trace had a 30-Count first offer bracket
and 4-Count later offer brackets. Its +2,279–2,416 Count
terminal brackets all end before the recent-arm window of the
new grade. The comparison uses the archived Mupen trace
from the earlier fixture.

The captured source is `0203667c`. The selected ROM SHA-256
is `07069c3534d00ff0dc580795e9825c62b0f7a10f43310aa00dd25ee368b8b121`.
The unselected ROM SHA-256 is
`100bff26227a3af8140fa478e286cc86da797d357fbf408a66b2490530e97f2c`.
The `SOW1` packets, original control, and guest receipts are
archived in `Accu64Validation/runs/si-wr64-restore-timing-6214c3a300cc`.

### SWS1 raw write status and sticky error

Direct NTSC SummerCart64 scopes #559/`0x3c` and /`0x40`
each passed all 42 visits. Both boots started with SI error
clear. The first short pair left the second guard unchanged
and showed the first set error in the status bracket at
+18–32 Count and +21–35 Count from the first store bracket
opening. The preceding status sample had bit 3 clear.
An ACK, a STATUS write of `8`, quiet dwell, later accepted
direct writes and WR64B, and RD64B followed by ACK all
preserved bit 3.

The second direct store was rejected at +836–837 Count on
both boots and accepted at +908–909 on both. The +884–885
offer was rejected on one boot and accepted on the other,
with matching old/new guard witnesses. The ROM scores
short-gap rejection and the explicitly separated control.
The intermediate crossover remains a measured aperture.

In all 60 active WR64B trains, the seven reads returned
`561 → 671 → 681 → 681 → 691 → 691 → 691` after removing
the sticky error bit. The first read occupied +0–18 Count
relative to the offer bracket. The late state appeared at
the fifth read, bracketed at +54–69 Count. The
ROM scores the ordered progression and stable busy bits.
The no-DMA visits stayed at `0x000` or `0x008`.

Same-ROM ares `edbd1966` held `0x411` and Mupen
`6a0f569e` held `0x001` across their entire early trains.
Both completed the functional tests. Both failed the scoped
error and progression checks and the new #559 Default raw
mask in all three direct-store arms.

The addressed request SHA-256 is
`0ae7e308e0de58cca9fb2fdde8ad9c6c2bf9766f1d783b5f6abff8c73e553c05`.
Exact ROMs, scoped and compact captures, and pinned native
receipts are under `Accu64Validation/runs/si-wr64-status-and-error-0ae7e308e0de/`.

### Direct PIF reads during a posted write

The scored ROM
`973d65e23ae1339e581efdc5cfe1886c337d589f599e4b7cc894734bf87eeb7d`
passed 74/74 arms on each of two independent direct SummerCart64
NTSC Expansion Pak boots. Boot A ran the scope first. Boot B ran
the original #559 and #1266 first. Both legacy controls passed on both
boots. The SIPR packets have SHA-256 values
`b74d6fe21e4191f0198e0b8ac66b4b645eb9fdd1d8179861bd8198ce23216891`
and
`4d70863867f6f6353c9e52aa0d1c220660fc50e4f31193718c18d406824c9505`.

The independent write-only IRQ and idle brackets are 883–963 and
1213–1292 Count in the first boot, and 925–1004 and 1213–1293 in the
second. Active PIF reads at the immediate cut issued at +37 to +39
Count. They took 2,986–3,028 Count across the two addresses. The
status-only reads take 12–15 Count over the entire sweep.

| Nominal offset | Written word, active minus idle | Neighbor, active minus idle |
| ---: | ---: | ---: |
| Immediate | +1,642 to +1,685 | +1,674 to +1,683 |
| 512 | +1,533 to +1,582 | +1,504 to +1,530 |
| 896 | +1,152 to +1,200 | +1,111 to +1,174 |
| 1,152 | +864 to +924 | +901 to +957 |
| 1,536 | +501 to +536 | +515 to +525 |
| 4,096 | −65 to −2 | −6 to +35 |

The table compares the reciprocal active and idle read intervals
within each visit and nominal offset. The raw packet retains both
realized issue brackets, which can differ by a few Count. At the
+1,536 cut, both busy flags were clear and raw MI.SI was already set
before every active PIF LW. The extra read time persists past the
observed write completion. Both word reads returned their respective
tags. The status-only read shows −1 to +2 Count across the active
minus idle pairs and observes the original completion independently.

The prototype's absolute return band rejected all 20 early PIF data
reads on each of two otherwise passing hardware boots. Their
store-relative returns of 3,033–3,113 Count followed an earlier scout
with returns near 3,300. The scored version compares each read with the
same-address idle control at the same scheduled offset. The older
captures and absolute samples remain available.

The scoped replays use reference lock
`857de38182958dd145e7ed8d5c066f56016220ec62b2de021d936955c0bbf2c8`.
Selected ares `b3141e49` completes the write-only arm and returns from
the first PIF read in 11 Count with DMA_BUSY still set and MI.SI clear.
The detached `writeFinished()` trial completes all 74 arms. Its PIF
reads take 11–12 Count, and ten early neighbor reads return the
written tag even though the final neighbor guard is intact. The
selected Mupen replay completes all 74 arms with the expected PIF
data. Its PIF reads take 1–2 Count, and its independent write-only
IRQ brackets are 2,281–2,345 Count across the two visits.

[Fixture and decoder](../si.md#direct-pif-read-during-a-posted-write)

### Posted PIF data-read return aperture

Two independent direct SummerCart64 NTSC cold boots with Expansion Pak
passed all 42 version 5 arms on ROM
`e1e894bc6857c05fd6c6e838031e022e9d2bb7c63b66b39376c8b15181287000`.
The raw packets have SHA-256 values
`19c104b82bb9f6fff831adb5aa1277b9b0bed9673ed0594ac5c12a303c8b22ed`
and `96b80760576494f744ef7536aa0925aa587a593fd75305558dd49d2deb5ad82f`.
Both runs verified the load values, full packet guards, ACK and absence
of a late SI IRQ. The version 1 caller and warmed access body have the
same linked addresses and bytes as on the parent. The new timing samples
are observations and use the original functional and bounded-issue checks.

| Planned delay (Count) | Active LW | Idle LW | Written minus idle | Neighbor minus idle | Intersecting issue brackets |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1,536 | 1,463–1,544 | 982–1,024 | +444…+482 | +474…+531 | 8/8 |
| 1,792 | 1,222–1,340 | 981–1,022 | +222…+261 | +221…+341 | 8/8 |
| 2,048 | 980–1,001 | 983–1,047 | −5…+6 | −60…+13 | 5/8 |
| 2,304 | 1,013–1,045 | 979–1,021 | +6…+27 | +3…+34 | 8/8 |
| 4,096 | 1,005–1,010 | 997–1,051 | +1…+12 | −42…+12 | 8/8 |

All active reads saw SI_STATUS `0x1000` and asserted MI.SI before
the LW. The +1,792 loads issued at +1,795…+1,797 and returned at
+3,017…+3,137 Count from the store bracket. The +2,048 loads issued
at +2,053…+2,055 and returned at +3,033…+3,056. Among the five
intersecting +2,048 pairs, the signed difference was −9…+13 Count.
The residual after write completion is measurable at +1,792, and the
next sampled opening reaches the settled read duration.

The write-only polling brackets for idle and IRQ coincided within each
visit. They were +820…+899 and +1,177…+1,257 Count on boot A and
+880…+960 and +1,177…+1,257 on boot B. The first poll opened
+473…+474 Count from the pre-store stamp in the forward visits and
+181 in the reverse visits. The archived version 2 one-shot and train
observations in the next section retain their own register order and
store brackets. Its WR64B upload-history rows keep the ACK-relative
clock.

Both pinned native builds completed 42/42 under lock
`c5be23a9d258cb8c07f2db44db0c6e48de253389c419a6031eff0ece90e226ed`.
At +1,792, ares had MI.SI set and took 11–12 Count. Mupen had MI.SI
clear and took 508–509 Count. Their signed active-minus-idle values
were −1…+1 and +506…+507 respectively. Both retain the functional
guards and show a shorter settled read at +4,096.

The archive keyed by the integrated ROM SHA-256
`dec8aa413bdd80fc6e032da923a5d8a48d14668c6fc110d9e304d47a2ccc6bcc`
contains both new console and pinned native packets, the original
version 1 and 2 packets, and signed comparisons with issue intersections.
[Fixture and decoder](../si.md#posted-pif-data-read-return-aperture)

### PIF store clock qualification

The updated #559/14 grade retains the SIPR5 actor and 42-arm packet.
The +1536 Count rows in the new captures still showed raw MI.SI
pending and both SI busy bits clear at the start of the load. A
first scored capture returned in 1,304 Count, below the provisional
absolute range of 1,400–1,610 Count. Compared with the archived
SIPR5 capture, initial status sampling and other MI bits differed.
Store offer, write acceptance and the early interrupt still lined up.
The grade uses each active arm's excess over its same-address,
same-visit idle control. All 40 closes share one Count residue modulo
48 in each dispatch. The two final cold boots and warm dispatch had
324–435 Count of excess at +1536. Both pinned native builds reproduced
their supplied packets byte for byte and failed the promoted grade.
At +1536, MI.SI was clear in each active arm and the read took 84–85
Count on ares or 772–773 Count on Mupen.

#559/2c uses a preceding settled guard read to recover both CPU
halves of Count. Each history covers all 96 write-opening clocks
and repeats the separate read cuts in reverse order. In the read
visits the target SW itself took two CPU clocks from the final offer
stamp to the first retirement stamp. The recent-read history delayed
both write-only witnesses and the early dependent read close at
matched openings. The CPU-visible retirement of the store therefore
does not determine either later edge on its own. The preceding
serial activity affects both edges. These samples do not resolve the
PIF's internal acceptance instant.

Both final cold boots and the warm holdout passed all 864 PWC1 rows.
The cold boots anchored opposite halves of Count. These measured
ranges include both traversal orders and the full set of tested phases.

| History | SI idle bracket (Count) | MI.SI rise bracket (Count) | +1024 dependent close (Count after store opening) |
| --- | ---: | ---: | ---: |
| Quiet | 831–979 | 843–959 | 2,663.5–2,784 |
| Recent read | 1,020–1,141 | 1,005–1,147 | 2,843.5–2,915.5 |
| Recent upload | 831–1,033 | 843–1,012 | 2,663.5–2,747.5 |

A warm scout at quiet phase 95 took about two extra periods to
clear SI busy and raise MI.SI with the same store opening and
retirement. The ROM grades the signed difference and timing bands
over the independently exercised first 48 store-opening clocks.
It retains the late half and the intermediate read cuts for
diagnosis. At +1792 Count, the quiet phase-0 and phase-24 controls
landed 58 and 59 periods after the nominal store epoch, respectively,
in every final capture. Phases 1 and 25 each spanned two adjacent
return edges. The pinned native builds both failed the write grade.

An earlier cold run found two +1920 reads at phase 72 one CPU clock
before a period boundary. The matching earlier capture agreed on
the reference half, offer, retirement and load opening. The first
divergence was the dependent-use close. That qualification allowed
one CPU clock on either side of the boundary and found one final
cold read one clock after it.

Two later warm PWC1 holdouts reproduced a dependent-close miss
at quiet phase 49. The +1920 Count read closed three CPU clocks
after the serial boundary, and the +2048 read closed two clocks
after it. The closest passing records agree through the guard
phase, store retirement, and target opening. A 512-arm control
with the pre-change sampler and bounds reproduced the +1920
miss at the fast VI cadence. An earlier matched enabled/paused
refresh sweep at the fast cadence completed within one CPU
clock in both modes. The archived warm PWC1 packet from the
original qualification also has a guard read three CPU clocks
late in a write-only arm. These captures establish the skew
at both endpoints of the comparison.

PWC1 accepts up to three CPU clocks of close skew on either
side of the serial boundary and grades the observation in the
same period. The store and read openings still require their
exact CPU phases. The read latency floors, end-period grades,
and write-only timing checks still apply.

The `pif-store-read-clock-a56de27efe8e` archive contains the
scoped ROMs, raw packets, earlier captures, pinned native comparison
and request revision.
[PWC1 fixture and decoder](../si.md#pif-store-completion-and-read-eligibility)

### PIF read-to-write terminal crossover

PXR1 used one prefilled writer and detector for both the data
word and WR64B on direct-boot NTSC SummerCart64. The guard LW
close supplied the serial reference. The forward traversal
selected 0 or 48 CPU clocks of phase shift and the reverse
selected 1 or 49. This exercised both Count halves and staggered
the first poll by 28 CPU clocks. Each run kept refresh enabled
and observed RI BANK before the guard, rising in forward order
and falling in reverse. The submitted ROM scored all 96 arms
in each dispatch, including Default. It checked the full
16-word result, ACK, and restored packet. The two Default
dispatches took 177.203 and 153.661 ms between the test
progress markers. The warm #1266, SIR1, and repaired PWC1
holdouts passed, alongside the dedicated warm PXR1 capture.

Both widths had an early plateau measured from the guard.
At the base phase, the terminal brackets are consistent
with that plateau through +480 Count and move with the offer
at +528 and later. At the half-period phase, WR64B began
moving by the +504 Count cut. The direct word at that cut
still overlapped its plateau and was moving by +552 Count.
The occasional additional serial period is retained in the
raw brackets and accounted for in the in-ROM service window.

In the earlier free-running RI fixture, the reordered Default
settled WR64B arm shifted idle from +2,335–2,376 to
+2,422–2,463 Count after the offer. The closest passing arm
matched the guard half, offer, and first busy poll.
After RI anchoring, a cold +336 Count WR64B arm also took
an additional service period. Its guard closed one serial
period sooner after the matched RI edge, with the same
realized offer relative to the guard and the same first
busy sample. The final grade admits a second late service
period for either WR64B history.

The early plateau separation is consistent with roughly 30
serial periods for the additional 60 bytes. The settled
half-period arms exposed a wider raw MI.SI gap than 30 periods
(1,440 Count). A shared recovery near ten serial periods fits
the early plateaus, with phase-dependent write service needed
to account for the later edges. These are CPU-visible completion
times. The internal PIF acceptance instant remains unresolved.

The exact tested ROMs, packets, crossover summary, and retained
PWC1 controls are in
`Accu64Validation/runs/pif-write-recovery-crossover-91b2e1806e49`.
[PXR1 fixture](../si.md#pif-read-to-write-terminal-crossover)

#### PXR1 BANK-to-guard floor

The original BANK-anchored cold packets measured 1,020–1,123 Count
from the closing BANK tap through the posted stamp stores and the
dependent guard LW to the first reference tap. The qualified warm
packet measured 1,021–1,111 Count. An earlier warm packet using
the same anchored worker reached 1,019 Count. The 960-Count floor
leaves at least 59 Count of margin against these measurements.
The fixed worker and 4,096-Count setup ceiling remain in place.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
[VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)

The original ares and Mupen bypass packets measured 50–68 and
45–63 Count respectively. All 96 visits in each fall below
the floor, including the 50 ares and 47 Mupen visits whose
prior flags were clear. On the new exact ROM, guard-restored
ares measures 1,023–1,079 and guard-restored Mupen 1,022–1,079.
Mupen still has the same five terminal timing misses.

The addressed request SHA-256 is
`c51c63d501a9b410f51ca90bc74acbb3234a611eb420d6a25d1441212da1312f`.
New physical and native packets, exact ROMs and comparison
scripts are in
`Accu64Validation/runs/pif-serial-guard-with-posted-stores-c51c63d501a9`.

#### PXR1 v3 and PXS1 interrupt admission

The #559 completion-owner row and its newer PXR1 subtest have
different histories. This repair concerns the read-to-write
crossover added in December 2026. The first failure occurred in
the second Default dispatch of a nine-command PPC1 qualification
boot. The two CPU openings, RI BANK polarity and first BUSY could
agree while the next **eligible PIF interrupt position** differed.

The original traces lack a background history. Their two
independent brackets identify a unique half-period point, but
cannot identify the exact interrupted instruction. Across the 984
visits in the original and recurrence packets, 892 fit immediate
admission, 88 fit one blocked word and four fit two. Seven earlier
v2 packets add 620 immediate and 52 single deferrals. This is a
retrospective classification. The raw flags are unchanged.

| Historical event | Guard to offer, CPU clocks | BUSY clear, Count | MI.SI, Count | Predicted point, Count |
|---|---:|---:|---:|---:|
| Direct, original | 1,201 | 1,533–1,574 | 1,546–1,582 | 1,560 |
| Direct, boot 03 | 817 | 1,428–1,469 | 1,440–1,476 | 1,464 |
| WR64B settled, boot 04 | 16,849 | 10,849–10,890 | 10,861–10,897 | 10,872 |
| WR64B settled, boot 10 | 16,849 | 10,849–10,890 | 10,862–10,898 | 10,872 |

The WR64B grade flagged the *early* row. Its +337-clock offer
was prompt at 2,808 Count. Its paired settled row was two periods
late, leaving only 135 Count of guaranteed IRQ contrast against
the 144-Count minimum. Boot 04 caught this before PPC1 ran. The
same cases can be produced on a command-free packet with no PPC1
predecessor. There is no need to invoke persistent parser damage
or controller timing to explain them. Running another command can
still change which background word the next visit encounters.

**Independent interventions.** With the old absolute limits and
the original write and poll PCs, a diagnostic used the preceding
guard train to target the skipped long jump. On each of two
boots, all eight +600 and all eight +408 targeted writes failed
the old absolute check. Their adjacent controls were prompt or
one period late. At +600, moving from position 75 to 76 shifted
the predicted write point from 1,464 to 1,560 Count. The first
post-write LW still closed at 3,360 Count, since the two blocked
words moved from read to write. This also explains the earlier
+552 forward case (1,512 Count). The new test keeps the original
bounds in PXR1 and exercises these delays explicitly in PXS1.

A second mechanism contributes much smaller displacements. Across
two boots, eight trains of 32,000 dependent reads showed 263
returns displaced by one or three CPU clocks from their serial
grid. The rest were on the grid. The exceptions cluster within
about three CPU clocks of horizontal phase. Changing H_SYNC and
both LEAP halves from 3,093 to 1,023 moved the fitted recurrence
from 5,958.383 to 1,972.005 CPU clocks. This also happened with
pixel type disabled and VI_CURRENT frozen. With VI enabled and
both windows empty, the cluster was about 50 CPU clocks after
the fitted change in the following VI_CURRENT sample. This is
a register-observer phase, not the time of an optical edge.
The small displacement fits the two-Count endpoint allowance.
It does not explain the additional 48 or 96 Count. In the long
read captures, all 45 complete background loops between matched
anchors (242,355 word positions, 3,177–7,911 per loop) fit the
control-flow model.

The fixed +337-clock train (3,200 writes of each kind) and three
one-clock sweeps (3,072 writes of each kind per boot) gave the
same eight CPU clocks from first opening tap to first close tap
on all 24,832 writes. After subtracting whole 96-clock periods
from the guard-relative brackets, the common BUSY interval in
the sweeps was 29–55 CPU clocks and the common MI.SI interval
35–51. The half-period model uses 48. Each Count-only poll tap
represents the lower clock of its Count. The intersections
assume a fixed offset and cannot resolve the order of those
two device transitions.

**Other boundaries.** These are first opening taps after a
dependent guard, in CPU clocks. The memory instruction is seven
clocks later. In a one-clock sweep the shortest return interval
changed from 31 to 32 periods at 1,014 for another LW. In three
sweeps the lower write completion step moved at 1,013 for SW.
WR64B mixed at 982–984 and moved by 985. These boundary
observations are diagnostic. The scored phases avoid that mixed
range. Separate status-only trains showed the delay before the
final interrupt. For example, at +1,201 clocks the first sampled
SI_STATUS with PIF state A or B had opening taps at 2,708–2,736
clocks for prompt SW and 2,816–2,826 for a one-period deferral.
WR64B gave 2,814–2,834 and 2,916–2,922 respectively. These are
the lower halves of Count taps. Polls can miss state A.

**Qualification.** Direct NTSC SummerCart64, Expansion Pak, four
neutral inputs, CPU interrupts masked, VI stopped after an empty
field. The tested revision is `c45b695456acd3898955d6850ebd6be3f3a9ef3d`.
Each scope used two independent boots.

| Scope | Visits per boot | Extra 0/1/2 periods on A | Extra 0/1/2 periods on B |
|---|---:|---:|---:|
| PXR1, `38` | 96 | 93/3/0 | 92/4/0 |
| PXS1, `100` | 52 | 25/14/13 | 26/10/16 |

All visits passed. The 884 recovery closes on each PXS1 boot
were on the predicted Count grid. Position 63 gave 16 prompt
settled writes. Position 64 gave two prompt, nine single and
five double deferrals. Frequencies are observations only.

The sequence #558 → #559 → PXS1 → PXR1 → #559 passed. The two
unparameterized #559 dispatches took 180.684 and 179.098 ms.
PXS1 took 7,126.336 ms and PXR1 143.770 ms. A separate integration
with PPC1 `e6bf75ac` passed the original sequence
`00 d0 d4 54 80 20 b0 b8 00` plus `38 100` on two direct boots
with the original power-off hold. First-in-menu #559 took
215.993–216.021 ms there, versus 181.294–181.923 ms after the
sequence. All 40 Default visits remain enabled.

Cold Default and warm ALL each returned 1,718 rows, zero issues
and no verdict changes by ID against the corresponding direct
boot reports for `c7c88229`. Both #559 results were TIMING_MATCH.

* Suite ROM SHA-256 `9c2e190525f98df19e1ab0608050e8c13ea66a65f958932a439cb9161d4e2569`
* PXR1 ROM SHA-256 `7be9c7c99816841f843b44476c90943d01f602899a11f8c18650bd20557692cb`
* PXS1 ROM SHA-256 `7dd013014a6f44185eb198ef83052356f5fd989dc1250caf6251e8bfe5e5bdf8`
* PPC1 integration SHA-256 `173eed9f3f7044dfb1162fcbc740fab04046793756444bfdc9be1c40dc93c7fc`

The raw packets, ROMs, reproducer and control experiments are in
`Accu64Validation/runs/c45b695456acd3898955d6850ebd6be3f3a9ef3d`.
[Timing model and fixture](../si.md#interrupt-phase-and-recovery)

#### PXV1 first variable PIF interrupt offer

Both reciprocal #559 cold scopes, `0x1d8` and `0x1dc`, passed
all 48 visits on the original NTSC Expansion Pak console, including
816 dependent recovery closes. Both widths captured prompt and
delayed first LW admission after a prompt k=82 store. Both widths
captured prompt and delayed k=83 stores with a prompt first LW.
The k=84 store and first LW were prompt in all 16 visits. The
captured guard was position 75 in 27 visits and position 76 in 21.

Scorer replay using the original terminal brackets and recovery
clocks passes all visits. Each of five late k=82 reads rejects
charging that delay to the store. Each of five late k=83 stores
rejects charging its delay to the first read. Delaying the mandatory
k=84 store fails in all 16 visits. Every visit rejects a fabricated
delay at a fixed recovery word. The verdict also accepts the later
variable-word continuations witnessed on hardware.

PXV1 ran in 3.37–3.52 seconds per scope and uses the existing bounded
PXS1 guard search. It is on demand. The existing PXS1 and PXR1 scopes
passed, and the compact #559 menu test returned TIMING_MATCH.

[Scoped ROM, raw traces, and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/pif-first-variable-offer-d5dda5ec-scoped/README.md>)

#### PXS1 adjacent guard acquisition

While qualifying PST1, a PXS1 `0x100` holdout stopped at row 36
after the 12,288-read search. The recorded BANK opening and
first guard were valid. The trace ends before a matched guard
or an upload offer. Both earlier cold controls for the same
row reached the planned signature and opened the 144-Count
upload at phase 49 CPU clocks after the whole-Count offset.

The fixed worker can use an adjacent guard for DMA. The
corresponding dwell reaches the same candidate PIF word and
keeps the grade on the same terminal and recovery path. The
first repaired cold run used five alternate guards. Each
actual launch cleared the BANK margin, and the projected
primary openings were within about 119 Count of a BANK
opportunity. For example, row 21 moved from guard 64 at +8,400
Count to guard 63 at +8,448 and kept candidate word 231.
Both terminal brackets and 17 recovery closes followed its
two-word deferral. In the same run, row 36 also completed at
its original guard. The independent repeat used seven alternate
guards, including a 144-Count treatment. In that row, guard 75
and the 480-Count alternate retained candidate word 77. The
original failure and both repaired cold
captures are in
`Accu64Validation/runs/settled-upload-store-admission-5afb49d6adcb-scoped`.

### PUR1 command-free write-to-read recovery

The current-main SIPR v2 `#559/0x08` control passed all 110
visits on the original console. Its ROM matched the pinned
`dcd63803` image used in the archived emulator comparisons.
The immediate post-upload LW took 1,751 and 1,760 Count.
The rested visits took 986 and 992 Count. The pinned baseline
ares and Mupen took 989–994 and 981–982 Count immediately after
upload. The trial builds took 1,756–1,757 and 1,797–1,798 Count.
The archived trial and physical results retain their realized
opening and completion brackets.

PUR1 `#559/0xe0` runs the no-command WR64B, SW and rested arms
at the same warmed LW (`0x8020f258`) and same PIF address
(`0xbfc007c4`). The quiet word-2 reply anchors the device
phase. Each programmed word-1 opening is checked against the
actual Count triplet. For the write arms, SI idle and MI.SI are
bracketed separately before ACK, and both are retained alongside
the write offer. The tables below use CPU clocks.

| Programmed dwell | After WR64B | After direct SW | Rested |
| --- | ---: | ---: | ---: |
| First reachable | 3,311–3,451 | 3,311–3,456 | 1,967–2,016 |
| 14 periods | 2,108–2,206 | 2,159–2,301 | 1,967–2,111 |
| 15 periods | 2,011–2,111 | 2,063–2,112 | 1,967–2,016 |
| 16 periods | 1,967–2,107 | 1,967–2,016 | 1,967–2,112 |
| 19 periods | 1,967–2,110 | 1,967–2,016 | 1,967–2,016 |

The table is the first scored cold capture. The earliest feasible
opening after ACK was 184–320 clocks from upload completion and
220–336 clocks from store completion, including bracket
uncertainty. At the 16-period setting the actual opening age
brackets covered 1,538–1,697 clocks after upload and 1,564–1,680
after store. In both cold runs and the warm replay, the 15-period
upload used the rested slot at some phases, while the direct store
took at least one extra slot at every sampled phase. Both histories
reached the rested slot in all eight phase cells at the 16-period
setting. The overlapping completion brackets limit comparisons
of the exact recovery ages.

The guest checks each load against the 1,957-clock floor and
the 96-clock cadence with a three-clock witness allowance.
After a write it also checks the 16.5-period recovery plus the
load floor against the earliest possible completion. The RAW
receipt keeps the individual phase and age of every reply.

Two independent cold boots and the warm replay passed all 384
visits per run. All three histories matched the actual Count half
and DPC opening residue within each of the 128 reciprocal phase
and age groups on each run. The warm PUR1 dispatch took 395.160 ms
between guest progress markers. Both PUC1 directions, SIPR,
#1266, and #559 Default before and after the scopes passed.

The addressed request SHA-256 is
`b139f74da99afefaeefc1ac44a5affa33540433bb7f72e262796ec7e42f67473`.
The archive is `Accu64Validation/runs/si-pif-upload-to-lw-turn-b139f74da99a/`.
[Fixture and decoder](../si.md#direct-pif-load-after-a-command-free-write)

### PRD1 parser carry into the first RD64B

The #559 `0xe4` and `0xe8` scopes passed 48 and 72 visits on
independent direct SummerCart64 NTSC cold boots with Expansion Pak.
The 8,192-Count quiet lead and dependent word-14 reply anchored the
WR64B and read offers. In the cold full sweep, WR busy cleared
2,687–2,779 Count from its offer and raw MI.SI rose in the
2,698–2,785 bracket. The early read offers followed both edges
by 144–182 Count. The 0x20eba0 source and 0x20ec20 receive buffer
were held fixed. Both reciprocal orders transferred the exact
inactive packet and restored the original PIF state.

At zero padding, the early RD64B IRQ was bracketed at
13,953–14,043 Count from WR issue, against 10,147–10,231
for the command-0 control. At eight bytes, the parser's IRQ
bracket moved to 18,499–18,555. Separate direct LW visits
returned at 8,304 and 12,864 Count. An additional 4,560 Count
at eight bytes is consistent with the same parser cost in both
paths. The RD64B completion follows the LW by about 5,664 Count
at both lengths. The FF model adds 528 Count per byte and
336 at each eighth byte. The same slope and carry account for
the 23/24/25-byte holdouts within the resolution of the edge
brackets and the observed whole-period slips.

Late RD64B offers reached MI.SI in 6,643–6,729 Count in the
cold full sweep. At both zero and eight bytes, the earlier near
offer still incurred about two additional serial periods, and
the later near offer reached the settled timing range. With a
00 skip before the eighth byte, the early IRQ moved by about 528
Count. Putting the skip on the eighth byte moved it by about
384 Count. The skips used no controller command and their
individual delays are observational.

Both sealed emulator releases completed all 72 visits with
correct packet, state, ACK and phase checks. Each fell short of
the early timing floor on 28 visits. Their early direct loads
returned at 3,888 Count for both padding lengths. The early
RD64B traces show the padding slope with no additional
eighth-byte step. The archived PPC1 ROM and reference inputs
retain the earlier direct-load result separately.

Both PRD1 scopes passed warm in both menu orders. The warm
SIR1 scopes at `0x20` and `0x24`, the command-free PUR1 scope
at `0xe0`, and #559 Default before and after the scopes passed.
A separate cold #559 Default boot returned a passing SOW1 row.

The addressed request SHA-256 is
`a449f19f30f1361210ef3cf62b1924af8e1b0d5c19deeee3de510f118d0f5292`.
The scoped archive is `Accu64Validation/runs/si-pif-parser-rd64-carry-a449f19f30f1/`.
[Fixture and decoder](../si.md#empty-list-parser-delay-on-the-first-rd64b)

### PRF1 first settled RD64B phase sweep

The compact `0xec` and full `0xf0` scopes passed 208 and 824
visits on separate original-console cold boots. The full scope
covered all 96 CPU clocks of the PIF period with each command
and reciprocal order. The guard-to-WR64B interval was 192
CPU clocks. The guard-to-RD64B interval was 55,488 clocks plus
the selected phase. The first poll ran at its selected 160, 179,
or 198-clock offset from the offer tap, with the same RD64B and
poll PCs on every visit.

In the cold full sweep, the busy-clear brackets ran from
13,225 to 13,589 CPU clocks after offer, and raw MI.SI from
13,234 to 13,601. Taking the signed difference from phase 52
to phase 53 in each matched command and order gives the
following guard-relative intervals. The brackets include the
unresolved half of each Count endpoint.

| First poll after offer (CPU clocks) | Busy-clear change (CPU clocks) | MI.SI change (CPU clocks) |
|---:|---:|---:|
| 160 | 25 to 191 | 35 to 181 |
| 179 | 19 to 251 | −19 to 241 |
| 198 | −5 to 191 | 29 to 193 |

The cold shift occurs between phases 52 and 53 across the three
poll starts. In both warm full sweeps it occurs one CPU clock
later, between phases 53 and 54 relative to the quiet reply.
Some matched pairs admit zero separation. The observer sweep
also changes the brackets at a fixed offer phase, and later
slots remain visible at several phases. The version 1 timing
verdict covers the gated offers and initial observation, alongside
the state, data and restoration checks.

The matched PRD1 replay from the handoff reproduces the
previous 4/28 settled MI.SI overlaps for the ares trial,
with a maximum gap of 15 Count, and 28/28 for the Mupen trial.
The new sweep supplies a physical phase for each observation
and preserves those earlier results as a separate control.

Cold #559 Default passed. Both warm orders passed PRF1,
the PRD1 compact and full selectors, SIR1 `0x20`, PUR1 `0xe0`,
and Default before and after the scopes.

The addressed request SHA-256 is
`4700210cd4d5b0235e109dbaa084b60f0abddb268daaef3caf0fba104f7f58f7`.
The scoped archive is `Accu64Validation/runs/si-pif-rd64-ready-phase-4700210cd4d5/`.
[Fixture and decoder](../si.md#settled-first-rd64b-offer-and-polling-phase)

### PRF1 joint serial response slot grade

All 2,680 original-console visits from the version 1 archive
have a common 96-clock slot in the two raw brackets before any
allowance. The exact landed main ROM at `c7c88229` added a cold
full sweep with 824 visits meeting the same condition. The last
phase that admitted slot 717 was 53 on that cold boot, as in
both earlier warm full sweeps. The earlier cold capture and the
new scored cold full capture last admitted it at phase 52.
The copied sampler kept its WR64B, RD64B and first-poll PCs
in all those contexts.

The grade accounts for the two possible CPU clocks of each
Count sample. It admits up to three clocks from the serial
response to either latch's publication, then allows the shared
quiet reply reference to move three clocks in either direction.
These allowances use the bridge beat from the shared PIF
reference controls. A reference shift cannot bridge two
incompatible publication windows. The first eligible slot is
717 through offer phase 56 and 718 from phase 57. This leaves
the measured one-clock boundary shift and the guard displacement
inside the conservative part of the floor. Later whole slots
remain eligible within the existing transfer timeout.
[PWC1 reference skew](#pif-store-clock-qualification)

Cold scored captures passed all 824 full and 208 compact visits.
Both scopes passed again in each warm order. The full warm
captures last admitted slot 717 at phase 53. Cold and warm #559
Default, PRD1 `0xe4` and `0xe8`, SIR1 `0x20` and PUR1 `0xe0`
passed. Eligible slots in the scored captures ranged from 717
through 719.

The host replay ran the guest scorer with both the original
timestamps and timestamps shifted across Count rollover. It
matched the decoder's grade on every retained hardware and
fixed-delay trial visit. With the new allowance, the archived
ares and Mupen trials have 340 and 268 visits with no eligible
joint slot. A synthetic fixed delay of 13,345 CPU clocks, rounded
from the mean of the earlier cold full slot latencies and using
the observed bracket widths, has 188 misses in 824 visits. The
ROM scores each visit independently.

The addressed request SHA-256 is
`fdf53c3016c8997c8e32b62ca88821470fd53badd9df9501e3108e85cb8fb633`.
The scoped archive is `Accu64Validation/runs/si-pif-rd64-slot-grade-fdf53c3016c8/`.

### PRF1 independent SI and DPC phase

The #559 `0xf4` scope passed all 96 visits on two scored cold
boots and in both warm runs. Each of the six groups identified
the slow SI_STATUS read at DPC residue 1 from a 24/25/24-clock
triplet. The guard-to-WR64B interval was still 192 CPU clocks.
The unchanged RD64B sampler offered at 55,488 clocks plus the
chosen phase from the guard and checked both completion brackets
and ACKs. Cold #559 Default and the warm Default, PRF1, PRD1,
SIR1 and PUR1 holdouts passed.

The table labels the actual quiet PIF guard return relative to
the measured DPC origin and to the slow SI_STATUS load. The
cut is the first offer phase for which the earliest observed
joint slot is 718. The reciprocal orders, three polling offsets
and both command bytes remain in each individual capture.

| Capture | Guard DPC residue | Guard SI residue | Raw Count residue | First offer in slot 718 |
|---|---:|---:|---:|---:|
| Original hardware, cold | 2 | 1 | 2 | 53 |
| Original hardware, warm | 0 | 2 | 0 | 54 |
| Sealed ares, default | 0 | 2 | 1 | 51 |
| Sealed ares, phase 1 | 1 | 0 | 2 | 52 |
| Sealed ares, phase 2 | 2 | 1 | 0 | 53 |
| Sealed Mupen, default | 1 | 0 | 1 | 53 |

The slow SI read retains its DPC-relative residue across those
runs. The raw Count labels differ for physically matched
histories. Ares phase 2 matches the cold bridge residue and
cut. Default ares shares the warm bridge residue and cuts
three CPU clocks earlier. Both sealed releases pass the
existing joint-slot grade. Later whole slots appear on original
hardware. The recorded emulator sweeps keep one slot per
offer phase.

Starting with the reported ares delivery of phases 51 and 52
on the same 76.5-clock edge, an uncontended 1.5-clock RCP
cadence and a fixed aperture at 76 clocks project a cut at 53
when delivery moves one edge earlier. The same projection
requires two edges to reach 54. The earliest hardware slot is
717 for both offers in that coincident pair. This witness
measures the CPU-to-bridge phase and leaves the internal SI
acceptance time unobserved. The cut comparisons remain
observational in the ROM.

The addressed request SHA-256 is
`399a07b79af77756b70c7e8b77a4eaa0c283a05c29c667cc33725339251b8bde`.
The scoped archive is `Accu64Validation/runs/si-rd64-bridge-phase-399a07b79af7/`.
[Fixture and decoder](../si.md#first-rd64b-boundary-against-the-si-and-dpc-clocks)

### PFD1 first destination word and RD64B retirement

Two independent NTSC original-console cold boots and both warm
passes each passed all 384 visits of #559 `0xf8`. Cold Default
and the warm Default, PRF1, PRD1, SIR1 and PUR1 controls passed.
The captured DPC-relative guard tap had residue 4 modulo six in
every scored visit. WR64B followed the guard return by 192 CPU
clocks, and RD64B followed WR64B by 55,368 clocks. All matched
terminal polls started 12,800 clocks after the RD64B offer tap.

The first destination word brackets span 10,625–10,803 clocks
after the offer tap. The last-negative and first-positive terminal
reads bracket a further 2,597–2,855 clocks to busy-clear and
2,605–2,867 to raw MI.SI. These ranges include unresolved Count
halves and the intervals in which the CPU loads obtain their
values. The untouched neighbor kept its initial word throughout.

Both terminal controls saw later slots. The following counts
refer to the first-word observer and use the PRF1 common-slot
projection on both terminal latches. The onset comparison uses
the earliest visits at the same guard-return residue and refresh
setting in the same capture.

| Capture | Refresh | Slot 718 | Slot 719 | No common slot | 719 with shifted first word | 719 excluding a full onset shift |
|---|---|---:|---:|---:|---:|---:|
| Original console | Paused | 239 | 17 | 0 | 17 | 0 |
| Original console | Enabled | 224 | 19 | 13 | 6 | 13 |
| Sealed ares | Paused | 64 | 0 | 0 | 0 | 0 |
| Sealed ares | Enabled | 52 | 11 | 1 | 0 | 11 |
| Sealed Mupen | Paused | 64 | 0 | 0 | 0 | 0 |
| Sealed Mupen | Enabled | 58 | 5 | 1 | 0 | 5 |

The late paused hardware visits admit a 96-clock shift at the
first destination word. Enabled refresh also produces late visits
whose first-word interval still overlaps the earliest interval
and excludes a whole-period shift. Both sealed emulators show
this latter pattern with refresh enabled. Off-grid terminal
brackets occurred in all three hardware observers only with
refresh enabled. RI samples at the ends of a visit cannot count
refresh events or locate them within a bracket. The raw records
retain all visits, including both later terminal slots in the
terminal-only arm, for further comparison.

The addressed request SHA-256 is
`cdf4f0227fbbcb5ce60d79e2610ada6fab9516735088b49d8679aac4538e7194`.
The scoped archive is `Accu64Validation/runs/si-rd64-first-data-slip-cdf4f0227fbb/`.
[Fixture and decoder](../si.md#first-destination-word-and-rd64b-retirement)

### PST1 settled PIF store admission

Two direct SummerCart64 NTSC boots with an Expansion Pak passed
all 21 [PST1 visits](../si.md#pst1-settled-pif-store-admission)
at #559 `0x198` and `0x19c` in opposite orders. The dependent
guard Count triplet and PXS1 local history locked the first gate.
The proof retains the guarded DPC origin, BANK brackets, realized
upload and SW openings, and all four dependent recovery closes.
The fixed WR64B, SW and recovery LW PCs were `0x8020f288`,
`0x8020f390` and `0x8020f3dc`.

The direct SW and standalone WR64B independently gave delays
of 0, 2 and 1 48-Count words at candidate positions 78, 79 and
80 in both traversals. With a preceding upload, each of those
three upload paths also worked with all three targeted store
positions. The phase-0 stores at 151 and 153 admitted promptly.
Position 152 advanced to 153 for every prior upload lane. Each
observation had a common path for the two terminal witnesses of
each operation and all four recovery closes.

| Settled SW candidate | Eligible word | Busy clear from SW, Count | MI.SI from SW, Count |
| --- | ---: | ---: | ---: |
| 151 | 151 | 854–893 | 865–899 |
| 152 | 153 | 908–947 | 919–953 |
| 153 | 153 | 854–893 | 865–899 |

For the prompt-upload reverse lanes at positions 152 and 153,
the same guard at position 76 gave identical four-close vectors
of 19,776, 22,752, 25,728 and 28,704 CPU clocks. The SW at position
152 issued one word earlier, while both stores were admitted at
position 153. Thus the added store delay is visible independently
of upload deferral and can leave the later recovery vector unchanged.
The PUC1-style phase-0 arm reproduced the one-word store delay
with a post-ACK age of 4,228–4,229 Count. The corresponding phase-24
arms were prompt in both boots.

The parked VI H_SYNC was 2335. The first three eligible guard
positions cover the joint safe BANK aperture for both actors.
The forward and reverse boots retained 19 and 18 BANK observations
separated by one opportunity and two and three separated by two.
In the preceding
matched scouts, the earliest failed evidence was the BANK window
or its assumed adjacency. The checked path admits only the
measured BANK ordinal, then grades the same terminal and
recovery expectations. The default PUC1 range is unchanged.

The retained m263 compact row bounds are 961–1,001 Count to
busy clear and 972–1,007 to MI.SI at phase 0. The prior m190
packet gave 906–947 and 918–953. The new console captures
demonstrate one separate settled word. The specific m263 path
remains unresolved. Its original compact trace has no local
eligibility history identifying the store's first possible
PIF word after the upload. The `PUCLATEFAIL` report now makes
the individual failing compact row identifiable while preserving
the SOW1 RAW packet.

The unselected #559 Default row passed in 266.426 ms from
USB dispatch to test end. PUC1 `0x44` and `0x48` each passed
240 visits. PXR1 `0x38` passed all 96 visits, and both
PXS1 `0x100` boots passed all 52 visits.

The raw scopes, holdouts, failed acquisitions and independent
path audit are in
`Accu64Validation/runs/settled-upload-store-admission-5afb49d6adcb-scoped`.
The `0x198` and `0x19c` ROM SHA-256 hashes are
`1f5b1196cb23d052cc01419ab98cecc57d2ff7f7a2bbc61282e0536c44f7944b`
and `ffdf7e27825309bd025d9f287ff05fb89223f593ca9a8d5503bf3c32c68d812a`.
The addressed handoff SHA-256 is
`5afb49d6adcb70aaa957345c09afbf5baacc04b96d7766117dbe41255d5aed8d`.

### PUS1 quiet upload successors

NTSC #559 selector `0x158` follows a guarded FE-only command-zero
WR64B with either another WR64B or a direct SW that changes the same
inert word. Both actors stage the second source after the first ACK
and use the same offer PC `0x8020f200`. The first source is
physical `0x20eba0` and the second is `0x20ec20`. A guarded DPC
origin labels the CPU/RCP residue. The quiet PIF guard supplies the
serial phase and the first terminal brackets identify the half-period
used to schedule the second offer.

The first reachable second offer is separated from the settled offer
by more than eight serial periods in both independent offer-to-BUSY
and offer-to-MI.SI comparisons for each treatment and traversal.
Both actors return through SYNC two CPU clocks after the store. The
16- and 17-word gates issue at 1,537 and 1,633 CPU clocks from the
projected first terminal. The settled gate issues at 8,257. The
three dependent PIF loads and all payload and ACK checks pass.
These brackets establish delayed completion after an early offer.
The exact internal PIF acceptance time remains unresolved.

All 16 visits passed on the cold scope and on both warm
dispatches. Across the phase-matched pairs, the earliest WR64B's
additional offer-to-BUSY interval was +580 to +713 Count, and
offer-to-MI.SI was +585 to +708. SW gave +635.5 to +823.5 and
+640.5 to +844.5 Count, respectively.

The original warm capture exposed a layout-sensitive SOW1
predecessor before the recent restore. The warmed path now owns
the first status and MI reads, normal ACK and restore entry.
Both compact rows pass with their existing timing limits.
PXR1 and PXS1 also exposed refresh-adjacent WR64B deferrals
with initial SI_STATUS 0x469. They now qualify at the same
guard-relative openings between projected BANK opportunities.
Their existing timing grades are unchanged. The scoped archive
retains the original failures, setup scouts and final captures.

The addressed request SHA-256 is
`dc7b2ffed5a8f4983b644f0108adb68cef087d3d3de859c216b5d660c893e58f`.
The scoped archive is
`Accu64Validation/runs/si-quiet-upload-successor-dc7b2ffed5a8-scoped/`.
[Fixture and decoder](../si.md#successors-to-a-quiet-wr64b)

### RDS1 steered RD64B admission and recovery

The NTSC #559 `0x104` packet used the same FE-only command-0
upload in every arm. The target history acquired after upload
preserved the transport. First data and terminal publication were
observed in the same exchange with refresh paused, alongside the
matched terminal-only observer and the unsteered control.

Both orders took the same steered paths. At 432, 480, 528, 576
and 624 Count plus the 72-clock sub-word offset, the modeled
admission delays were zero, zero, two, one and zero words.
BUSY clear and MI.SI both covered the predicted slot. The five
recovery closes followed the selected background path. The
528-Count steered data bracket excluded the earlier prompt
bracket. The ordinary 528-Count control could use the prompt
slot at the same CPU opening.

The scout and scored captures exercised different measured
SI residues while each reciprocal comparison held its residue
fixed. The test retains the initial DPC/SI witness, the final
guard triplet and its recent history, and both last-negative and
first-positive terminal taps. First-data brackets include CPU
load service and Count uncertainty. They do not timestamp an
internal PIF instruction.

The final cold and two warm sweeps each passed all 24 visits.
Cold Default and the warm Default, PFD1, PRF1 bridge, PXR1 and
PXS1 checks passed. The warm dispatches took about 2.1 and
2.3 seconds. A single history acquisition is bounded by 12,288
direct reads, already beyond the 200 ms Default budget at the
maximum. A representative prompt and double-block pair needs
two independently acquired histories.

The prequalification warm attempt produced an incomplete RAW
frame. A subsequent recovery control faulted in the RI BANK
helper when called without a bracket destination. The final
fixture uses an actual BANK bracket before each acquisition and
one independent phase witness for the entire cohort. Both warm
controls then returned complete packets. The timing bounds did
not change.

The scoped archive is
`Accu64Validation/runs/si-rd64-steered-admission-fdb9b905a7ea-scoped/`.
[Fixture and decoder](../si.md#steered-first-rd64b-admission-and-recovery)

#### RDS1 steered aperture

Cold and warm direct-boot NTSC #559 `0x108` captures passed
all 40 visits. They used the FE-only command-0 packet, the
position-76 guard history, and paused refresh. RD64B still
issued at `0x8020f344`. The endpoint data observer and
terminal-only observer agreed on the admission path in both
orders. Cold #559 Default and the complete warm Default,
RDS1 `0x104`, PRF1 bridge, PFD1, PXR1 and PXS1 sequence
passed. The aperture scope took 4.4–5.1 seconds in those runs.

The cold runs and the two aperture dispatches in the complete
warm sequence measured DPC/SI guard residues 2/1. Both ages
and both orders selected the later path from phase 53. The
first warm capture measured 0/2 on the normal guard returns,
and both ages selected the later path from phase 54 there.
One reverse +480 Count visit in that packet took the later
path at phase 52. Its recorded guard class moved to 2/1,
the last history interval gained one Count and all five
recovery closes moved two CPU clocks earlier relative to the
recorded guard. This is consistent with a two-clock guard
observation delay. The trace retains the individual visit.

The hardware transition labels agree with the measured PRF1
bridge cuts for the ordinary guard returns, even with the
dependent read history after upload. At +528 Count the earlier
and later paths separate by three words at retirement and by
one word at the first recovery close. At +480 Count they
separate by one word at retirement and three at recovery.
Replaying the guest predicates on the measured packets rejected
both combinations that splice one path's terminal brackets
to the other path's recovery, at each age.

The first warm sequence saved a complete aperture packet,
then timed out after the `0x104` test-begin message. The
matched sequence used the same ROM and an acknowledged menu
command between dispatches. It captured the complete holdout
sequence. The earlier transcript and valid aperture packet
are retained with the scoped receipts.

The scoped archive is
`Accu64Validation/runs/si-rd64-steered-aperture-e1b1a26e4f72-scoped/`.
[Fixture and decoder](../si.md#steered-rd64b-slot-boundary)

#### RDS1 first-beat collision sweep

On the NTSC console with an Expansion Pak and direct SummerCart64 boot,
the ascending and descending warm sweeps passed all 292 visits across
`0x10c` through `0x134`. Both warm Default rows and the `0x104` RDS1,
PRF1 `0xf4`, PFD1 `0xf8`, PXR1 `0x38`, and PXS1 `0x100` holdouts passed.
The cold `0x134` prompt scope passed all 14 visits. The DPC and
SI_STATUS bridge, each guard and load triplet, and the BANK brackets
before and after each visit are retained in RDS1 version 8 captures.

Cold `0x110` at DPC/SI 0/0 reached payload at +5422 Count in both
orders. Its +5421.5 opening returned the sentinel and closed at
+5446 Count.

At DPC/SI residue 2/2, warm hardware still read the sentinel at a
+5421 Count opening and read payload at +5421.5. At the latter opening,
the target and neighbor closed at +5451 Count, 52 CPU clocks after
the load instruction. They also shared the +5451 close at +5422 Count.
Both experimental engines ran the exact `0x110` scope ROM at residue
2/2. Ares returned the sentinel through +5422.5. Mupen first returned
payload at +5422 and closed at +5448.5, five CPU clocks ahead of the
original console at that opening. The console's warm SI_STATUS and MI
snapshots were both `0x8`, compared with zero in the engine traces.
The return window and value constrain the data race. The internal SI
grant time remains unresolved.

An earlier fixture waited for a BANK transition after position 76.
It exhausted acquisition in warm `0x11c` and cold `0x134` before
issuing RD64B. The final fixture uses the calibrated horizontal
period to select a quiet pause window and independently checks it
against a second BANK bracket. It keeps the offer at +528 Count
plus 72 CPU clocks and retains the same terminal and recovery checks.
The warm projections leave at least 157 Count from the prior refresh
opportunity to the pause and at least 94 Count from the pause to
the next opportunity.

The request SHA-256 is
`1dbbbda80187888cc03181008c9a11f90b992bc168096b75079703e2d1c283b7`.
The ROMs and raw captures are in
`Accu64Validation/runs/si-rd64-first-beat-collision-1dbbbda80187-scoped/`.
[Fixture and decoder](../si.md#first-beat-collision-sweep)

#### RDR1 row primer and CPU return

On original NTSC hardware, direct SummerCart64 cold boots of
`0x13c` and `0x148` passed all 18 visits per scope. The warm
suite ran all five selectors in both orders. It retained both
verified position-76 history and bounded ordinary visits, with
the same `+528 Count +72 CPU clocks` offer and the same
offer-relative load gate in every primer arm.

At DPC/SI 0/0, the cold +10843 target returned the sentinel
with all three local treatments. Destination priming reduced
its dependent load time from 42 to 34 CPU clocks. At DPC/SI
2/2, the warm +10843 target returned payload and its close
moved from +10902 to +10896 with destination priming. The
remote-device visit at +10844 took 51 clocks at the same DPC/SI
phase, compared with 34 in the earlier quiet visit at both BANK
polarities. At DPC/SI 0/0 the cold remote load took 34 clocks
in both visits. The first-word visibility and dependent close
remain observations.

The addressed request SHA-256 is
`2657d0ea8054120ea0e1bb3785d3148e80380550be1761921d253a34e3aade0f`.
The scoped archive is
`Accu64Validation/runs/si-rd64-row-vs-return-2657d0ea8054-scoped/`.
[Fixture and decoder](../si.md#rd64b-row-primer-and-cpu-return)

#### RDS1 posted address and refresh phase

Two direct NTSC SummerCart64 cold boots and both warm dispatches
of #559 `0x14c` passed all 64 visits each. The scoped ROM SHA-256
was `11865cc61d0a2425d5391a4892d3262efd60b944e984a4b269620c32f6ec064f`.
The RD64B and terminal poll PCs stayed at `0x8020f344` and
`0x8020f54c`. All four version 13 packets had DPC/SI guard class
2/1 and a 1,488 Count final interval. The isolated and 24-clock
arms switched at phase 53 in both orders. All one- and six-clock
predecessors took the later path across phases 49–56.

Within each packet and order, match guard class, interval, offer
clock, Count half and RI values. Of 30 one-clock and 35 six-clock
pairs, 16 and 15 changed paths respectively. For those 31 pairs
the predecessor minus isolated intervals spanned +98 to +202 Count
for BUSY clear and +102 to +171 Count for raw MI.SI. The post-SYNC
brackets overlapped within one CPU clock. None of the 30 matched
24-clock pairs changed path. Earlier prototypes also captured the
phase-54 switch in a different guard class.

Version 10 stalled on cold selection and on a second warm dispatch
after PXS1 despite the 512-edge recovery sweep. In a matched diagnostic,
steering the refresh disable toward BANK stalled after seven completed
visits. Steering into the interior completed 64. A separate pair kept
the FE upload and history search, omitted the posted window, RD64B and
recovery reads, and scheduled the same re-enable phase. The near-edge
run stopped after two returns, with disable stamps about 2–4 Count
after the projected edge. The interior control returned 64 times with
stamps at +487 to +490 and a roughly 500 Count longer pause. Both
targeted re-enable near +363. These diagnostics deliberately fail
the exchange grade. The last returned stamps locate the challenge
window. The stalled visit has no return stamp. This isolates a hazard
in disabling refresh around BANK. The internal RI failure mode remains
unknown.

With the calibrated pause, the 256 posted visits cleared the preceding
and following projected edge brackets by at least 146 and 89 Count.
Separate cold selections passed the compact row, all 24 visits of
`0x104` and all 40 of `0x108`. All 14 warm dispatches passed, including
`0x14c` on either side of PXS1, `0x104`, `0x108`, `0x10c`, `0x134`,
`0x138`, PXR1, PRF1, PFD1 and three compact rows. BUSY, MI.SI and
five-close path bounds are unchanged.

The addressed request SHA-256 is
`f8425200d682bb15e0571f7b79abd3f1e54b1ababad4682935a16ca02cb85977`.
The scoped archive is
`Accu64Validation/runs/si-rd64-posted-aperture-f8425200d682-recovery/`.
Earlier evidence is under
`Accu64Validation/runs/si-rd64-posted-aperture-f8425200d682-scoped/`.
[Fixture and decoder](../si.md#posted-si_dram_addr-predecessor)

#### Steered RD64B successor offers

The scored #559 `0x154` passed 48 reciprocal visits in a direct
NTSC SummerCart64 cold capture and in each of two warm dispatches
on a separate direct boot. The warm sequence also passed `0x104`,
`0xf8`, `0xf4`, `0x38`, `0x100` and compact Default in both
positions.

At the earliest successor cuts the DMA stores returned through
SYNC in three CPU clocks. RD64B retired 171 PIF words after the
first retirement at the earliest cut and on both sides of +32 words.
The +48-word offer moved retirement 16 words later. With matched
opening and DPC/SI phase, the subsequent PIF reads closed 140 words
later after RD64B and 34 words later after WR64B than in the LW arm.
The raw WR64B terminal brackets and the exact internal admission
phase remain observational.

The first pre-repair compact dispatch failed the existing SOW1
recent adjacent restore window. Its reverse BUSY bracket was
2,723–2,772 Count and raw MI.SI was 2,746–2,778. The last compact
dispatch passed at the same guard-to-offer offset. A matched
BANK-phase scout exposed slower service near a BANK edge.
The repair fixes the recent adjacent predecessor launch to the
tested BANK aperture after upload. The short PIF-relative gate
and existing timing bounds are intact. The scoped archive keeps
the original failed packet, pinned-main comparison, phase scout
and repaired Default receipts.

The addressed request SHA-256 is
`606185a2d9927496523ed1b74023b8b2ee3ed38d7512c7494c71ed65972a0859`.
The evidence is under
`Accu64Validation/runs/si-steered-successor-dma-606185a2d992-scoped/`.
[Fixture and decoder](../si.md#steered-rd64b-successor-offers)

#### Fixed RDR1 guard return

The original NTSC console ran #559/0x150 through direct SummerCart64
boots and repeated warm dispatches. The fixed observer loaded the
untouched same-row guard at +10850 CPU clocks from the RD64B offer tap.
The conflict-first sequence was repeated under both BANK polarities
before a diagnostic ROM reversed the primer order.

At DPC/SI 5/2, direct position-76 conflict visits at BANK 0 and BANK 1
both had a 9-clock store return, 42-clock primer response, and
+10902 dependent close. They bracketed BANK 112–149 Count before the
pause, with the historical 356-Count pause lead shortened to 232 and
281 Count in these visits. The earlier +10902/+10908 pair shared the
same observed guard, offer, primer and pause timings. The historical
capture did not stamp the RD64B return, and the exact cause of that split
remains unresolved. The ROM grades the fixture and payload checks.
The dependent close alternatives remain observations.

The addressed request SHA-256 is
`6aa973f74ae69a0c05571032bfab0fd5f58744ec242be64ddbd878f9b001555b`.
The scoped archive is
`Accu64Validation/runs/si-rd64-fixed-conflict-return-6aa973f74ae6-scoped/`.
[Fixture and decoder](../si.md#fixed-conflict-guard-return)

### Settled direct PIF word latency

Two independent direct SummerCart64 NTSC cold boots with Expansion Pak
and four neutral ports passed all 40 #559 SIL1 arms each. SI stayed
idle with its interrupt and raw MI.SI clear throughout the sampled
boundaries. All 16 PIF RAM words matched their initial snapshot.
The 8,192 and 32,768 Count quiet controls and both orders passed.
[Fixture and capture commands](../si.md#settled-direct-pif-word-latency)

| Predecessor at target | First LW, Count | Penultimate LW, Count | Final LW, Count |
| --- | ---: | ---: | ---: |
| Register sham | 992–1,025 | 984–1,024 | 981–1,019 |
| PIF word 1, adjacent | 1,486–1,535 | 1,486–1,487 | 1,486–1,487 |
| SI_STATUS, adjacent | | | 983–1,017 |
| PIF word 1, observed gap 261–262 Count | | | 1,226–1,227 |
| PIF word 1, observed gap 8,196–8,197 Count | | | 1,019–1,020 |

The independent SI_STATUS read and the one immediately before the
final word both took 13 Count. The adjacent PIF predecessor added
462–534 Count against same-word settled runs. The settled final-minus-first
differences were −27…+27 Count and final-minus-penultimate differences
were −29…+14. SI_STATUS followed by the final word stayed within
−25…+28 Count of the settled final word.

The final load returned at 1,488 Count after the predecessor's closing
stamp in every adjacent and short-gap comparison. Moving the second
issue 260 Count later shortened its load interval by the same amount.
Three scored adjacent first-word trials returned at 1,536 Count
after the predecessor. The gap scout also saw that 48-Count step
in a short-gap final-word trial. The timing bounds retain the
extra step within the recent-read condition and grade the recovery
interval and settled comparisons independently.

Pinned ares `91578fbf530d7733cf3fe964cf5e1e23cabe1a92` and Mupen
`4f78aa8703cace0738144b2ffffb28f66c855b77` completed all 40
functional visits. Their PIF loads took 11–12 and 6–7 Count,
respectively. For each engine the short gap moved the return
260 Count later relative to the predecessor. Both failed timing.
The older version 3 idle final-word values of 1,439–1,441 Count
come from a fresh-upload setup. Version 5 also includes an upload
and samples later after it. The read-only scope distinguishes the
effect of an adjacent direct read from the settled address comparison.

The candidate also passed the existing version 3 and version 5 cold
holdouts with 48 and 42 arms, respectively. The unparameterized #559
Default row passed the warm USB preflight in 68.019 ms.

The scope SHA-256 is
`fa2b25dee76f19e4cdc72faf698fb37e2a74185983b9861456eb2dee6eb52527`.
The hardware packet hashes are
`fa3c077a2161147fb5bb87b7240dd9fe91c747521a57a9ef99a5897df1bb84b0`
and `e8fcb71022a91b51135f70c545ebd40c47e30b25c7aaeedb52aa795726e4726a`.
The archive under release hash
`044a287351f3d8f3a7f60982f4a29b5b37248a60ace4ecc493006534ba47e674`
retains both scouts, the scored raw packets, the native capture
manifests, and the independent holdouts.

### SIR1 direct PIF read recovery edges

[#559 parameters `20` and `24`](../si.md#direct-pif-read-recovery-edge-sweep)
each pass all 384 visits on a direct NTSC SummerCart64 cold boot and
again from the unselected ROM in a warm session. Two scout boots also
completed both refresh controls. Each pass covers every Count phase in
each 48-Count sweep. The warmed predecessor and target LWs run at
`0x8020f078` and `0x8020f0c4`. The first predecessor's closing
triplet supplies the phase for the run, and each pair checks its own
relative gap and close. The PIF packet, SI state and RI mode checks pass.

In the graded captures the final-to-final sweep returns at +1,488 Count
for all eight visits with a 509-Count gap, and at +1,536 for all eight
with a 510-Count gap. The settled sweep moves from the +9,216 edge to
the +9,264 edge between gaps 8,237 and 8,238 Count. The earliest edge
at the crossover agrees across all three address pairs. The results
below count completed visits by how many whole periods elapsed after
their earliest eligible return. These counts are diagnostic.

| Capture | Earliest edge | One extra period | Two extra periods |
| --- | ---: | ---: | ---: |
| Cold, refresh paused | 354 | 29 | 1 |
| Cold, refresh enabled | 353 | 31 | 0 |
| Warm, refresh paused | 349 | 35 | 0 |
| Warm, refresh enabled | 350 | 34 | 0 |

At word 1 to first word and gap 520, the paused scout's two visits
opened the predecessor 8,954 Count after the upper RI bracket and
measured 2,013 CPU clocks through its close. The actual target gap
matched. The target closed at +1,536 and +1,584 Count. The two-period
case appears at gap 524 in the paused cold qualification. Its
reciprocal visit has the same addresses and gap and measures one
extra period. Later returns persist with either refresh mode and
also occur after settling and on the repeated final word. The
phase and address controls establish the earliest eligible edge.
The cause of additional periods remains unresolved, and the
ROM retains them as observations.

Pinned Ares `38cdd9a` and Mupen64Plus `b53ea006` complete all
384 visits on the same refresh-enabled ROM in both tested settings.
Their default fixed delay gives 2,003 CPU clocks per bracket and
fails the hardware phase grade. With `N64_TRIAL_SI_CLOCK=1`,
both pass and return on the earliest edge at every gap.

The warm #559 Default row passes before and after the scopes in
62.031 and 47.490 ms from USB dispatch to test end. SIL1 selector
`18` and SIC1 selector `1c` pass all 40 and 624 visits. Host checks
run 337 tests with 29 optional skips.

The paused scope ROM SHA-256 is
`8bd3917272993e2e4f5d5f9c23b881fbd8217dfcca98e2a3d8a3b11c78241cda`.
The enabled scope ROM SHA-256 is
`2858e3f31b97999c553bcc1bc094f1c8fc19d84743d3483096e1ede5ed985af5`.
The addressed request SHA-256 is
`863e494a3b2a7af997e2ba296c91ef8ccd86b35668e9f57c1a2412f41b8cfddb`.
The raw packets, exact ROMs, host and native measurements, and
repeat instructions are in
`Accu64Validation/runs/8bd3917272993e2e4f5d5f9c23b881fbd8217dfcca98e2a3d8a3b11c78241cda/`.

### SITR consecutive direct PIF reads

Independent direct NTSC SummerCart64 boots and both warm controls
passed 120 trains each with #559 selectors `0xa8` and `0xac`. Each
train has one initial read and seven continuations. The worker
keeps all eight words and Count triplets in registers through
the last close. Every read uses the warmed LW at `0x8020f0c4`.

| Original console | Earliest interval | +48 Count | +96 Count | Off-grid interval |
| --- | ---: | ---: | ---: | ---: |
| Cold, RI paused | 761 | 77 | 2 | 0 |
| Cold, RI enabled | 770 | 65 | 2 | 3 |
| Warm, RI paused | 780 | 53 | 3 | 4 |
| Warm, RI enabled | 762 | 73 | 1 | 4 |

A displaced close was two or three CPU clocks beyond the cadence.
When a successor was available, it rejoined the original grid.
One cold enabled train ended at a displaced close. All elapsed
intervals from the last on-grid reply satisfy the accumulated
earliest-edge bound. The original SIR1 pair grade stays exact.

In the repeated-gap portion, 34 of 240 on-grid intervals after a
late continuation were late, compared with 202 of 2,625 after an
on-time continuation. This count excludes off-grid predecessor
and successor intervals. The settled lead-in was late in two of
35 visits after an initial read of at least 2,054 CPU clocks,
compared with 37 of 444 after a shorter initial read. Late-to-late
distances vary within the trains and late replies occur in both
lead-in shifts and with refresh paused or enabled. Two periods
is the largest observed whole-period delay. There is no scored
frequency or upper limit.

The handoff-pinned ares `aa45a0b2` and Mupen `2b1aa27e` return
at the earliest edge in all 840 continuations per refresh mode.
The earlier SIL1, SIC1 and SIR1 warm controls passed. The original
Default row passed in 197.409 ms and in 164.040 ms after the
scopes. The two warm explicit train scopes took 737.133 ms and
761.923 ms. The bounded refresh setup and cleanup together with
the PIF guards leave about 48 ms outside the first-to-last sampler
interval. The train therefore stays an explicit selection alongside
the existing Default cohort.

The paused scope ROM SHA-256 is
`b4a1c801f1b2b4106c68482a23704308d41bcb92a19cfe1de5b0153565aae7d0`.
The enabled scope ROM SHA-256 is
`d45ecbcee82b9ce068b79d6037a64be011c873519b4d3db50c296b8d43272755`.
The addressed request SHA-256 is
`c1e6a962b28c4230eea6fb966d1473f98e476068971df924520f3ae527aa5878`.
The archive is `Accu64Validation/runs/si-direct-pif-recovery-train-c1e6a962b28c/`.
[Fixture and decoder](../si.md#consecutive-direct-pif-reads)

### SIHE single-CPU-clock direct PIF edge

Direct NTSC SummerCart64 cold captures with #559 selectors
`0xb0` and `0xb4` passed all 432 trains each. The paused and
enabled runs put the 16,475-clock opening in opposite absolute
Count halves. The earliest return stayed at 18,432 clocks from
the prior reply. Each train uses that device-relative anchor and
records a guarded DPC Count origin for the CPU/RCP phase comparison.

| Gap (CPU clocks) | Earliest return from preceding reply | Opening-to-reply interval |
| ---: | ---: | ---: |
| 1,018 | 2,976 | 1,958 |
| 1,019 | 2,976 | 1,957 |
| 1,020 | 3,072 | 2,052 |
| 16,474 | 18,432 | 1,958 |
| 16,475 | 18,432 | 1,957 |
| 16,476 | 18,528 | 2,052 |
| 16,570 | 18,528 | 1,958 |
| 16,571 | 18,528 | 1,957 |
| 16,572 | 18,624 | 2,052 |

The cold paused run observed seven displaced closes and the cold
enabled run observed six. These closes were one to three CPU clocks
past a 96-clock slot. On-grid replies sometimes used one or two extra
periods at the same exact gap and opening phase. Both refresh modes
showed this behavior. A one-clock shift across the boundary forces
the later slot independently of these extra periods. The ROM checks
every measured reply against its applicable lower edge.

Both warm scopes passed, along with SIL1, SIC1, and both SIR1
and SITR refresh modes. The unparameterized #559 row passed
before and after the scopes in 197.178 and 163.951 ms from guest
test begin to end. The warm SIHE runs took 2.987 and 2.984 seconds
and are explicit selections.

Replays with the pinned ares `aa45a0b2` and Mupen `2b1aa27e`
returned a period later at all 112 continuations per boundary gap
(1,019, 16,475, and 16,571) per refresh mode. They used the earlier
slot at the adjacent shorter gap. Their later replies satisfy the
lower-bound verdict. The raw packets show the one-clock discrepancy.

The addressed request SHA-256 is
`59b76f5aacc95d1d7554de36391f35fd92c78b08df1c613e23d9cb34d1be72e5`.
The archive is `Accu64Validation/runs/si-direct-pif-half-edge-59b76f5aacc9/`.
[Fixture and decoder](../si.md#direct-pif-read-at-the-single-cpu-clock-boundary)

### SIM1 omitted-middle comparison

Two direct NTSC SummerCart64 cold boots and both warm controls
passed all 144 visits per capture. The actual target openings
matched at +2,046 and +2,093 Count from the reference reply
whenever the middle was prompt. The reference and target use
the warmed LW at `0x8020f0c4`. All four packets preserve the
Count triplets and reply words before publishing the samples.
The RI brackets surround the bounded refresh mode, outside
the measured train. The longest train spanned 24,697 Count.

These target counts use prompt references and prompt middles
where applicable. Denominators are the eligible visits.

| N64 capture | +2,046 middle | +2,046 omit | +2,093 middle | +2,093 omit |
| --- | ---: | ---: | ---: | ---: |
| Cold, RI paused | 2/21 | 1/23 | 3/19 | 5/22 |
| Cold, RI enabled | 2/23 | 0/22 | 0/19 | 2/24 |
| Warm, RI paused | 1/20 | 1/22 | 0/23 | 4/23 |
| Warm, RI enabled | 0/23 | 1/23 | 0/21 | 2/23 |

At +2,093 Count, all four captures observed more late targets when
the middle was omitted. At +2,046 Count, the direction varied with
the capture. After a late reference, the +2,046 omitted arm was late in
2/6 visits and the matched prompt-middle arm in 0/4. With prompt
references, the longer omitted controls at +3,582 and +5,118 Count
were late in 5/92 and 5/88 visits. An intervening read is therefore
unnecessary for a late target. The sample does not establish a decay
law. The largest target slip was 96 Count above its earliest eligible
close. SIM1 saw no off-grid clocks in these captures. The warm SITR
controls retained the known short off-grid excursions and passed.

The unchanged pinned ares `aa45a0b2` and Mupen `2b1aa27e` each
passed and returned at the earliest edge on every visit for both
refresh modes. The existing #559 Default row passed before and
after the warm controls in 196.862 and 164.893 ms. The two SIM1
scopes took 593.832 ms paused and 595.977 ms enabled, so they
remain explicit selections.

The paused ROM SHA-256 is
`3e33c345be9dd639e8f0cc18f7f39d093b1f7e942c791094d532bb1589e3fe00`.
The enabled ROM SHA-256 is
`123133b7c1514d08e70e55a56b23abf61fb5b47310c3899f24d0402fd54c8520`.
The addressed request SHA-256 is
`6a6daca37176eafe695ad78775615abb21bb05707cc47c4007d4919e912ebe94`.
The archive is `Accu64Validation/runs/si-direct-pif-omitted-middle-6a6daca37176/`.
[Fixture and decoder](../si.md#direct-pif-reads-with-and-without-a-middle-access)

### SIFO fixed target opening

Two direct NTSC SummerCart64 cold boots and both warm controls
passed 384 visits each. All 1,536 targets opened exactly +2,046
or +2,093 Count after the dependent reference close. The fixed
sampler retained that opening through 57 one-period middle delays.
No middle slipped by two full periods in these captures. The
largest target slip was two periods. The longest train spanned
21,687 Count with RI sampled outside the measured window.

The table counts target returns at least one whole period late
relative to the +3,072-Count slot, among visits with prompt
references. Denominators include the few displaced closes, which
are tracked separately in the archive. The middle arms include
the delayed middle replies at the same actual target opening.

| N64 capture | +2,046 middle | +2,046 omit | +2,093 middle | +2,093 omit |
| --- | ---: | ---: | ---: | ---: |
| Cold, RI paused | 8/88 | 9/91 | 6/87 | 5/87 |
| Cold, RI enabled | 8/89 | 8/85 | 4/92 | 4/86 |
| Warm, RI paused | 4/91 | 4/93 | 12/87 | 6/92 |
| Warm, RI enabled | 6/85 | 3/88 | 6/84 | 6/91 |
| All | 26/353 | 24/357 | 28/350 | 21/356 |

The pooled +2,093 direction reverses the earlier SIM1
prompt-middle comparison. This result describes the captured
visits. The timing grade checks each opening and lower bound,
independent of the late-reply counts. Both pinned emulators
completed all visits in both modes at the earliest edge.

The existing #559 Default row passed before and after the warm
scopes in 197.550 and 164.630 ms. SIL1, SIC1, SIR1, SITR, SIHE
and SIM1 passed on the same run. SIFO took 1,514.385 ms paused
and 1,503.484 ms enabled in the warm run.

The paused ROM SHA-256 is
`591f73ec3dc3e24a1cfb83e6a800e55cb700cf08259361073eea5552369fc453`.
The enabled ROM SHA-256 is
`9903d6415031f28f6ae6d9a4c8bd83e97e1337527307a8b2b052e28a74ee56b1`.
The addressed request SHA-256 is
`e2389167ea49ef3187e37f639e1ded67229282f25651faefa9b912485e23b3f7`.
The archive is `Accu64Validation/runs/si-direct-pif-fixed-opening-e2389167ea49/`.
[Fixture and decoder](../si.md#fixed-opening-direct-pif-reads)

### SBP1 direct PIF boot bound

The 91 archived SBP1 reads sampled both Count halves but missed the
opening that can return in 1,957 CPU clocks. The SIHE audit found
29 quiet first reads at 1,957 clocks and three at 2,053 clocks at
that residue. Both observers time from the last pre-LW Count tap to
the first Count tap after the immediately dependent OR.

A direct-boot scout kept SBP1's prior grade and used the exact
six-residue schedule at the original boot stage and load address.
All twelve controlled openings matched. Both visits at residue 17
returned in 1,957 CPU clocks on close residue 54. The old floor made
these replies 96 clocks early in the verdict. At residue 18, the
first allowed close took 2,052 clocks. Two cold runs with the
corrected SBP1 grade each passed all 13 reads. Their close residues
were 54 and 41, and the second run also measured a 1,957-clock reply.

The graded phase bracket covers the one-to-three-clock close
displacements retained in SIHE. Each of these three SBP1 captures
had one observed close residue within the boot. Decoder tests
cover a displaced anchor, a reply before the floor, and
incompatible close residues.

SIR1, SITR and SIM1 place their checked openings an even number of
CPU clocks after the preceding reply. Rounding either 1,957 or
1,958 up after that even gap yields the same 96-clock slot. PWC1
and PUC1 use fixed sets of openings relative to the reference
close. Their sets avoid the critical opening, including the
three-clock witness bracket. The archived SCB1 second openings
project to residues 65–71 after the paired NOP aperture. The
first-read floor there already accepts 1,957 CPU clocks.

The compact Default row exposed a WR64 setup failure independent of
the boot scope. In both matched failing captures, row 13's BANK
bracket after readback and ACK exceeded the 96-Count limit
(158 and 143 Count). The matched main ROM passed both dispatches.
The repaired poll fills all of its instruction lines before either
observation and keeps both samples in registers. The repaired WRF1
compact scope passed all 28 visits, with observed brackets of
48–50 Count. Both compact Default dispatches passed, along with
the WRC1 and SWS1 holdouts.

The observer runs after RDK finishes PIF boot signalling. The
stock US game's pre-termination read belongs to a separate
PIF firmware state.

The addressed request SHA-256 is
`2297a91d10db0e18ba795315c674f55310b34a49cc9b1d3baef30b3de357b04e`.
The archive is `Accu64Validation/runs/si-direct-pif-boot-bound-audit-2297a91d10db/`.
[Fixture and decoder](../si.md#cold-direct-pif-reads-with-the-ipl3-count-origin)

### SIC1 idle SI register and PIF return clocks

Two direct NTSC SummerCart64 cold boots of #559 selector `1c` each
passed 624 visits. Each case ran forward and reverse across six CPU
phases. The two-phase compact #2529 scope passed all 48 visits, and
its unselected-ROM USB dispatch took 68.998 ms. Warm order
`2523 2529 559 2529` passed all four dispatches, with #2529 taking
51.875 and 63.015 ms. The earlier SIL1 selector `18` passed all 40
visits and the existing #559 Default row passed in 57.973 ms.
[Fixture and decoder](../si.md#idle-si-register-return-in-cpu-clocks)

The values below are CPU clocks from the opening stamp to the first
closing stamp. Delaying the dependent AND by one independent slot
gives the same time as an independent close. Immediate use adds
one clock for each of the three loads at every phase. Changing the
CPU phase shifts each load bracket by one clock. Both SI registers
have the same timing.

| Target and use | Phases 0, 3 | Phases 1, 4 | Phases 2, 5 |
| --- | ---: | ---: | ---: |
| NOP, all modes | 4 | 4 | 4 |
| SI_STATUS or SI_DRAM_ADDR, immediate | 27 | 26 | 26 |
| SI_STATUS or SI_DRAM_ADDR, delayed or independent | 26 | 25 | 25 |
| MI_INTR, immediate | 16 | 15 | 16 |
| MI_INTR, delayed or independent | 15 | 14 | 15 |

Each cold boot supplied 480 isolated final-word PIF visits. All
480 close stamps in each boot shared one residue modulo 48 Count.
The corresponding CPU-clock residues modulo 96 were 89 and 17.
Issue covered 95 and 96 different residues. The NOP and SI_STATUS
predecessor controls both preserve the return period. The ROM
grades the fixed spacing of 11 CPU clocks plus the programmed
extra slots and the close phase relative to the first measured
PIF return. It retains the absolute read duration for analysis.

The two scored boots measured 1,957–2,142 and 1,957–2,215 CPU
clocks from the last issue stamp to the first closing stamp. Using
the scout's earliest observed return family, the first boot has
26 one-period delays and the second has 33 one-period delays and
one two-period delay. In reverse visits with the NOP predecessor,
the 581-Count gate, three extra slots, CPU phase 4, and normalized
issue residue 95, both boots gave the same 614–626 Count RI
aperture. They closed in 2,017 and 2,113 clocks. The slips occur
at multiple issue residues in both predecessor modes. The number
of elapsed periods remains observational.

Pinned Ares `b470ab74` and Mupen `f7dacae6` reproduced their
archived SIL1 raw packets byte for byte and completed every SIC1
functional guard. Ares measured 24 clocks for both SI registers
in every mode, and Mupen measured 14. Both reproduced the MI_INTR
table. Both gave a fixed 2,003-clock PIF span and spread their
closes over all 96 residues, failing the original-console timing
grade. The 48-Count result applies to isolated reads in this
fixture. The older SIL1 adjacent-read recovery and game brackets
retain separate contexts.

The scoped ROM SHA-256 is
`5de939aed6b560bbf12a0b4ebee764d1bbae80c8120ace92cf73f10c8b971292`.
The two scored cold packets are
`953690f5050a087b89742f39dc98e32f07af775210805843a45c72365cac1719`
and `8b17d0fa48dc982a50e8a5f7b5926305667869ffae79335210d4a8c9a86392e7`.
They address request SHA-256
`70e4c6a1fd523665b427ab8f91a8ed51b5a8d9bdffe81ed3353d2320f8001f54`.
The ROMs, packets, absolute and normalized timing, and reference
pins are retained under
`Accu64Validation/runs/5de939aed6b560bbf12a0b4ebee764d1bbae80c8120ace92cf73f10c8b971292/`.

### PIF read history and one-shot completion

Two direct SummerCart64 NTSC cold boots with Expansion Pak passed all
110 version 2 arms on cartridge
`14100c16cbb65785658b5afd003c3c424bfb2a3c175bb594feb500d1c43cb926`.
The 74-arm version 1 scope, the original #559 and #1266 all passed
on both boots. Boot A ran version 2 first and boot B ran it last.
The new raw packet SHA-256 values are
`652cf3fd75507d003b25f564ae9e4b34a4c658763f923a5ba51425580a6c890b`
and `3255db6071916e306012d7a9398ae45d81e31b63fc37f2b1dfa169d70240b594`.

| Planned delay from ACK or sham (Count) | Fresh WR64B LW | Settled LW | Fresh minus settled |
| ---: | ---: | ---: | ---: |
| 0 | 1,756–1,855 | 979–1,021 | +754 to +876 |
| 128 | 1,646–1,648 | 999–1,009 | +639 to +648 |
| 512 | 1,259–1,267 | 999–1,009 | +250 to +268 |
| 1,152 | 1,004–1,009 | 984–1,042 | −38 to +25 |
| 4,096 | 985–994 | 1,008–1,019 | −29 to −15 |

All 20 history pairs across the two boots have intersecting read-issue
brackets. At the immediate opening, the LW issues 22–25 Count after
ACK or its sham. Across the first three fresh offsets, loads return
4,121–4,248 Count from the WR64B offer despite their different issue
ages. This establishes a transient upload-related hold in this aperture.
The original six-offset scope uses a different opening sequence.
Its immediate idle target reads took 1,301–1,350 Count and the
neighbor took 1,338–1,388 on these same two boots.

In the direct SW trials all four status-only visits bracket both the
STATUS IRQ bit and idle between approximately +1,060 and +1,171 Count.
At the programmed +1,152 opening, STATUS showed `0x1000` on boot A
and `0x1008` on boot B, both with BUSY clear. In the MI-only visits
three samples showed raw MI.SI asserted and one clear. In the MI-first
visits one was asserted and three clear. On boot B, the raw MI bit
differed between these modes even with intersecting first-read brackets.
The status-first pairs and the earlier polling-train pairs agree on
BUSY and IRQ wherever their actual register apertures intersect.
The IRQ and idle brackets still overlap within each paired observer mode.
In the original write-only holdout, the IRQ and idle first-positive
brackets coincided within each visit and moved across visits.

The selected ares `72b1cb1366ad` and the separate CPU read-hold trial
under lock `157b876e2d42cee3ad6c2b54966524a5f505edb88f92baabec189cf2af908da6`
complete all 110 arms. The trial takes 1,001–1,002 Count throughout
both history series. It has zero fresh-minus-settled contrast while
matching the approximate settled time, and it still shows BUSY with
MI.SI clear at +1,152. In the trial's status-only visits, IRQ and idle
both appear between +1,219 and +1,299 Count.

[Fixture and decoder](../si.md#pif-read-history-and-one-shot-completion)


### Direct reads after a zero-command PIF control-word write

Cartridge `697a7bef6023497c32af650454e50328e00e0615e0a8edd9574fe856874d4e1b`
passed all 48 arms on two direct SummerCart64 NTSC cold boots with
Expansion Pak. Both runs restored the original PIF packet. The
six-offset scope, the read-history and completion scope, and the
independent #559 and #1266 controls also passed on both boots.

| Write target and payload | Immediate same-word LW | Immediate neighbor LW | Spaced neighbor LW | Neighbor became the write destination |
| --- | ---: | ---: | ---: | ---: |
| `1FC007FC`, `71E29300` | 3,114–3,120 | 3,126–3,174 | 3,054–3,064 | 4/4 immediate, 0/4 spaced |
| `1FC007C0`, `71E29300` | 3,123–3,124 | 3,093–3,117 | 3,061 | 4/4 immediate, 0/4 spaced |
| `1FC007C0`, `71E293A4` | 2,692–3,120 | 3,120–3,172 | 3,016–3,064 | 2/4 immediate, 0/4 spaced |

Times are CP0 Count. Immediate load issue brackets lie +1 to +3 Count
from the store. The 16-NOP arm issues at +9 to +11. On redirection,
the first neighbor read returns the tag and the settled neighbor
contains it. The offered word keeps its original value. The
preflight captured both destinations for the final-word write and
also captured redirection at the ordinary data word. Its Count
brackets do not resolve the effective subcycle.

With identical payload `71E29300`, the signed final-word-minus-data-word
latency at intersecting openings was −10 to −3 Count for same-word
reads, +21 to +57 for immediate neighbor and −7 to +3 for the spaced
neighbor. With no posted write both final-word-side data reads took
1,434–1,463 Count. On console, immediate SI_STATUS returns BUSY and
immediate raw MI.SI is clear. After the PIF RAM read, BUSY is clear
and MI.SI is pending. The independent final-word write-only IRQ and
idle brackets coincide within each visit and span +1,266 to +1,386
Count across the four visits.

The `9a916b76` ares bundle passes the packet's functional guards.
It keeps the write at the offered address in all immediate visits.
At the final-word opening it is −1,499 to −1,493 Count on same-word
LW and −1,553 to −1,504 on immediate neighbor. The `f0eb07c8` bundle
loses completion after the first data-word trial, before the guest
reaches the final-word cases. The observed zero-command write and
read outcomes leave the exact IPL3 lockout access unresolved.

Raw version 3 packet SHA-256 values are
`8f5eb3349aa0f1d2aa0d33b3933545a8c906eab46e4f6d5bd663394c2f417ba8`
and `6da278e2d2904029a5a55ea7cd28f48a92818229f830cc364b204ee0b01a6929`.

[Fixture and decoder](../si.md#direct-reads-after-a-zero-command-pif-control-word-write)

### Posted turn at the last two neutral PIF words

The exact #559 SNW1 ROM passed all 896 visits in each order on
separate NTSC SummerCart64 direct cold boots with an Expansion Pak
and the neutral four-port receiver. On the same build, #559 Default,
#559/0x2c PWC1, #559/0x0c SIPR and #2871/3 SPT1 passed. All
1,664 posted-read visits returned the addressed word and left zero
at the offered destination. At every post-read bracket, raw
SI_STATUS was `0x1000` and MI.SI was set. The independent no-store
reads retained both seeded words and read idle SI with MI.SI clear.

Each final boot supplied 1,280 within-boot phase-matched address
pairs. All 896 cells matched the reciprocal boot in measured
CPU/RCP and serial issue phase. The read differences include both
signs, up to two whole serial slots. At quiet phase zero, both
graded boots put the penultimate and final STATUS-only idle edges
in the same +1,756…+1,811 CPU-clock bracket after the offer's first
Count tap. Two calibration boots had disjoint brackets at that
same cell, +1,756…+1,811 for the penultimate word and
+1,850…+1,907 for the final word. Other phase cells showed
overlapping windows and resolved differences in both directions.
The ROM grades early and settled ordering against each same-phase
poll and retains these signed address comparisons individually.

The early +64 Count penultimate-SW to final-LW contrast gives the
following replies with a quiet reference at serial phase zero.
The interval is CPU clocks from the LW opcode to the first Count
stamp after its dependent use. The native and console runs share
the serial cell and capture different CPU/RCP issue phases.

| Replay | CPU/RCP issue phase | CPU clocks | Data | Post-read SI_STATUS | Raw MI.SI |
| --- | ---: | ---: | ---: | ---: | ---: |
| Both original-console boots | 3 | 5,241 | `51d6a700` | `1000` | set |
| Pinned a176 | 4 | 22 | `00000000` | `0b91` | clear |
| Pinned m176 | 2 | 12 | `51d6a700` | `0b93` | clear |

Ares remains busy through the bounded drain in that visit.
Mupen drains and acknowledges afterward with the correct backing
words, while its early return fails the observed SI/MI ordering.
Both native builds completed the preceding 104 ordinary-word visits
before reaching this first crossover. Reverse replay reaches the
final-word SW and LW first. Ares returns in 22 CPU clocks with busy
still set at the recent +1,248 Count cut, versus 3,184 on the
console. Mupen returns in 12 clocks with busy set at its first
failing cut at +2,112 Count, versus 2,032 on the console.
Their pinned SPT1 packets agree with the console in all 48
archived timing groups.

Forward ROM SHA-256
`22ac8f1f0fe6cf5645763ebbabae665e07b7ad51b4071f06dcd86ac39821497b`.
Addressed request SHA-256
`f182f5e46e087af297549994a5b112b2b1ec107f5da78401ac94d04bb8ad01a2`.
The scope ROMs, receipts, raw packets and decoder comparisons are in
`Accu64Validation/runs/si-final-neutral-word-turn-f182f5e46e08-scoped/`.
[Fixture and decoder](../si.md#posted-turn-at-the-last-two-neutral-pif-words)


## Rapid controller polling and optional SI fixtures

The new SI cases passed original-console holdouts on three NTSC cold boots
with an Expansion Pak, EverDrive-64 X7 and four Teensy responders. The
scored ROM is
`5ee840f80a15b2e545d0d705cde4e973d5bdbe6c7d1e8a9e44a5d261fb018c71`,
build label `648da52`, using libdragon `e356bf3f56f7` on main `d52861a`.
The default image remains equivalent apart from the displayed Git label.
[Cases, calibrated bounds and complete qualification](../si-fixtures.md#landing-on-current-main)

All five rapid-polling cases passed startup, two ordered reruns and three
shuffled batches with nonneutral sticks. Settled INFO preflights also
removed the #529 transient-absence mismatch seen in the earlier shuffle
controls. The on-demand checks passed both unchanged short-cell profiles,
all 15 2.3 µs presence masks, partial-population 3 µs requests, individual
ports, neutral data, CRC32 replies, RX bounds and missing-fixture controls.
There are 59 complete 794-row reports; two incomplete USB reports were
excluded and their checks replayed with the corrected local capture helper.

The whole suite is not clean: #139 and #544 remain non-passing at startup;
warm runs add resource skips #396/#1036, a #1292 cart-write difference and,
in the two ordered reruns, #1137's first-extension pair failure. These
issues remain visible to the checker and are not accepted as passes.
OBS was unavailable. Standard Teensy firmware was restored after each job.
All 75 host tests and each commit-boundary build pass, including individual
AI-setup, CPU-traversal and frozen-RDP diagnostic builds. All fixed RDRAM
fixture addresses are preserved. Firmware and hardware tools stay local.

## SI, prior DP and the second VI notification

ROM SHA-256 `b60ca1cb8ecca733224c02ed2e328e188c3fce7effa5d3be103499f71cce655e`,
source `57909f3`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 678-row cold
batches had 248 exact matches, 143 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 22
planned skips. #380, #1026 and #1033 matched. Both targeted #1033
reruns matched. The optical report from boot A agreed with USB.
The #24 rerun measured 129 Count and #524 detected four controllers.
[Fixture](../si.md#si-prior-dp-and-the-second-vi-notification)

A separate unscored console boot established the order before it
was added to the guest assertion. The matched workload predicts
VI 2 from the first raw VI and the immediately measured field
period. It schedules raw SI about 1,300 or 24,000 Count before
that edge using an independent SI latency measurement. The
outstanding and drained schedules submit the same RDP END about
1,850 or 32,000 Count before the predicted edge, respectively.
The scored boots measured periods of 783,520–783,524 Count and
SI read-to-raw-IRQ brackets of 55,958–56,086. The traces retain the actual per-arm SI write, END, raw VI
and scheduled targets.

| N64 arm | Raw MI.SI relative to VI 2, Count | Raw MI.DP relative to VI 2, Count | Second token |
| --- | ---: | ---: | ---: |
| Near SI, outstanding DP | −1,379 to −1,182 | +854 to +1,041 | 3 |
| Near SI, drained DP | −1,363 to −1,195 | −29,277 to −29,163 | 2 |
| Early SI, outstanding DP | −24,090 to −23,925 | +853 to +1,063 | 3 |
| Early SI, drained DP | −24,102 to −23,875 | −29,308 to −29,174 | 2 |

In all 48 scored trials SI was acknowledged before VI 2.
In the outstanding arms, DPC_STATUS was `0E0` or `0E8` at
that edge. The VI service found token 1 still in the mailbox,
dropped token 2 and later posted token 3. The first take
followed the DP ACK and initiated the wait that received token 3.
In the drained controls DPC_STATUS was `080`. Both acknowledgements
preceded the first take and the mailbox accepted token 2.
All trials verified the controller reply guards, painted corners,
terminal CURRENT and individual acknowledgements.

Pinned ares matched. Its outstanding DP bracket was +1,533
to +1,673 Count across the two SI phases, +470 to +820 Count
against the physical envelope. Sealed Mupen64Plus v27 scored
`0x00200020`. It raised DP at −1,833 to −1,765 Count in the
outstanding arms, a signed difference of −2,896 to −2,618
against the console. Its near SI completion stayed at −1,330
to −1,242 Count in the outstanding arm. The mailbox accepted
token 2 in all four arms. This is the ordering of the authored
workload and its software consumer.

| Source | Raw SHA-256 |
| --- | --- |
| Unscored N64 calibration USB | `799a5780b9e1b754a5017a4d83dd716566a210217708506293d6edf402aca95b` |
| Scored N64 boot A USB | `678e249773851270cb3eeba9156fa11d048d628d95a59e6c34e231acb0987224` |
| Scored N64 boot B USB | `094bebbb17a153c0eb25e49873b3e805be2fbf08b5b6233f876d6a518284790c` |
| Pinned ares trace | `2bcd35af9091ed10c63c2494d56ead4390c9c90bd6c66b373c164e2c0461dd9d` |
| Sealed Mupen64Plus v27 trace | `d8b4d0d39e726d29828b45580dbeabafb9224b1fce1b9a20cd30b6ed1ce91732` |

The exact ROMs, original unscored source patch, raw packets,
pinned component hashes and signed brackets are archived by ROM
SHA-256.

## Multi-port SI burst timeline

ROM SHA-256 `9dcf335b0ab8cb9a8ca58f5d3b92f437dd0a10c6e9fab6048489b761f442a013`, source `15b8a93`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Each 662-row boot had 239 exact matches,
143 in-range timings, 262 observations, one expected fault,
the known EverDrive #139 difference and 16 planned skips.
IDs 552–558 matched in both cold batches and in targeted USB runs.
Boot A supplied the tracked screenshots. Their optical packets were
verified against USB generations 1, 1 and 2. USB #24 measured 129 Count
and #524 reported all four ports.

The four-pad runs detected mask `F` in every arm. The commanded masks
were `0/1/3/7/F/1/F` in test order. The final READ replies were neutral,
the reset replies carried the standard controller ID, and
168 of 168 trials witnessed the ordered first-new/last-old split.
Both endpoint and full-scan traces retain Count brackets, sampled
BUSY and READ_PENDING, and the cursor and raw MI.SI through ACK.
[Fixture](../si.md#si-read-burst-timeline)


With two pads connected, #554 also matched and recorded
a first-to-IRQ endpoint bracket of 1,068–1,480 Count. #555,
#556 and #558 skipped for insufficient ports.

With three pads connected, #555 matched and recorded a
first-to-IRQ endpoint bracket of 1,077–1,625 Count. The four-port
cases skipped for insufficient ports.

The endpoint-observer bounds below combine the two four-pad boots and
targeted runs. Times are CP0 Count from RD64B, with signed differences
formed within each trial. The full-scan observer and individual
samples are retained in the archive.

| ID | Command | First data | Last data | Raw MI.SI | First data to IRQ | Last data to IRQ |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| #552 | No wire | 29,657–29,977 | 30,961–31,483 | 30,859–31,365 | +1,070 to +1,648 | -547 to +344 |
| #553 | READ 1 | 41,817–42,148 | 42,920–43,726 | 42,979–43,554 | +1,052 to +1,623 | -555 to +347 |
| #554 | READ 2 | 53,957–54,262 | 55,264–55,835 | 55,315–55,728 | +1,079 to +1,659 | -520 to +344 |
| #555 | READ 3 | 66,061–66,417 | 67,389–67,973 | 67,218–67,869 | +1,044 to +1,627 | -572 to +320 |
| #556 | READ 4 | 78,251–78,575 | 79,558–80,130 | 79,411–80,023 | +1,069 to +1,636 | -573 to +347 |
| #557 | Reset 1 | 40,940–41,301 | 42,272–42,814 | 42,101–42,645 | +1,046 to +1,459 | -533 to +279 |
| #558 | Reset 4 | 74,778–75,094 | 76,079–76,701 | 76,130–76,596 | +1,055 to +1,645 | -516 to +344 |

Each added READ moved first publication later by
+11,799 to +12,514 Count and raw MI.SI by
+11,490 to +12,805 Count. These are conservative
differences between endpoint bracket ranges. The first-to-IRQ ranges overlap
for all seven cases. Last-data and IRQ brackets overlap, which limits the
ordering claim at the final burst. The observers measure the CPU-visible
budget from RD64B and do not timestamp the Joybus wire edges.

The selected emulator replays used the same ROM and four neutral ports.
Both the guest results and the two observer modes are preserved. The
signed differences below use full-scan brackets, which continue sampling MI
before first publication. Negative values are earlier than hardware.

| Engine | ID | First data minus N64 | Last data minus N64 | Raw IRQ minus N64 |
| --- | --- | ---: | ---: | ---: |
| ares | #552 | -786 to +488 | -2,250 to -925 | -2,371 to -850 |
| ares | #553 | -922 to +816 | -1,873 to -337 | -1,896 to -180 |
| ares | #554 | -135 to +912 | -1,380 to -404 | -1,441 to -357 |
| ares | #555 | +279 to +1,478 | -1,175 to -96 | -1,057 to +143 |
| ares | #556 | +733 to +1,810 | -764 to +395 | -690 to +387 |
| ares | #557 | -906 to +398 | -2,016 to -1,059 | -2,045 to -1,022 |
| ares | #558 | -765 to +453 | -2,122 to -820 | -2,009 to -826 |
| Mupen64Plus | #552 | -538 to +530 | -2,021 to -637 | -2,110 to -711 |
| Mupen64Plus | #553 | -589 to +964 | -1,554 to +46 | -2,119 to -423 |
| Mupen64Plus | #554 | +158 to +1,240 | -1,192 to -73 | -1,348 to -233 |
| Mupen64Plus | #555 | +532 to +1,619 | -963 to +69 | -847 to +276 |
| Mupen64Plus | #556 | +904 to +1,857 | -411 to +549 | -433 to +688 |
| Mupen64Plus | #557 | -39,441 to -38,102 | -40,558 to -39,700 | -40,589 to -39,698 |
| Mupen64Plus | #558 | -73,284 to -71,976 | -74,620 to -73,451 | -74,565 to -73,534 |

ares returned `0xC0` for each burst case. The guest did not observe an ordered split or a busy intermediate cursor.

Mupen64Plus returned `0xC0` for each burst case. The guest did not observe an ordered split or a busy intermediate cursor.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 four-a USB | `605d3170829f3a5d1596e7fb95bff3a13699f9f0b8919c241f6cb48740fcc083` |
| N64 four-b USB | `7d4dedae287fe12d6fd049f5bd72b34d6a8f17a18f26bd719e9b3f38c7beb9d4` |
| N64 two USB | `07e0e5055a65cf66f42a23832a96a36022a331d70992acba41a16f47cd6477c7` |
| N64 three USB | `1c12391f49c7633fcd468c9493b9f185581ef2add9c06b4cf4f8b346b4c028f4` |
| ares RAM | `2c153ff25185b4cb8536752acb819cf7e1a265e139cee91b5842aff5a05742e7` |
| mupen RAM | `194d20967ffcd71df4ad9396fa623750155a4d1dd48a670b72b8f828540dab5a` |

The exact ROM, raw packets, timing brackets and verifiers are archived by ROM SHA-256.

## SI read burst timeline

ROM SHA-256 `b85d48f5d49cadfcda4be4881769067b7d46d98f9d6886af83340d9d718065d8`, source `ac9b1df`
ran on two NTSC cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers. Both 656-row startup batches completed
with 233 exact matches, 143 timings in range, 262 observations, one
expected fault, the known EverDrive #139 difference and 16 planned
skips. Both targeted #552/#553 USB runs matched. The first boot
supplied the tracked screenshots. Their optical packets matched USB
generations 1, 1 and 2. USB #24 measured 129 Count and #524 reported
all four controller ports.

In 64 of 64 trials, including startup and targeted runs,
the CPU read burst 0 as new before reading burst 7 still at its
sentinel. With either command the cursor observations spanned
every eight-byte offset from +0 to +56 across repeats. Intermediate
offsets were visible with DMA_BUSY set and MI.SI clear. READ_PENDING
stayed clear in the sampled intervals. The endpoints sampled after
MI.SI matched the completed payload. Drain and ACK kept the terminal
cursor at +56. [Fixture](../si.md#si-read-burst-timeline)

The brackets give signed CP0 Count differences from the source
observation to the destination observation. They include the guest's
uncached reads and MMIO. The last data and IRQ brackets overlap, so
the observed split after the first burst provides the stronger
ordering witness.

| Test | Observer | First change to last change | First change to MI.SI | Last change to MI.SI |
| --- | --- | ---: | ---: | ---: |
| #552 | Endpoints | +1,070 to +1,742 | +1,068 to +1,682 | -548 to +391 |
| #552 | Full scan | +664 to +1,849 | +626 to +1,855 | -774 to +550 |
| #553 | Endpoints | +1,020 to +1,719 | +1,063 to +1,628 | -565 to +347 |
| #553 | Full scan | +327 to +2,028 | +396 to +1,944 | -898 to +734 |

Both locked emulator builds ran the same ROM with four neutral ports.
Each #552/#553 result was `0xC0` across eight trials, for the absent
ordered split and intermediate cursor. The sampled cursor moved
from +0 to +56. Their first post-IRQ endpoint reads returned the
completed payload. The full sweeps also retained old data samples
taken before the first MI.SI read. The separate post-IRQ reads order
the two endpoints relative to that observation. #545/#546 returned
`0x2000` on both locked builds.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 boot A USB | `091b974a161575bdb15306d730886363e93036f49015a05b21e8beca9d7a328f` |
| N64 boot B USB | `0c14111ccab76df16bed2c2a848762bebefe343887c51a4068ede0547c479254` |
| Locked ares RAM | `fb6e1a2576e939adc8f0307d9a5cbebf5810ee95a63dc18de66fd3bb01995a3d` |
| Locked mupen RAM | `418d2edb90e658fb7b63eab14d0e9f3d3ecb187a26efacf91458abdecebc9aa3` |

The exact ROM, USB wires and emulator packets are archived by ROM SHA-256.


## AI FIFO, prior DP and SI ordering

Tests 1025 and 1026 were built from a source archive with the pinned
libdragon SDK. ROM SHA-256 `d271a8a2d4587a7a52b11147cb36dcaa7793783262d22b57e445005ed853d87f`.
The NTSC N64, Expansion Pak and EverDrive-64 X7 booted the same ROM
with four neutral controllers and with all controllers absent. Both
rows passed the full batches and targeted reruns. The 579-row
four-controller batch retained the known X7 and controller-fixture
exceptions at 139 and 539. All three corrected optical packets
from the four-controller retry matched USB. A separate build measured the
test 380 successor FullSync at 10,997–11,179 Count. Its upper
acceptance limit is 11,500 Count to cover that observed spread.

Both arms used the same AI queue and SI packet. Prior MI.DP was
visible and separately ACKed before SI issue in the outstanding
arm. The drained arms had no DP edge in the measurement window.
The table retains launch-relative CP0 Count across three pairs
from each cold batch and each targeted rerun.
[Test schedule](../si.md#audio-fifo-prior-graphics-and-si-ordering)

| Controllers | Prior DP | Raw DP | SI issue | Raw MI.SI | SI software service | Issue to raw MI.SI |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Four | Drained | — | 8,232–8,267 | 64,220–64,288 | 64,293–67,105 | 55,975–56,056 |
| Four | Outstanding | 2,716–2,794 | 8,238–8,294 | 64,241–64,342 | 64,273–66,697 | 55,992–56,073 |
| None | Drained | — | 8,232–8,265 | 55,206–55,254 | 55,284–58,398 | 46,949–47,014 |
| None | Outstanding | 2,729–2,797 | 8,237–8,291 | 55,219–55,327 | 55,251–57,936 | 46,966–47,064 |

Outstanding-minus-drained SI latency was −64 to +98
Count with four controllers and −48 to +98 with none.
Pinned Mupen v23 on the same ROM observed the outstanding DP edge
at 0–132 Count and failed the qualified DP interval.
The raw reports retain MI bits, both ACKs and the service brackets.

Selected ares v15 reached all three pairs on the exact ROM after
extending the host packet reader's frame limit. Its machine objects
were the sealed versions. The raw outstanding DP bracket was
+3,436 to +3,472 Count, or **+642 to +756 Count** against the
four-pad N64 envelope. The corresponding Mupen deviation was
−2,794 to −2,584 Count. These signed bounds subtract the
hardware upper edge from the emulator lower edge and the hardware
lower edge from the emulator upper edge. Ares passed the guest
assertion, and its paired SI latency difference (−58 to +58 Count)
was within the hardware spread. The receipt SHA-256 is
`a25610fc008d23bfba0d8fb77f1d9909cf01202318831639380f022098b37416`.

### Posted PIF address selection across CPU and RCP phases

Two cold direct SummerCart64 NTSC boots with Expansion Pak of ROM
`95658220ac9f7ba117eb9d1c3ad3c33125532ab3466c8fe6c6aa61064455962e`
passed all 504 version 4 visits each. Each boot covered both Count halves
and all three inferred RCP residues for every address, read target and
NOP gap. There were 18 and 19 individual visits where the RDRAM
references did not resolve the RCP residue. Their destination, timing
and IRQ observations are retained. All reads returned with SI_STATUS
`0x1000` and raw MI.SI set. The subsequent ACK cleared both.

The table counts how often the neighbor became the settled write
destination out of 36 neighbor reads at each gap. Each group includes
the two data payloads, the zero-command final-word write, and both
visit orders.

| Executed NOPs | Cold N64 1 | Cold N64 2 | Detached ares | Detached Mupen64Plus |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 30 | 30 | 36 | 36 |
| 1 | 29 | 30 | 36 | 36 |
| 2 | 24 | 24 | 0 | 18 |
| 3 | 18 | 18 | 0 | 0 |
| 4 | 12 | 12 | 0 | 0 |
| 8 | 0 | 0 | 0 | 0 |
| 16 | 0 | 0 | 0 | 0 |

Both destinations occur within intersecting Count issue brackets at
each gap from 0 through 4. The retained-address opening changes between
cold boots even when the Count half and inferred RCP residue agree.
A three-slot rotation of the six opening labels describes 251 of 252
neighbor decisions across the boots. The remaining case is one
zero-command data visit at 1 NOP. The rotation is a property of these
captures. The SI-side phase and exact address latch time remain
unobserved.

The hardware PIF read takes 2,648–2,793 Count. The detached ares
pending-address trial is +254 to +393 Count at intersecting CPU issue
brackets, including the same range among measured phase matches.
The detached Mupen64Plus trial is +253 to +393 at intersecting CPU
issue brackets. Its reference reads leave the RCP residue unresolved.
Both trials pass data, final destination consistency, and IRQ guards
on all 504 visits. The timing and destination distribution remain
independent of that verdict.

Cold SIPR SHA-256 values are
`db1dcbf8dc02cb53f55ee2d0a471ad99d6adcd467c3d3c3097cb838ba570ea7b`
and `67b4b7760baab016cafd79af30a63c0b7ac3738b542a5e3bcc955551fb98be2d`.
The native packets are `dac05fa00823ec9ac263d29f24619e8696abd2fcb171f670675ee9e07c968c11`
and `b05efda5c50c8823bdc9447f21091170715c5d62e86b8a77613987107db7bba0`,
under input lock `35b881ca6e6f2c419a3842bdc98a4d200ce05401b261d091718bfcd3b44d3b56`.
The raw captures, exact native component receipts and linked layout
are in the corresponding Accu64Validation ROM archive.

[Fixture and decoder](../si.md#posted-pif-address-selection-across-cpu-and-rcp-phases)


### Y79 game observer controls

The Y79 game observer on selected ares v15 and N64 used the same
diagnostic ROM, controller movie and EEPROM seed. Both selected the
lower audio list at `0x1d0500` with length `0x9e8`. At StartGo the
N64 had prior graphics outstanding (DPC_STATUS `0x168`) and serviced
DP at +19,953 Count. Ares started with DPC idle (`0x080`) and
recorded no DP service through the sixth-VI freeze.

| First PIF read | N64 | ares v15 |
| --- | ---: | ---: |
| Issue bracket from StartGo, Count | +91,173 to +91,174 | +61,472 to +61,473 |
| SI callback from StartGo, Count | +155,559 | +125,775 |
| Issue to callback, Count | 64,385–64,386 | 64,302–64,303 |
| RSP PC at callback | `0xe8c` | `0x008` |
| Kernel SP / DP deliveries through freeze | 4 / 2 | 2 / 0 |

The decoded trigger bytes matched. The ares read issued about 29,701
Count earlier, with only 83 Count between the midpoints of the two
issue-to-callback intervals. The selected Mupen v23 comparison also
showed DPC idle at StartGo and earlier SI issue, with a different
audio bank. The hardware used an EverDrive warm launch and ares used
a cold frontend boot. The matched bank and size leave the synthesized
audio bytes and the earlier game execution open.

These comparisons motivate both #1026 arms even when the audio bank,
list length and decoded controller bytes match. The standalone guest
fixes the AI FIFO, SI packet and SI issue schedule, and varies prior
graphics state. Its acceptance
windows use standalone N64 measurements. Game receipt SHA-256 values
are `16a65b91f078befe6afbe62ddb7c08d4e03f5119052a8e98b50f3babf77c52cc`
for ares v15 and
`6288f2996386941b4fd59cd7416be692a374ea933a15a069203d75d1f1c240e4`
for Mupen v23.

## SP DMA progress and normal completion with an AI FIFO

Test 1024 was integrated on top of `8b1294e` using the pinned libdragon
SDK. The source archive build used the CRC1 identifier.
ROM SHA-256 `d1bb19849ffec578e6be02b76519758f30e4548392eec046d62756abdd152b62`.

The NTSC N64 with an Expansion Pak and EverDrive-64 X7 loaded the same
ROM over volatile USB after 5.030 seconds off with four neutral
controllers and 5.021 seconds off with none. The cold batch and
targeted USB rerun contributed three pairs each per configuration.
Rows 277–278 and 1020–1024 passed in both configurations.
The four-controller batch completed 576 rows with 202 exact matches,
140 timings in range, 231 observations and one expected breakpoint.
The X7 format difference at 139 and early controller-fixture timing at
539 were the four-controller exceptions. Only the X7 format difference
remained in the no-controller batch. All three corrected optical packets
matched USB.

Both arms launched at VI halfline 192 with DPC drained. AI_LEN at
launch was zero in the idle arms and `0x1f0` with
the active FIFO. The FIFO remained busy and full at the fixed
checkpoints. At MI.SI both SP status reads showed BUSY and the SP
cursors matched progress inside the first descriptor. MI.SP came
later with terminal status `0x301` and both payloads verified.
Count brackets below include the polling interval. Payload progress
is from the earlier source cursor in each bracket.
[Test schedule](../si.md#sp-dma-progress-and-normal-completion-with-an-ai-fifo)

| Controllers | AI | MI.SI | MI.SP | MI.SP minus MI.SI | DMEM bytes at MI.SI |
| --- | --- | ---: | ---: | ---: | ---: |
| Four | idle | 57,026–57,227 | 73,491–73,925 | +16,362 to +16,758 | 381,440–382,616 |
| Four | FIFO | 57,012–57,124 | 73,709–73,824 | +16,618 to +16,812 | 380,320–380,928 |
| None | idle | 48,013–48,134 | 73,783–74,190 | +25,649 to +26,131 | 304,256–305,200 |
| None | FIFO | 47,975–48,119 | 73,973–74,069 | +25,877 to +26,090 | 303,232–304,000 |

| Controllers | AI | Bytes at +16,384 | Bytes at +32,768 | Bytes at +45,056 |
| --- | --- | ---: | ---: | ---: |
| Four | idle | 35,904–36,160 | 175,152–176,048 | 280,160–280,544 |
| Four | FIFO | 35,776 | 174,896–175,280 | 279,552–279,680 |
| None | idle | 35,904–36,160 | 175,152–176,048 | 280,160–280,544 |
| None | FIFO | 35,776 | 174,896–175,280 | 279,552–279,680 |

Paired FIFO-minus-idle shifts use the midpoint of each Count
bracket. The SP completion shifts include both signs.

| Controllers | MI.SI Count | MI.SP Count | MI.SP−MI.SI Count | DMEM bytes at MI.SI |
| --- | ---: | ---: | ---: | ---: |
| Four | −155.5 to +38.5 | −154 to +262 | +1.5 to +277 | −2,168 to −512 |
| None | −67 to +0.5 | −132 to +224 | −132.5 to +291 | −1,712 to −560 |

The pinned Mupen64Plus v23 binary set ran the same ROM in the
packet harness with four neutral controllers. Launch AI_LEN was zero
with AI idle and `0x1f8` with the FIFO active. Both AI arms reached
the expected final payload and addresses. MI.SP preceded MI.SI.
The halted SP was already at the second descriptor's terminal cursor
at every fixed checkpoint and MI.SI. The signed deviation columns
subtract the corresponding four-controller hardware brackets.

| AI | Mupen MI.SI | SI deviation | Mupen MI.SP | SP deviation | SP−SI deviation |
| --- | ---: | ---: | ---: | ---: | ---: |
| idle | 57,435–57,523 | +208 to +497 | 2,967–3,136 | −70,958 to −70,355 | −71,297 to −70,700 |
| FIFO | 57,413–57,485 | +289 to +473 | 2,991–3,044 | −70,833 to −70,665 | −71,304 to −70,987 |

Mupen manifest SHA-256 `a92e1843a9af1ded5c3de3e2a88e9b77343243e8000b2d2f361a9c8559400881`.
Guest packet SHA-256 `09b9bff1c163b14edbb7539e89c9478d04fa1d4091818a8a167e296b1b4076be`.
Four-controller raw USB SHA-256 `83d2c7c0d991ecfd91e3a1d0bfdfaec79da2f4d83a17fa514af0101fb5400150`.
No-controller raw USB SHA-256 `5cae6b5367b39661a07df834f7014cf7d903e9bd7747f25acf17fdeca4db1291`.

The stock-game event order motivated this controlled fixture. The
b7-calibrated Mupen replay supplied two 17 ms SI approach holds at
q2619 and q2623. The physical boot and the default Mupen replay used
neither hold. The default replay preserved SP-before-SI ordering with
the same ROM, movie, save, upper buffer, sampled VI position and idle
DPC. All times below are launch-relative CP0 Count.

| Stock-game run | Audio list bytes | Launch AI_LEN | First normal SP | First SI callback | SP at SI callback |
| --- | ---: | ---: | ---: | ---: | --- |
| N64 | `0xA28` | `0x120` | +252,721 | +142,873 | Running, DMA busy |
| Mupen v23 default | `0xA58` | `0x128` | +15,173 | +130,356 | Halted |
| Mupen v23 with progressive DMEM | `0xA58` | `0x128` | +138,365 | +124,252 | Running, DMA busy |
| ares v15 default | `0xA58` | `0x120` | +187,890 | +125,168 | DMA busy |

The progressive-DMEM trial used the same no-hold ROM, movie, save and
StartGo snapshot as sealed Mupen. With the opt-in core change, the RSP's
`RD_LEN=0xFFFFFFFF` was admitted at +14,316 Count from an idle DMA state
as 256 rows of 4 KiB with `0xFF8` source skip. Progressive service was
sufficient to move the normal SP event after the busy SI sample. The
first normal SP was still −114,356 Count relative to N64, and the
launch list size and absolute DMA progress differed.

Default ares used no programmed approach holds or provisional paint
deadline. It reproduced SI-before-SP ordering and the N64 launch AI_LEN
with a different CPU-generated audio list. Ares used the lower buffer
at `0x1D0500`, with its first malformed command at offset `0xD8`. The
N64 used the upper buffer at `0x1D3700` with offset `0x1B8`. Both
observed the operand `0x03103F7D`. Ares issued the 256-row wrapping read
from `0x1D0F58` at +40,850 Count.

The game intervals reflect different input lists and cannot calibrate a
DMA rate. Matching AI_LEN alone leaves the audio task phase open. The
opening retrace differences recur in the title and menu timing work,
where their cause remains open. In both AI arms, test 1024 requires
BUSY and matching source/local progress inside the first RSP-issued
descriptor at MI.SI, followed by a separately acknowledged normal MI.SP
after the short successor drains. Its signed timing ranges come from
the standalone console captures.

Observer receipt SHA-256 values

- N64 `dc87da5d0200160d96420c6533d9beddcacbc3e3d29d007b3f30e312b48bcacd`
- Mupen v23 b7-calibrated `1d46b231ac97abfec56ff1d9643c72a4daf43e3ded3649ab9f3b295ba9eedaad`
- Mupen v23 default `fc0e448236affd03119f2ee633aebd132c69f4b346decf9e3905c9414a15600b`
- Mupen v23 with progressive DMEM `8642663e334d4dd024b531d2e9aa7f671089efb7cfb7ea6c25f33784651e7af8`
- ares v15 default `335920dead3e2c83920239252bb00c2c536c88016c13fb1d9c0c988d09162f6c`
  with build ID `7c46c4f4d7287bce9ec8e1be819fec120ec5a2fcdf08d2b500cc743aa856bae0`

## SP DMA progress at SI completion with prior RDP work

Test 1020 was integrated on top of `961dfb7` using the pinned
libdragon SDK. The source archive build used the CRC1 identifier.
ROM SHA-256 `2ca572bf3794ccca66eb118edc6adfff76a9ac7a1bfeffa2b3544cb73c538134`.

The same ROM cold-booted on the NTSC N64 with the Expansion Pak and
EverDrive-64 X7 after 5.024 seconds powered off
with four neutral controllers and 5.026 seconds
with no controllers. Both full batches and targeted reruns passed
1020. The four-pad run completed 572 rows with 198
exact matches, 140 timings in range, 231
observations and the expected breakpoint. The existing X7 boot-format
difference (139) and early controller-fixture timing (539) were its
only exceptions. The no-pad run had all 141 timings in range.
Each boot’s three corrected optical packets matched USB.

Each arm has six measurements per controller fixture, three during
the cold batch and three in its targeted rerun. Event brackets are
relative to SP release and include MI polling traffic. The RSP startup
loop gives the old list time to finish while the ordinary SI transaction
is underway. Both arms saw active first-descriptor progress at MI.SI
and a later BREAK at the terminal second-descriptor cursor. The raw
running SP PC varied on hardware. The halted BREAK PC, DMEM payload,
RDP payload and controller guards agreed.
[Test schedule](../si.md#sp-dma-progress-at-si-completion-with-prior-rdp-work)

| Controllers | Prior list | SI trigger | MI.DP | MI.SI | SP BREAK | First SP payload bytes at MI.SI |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Four neutral pads | Drained | 1,027–1,098 | — | 57,041–57,160 | 74,762–75,062 | 382,744–383,384 |
| Four neutral pads | Outstanding | 1,029–1,038 | 2,683–2,760 | 57,031–57,124 | 74,787–74,871 | 382,616–383,128 |
| No pads | Drained | 1,027–1,098 | — | 48,014–48,116 | 75,043–75,345 | 305,456–305,968 |
| No pads | Outstanding | 1,028–1,038 | 2,682–2,760 | 47,976–48,135 | 75,048–75,120 | 305,200–306,096 |

| Controllers | Outstanding minus drained SI latency, Count | Outstanding minus drained first SP payload, bytes |
| --- | ---: | ---: |
| Four neutral pads | −55.5 to +44.5 | −768 to +384 |
| No pads | −43.5 to +82.5 | −640 to +640 |

Selected Mupen v23 ran the same synthetic ROM with four full-width
neutral replies and passed the controller and payload controls.
In the outstanding arm DPC was already at terminal CURRENT with
STATUS `0x80` and MI.DP set at launch. It observed BREAK at
2,980–3,256 Count and SI at 57,428–57,544 Count.
Its SI snapshot had SP_STATUS `0x43` and SP_DRAM_ADDR
`0x245fe0`, the terminal second-descriptor address.

The separate game observer paired the exact diagnostic ROM
`7c7521c3feb32afb22f064eebc0896159bf3b1cc0777aae9cbdfe5acb8b55e96`.
On N64, old DP was delivered at +14,970 Count, SI at +154,546
with the first SP transfer in progress at `0x316780` and PC
`0x484`, and an
unregistered SP BREAK at +255,655. The v23 replay began with
DPC already drained and saw the second transfer's terminal address
`0x5355a0` and PC `0x334` at its earlier SI callback (+129,225).
Both endpoints
were poll 3906 on all four controllers. The stock BREAK instruction
and the sources of its device timing divergence remain open.
Receipt SHA-256 values are
`52b616a0008e904cbd3cf6c8b02db124b6996f9642e02e64f9c23dd402ed7e43`
(N64) and `5c110d521dd3989e668604e18d753ecb07fe2716cc2806032e94f8673468a09a`
(Mupen v23).

The four-pad and no-pad USB wire captures have SHA-256
`a1c47897c04c50c41788585a2e54323547701034d8ee9d6aa1ade42ac15807f6` and
`34080652f9c04501b48eea0acfa1ec9e28fe582aca725285ff88fe8da3e555f9`.
The v23 RAM export has SHA-256 `5d9ae04955cac637c7afb714ab1c96ce05cdc8e6b91c296a419b77276617760a`.

## SI destination visibility

Tests 545 and 546 were integrated on top of `5eec26e` using the
[pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `f21b3d7385a61df0edb3b62f0a5e627f04fdab87a71db62355101a4e216c08a7`.

### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted the
same ROM from volatile USB with the neutral four-pad fixture and
with all controller ports disconnected by the fixture. The
power-off intervals were 5.030 and 5.024 seconds.
Both SI rows passed at boot and on targeted USB reruns in each
configuration. The four-pad full batch completed 551 rows with
195 exact matches, 122 timings in range, 231 observations,
and the expected breakpoint. The documented X7 boot difference
occurred at ID 139. The port 2 INFO fixture was early at ID 539.

The uncached word was `0x8ba7dce1` on both sides of the trigger.
The first changed word was `0x00ffffff` with no wire request,
`0xff010401` with P1 present, and `0xff018401` with P1 absent.
All three changes were observed at SI_STATUS `0x159` with MI.SI clear.
The IRQ sample read SI_STATUS `0x1008` and MI.SI set. After ACK,
the word held and both pending flags cleared. All values include the
inherited sticky error bit. The cached first response word remained
`0x313a434c` in both P1 transactions. Invalidation exposed the neutral
response on the connected fixture. [Test schedule](../si.md#si-read-destination-visibility)

### Count brackets

The brackets include the guest's sampling traffic and use the Count
read immediately before the trigger as zero. The N64 ranges combine
cold and targeted samples. The first changed word preceded MI.SI by
the following bounded intervals in Count: no-wire 1,256–1,439, P1 present 1,281–1,400, P1 absent 1,284–1,428.

The signed midpoint difference is Mupen minus the N64 range
midpoint. The signed gap is the nearest-edge deviation for disjoint
brackets, or zero for overlapping brackets.

| Transaction | Event | N64 Count | Sealed v22 Count | Midpoint difference | Signed gap |
| --- | --- | ---: | ---: | ---: | ---: |
| no-wire | change | 29,644–29,820 | 29,681–29,696 | -43.5 | +0 |
| no-wire | MI.SI | 31,023–31,160 | 29,684–29,699 | -1,400 | -1,324 |
| P1 present | change | 41,925–42,113 | 42,356–42,371 | +344.5 | +243 |
| P1 present | MI.SI | 43,269–43,450 | 42,359–42,374 | -993 | -895 |
| P1 absent | change | 39,678–39,881 | — | — | — |
| P1 absent | MI.SI | 41,026–41,246 | — | — | — |

Sealed Mupen v22 used the same ROM and returned the same neutral P1
response in this comparison. It also retained the immediate sentinel.
Its first changed sample already had MI.SI set and SI idle in both
arms. On the connected transaction its KSEG0 alias had changed by
ACK. Its completed write cursor stayed at the starting address, while
the N64 advanced it by 56 bytes.

### Mupen v23 cache-storage candidate

The candidate ran the same Accu64 ROM and neutral fixture as v22.
Its connected P1 arm retained the cached command response word
`0x313a434c` through ACK and returned `0x00000000` after
invalidation. The sentinel and both visibility and MI.SI brackets
matched v22 exactly in both arms. The first changed sample still
had MI.SI set and SI idle, and the write DMA cursor still failed
to advance. Both rows returned `0x00002002` for those two checks.

The independent stock-game replay restored the physical backing-word
witness with unchanged trigger and callback times.
[Paired replay provenance](../si.md#si-read-destination-visibility)

### USB and optical verification

The four-pad cold report sent 46,978 bytes in 0.228 seconds.
USB round trips for IDs 24, 524, 545, and 546 completed with both
fixtures. Both raw USB reports passed verification. The four-pad
run's three corrected 640×480 optical packets matched its USB
reports. The no-controller capture produced blank video frames.

## Four-port controller timing

Controller timing checks were integrated on top of `30b1481` and built
with the [pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `539706d2ea79629b342b770bcd0e03763fe915a40054be7047aa3d49328eab77`.

### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.023-second power-off interval.
The standard capture used neutral Teensy replay on all four ports. All
390 rows completed with 187 exact matches, 122 timings in range, one
timing outside its range, 78 observations, and the expected breakpoint.
ID 139 recorded the usual EverDrive `VI_CONTROL = 0x00013002` difference.

The four-port INFO check (ID 539) caught the known fast port 2 timing
from the replay board. Its early brackets spanned 77,396–77,427
Count ticks, below the 77,570–77,826 reference. The same test recorded
an in-range bracket of 77,636–77,655 ticks. A separate cold boot with
only port 1 active passed all 123 timing checks, including all 15
controller timing rows. That control used the preceding integrated ROM
with SHA-256 `ec07b69004d9a39953355eec7dc0081043f6c69b19877680860df824fc9e18a4`.
[Controller timing bounds and fixture](../si.md#controller-detection-and-pif-replies)

The DIV.S issue checks (IDs 769 and 778) matched their existing
references after moving warmup into the assembly probe. The combined
ROM had exposed an instruction-cache conflict between the probe and
the caller used between warmup and measurement.

### USB and optical verification

The cold four-port report sent 31,409 bytes in 0.158 seconds. USB reruns
of IDs 24 and 524 returned complete batches. ID 24 measured 129 Count
within its 129–130 range, and ID 524 recorded all four controllers.
All three corrected 640×480 screenshots decoded and matched their
corresponding USB batches.

## Joybus state isolation and EEPROM first-miss reporting

Main `55c43ec` and candidate `38b87dd` ran on separate cold boots
of the original NTSC N64 with an Expansion Pak, direct SummerCart64
launch, four neutral Teensy controller ports, and the same isolated
4 Kbit EEPROM image. Both builds used libdragon `e356bf3f56f7` and
the default suite with an empty skip list.

| ROM | SHA-256 |
| --- | --- |
| Main | `034bed9f41cbb759a0c4c27d2967b5e907babbd86b5786803ca0d8314e6afcad` |
| Candidate | `e10246e398c1333a6366fa415ddf5175524a30756415d2e1a51f1dad4edaa71f` |

All 1,065 outcomes matched main by test ID in the cold startup batch,
the first warm `ALL`, and `SHUFFLE 3735928559`. Both candidate
`SHUFFLE 1` batches also matched the candidate's cold outcomes.
#525, #590 and #867 returned observations, and #1242 matched, in all
six candidate batches.

The second warm `ALL` returned `DIFFERENT 0x2` in #539. The
bitmap marks a port 2 INFO reply or presence mismatch. This
matches the [known P2 controller fixture symptom](rdp-texture.md#yuv4-loadtile-with-reversed-t).
The three subsequent full batches all passed #539. A separate cold
boot of the exact main ROM returned the same `DIFFERENT 0x2` once in
64 targeted `RUN 539` visits, at visit 28. The other 63 visits passed.
The strict repeatability comparison retains the failed second warm
batch. The isolated, pre-existing Teensy P2 fixture result did not
block qualification.

The final diagnostic replay ran #525, #867, #590 and #1242 in that
order. It switched the two SI isolation changes independently.

| Shared SI cleanup | #867 PIF preparation | #590 | #1242 |
| --- | --- | --- | --- |
| Previous | Previous | `DIFFERENT 0x68301` | `MATCH` |
| Updated | Previous | `OBSERVED` | `MATCH` |
| Previous | Updated | `OBSERVED` | `MATCH` |
| Updated | Updated | `OBSERVED` in both visits | `MATCH` in both visits |

The #590 failure word preserves the first STATUS request's `0x83`
receive header and indicates that the read-only retry recognized an
EEPROM. A separate arm finished with the configure upload and reproduced
`0xC0` in #1242. Both reads from `0xA4800008` then returned `1`.
With the saved packet uploaded last, both reads returned zero and the
original #1242 scoring held.

The validation archive under the candidate SHA-256 retains the ROMs,
full USB transcripts, strict per-ID comparisons, diagnostic source
patches, and host tests. The host suite ran 96 cases with three skips
and no failures.

### Startup SI reset and read-only EEPROM

Two independent direct SummerCart64 NTSC cold boots of ROM
`f88015812ecfbf40144c5e3c62dcf29f1d729e2f98786f2439b6503a1d8c9410`
passed 24 visits each for #557 and #558 and 144 visits for #589. The
original #544, #557, #558 and #589 holdouts also completed on both
boots. The original SI timing and observer bodies retain their linked
addresses and bytes. Each EEPROM run read the same 512 bytes before
and after the scoped exchanges.

On silicon the raw WR64B IRQ is roughly 2.3–2.4k Count after issue.
The earliest controller RD64B starts +326–632 Count after that IRQ
bracket. The following are pooled hardware RD64B issue-to-raw-IRQ
bounds from the IRQ-only visits, in Count.

| Nominal WR IRQ wait | One addressed controller | Four addressed controllers |
| ---: | ---: | ---: |
| 0 | 42,254–42,558 | 76,095–76,406 |
| 512 | 42,314–42,410 | 76,154–76,202 |
| 8,192 | 34,634–34,728 | 68,475–68,533 |
| 16,384 | 26,438–26,497 | 60,243–60,337 |
| 30,720 | 17,267–17,340 | 49,079–49,208 |
| 49,152 | 17,294–17,341 | 49,106–49,165 |

WR64B issue to RD64B IRQ stays near 45.2k and 79.1k Count through
the 16,384 wait. By the 30,720 wait, the RD64B service has reached
the measured plateau in both cases. The exact PIF handoff inside
the readiness interval remains unobserved. Each console boot also
saw ordered first/last burst publication on all 12 endpoint-observer
visits per controller case.

Under reference lock
`3e8c38e6c24d219c4fd788312096b5cf1017a7c1ad43977580eb2807c61a0388`,
ares reproduces the change with gap. For four controllers its first
IRQ-only read service is −1,580 to −1,413 Count from hardware and
its 30,720 arm is +266 to +490. Mupen64Plus is −74,105 to −73,759
and −46,907 to −46,713 at those two apertures. Its early and 8,192
read-service intervals overlap. Both native engines observe the
reply data and IRQ/ACK with zero observed first/last split visits.

The EEPROM table uses direct SC64 as the measured 4 Kbit backend.
It pools pacing arms and gives RD64B issue-to-raw-IRQ bounds.

| Nominal WR IRQ wait | Padded STATUS | Stock-shaped READ | READ with one leading FF |
| ---: | ---: | ---: | ---: |
| 0 | 30,251–30,529 | 39,362–39,494 | 39,662–39,753 |
| 8,192 | 22,468–22,584 | 31,466–31,561 | 31,754–31,857 |
| 30,720 | 17,710–17,821 | 27,218–27,324 | 26,978–27,084 |

The 12 ms software Count wait extends the READ ACK-to-next-WR
aperture from 3,316–3,530 to 563,515–563,614 Count on hardware.
At fixed shape and gap the paced-minus-unpaced WR-to-RD-IRQ
difference stays within −106 to +120 Count across both opcodes.
The save hash matches the EEPROM seed in both runs and both engines.

At zero nominal wait, selected Mupen64Plus is −319 to −145 Count
on stock-shaped READ service and −37,453 to −37,325 with the leading
FF. Its dedicated 4 Kbit READ timing path recognizes the header at
byte 4. The control that shifts the header to byte 5 uses its generic
SI timing. The selected ares service differences are −218 to −19 and
+68 to +225 for the same two shapes. The stock-shaped controls leave
the game's aggregate EEPROM load and scheduler residual unresolved.

The six cold SIS1 packets and exact emulator receipts with signed
per-arm comparisons are retained under
`Accu64Validation/runs/f88015812ecfbf40144c5e3c62dcf29f1d729e2f98786f2439b6503a1d8c9410/`.
The Mupen runner collects each raw packet before display setup
because the multi-command replay encounters a display allocation
failure after the first scoped result.

[Controller scope](../si.md#resetidentify-preparation-before-rd64b) ·
[EEPROM scope and decoder](../si.md#staged-read-only-4-kbit-eeprom-pairs)

### Late reset with an addressed absent port

Two direct SummerCart64 NTSC cold boots of scoped ROM
`9d1434f3a6adddc2094f99e2bab3543d2a9c0fce6a0490436bc02939b8455cfd`
passed all 28 #558 visits with P1–P3 responding and P4 absent.
The unmodified four-present scope passed 24 visits in a separate
cold boot. All 24 absent-P4 endpoint-observer visits saw an ordered
first/last publication split.

| Wait from WR64B IRQ | Absent P4 RD64B issue to raw MI.SI | Four present on the same build |
| ---: | ---: | ---: |
| 30,720 Count | 48,578–48,637 | 49,118–49,165 |
| 49,152 Count | 48,578–48,636 | 49,067–49,165 |

The signed absent-minus-present service interval at these two gaps
was −587 to −431 Count. Both consoles returned `FF0103FF` on every
pre-RD64B P4 header tap and `FF0183FF` in settled PIF and RDRAM.
The signed header-tap-minus-IRQ-only service intervals were −86
to +64 Count. The actual issue gap and direct read brackets are
retained separately.

Selected Mupen under lock
`385f2a4d9ab0de6157d21b81d69274ae0b02cc208afb9d26428f02835e525ff3`
was +1,861 to +1,956 Count late across the two waits and two
hardware boots. The detached timing split gives −24 to +71 Count
with unchanged final replies and before/after header values. Its
IRQ-only bounds through the 16,384 wait move by at most 1 Count.
Both native builds retain failure bit `0x20` for the endpoint
observer and show no first/last publication split.

The scoped ROMs, raw packets, signed comparisons and build receipts
are retained under
`Accu64Validation/runs/95057fa142f8edeabee746266625508cff7254835707e0d8a5508c077b54f0b3/`.

### CPU IRQ delivery for read-only EEPROM

Two independent 30-second-off direct SummerCart64 NTSC cold boots of
ROM `7a221c2344a4a213312cac785247112a151618ba902e0c4d25884d0235cadb8b`
passed all 240 delivery-scope visits each. The original #589 raw
SIS1 and default observations and the #586/#587 wait controls also
completed on both boots. The existing #589 timed routines retain
their linked addresses and bytes. Both 512-byte before/after
snapshots equal the isolated 4 Kbit seed. Cause and EPC authenticate
the SI-only handler and the resumed foreground on each delivery arm.

The deadline polling loop reached each SW launch gate within 0–2
Count. Actual RD64B opening relative to the closing WR64B stamp was
12,293–12,303 or 34,821–34,831 Count. A full warmup precedes the
WR64B gate. The initial scout only budgeted 512 Count for that work
and exposed a late gate, so its timings are retained separately.

The following short-gap READ observations pool both hardware boots
and both CPU loops. All intervals are in Count.

| Observation | Hardware | Mupen64Plus | ares |
| --- | ---: | ---: | ---: |
| WR64B issue to raw MI.SI | 2,294–2,410 | 2,348–2,355 | 2,367–2,394 |
| RD64B issue to raw MI.SI | 29,721–29,837 | 29,465–29,481 | 29,699–29,727 |
| RD64B fast vector entry to foreground | 21–25 | 19–24 | 21–25 |
| RD64B vector entry to foreground with ACK observer | 34–38 | 27–31 | 39–42 |
| RD64B ACK store to clear in the observer arm | 0–20 | 0–14 | 0–25 |

The last-negative to first-positive MI read bracket is 16 Count on
both consoles, 5–6 on Mupen64Plus, and 25–26 on ares. The hardware
first-instruction stamp follows the pre-ERET stamp by 2–3 Count.
The resumed foreground checkpoint follows by 3–7 more Count.
The raw IRQ and enabled entry arms come from separate transfers.
Their signed differences can overlap zero, so the data provide no
exact IRQ assertion-to-entry delay. The ACK store stamps bracket
CPU issue and the ACK observer separately bounds when MI.SI clears.
Cause.BD was set on 107 and 106 of the 384 enabled observations
per console boot, compared with 28 on ares and zero on Mupen64Plus.
The packet retains those EPC/BD pairs as phase observations.

For the short-gap READ hot loop, the paired native-minus-hardware
RD64B issue-to-entry residual is −344 to −259 Count on Mupen64Plus
and −117 to −33 on ares. The local entry-to-foreground residual is
−4 to +2 and −3 to +3, respectively. For the short-gap STATUS raw
RD64B arm, paired differences are −425 to −293 on Mupen64Plus and
+393 to +545 on ares. These early differences occur in the SI
transport aperture. The authored handler ends at a foreground
checkpoint. Blocked game-thread dispatch remains a separate interval.

The two native runs pass all 240 visits each. Their selected build IDs
are Mupen64Plus `f1a315189bc092172ad49b5f38aec41b90567efd6f66db687482b58e4fc6e910`
under lock `efd9be39a070c31b08378618f0babb5b096e963be5e94f91689be3a761ef4dcd`,
and ares `adc1ba3ce2ccc9c22afeb32b636d65d6af4251ac941b519a19219caffd248d0c`
under lock `3e8c38e6c24d219c4fd788312096b5cf1017a7c1ad43977580eb2807c61a0388`.
The capture relinks the command hooks and leaves the SI devices and
plugins unchanged. Exact linked identities and signed per-visit
intervals are in the Accu64Validation archive named by the ROM hash.

[Fixture and decoder](../si.md#cpu-interrupt-delivery-for-read-only-eeprom)

### EPR1 EEPROM STATUS and the next WR64B recovery

#4168 puts the next READ upload inside or beyond the roughly 3,856
Count interval from the preceding RD64B IRQ. The short-gap floor
persists after padded ready STATUS, unpadded ready STATUS, channel-5
STATUS with untouched bytes, and an ordinary EEPROM READ. With
SummerCart64 save emulation disabled it also persists when channel-4
STATUS returns the explicit `83` receive error. The final READ
then returns `88` and has a shorter download service. The channel-5
control replaces a parser pad with a channel skip, and independently
the EEPROM-disabled case keeps the exact channel-4 command.

Delaying the predecessor ACK by 768 Count at the same completion-to-WR
gap retains the floor. Moving the STATUS download from the early to
the settled aperture also retains it. An equal-dwell STATUS upload
without the download leaves ordinary next-WR service. These controls
locate the visible floor relative to RD64B completion before the ACK
for the measured packet family. Internal firmware readiness and
the next WR's acceptance or release remain unobserved.

The ROM requires the full realized Count bracket to lie in
3,760–4,010 Count for short-gap completion measured from the preceding
RD64B IRQ. For the later gaps and omitted download it requires
2,210–2,480 Count for WR64B issue to IRQ. The transition gap is bracketed
by the 1,408 and 1,536 Count programmed waits. The bounds include
the retained poll brackets and measured serial and refresh effects.
Both qualified EEPROM configurations retain the same floor verdict.
The separate final READ interval and the busy-reply case remain
observations. The earlier SC64 write receipts returned only ready
STATUS. This scope uses read-only packets.

## Steady RD64B streaming

Two independent NTSC direct SummerCart64 boots ran SST1 with
four neutral standard controllers. All 14 arms per boot
passed the 500-read loop and the independent state and
publication probes. The fixed scratch issue and P4 load PCs
are `0x8020f07c` and `0x8020f0d4`.

The table gives the mean Count between offers in the measured
500-read train, with one completed read before the timed
train. It uses both reciprocal visits on both boots.
Every mode retains the raw Count brackets.

| Addressed controllers | Console sticky | Console ACK | Selected ares sticky | Selected Mupen64Plus sticky |
| --- | ---: | ---: | ---: | ---: |
| No wire | 8,207.60–8,208.10 | 8,207.52–8,218.80 | 7,179.00 | 7,072.50 |
| P4 | 20,543.03–20,545.26 | 20,543.50–20,553.87 | 19,494.00 | 19,412.50 |
| Four | 57,551.01–57,556.04 | 57,551.02–57,556.18 | 56,454.00 | 56,432.50 |

The four-port sticky train took 28,775,498–28,778,016 Count
from the opening offer through the loop close. In the
same-mask reciprocal comparisons the selected ares build
was about 1,097–1,102 Count early per offer interval. The
no-wire discrepancy was already about 1,029 Count. The
last four-port sticky busy-clear bracket was 57,489–57,537
Count on console and 56,403–56,431 on ares. The quiet
loop averaged 28.79–28.83 Count on console and 28.50–28.51
on ares. Both selected engines under lock `3d012faa…`
completed every functional arm and the raw receipts identify
the exact loaded binaries. The selected Mupen64Plus
four-port sticky deficit is about 1,119–1,124 Count per offer.

In the separate four-port probes, the first BUSY samples
opened and closed between +20 and +53 Count. Fresh MI.SI
assertion in the ACK arm was bracketed at +57,335…+57,465.
The sticky arm keeps raw MI.SI high throughout the boundary
samples. With the guarded destination, first-beat
publication brackets span +56,012…+56,130 across the
sticky and ACK arms, and last-beat brackets span
+57,358…+57,474. The independent state probe's successor
offer is bracketed at +57,500…+57,557 in sticky and
+57,591…+57,600 in ACK. These are distinct observer visits
with their own CPU and SI read costs. The shorter native
interval is already visible at busy clear and with zero
addressed controllers.

### Sticky completion and turnaround

The retained four-port state visits measure the offer, the
last BUSY and first idle observations, and the next offer on
one Count axis. Raw MI.SI was already pending at the offer
and was also set in the idle sample and before the next offer.
The rows include both reciprocal visits on each boot.

| Interval in Count | Direct SC64 | Selected ares | Selected Mupen64Plus |
| --- | ---: | ---: | ---: |
| Offer to BUSY clear bracket, state visit | 57,323–57,458 | 56,358–56,449 | 56,407–56,437 |
| First idle sample aperture to next offer | 97–128 | 107–142 | 97–102 |
| Closing idle timestamp to next offer | 97–99 | 107–109 | 97–99 |
| Final offer to BUSY clear bracket, tight train | 57,489–57,537 | 56,403–56,431 | 56,417–56,425 |

The state visit reads SI_DRAM_ADDR, SI_STATUS and MI_INTR in
each sample, with one further device snapshot before the next
offer. Its post-idle interval measures that observer path. On
reciprocal matches the closing idle timestamp to next offer is
+8…+12 Count on ares and −2…+2 on Mupen. The tight stream
only polls SI_STATUS before consuming P4. Its final offer to
BUSY clear difference is −1,134…−1,058 Count on ares and
−1,120…−1,064 on Mupen. Both observers place the large deficit
before the first idle sample. Polling cadence remains an
independent variable.

The separate F7 passive stock ledger clocks BUSY clear at
56,384 Count, then P4 load, payload store, and next offer after
182, 84, and 107 Count respectively. Its 31 adjacent intervals
each total 56,757 Count. The older four-active packet instead
measures acknowledged repeat reads to MI.SI, with midpoints
of 56,527 Count on physical hardware, 56,412.75 on selected
ares, and 56,429.75 on selected Mupen. These comparisons use
their own endpoints and builds. The source receipts are
`ares-f7-si-ledger.json.gz` and `f7-si-four-active-current.json.gz`
under `sm64-research-archive/inputs/rdram-arbiter-2026-12-10`.

The exact cold, Default and warm packets, scoped and scored
ROMs, decoder, ELF and selected native receipts are in
`Accu64Validation/runs/e9c392b9123bdfbb6ddc87771f09081340c7f208f8025d7573d6ece9a9287570`.
[Fixture and decoder](../si.md#steady-rd64b-streaming)

## Repeated RD64B idle dwell

Both direct SummerCart64 cold boots of SST2 passed all 288
visits with NTSC, Expansion Pak, four neutral ports, and an
isolated 4 Kbit EEPROM seed. The prepared Joybus bytes and
final responses match across dwell and observer arms of each
addressed mask. An independent cold boot of the SST1 selector
on the same build passed all 14 streaming arms.

The table pools read ordinals 2, 3 and 16 and both reciprocal
visits on the two SST2 boots. Elapsed idle is from the preceding
idle STATUS close to the next offer. Offer-to-clear entries come
from the tight STATUS visits.

| Dwell arm | Measured idle, Count | Zero addressed offer to BUSY clear | Four addressed offer to BUSY clear |
| --- | ---: | ---: | ---: |
| Short | 61–97 | 8,104–8,201 | 57,428–57,543 |
| 512 | 520–522 | 7,652–7,733 | 56,981–57,078 |
| 1,024 | 1,031–1,034 | 7,141–7,237 | 56,485–56,568 |
| 2,048 | 2,056–2,058 | 6,644–6,728 | 55,989–56,037 |
| NTSC field | 781,257–781,260 | 6,629–6,759 | 55,975–56,104 |
| 1,024 with sixteen uncached result reads | 1,031–1,034 | 7,141–7,222 | 56,485–56,521 |

The first read after the acknowledged upload takes
30,528–30,955 Count with zero addressed ports and
79,400–79,505 Count with four. No preceding read or inter-read
dwell applies to that ordinal. The second, third, and
sixteenth reads share the dwell dependence. For four ports,
the previous idle to next clear spans 57,503–57,605 Count
across the short through 1,024 arms. At 2,048 the
corresponding interval increases to 58,046–58,093 Count.

The sixteen uncached reads take 290–321 Count, inside the
matched 1,024-Count gates. Reciprocal paired openings differ
by at most three Count. Among pairs with intersecting actual
idle brackets, the copy-minus-quiet tight BUSY contrast spans
−49…+32 Count for four addressed ports (6/12 pairs) and
−82…+80 for zero addressed ports (5/12). The separate
one-event observers preserve both edges. For example, in the
four-port quiet 1,024 arm the fresh MI.SI edge spans
56,484–56,575 Count and the final beat spans 56,466–56,557.
These brackets come from independent visits. The older
acknowledged repeated-read midpoint, 56,527 Count, lies
inside the 1,024-arm MI.SI interval. Its signed clock
receipts are retained separately from the SST2 apertures.

The selected native builds under lock `3d012faa…` both pass
all 288 guarded visits. Their four-port repeat BUSY brackets
stay at about 56,420 Count over the entire dwell sweep. The
console measurements support an idle-dependent component of
repeated-read service, including with zero addressed ports.

The scoped ROM SHA-256 is
`bdaa1778200ce0a8f3fc873dd406ed73dc48b6cdd5b5c5a8574789f54d961cce`.
The exact ROMs, raw console frames and matched signed
comparisons are in
`Accu64Validation/runs/8052293aca96889b5fea4a43bf5d513c0b2a1446c7955f66a0fd3174b4eb59e6`.
[Fixture and decoder](../si.md#repeated-rd64b-idle-dwell)

## Repeated RD64B with a short CPU copy

Both independent NTSC SummerCart64 direct cold boots passed
all 144 SST3 visits with an Expansion Pak and four neutral
controllers. The one-line issuer at `0x8020f2a0` and its
Count and SYNC instructions come from the same 704-byte
scratch image in every arm. The earlier 384-byte SST1 and
736-byte SST2 installed images are byte-identical to their
qualified controls.

Count ranges below pool the reciprocal cached dependent
visits and both cold boots. Age means the fifth offer
relative to the fourth read's first idle observation.
BUSY and raw MI.SI use separate visits. Each timing range
includes the last-negative and first-positive uncertainty.

| Addressed ports | Target age | Actual age, BUSY visits | Offer to BUSY clear | Offer to raw MI.SI |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 128 | 127–141 | 8,045–8,079 | 8,019–8,122 |
| 0 | 350 | 349–363 | 7,823–7,916 | 7,830–7,859 |
| 0 | 512 | 511–525 | 7,664–7,698 | 7,662–7,681 |
| 0 | 4,096 | 4,094–4,107 | 6,673–6,706 | 6,643–6,694 |
| 4 | 128 | 127–141 | 57,389–57,470 | 57,390–57,419 |
| 4 | 350 | 349–363 | 57,172–57,249 | 57,169–57,241 |
| 4 | 512 | 511–525 | 57,007–57,089 | 57,012–57,083 |
| 4 | 4,096 | 4,093–4,107 | 55,973–56,095 | 55,983–56,044 |

The 350-Count cached direct-BUSY visits span 57,546–57,602
Count from offer to offer with four ports, and 8,199–8,268
with zero. At the same gate, the aligned uncached LW takes
17 Count in the primary dependent visits. The posted SW
has a one-Count CPU issue bracket.

All four delayed-copy pairs per mask and observer intersect
at the actual reoffer. The change in LW opening is
+160…+218 Count with the bracket uncertainty included. The
delayed-minus-early direct BUSY contrast spans −78…+42
Count with four ports and −91…+94 with zero. The separate
raw MI contrasts are −61…+19 and −29…+71. The dependent
versus independent, register sham and row-placement ranges
also span zero at this resolution. The uncached issuer has a
wider offer bracket that includes its uncached post-store
fetch. Three of four four-port raw MI pairs intersect by
the observed-idle bracket, and all four intersect by the
wider completion-age bracket.

The pinned ares and Mupen captures completed all 144 visits
with intact data and IRQ guards. Both miss the scored
short-versus-rested recovery. At common four-port 350-Count
openings their signed direct-BUSY residuals are −844…−740
Count for ares and −834…−749 for Mupen. At the rested
opening they are +310…+460 and +320…+450, respectively.
These are signed interval differences against each matched
console visit. The archived decoder and summary retain
both observers and all unpooled visits.

The unconfigured ROM, scoped ROM, ELF, packets, exact
reference lock and handoff revision are in
`Accu64Validation/runs/a029e4665b605604903cf7d6bf0a8b46d3c950d3860275543ed919d20b424354`.
[Fixture and decoder](../si.md#repeated-rd64b-with-a-short-cpu-copy)

## RD64B contention with a dependent CPU load train

Two independent ROM-direct NTSC SummerCart64 boots qualified
[SBA1 #2517](../si.md#rd64b-contention-with-a-dependent-cpu-load-train)
with an Expansion Pak and the four-port neutral controller fixture.
Each boot passed all 276 timing visits and 18 publication and
state visits. The compact Default row passed, and the independent
USB-menu #997 control scored +27 Count within its existing band.

| SI destination physical address | Placement relative to the ring | Console full-train active minus dry (Count) |
| --- | --- | ---: |
| `0x206480` | Same 2 KiB page | −23…+62 |
| `0x246480` | Other page, same 1 MiB region | +32…+129 |
| `0x3b6480` | Other 1 MiB region | −22…+52 |

All 32 matched full-train placements gave a larger signed penalty
for the other page in the same region than for the same page.
The increase was +7…+144 Count, and +7…+79 among the 17
comparisons with matching ordered pre-offer RI BANK observations.
The same-region four-load contrasts were −1…0 at the early
control, +1…+48 in the interior and 0…+48 around the last
publication. The settled controls gave +1…+2. The measured
contention thus extends into the transfer interior. Individual
DRAM grants and the address-to-bank mapping remain open.

Independent first and last destination brackets span
+5,262…+5,366 and +6,628…+6,744 Count from the offer.
Each paired separation lies within +1,285…+1,430 Count.
The state visits retain progressive public cursor transitions and
terminal IRQ independently of the payload reads.

Both references preserved all functional witnesses on the
argument-1 ROM. Ares `8afdc5e2` had overlapping first and
last publication brackets and reached a first-bracket endpoint
at +7,205 Count. Mupen `c66f7b93` reached +5,740 at its
latest first-bracket endpoint. The first-publication score is
+5,000…+5,550 Count. Their same-region full-train contrasts
were −64…+48 and −18…+31, respectively.

| Raw packet | ROM SHA-256 | Packet SHA-256 |
| --- | --- | --- |
| N64 A | `8909183feff4054a35948632d9f757f701ce3375a816e653d8c8757710571e5a` | `ae5ebcefc9901235c6752ae1b32c44d8a3fd58671bba2074aa46bdcd7256e5e5` |
| N64 B | `c71599de367ed18d57d0643d179ae3ce3458c7ab9083f5576788e4780ac1b3b1` | `6ff057e81b7e5f219ffcc23cad1d4d754bf8301b4561ad2b2280f0a8a925e33d` |
| Ares | Same as N64 A | `02592f58925aa98d2f0197e34c6161c70a6b6977d555707b8d2276441941c8be` |
| Mupen | Same as N64 A | `a11af79aeb7e1e012ea2839c55813d8f54496478b3b1d3ccc7cb11987db6f3fa` |

The decoder, raw traces, reference receipts and exact request
`5a14aaa0a693479a6a35fc2d51e495a8ea60b8d4cba5232e22d33094dc8e8e02`
are retained under
`Accu64Validation/runs/8909183feff4054a35948632d9f757f701ce3375a816e653d8c8757710571e5a/`.

## SWW1 SI WR64B source read window

[SWW1](../si.md#wr64b-source-read-window) brackets the
WR64B source reads with two ignored PIF tags and one timed
uncached store at a time. Legacy #559 and #2517 menu holdouts
passed on the candidate ROM.

Both direct SummerCart64 cold boots passed all 128 visits of
#2523, profiles 1 and 2. Compact Default passed in
60.703 ms from USB dispatch to test end.
Original-console IRQ brackets span 2302…2417 Count relative to the
WR64B issue brackets. The source stays at physical `0x20ebb0`,
with warmed runner `0x801c8000` and issue PCs `0x801c8094` and
`0x801c817c`.

The table gives the observed CPU marker issue intervals in Count.
The edge columns enclose the last replacement and first original
outcomes in each reciprocal order. They bracket the sensitivity to
a posted CPU store. The last replacement and first original brackets
can overlap across visits near the late transition. The middle cut makes the two hardware
outcomes separately repeatable while the SI transfer is active.

| Capture | Word 1 last replacement | Word 1 first original | Word 14 last replacement | Word 14 first original | Word 1 / word 14 at +530 Count |
| --- | ---: | ---: | ---: | ---: | --- |
| Original N64, profile 1 | -9…-5 | 16…19 | 2000…2035 | 2032…2067 | old / new |
| Original N64, profile 2 | -9…-5 | 15…19 | 2032…2066 | 2063…2192 | old / new |
| Original N64, d0ba76f5 fixture build | -9…-5 | 15…19 | 2031…2035 | 2063…2066 | old / new |
| Mupen64Plus 541a672a, d0ba76f5 fixture build | -9…-5 | 16…19 | -9…-5 | 16…19 | old / old |
| Ares f362b5e5, d0ba76f5 fixture build | 2315…2319 | 2517…2521 | 2315…2319 | 2517…2521 | new / new |
| Ares f362b5e5, branch scope ROM | 2315…2319 | 2517…2521 | 2315…2319 | 2517…2521 | new / new |

The two original-console source locations remain sensitive to stores
in different intervals. The split is consistent with paced source
reads. The ROM observes PIF RAM after the raw IRQ and ACK, so
individual RDRAM grants and their ordering within either group
remain open.

Both pinned emulators ran the same d0ba76f5 build with SWW1 added.
Mupen64Plus gives the original tag at both locations at the middle
cut, as expected for the launch snapshot in the archived model.
Ares gives the replacement at both, as expected for the completion
snapshot. The exact branch ROM gives the same Ares result. The
pinned Mupen64Plus build enters `_exit` before publishing a mailbox
on both the current SWW1 ROM and the current #2517 control. Its
original d0ba76f5 #2517 control publishes a mailbox. The older
comparison build retains the same SWW1 source and instruction PCs.

The sealed d0ba76f5 Default records show #559 passing on the
original console and both emulator candidates. #2517 checks RD64B
in that baseline. SWW1 measures the opposite transfer direction.

The scope ROM SHA-256 is
`f221e04096de3289c0c39f213adc99785cde41fb3fd36dbd773dd9384f4bf198`.
Profile 2 uses
`011f1ddf44439bccd01c8e3bfe944d18a4099b021578814ffc2553ffb3dea847`.
The d0ba76f5 comparison ROM uses
`c6a0d3820ac5a4be1560d97bdbbab4690f86eccd1441d1de906c79640dc9fbc6`.
The request SHA-256 is
`00dddffa982e0d5138f85da01afa6463426c70e25bf8ca9c499c3c760e041cbf`.
The ROMs, raw packets, sealed exports and build pins are retained
under `Accu64Validation/runs/f221e04096de3289c0c39f213adc99785cde41fb3fd36dbd773dd9384f4bf198/`.

## SFO1 idle refill dependency and dirty-victim drain

Two independent NTSC direct SummerCart64 boots of #2871/1 and /2
and a reordered warm dispatch agree on all 504 visits each.
All 234 signed contrasts per dispatch share their RI-relative
opening bracket at the same guarded DPC-relative CPU phase.
The first cut is one CPU clock longer with the dependent OR in
every phase and cache treatment. Dependent and independent dirty
totals are both 121, 121 and 122 CPU clocks through the +22 gap,
indexed by the opening phase modulo three. At +23, the dependent
totals are 1, 2 and 1 CPU clocks longer. Later contrasts follow
the phase of the resumed second request. Normalized for programmed
spacing, the settled dirty second interval is 48–49 CPU clocks,
and the clean second interval is 38–39. The outgoing writeback
grant remains unobserved.

The Default row retains all 270 original SSF1 cuts and their
cache and backing witnesses. The new 90-visit compact path is
also replayed separately and agrees with the corresponding full
sweep samples. Complete warm Default dispatch took 137.386 ms
before the holdouts and 119.816 ms after. The SI ownership,
posted-write and idle-register controls (#559, #1266 and #2529)
passed, as did the #1010–1017 Default and four scoped reuse cases.

The exact scoped ROMs and raw packets are under
`Accu64Validation/runs/dirty-lw-consumer-overlap-827f24d9002f/`.
Addressed request SHA-256
`827f24d9002f79108e41281ae37c312c8c931cfa271b2fcbc5e9c160b52b256f`.

## SFE1 CPU fetch during a direct PIF data write

Two independent NTSC direct SummerCart64 boots passed all 108 SFE1
visits on #2871/3, including the existing 90 compact SFO1 visits.
Every resolved CPU-clock interval matched across the boots. DMEM
and IMEM took 301–303 clocks for the eight-instruction call and
1,261–1,263 for the 40-instruction call, yielding 30 clocks per
extra instruction. The warmed cached control took 13 and 45
clocks. All paired posted-minus-idle intervals were zero.

The four-read SI_STATUS train added 84 CPU clocks over the
eight-ADDIU control in DMEM and IMEM, and 88–89 in cached RDRAM.
The posted-minus-idle train contrast was zero at every phase.
The timing includes each dependent OR and its instruction fetch.

All posted arms opened at +76–79 Count from the write slot and
read `0xb83` before and `0xb93` after their timed bodies. The
completion brackets were 43 Count wide and fell within
+829–975 Count across the two boots. The offer-to-open bracket
and common RI-relative opening are separate from completion.

Warm Default passed before and after the holdouts. The full warm
scope matched the same 108 intervals with the inherited SI_ERROR
bit set. The warm holdouts covered #1491, #559, #1266, #2529
and both reciprocal SFO1 sweeps.

The addressed request SHA-256 is
`0fdf4cb879c6e0dfacb915670add4624367f03bc8df18b761183464735b73a89`.
The scope ROM SHA-256 is
`dd772cc77f14784219d9276b164ff2a767ea0787807930855554fc7991540371`.
The ROMs, packets and scoped verification are under
`Accu64Validation/runs/si-serial-busy-sp-fetch-0fdf4cb879c6/`.

### Phase-matched absolute grading

On the follow-up ROM, two cold direct SC64 boots and the warm
#2871/3 replay agreed with the preceding qualification on all 108
absolute intervals. Both warm Default orders passed their 36 SFE1
visits and exported the two opening phases in the SSF1 suffix.
The compact and full scopes share their DPC-relative phase gate.
The two compact cohorts intersect at 275–303 Count after the RI
BANK edge. Warm Default completed in 166.815 and 147.000 ms.
The previous #1491, #559, #1266, #2529 and reciprocal SFO1
holdouts passed.

The earlier Mupen mreg packet matched 52 of 108 absolute intervals,
including all 36 cached intervals. Its SP four-read increment was
46–48 CPU clocks. The earlier ares afetch packet matched 46 of 108
intervals and had an 80-clock SP increment. The original console
matched 84 in both SP mappings at all six phases. Completion remains
a separate raw SI and MI witness.

The addressed request SHA-256 is
`fb1955091bf3c4070765340087bfadf566cb22a2742a21562b01859c50f7862b`.
The scope ROM SHA-256 is
`59ae4f940933d7873008d56c5cfe2f04227f2698a201d286368061b0c95af571`.
The captures, phase comparison and ROMs are under
`Accu64Validation/runs/si-serial-fetch-absolute-fb1955091bf3/`.

## SI_STATUS consumer timing and posted-word retirement

Two independent direct NTSC SummerCart64 cold boots and a warm
#2871/3 dispatch passed 228 SPT1 rows each, as well as the earlier
SFO1 and SFE1 scopes. The DPC-relative opening uses all six phases
and the reciprocal visits grade the same arms in both orders.
Original SP IMEM, SI state and the PIF packet were restored.
The warm #2871 Default runs before and after the scope took
181.736 and 145.201 ms from guest begin to end. The #1491, #559,
#1266, #2529, #2871/1 and #2871/2 holdouts passed.

| Placement | Twelve-slot integer control | Independent four reads | Immediate consumer | One intervening slot |
| --- | ---: | ---: | ---: | ---: |
| Halted IMEM | 422 / 421 / 423 | 506 / 505 / 507 | 506 / 505 / 507 | 506 / 505 / 507 |
| Warm cached RAM | 17 / 17 / 17 | 101 / 102 / 101 | 107 / 107 / 106 | 101 / 102 / 101 |

The entries are CPU clocks at opening phase modulo three. The
idle and posted counterparts agree exactly. Removing immediate
dependence leaves the 84-clock increment intact in IMEM. Cached
RAM shows five or six extra clocks over the four-read independent
control, all removed by the intervening slot. This measures the
consumer cost exposed to the timed sequence.

| Guard history and poll opening | First idle poll | First idle bracket close (Count from store) | MI.SI witness close (Count from store) |
| --- | ---: | ---: | ---: |
| Settled | 11 | 1,014–1,018 | 1,038–1,043 |
| Recent read, earlier | 14 | 1,201–1,206 | 1,226–1,230 |
| Recent read, later | 13 | 1,202–1,206 | 1,227–1,230 |

An initial warm recent-read visit and a cold +24-Count adjustment
each took an extra poll. The closest passing cold +24 control
had the same guard-relative offer, accepted SW and opening
stamps. The first observed difference was the raw SI_STATUS at
poll 13, at the same poll aperture. The final early and late
controls place their poll trains 72 Count apart. One poll takes
141 CPU clocks. The final captures consistently reached the
same first-idle aperture at polls 14 and 13 respectively,
and MI.SI was asserted at the separately bracketed read.

One early scout waited for rising BANK to recur and missed its
scheduled long-history store by a cadence slot. The final scope
checks either BANK transition around the projected opportunity.
When the visible bit holds through the window, it retains the
original bracket and projects two line periods. It confirms the
refresh state at the upcoming store opportunity and after the
measured sequence. The store still uses the guard read's phase.

The archived atim and mtim source revisions were rebuilt locally.
Their executable or bundle hashes differ from the supplied
artifacts. Both reproduced the earlier SFE1 raw packet byte for
byte. On SPT1, the ares rebuild adds 80 IMEM clocks for each
four-read arm. The Mupen rebuild adds 84–85 for the independent
and separated arms and 89–90 for the immediate consumer.
Both replay the cached controls exactly. Ares first observed
idle in the settled arm at +1766…+1768 Count and Mupen at
+2418…+2421. Their later retirement extends past the qualified
refresh window. Both fail its guest check and retain the full
raw train and poll records.

The `si-serial-sp-poll-turn-917b5b9d2c33` archive retains the
scoped ROMs, matched failed captures, final receipts and native
comparisons.
[Fixture and decoder](../si.md#si_status-consumer-timing-and-posted-word-retirement)

## SDT1 DPC and MI reads after a posted PIF write

Original-console #559 selectors `0x1e8` and `0x1ec` each passed 528
settled visits in reciprocal order on direct-SC64 NTSC Expansion
Pak boots. Both cover both Count halves and all three CPU/RCP residues.
The dependent PIF guard and warmed Count gate bound the worker
opening independently of the later register value. SI_STATUS and
MI.SI are separate observations after the worker returns. A terminal
poll records the last nonterminal observation and the first idle
and interrupt observation.

At the same IMEM slots, DPC_STATUS and DPC_CLOCK each add 21 CPU
clocks relative to the register copy. MI_VERSION adds 12. A pending
PIF write leaves those increments unchanged. The post adds three
clocks before the probe, and the return retains those three clocks
through the dependent copy and SP redirect. The following DMEM store
adds three clocks with each treatment. The pre-drained and idle paths
agree. The cached immediate read has additional posted-write costs of
3/4/3 for either DPC register and 6/8/6 for MI_VERSION across the
three opening residues. Those costs disappear at the next sampled
separation. The early post remains busy after the cached read and
its successor have returned.

Forward visit 32 and visits 323, 325 and 327 share an IMEM pre-store
stamp of +743 to +744 CPU clocks from the guard. The short copy arm
observes SI busy at +529 to +541 Count. The three longer arms preserve
the same guard placement and observe SI busy again after their
dependent results, DMEM stores and redirects. The reciprocal controls
are visits 495, 204, 202 and 200. The exact SI interrupt edge remains
between taps. At the 55-slot IMEM cut, some status samples still see
busy and their later MI samples already see the interrupt. The later
idle sample does not change the measured register service.

The last-nonterminal and first-terminal taps from the early IMEM
arms span 956–1027 and 1003–1074 Count respectively from the first
worker stamp. The corresponding cached observations span 1000–1072
and 1047–1119 Count. These are observed envelopes across visits and
placements. The tested CPU timings and the status sampled after
return distinguish the uncached read service from waiting for the
whole serial operation. The internal store strobe remains unresolved.

The ROM scorer replay accepts both captures. Each 528-visit order
rejects a corrupted dependent value or guard half in all visits,
a ten-clock reduction in register service in 396 cases, removal of
the immediate cached delivery interval in 18, a displaced IMEM
successor in 264, and an early false-idle observation in 48.

Both pinned phase-61 native engines reproduce the isolated IMEM
register increments. The ares build charges a two-clock IMEM post
prefix and differs in the immediate cached reads. Its timing grade
fails in 106 visits. The Mupen build preserves the three-clock IMEM prefix and
cached DPC increments. It charges 3/4/2 clocks for the immediate
cached MI_VERSION interaction and fails the six corresponding visits.
The game trace's 44-clock loop-entry discrepancy remains open.

Compact #559 finished with `TIMING_MATCH` in 252.094 ms over USB.
The idle #559 `0x1c` and #2871 profile `3` holdouts passed. The
source, exact ROMs, raw packets and verdict replays are archived in
`Accu64Validation/runs/sp-serial-posted-dpc-turn-24d267e970fe-scoped`.

## Fixed-slot first and successive SI_STATUS returns

On-demand #4017 SIQ1 passed all 324 visits on each of two direct NTSC
SummerCart64 cold boots. Each boot sweeps the same six DPC openings in
reciprocal order. At every phase and issuer the measured BANK-age
brackets intersect across the visit orders. The KSEG1 alias runs in
the primed instruction row at physical `1a8800`. The Count triplets
give exact CPU clocks, and the idle SI_STATUS, MI interrupt word,
PIF packet and halted SP state remain stable throughout each run.
[Fixture and decoder](../si.md#fixed-slot-first-and-successive-si_status-returns)

The sham and the successive differences below use CPU clocks. The
sham tuples are in order of opening phase modulo three.

| Issuer | Sham | 0 to 1 read | 1 to 2 reads | 2 to 4 reads |
| --- | ---: | ---: | ---: | ---: |
| Warm KSEG0 | 17 / 17 / 17 | +21 / +22 / +21 | +21 | +42 |
| Halted IMEM | 422 / 421 / 423 | +21 | +21 | +42 |
| Primed KSEG1 | 465 / 467 / 466 | +24 | +24 | +48 |

Moving the sole read from the first to the last slot changes none of
the measured totals. In the cached phase 2 arm, moving the divide
ahead of the unchanged SI slot shifts that slot by 68 CPU clocks and
raises its read increment from 21 to 22 clocks. The scout's issue
witnesses measured whole multiples of three for the corresponding
IMEM and KSEG1 moves, so those perturbations were omitted from the
scored matrix. The independent PI register read adds 22 / 21 / 21
clocks in KSEG0, 21 in IMEM and 24 in KSEG1.

Both pinned engines from phase479 fail the scored ROM with every
functional witness intact. Their IMEM one-read arms are one clock
longer than hardware at every phase, and their successive IMEM
increments match hardware. Their uncached RDRAM SI increments are
three clocks short per read with the same integer control totals.
The stored phase476 comparison reproduces with its original
SPT1 and SFE1 evidence and verified ROM hashes.

The independent #2871/3 holdout passed its 108 SFE1, 228 SPT1
and 896 SSA1 visits. All 228 SPT1 timing and poll-count tuples
agree with the archived physical control. The #2871 Default
holdout passed with its 36 SFE1 visits in 148.435 ms of guest
time. Host checks ran 478 tests with 42 optional skips.

The scoped ROMs, native and console packets, and original-ROM
holdouts are preserved under
`Accu64Validation/runs/si-serial-first-return-phase-4b32c7c72116-scoped/`.

## Single-shot SI_STATUS and MI.SI apertures

SSA1 uses the original SPT1 guard and PIF store at `0x801a81f8`.
The warm cached and halted IMEM bodies run at `0x801a8800`
and `0xa4001200` respectively. Each visit samples a single
register and brackets its dependent use. Count triplets retain
the exact caller phase. The RI opportunity is checked on either
side of each aperture with VI stopped.

Both cold direct SummerCart64 boots pass all 832 visits and the
earlier 90 SFO1, 108 SFE1 and 228 SPT1 visits.

| CPU placement | SI_STATUS | MI_INTR |
| --- | ---: | ---: |
| Cached RDRAM | 31 / 32 / 31 | 21 / 21 / 20 |
| Halted IMEM | 204 / 203 / 202 | 195 / 194 / 193 |

These are CPU clocks for the complete call and return at DPC
opening phase modulo three. The grade uses exact durations for
the posted and idle-sham paths. It checks the stable sides of
the device boundary independently. The middle retains the raw
SI_STATUS and MI_INTR values.

| Guard history | Reader | Cached first positive opening | IMEM first positive opening |
| --- | --- | ---: | ---: |
| Settled | SI_STATUS idle | 875 | 875 |
| Settled | MI.SI pending | 878–879 | 879–880 |
| Recent | SI_STATUS idle | 1067 | 1067 |
| Recent | MI.SI pending | 1070–1071 | 1071–1072 |

The table uses the inner pre-load Count minus the post-store stamp.
The first positive openings shift by 192 Count between the two
guard histories in both mappings. In the settled history the
first idle SI_STATUS sample closes at +888–889 Count in cached
code and +931–932 in IMEM. At the same realized opening, some
independent visits still return different states. The cold
packets include four pairs with busy SI_STATUS and pending MI.SI
in IMEM. The brackets constrain the response without imposing a
single transition time on these visits.

The archived ares aguard and Mupen mguard builds both complete
all 832 visits of this ROM. Their SFE1 and SPT1 grades pass.
They both match all cached durations and the IMEM SI_STATUS
durations. For the 208 IMEM MI_INTR visits, ares is eight CPU
clocks late at every matched phase and Mupen is two early.
Both are inside the broad early and late device boundary grades.

The addressed request SHA-256 is
`fefa6a0c9bf692cb1eb447f3cddd5df8102e64ff86bc34bc49f161719159e575`.
The scope ROM SHA-256 is
`97eb2058fca0ac1624362e2284801e8960606f19909e68c59eabf717734bde13`.
The capture archive is
`Accu64Validation/runs/si-sample-aperture-fefa6a0c9bf6/`.
[Fixture and decoder](../si.md#single-shot-si_status-and-misi-apertures)


### SSL1 direct PIF write and local MI sample

Reciprocal #2871/4 and /5 boots on the original TAS-Mini console
passed all 1,296 visits each. The control covers the 96 realized
CPU clocks in one store-issue period. The independent idle
brackets are 28–29 Count wide. Each admits one completion slot
on the established half-period grid. The forward slots 148,
149 and 150 occurred 49, 45 and 2 times. The reverse counts
were 50, 44 and 2.

All 2,592 rows check the exact call interval and dependent value.
The independent state checks cover 213 and 215 definite early
reads, 62 and 61 definite late reads, and 96 sham controls in
each direction. The other 925 and 924 state observations retain
their raw apertures. At IMEM gate 1828 the original console
returned MI.SI pending in both orders. Its same-visit SI
witnesses bound the transition without resolving a single
serial slot for that sample.

The replay rejected a stale MI result in all 30 certified late
MI reads per order. It also rejected premature MI in 56 and
61 samples, a shifted store or reader gate, and a one-clock
return change at every visit. The legacy #2871/3 scope
returned all 896 SSA1 and 228 SPT1 visits clean. The compact
row returned TIMING_MATCH at 184.233 ms.

The addressed request SHA-256 is
`d9988d8ee51abc068f28aef8556c962b9bcbc660c9621992b7aefd6730fd21bc`.
[Console ROMs, packets and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/si-direct-post-late-mi-sample-d9988d8ee51a-scoped/README.md>)

## WRR1 local SI return phase

The #559 phase sweep shifts the WR64B offer by up to two CPU clocks
from the same PIF return. A 25-clock no-store SI_STATUS return in
one of three residues identifies the local SI phase. The other two
residues return in 24 clocks. Clock-only visits keep the register
load's opening independent of its return. Both quiet BANK polarities,
both original serial ages and reciprocal visit order are retained.
Both direct NTSC boots passed all 816 visits and qualified four
groups for each of the three fine phases. The warm original
selectors `0x58` and `0x5c` also passed all 816 visits each. The
eight-visit warm `0x60` returned an unqualified fine phase because
both sham reads took 24 CPU clocks. Its shared checks passed.

| Slow sham gap modulo three | Active minus sham at +1/+4/+7/+10/+13 | First `0x661` | First `0x671` |
| --- | --- | ---: | ---: |
| 0 | 9 / 6 / 3 / 3 / 3 | +30 | +32 |
| 1 | 7 / 4 / 3 / 4 / 1 | +30 | +31 |
| 2 | 9 / 6 / 3 / 3 / 3 | +31 | +32 |

All times are CPU clocks from the matched WR64B offer slot or
signed differences against its no-store control. The newly observed
residue zero reproduces the archived Mupen candidate's two adjacent
`0x661` replies. Its zero excess at +10 and +13 still differs from
the console's three-clock penalty. Regrading the exact older raw
packets flags 36 latency rows per order, including the +13 cursor
read, while all four original console comparison packets match.
The late latch changes with offer shift even at the same sham
phase. Residue zero reaches `0x681` at +33 with a one-clock shift
and still returns `0x671` at +37 with a two-clock shift. Residue
one reaches `0x681` at +33 with a one-clock shift and at +34
with zero shift. The version 3 packet keeps late transitions
without established bands separate from the exact early checks.
The +148 cut returns `0x691`.

Warm Default and its reordered control passed in 196.546 and
167.051 ms. The SOW1 scheduling repair kept the settled offer
ages within +194…281 Count cold and +189…282 Count across both
warm passes, inside the existing +128…384 Count acceptance window.

The addressed request SHA-256 is
`432118ee8651c0051fa821a6c5c03c0f2f2fd3001250dee1264725a57cb5b5f2`.
The capture archive is
`Accu64Validation/runs/si-wr64-return-phase-grade-432118ee8651/`.
[Fixture and decoder](../si.md#first-dependent-si-return-after-wr64b)

### PPC1 padding and pointer carry

Paired direct NTSC SummerCart64 boots of #559 `0xd4` passed all
64 visits. The warm compact `0xd0` and full `0xd4` selections
passed 28 and 64 visits, respectively. The source was
`0x20eba0`, with the WR64B at `0x8020f0bc` and the dependent
probe LW at `0x8020f1d4`. The exact launch and the completion
observation are retained separately from the LW opening and close.

The early direct read closed at an observed lower edge of about
4,509 Count from WR64B for command 0 at either padding length.
For command 1, the corresponding edge with zero padding was
8,301 Count. The low edge advances by about 528 Count per padding
byte and adds about 336 more at 8, 16, and 24 bytes. The 23–25
visits exercise the same prediction at a third boundary. Individual
paired differences retain the serial-slot variation. The command-0
controls and settled loads stay flat across the padding lengths.

The unchanged sealed ares `aa45a0b2` and Mupen `2b1aa27e`
each complete all 64 visits with exact packet data and IRQ checks.
Both return the early LW at 3,885 Count from the WR64B
regardless of command or padding. Their 32 early visits miss
the lower timing check. Both pass all settled visits.

The dedicated parser scopes use `0xd0` and `0xd4` on the
existing #559 row. The standalone catalog entry exceeded the
resident startup window. The sampler and its data reside in
the SI overlay. The request SHA-256 is
`b08340cc034429a588bd0d6dc8df7e1bfbabf12c8b695e7bfa9815f0c81c11e7`.

The parser build exposed a WRF1 compact observer that could
refill instructions between its post-ACK BANK reads. The
matched failure had a 117- or 144-Count bracket at row 13,
before the preloaded polling loop restored the bracket to 48
Count at that row. The 96-Count guard stays in place.

A separate PXR1 Default dispatch measured raw MI.SI at
+1,546–1,582 Count on the reverse half-phase +600-Count direct
write, above the then-applicable +1,536 Count upper edge.
Controlled runs reproduced the two-word delay without PPC1 by
moving the background PIF execution phase. The PXR1 v3 and PXS1
repair on main accounts for interrupt eligibility and keeps
the established limits. The original failure packet and the
PPC1 integration controls are preserved in the repair evidence.
[Repair and original-console qualification](#pxr1-v3-and-pxs1-interrupt-admission)
The scoped archive is
`Accu64Validation/runs/si-pif-parser-nibble-carry-b08340cc0344-scoped/`.
[Fixture and decoder](../si.md#pif-parser-padding-carries)

#### PPC1 guard-relative early edge

Two direct NTSC boots exercised 2,048 immediate visits. The WR
opening stepped one CPU clock at a time from 144 clocks earlier
to 111 clocks later than the normal opening, in both orders. The
four profiles were transport only and parser pads 0, 7 and 8.
The scout preserved the WR and LW PCs and used the same guard
and completion observer. Every close was on the predicted
guard-relative slot or one or two words later.

A separate sweep delayed WR in whole-word steps. At +672 CPU
clocks all eight closes were still on the guard-relative slot.
At +864 every close moved one or two words later, and at +1,152
all eight moved four words later. This separates the early
plateau from the write-limited part of the aperture. The
production opening checks the first pre-WR Count tap at +192
clocks after the guard tap, placing the store at +199. The
score allows three clocks of dependent-observer skew at the
first slot and admits later slots.

The tightened scorer passes cold `0xd4` and warm `0xd0` and
`0xd4` on original hardware. Both warm #559 Default holdouts
pass. Replaying the pinned timing packets through the guest
score rejects all 32 immediate visits from ares `944773e7`
at one word early and accepts the corrected ares `c58d0b77`
and trial Mupen `2c26abdf` packets. All settled visits still pass.
The scoped archive is
`Accu64Validation/runs/si-pif-parser-early-edge-ecc6061cbf20-scoped/`.

## PFR1 PIF load return from halted SP memory

`RUN 559 164` and `RUN 559 168` run 288 post-boot visits in opposite
orders. The one-line CPU worker executes at `0x8020f380` in warm
cached RDRAM, `0xa4000200` in halted SP DMEM, or `0xa4001200` in
halted SP IMEM. Each location crosses an adjacent dependent or
independent ALU instruction, zero through three extra independent
instructions, six CPU/RCP opening phases, and a matched register-only
replacement for the ordinary `LW` from `0xbfc007c8`. The test uses
the original data word and keeps SI idle. It restores both SP memory
lines after the sweep and checks the original PIF words.

The copied caller keeps the serial reference, the realized opening,
the worker entry and the closing Count samples in registers through
return. Three Count reads with three CPU clocks between each pair
resolve the opening and closing halves. The shared DPC sampler
establishes CPU/RCP phase before the cache preparation. The caller
warms the nonsequential return at `0x8020f180` and records its valid
I-cache tag before and after. The cached worker line is also explicitly
warmed. The branch delay instruction and return target are fixed
across placements. The processor manual describes the load interlock,
Count and uncached accesses in §§4.6.5, 6.3.3 and 12.5.4.
[VR4300 user manual](https://hack64.net/docs/VR43XX.pdf)

After warming, the fixture brackets a rising RI BANK edge with all
clients idle, allows a 128-Count settle, then anchors on the warm
PIF read. It keeps the 8,256-Count reference-to-opening dwell
plus the small CPU/RCP phase adjustment. The resulting aperture
starts after the third subsequent line refresh and closes before
the fourth in the stopped NTSC geometry.

The in-ROM active grades use the measured opening age from the
first warm dependent-use reference tap. They check the following
reference-to-close residues modulo 96 CPU clocks, with `n` denoting
the number of added instructions. The reference slot is the
CPU/RCP phase reduced modulo three. For an SP-memory worker, the
reference slot selects the three-clock return slot in the
`57–59` independent and `59–61` dependent zero-padding apertures.

| Worker | Reference slot | Independent | Dependent |
| --- | ---: | ---: | ---: |
| Cached RDRAM | any | 1 + n | 2 + n |
| Halted DMEM or IMEM | 0 | 59 + 30n | 59 + 30n |
| Halted DMEM or IMEM | 1 | 58 + 30n | 61 + 30n |
| Halted DMEM or IMEM | 2 | 57 + 30n | 60 + 30n |

The cached sham takes exactly `21 + n` CPU clocks from the opening.
The SP shams take `63–64 + 30n` CPU clocks from the coarse
worker-entry Count, with the two admissible values accounting
for the unobserved Count half. Absolute active reads sometimes
differ by one full serial period. The decoder retains that
difference, the signed active-minus-sham intervals at identical
opening phase, and both RI and SI/MI endpoints. The experiment
covers idle ordinary data reads. The existing SI scopes cover
reads with an outstanding posted write.

Both reciprocal NTSC direct-SC64 qualification boots passed 288/288.
The forward boot selected reference phase 0 and the reverse selected
phase 5. Earlier BANK-aligned captures exercised phase 2 and
returned the same SP residues as phase 5. Reference slot 1 is
a prediction of the measured three-clock slot law. No original-console
capture selected it.

The earlier free-running schedule had one DMEM read land six
CPU clocks after its matched return slot, with an unchanged
worker-entry Count and a BANK transition between the outer
observations. The final visits opened 9,369–9,466 Count after the
BANK bracket's upper endpoint and all closed by 10,639 Count from
its lower endpoint. The six-clock displacement was absent at the
matched reference slot. The outer snapshots alone cannot identify
the precise cause of the earlier displacement.

The ares rebuild of `5669c4a1` returns the two cached load-use arms
at residue 2 and the two SP arms at 60 in its reference phase 0.
The retained Mupen components from `c9d60c6b` also return 2 and 60,
with reference phase 4 and a one-clock SP sham displacement on
some openings. Both produce the expected payload and idle state.
The ares executable differs from the earlier build at the same
source revision. Its independent replay of SNW1 reproduces the
archived raw packet byte for byte.

The scoped archive is
`Accu64Validation/runs/si-pif-load-from-sp-memory-299256e6e115-scoped/`.

## SRT1 PIF successor and return through halted SP banks

The neutral NTSC direct-boot scopes for #559 `0x16c` and
`0x170` each collect 144 visits across the six opening
phases in reciprocal orders. The initial dependent cached
PIF reply is the serial reference. The guarded DPC Count
origin defines the CPU/RCP opening phase. The rising RI
BANK bracket qualifies the complete SP interval. The
original-console scouts exercised serial-reference slots
zero and two modulo three. Slot one follows the PFR1 slot
law with the same fixed SP instruction count.

| Matched change | Return difference in CPU clocks |
| --- | ---: |
| Landing in DMEM versus IMEM | 0 within the serial period |
| Annulled likely branch versus the equal-length ALU control | 0 within the serial period |
| Independent SI_STATUS read and adjacent ANDI | +21 within the serial period |
| One extra SP fetch in the sham | +30 elapsed |

The cross-bank sham agrees in exact elapsed time. The
dependent ANDI and OR agree within the serial period. Some
direct PIF LW visits take a whole extra 96-clock period. Their
extra time is visible at the landing stamp, and their landing
to warm return interval still admits the fixed 63-clock tail.
The subsequent cached reply returns to the first reply's
serial position in the retained Count epoch.

The cold `0x174` fixture inserts one matched NOP or Count
write after the landing ALUs and checks 48 pairs. The first
warm stamp observes one CPU clock from the zero seed, and
the late cached reply projects to one clock earlier using
the matched retained bridge. A scout pair rotated the
pre-write reference label by three clocks after reacquiring
the DPC origin. Its old-epoch landing brackets still
intersect on the serial axis. The scorer checks both clocks
in each single-Count landing bracket and separately grades
the exact phase carried into the late cached reply.

On the exact forward ROM, the source-pinned ares
`5669c4a1` and Mupen `c9d60c6b` replays preserve
payload, status and all cross-bank return phases. Both
measure a one-clock difference between the equal-length
branch controls where the console measures zero. Both
measure the 21-clock SI_STATUS increment. In the cold
Count scope both observe one clock from the seed to the
return and project the late reply to phase zero. Original
hardware projects it to phase minus one. The 32-clock
displacement reported in the game remains unresolved.

SCB1 `0x30` and #559 Default pass on independent cold
boots. On the unscoped ROM, #559 Default and PWC1 `0x2c`
pass in one session. A second session passes #559 Default,
SAL1 #2500, #559 Default again and SPT1 #2871 `0x03`.

The forward ROM SHA-256
`811dfc4adff99d3378bd2ee20b1a4ed2311adb2cd37156966ca8f23a20b88e88`
identifies the original-console archive, which also contains
the native replay receipts and the pinned rebuild.

## SCW1 Count write position before the cached return

Original NTSC Expansion Pak boots of #559 `0x178` and `0x17c`
passed 192 NOP/write pairs each. Both visit orders cover all six
DPC-relative opening phases in halted IMEM and DMEM, with quiet
VI and a rising RI BANK aperture. The first warmed dependent PIF
read supplies the serial origin. The paired opening ages may differ
by three clocks after the DPC origin is reacquired. The scorer
accounts for that shift before comparing the phase carried from the
immediate return triplet to the second warmed dependent PIF reply.

The write costs exactly one physical CPU clock when it immediately
precedes the return jump to cached code. With one through five
intervening words or a first-in-SP write the cost is zero. The
early MFC0 leaves the same boundary. In the first-in-SP write arm
it samples 29 Count ticks and the cached return samples 302 CPU
clocks from the seed. The other early taps precede the write and
intersect the retained arm's old-epoch Count bracket. The taken
local branch skips its sentinel and reproduces zero cost for the
write immediately before it. In that same stream the write just
before the cached return still costs one clock. Whole late-read
serial periods are retained separately from the projected phase.

On the exact forward ROM, ares `5669c4a1` and Mupen `c9d60c6b`
agree on all 192 seed-to-return stamps. Both model zero physical
cost at the final write on all 36 pairs there, which fails the guest
timing grade. The early retained read to cached return also differs
in Mupen. Its single-Count bracket is 244–245 clocks where the
console and ares observe 243–244.

Cold SRT1 `0x174`, SCB1 `0x30` and #559 Default pass on the
same build. The unscoped ROM also passes #559 Default in the
menu preflight. Its USB command-to-test-end time is 272 ms.

The forward ROM SHA-256
`e4732332864572b447b14163ac5d8eb5e4d0197d771540d08f9f46b7872cfd45`
identifies the scoped archive and exact native comparisons.

## SCB1 RI BANK aperture

The unchanged SCB1 holdout on a direct NTSC boot recorded a
three-clock late-reply phase excursion. The closest retained
arm shared the old epoch and matched the first reply phase,
pre-launch phase and bridge. The warm timer and the next read
opened 16,395 CPU clocks after return in both arms. The dependent
reply took 2,244 clocks in the failing arm and 2,049 in the matched
control, a two-period delay plus three clocks.

Two expanded diagnostic boots retained the original SCB1 worker,
observations and grade for 1,728 visits each. The forward boot
caught a 257-clock retained bridge at an opening that requires
256. The reciprocal boot measured three 125-clock seed-to-return
intervals where the supported interval is 122. Those cases also
shifted the projected late phase. This isolated a distinct
SP-bridge source of late-phase errors in the unguarded fixture.

The repair schedules both dependent reads and the SP crossing
inside a checked rising RI BANK aperture. The earliest first
opening was 132 Count ticks after the bracket and the latest
was 135. The worst bound on the late endpoint was 10,676 ticks
from the bracket start. The capture retains the edge and setup
register. Expanded verification passed 1,620 visits in each
order with the original bridge, seed and late-phase grades.
The standard 36-visit scopes also passed in both orders.

## SCB1 dependent DMEM store before Count reset

Two original-console direct NTSC boots of #559 `0x31` and `0x35` passed
96 visits each. Both starting orders covered six launch gaps with
reciprocal sweeps. An immediate store of the old Count saw a value
14–15 Count earlier than the eventual register value. The immediate
store after reset agreed with the eventual new Count in all tested
visits. In the arm with both stores, the independent DPC and PIF
brackets placed the effective zero epoch 122–130 CPU clocks after the
old stored observation and 93–101 clocks after the eventual old
register observation. The retained-new arm put the interval from the
stored observation at 123–130 clocks. Relative to their matched NOP
controls, both reset arms admitted a 0–6 CPU-clock difference over the
full pre-call to warm-return interval. These envelopes describe the
synthetic worker and its covered phases.

On the same forward ROM, source-pinned ares and Mupen 445 passed the
causal checks. Their bounds from the old stored observation with both
stores were 120–128 and 119–127 CPU clocks. The forward ROM SHA-256
`1863efc55d1516045beff305c13b85c896fed1b549e48276128b5611c74cc247`
identifies the scoped archive.

## SNC1 neutral PIF serial chain through halted SP memory

Cold #559 selectors `0x180` and `0x184` each passed 72 NOP/write
pairs. The two independent NTSC boots held the VI quiet and
covered both SP banks and all six guarded DPC opening phases.
The forward scope runs the retained arm first. The reciprocal
scope reverses the cell order and runs the written arm first.
The CPU offers the unchanged `fe000000` at `0xbfc007c0` and
verifies the idle pre-store state, terminal IRQ and restored data.

The unchanged post costs three clocks modulo 96. Replacing both
likely branches or replacing the resolved local JR preserves the
phase. The full chain costs 24 clocks relative to the load-only
arm. Both Count epochs take 45 Count ticks from the pre-JR stamp
to landing. The seed-to-cached-return interval is two CPU clocks
in every written arm. The late dependent read carries back to
the first serial phase in both epochs. Some raw intervals move
by an entire 96-clock period, already visible at the pre-JR tap
in the diagnostic arm.

The provisional reverse grader treated a three-clock opening-age
rotation as elapsed body time. Its failing samples and their matched
controls show the first direct PIF reply inside SP reanchors the
stream. The old-epoch stamps intersect on the serial-reference axis,
and the projected late phases are zero on that axis.

The source-attested ares `557c46fc` and Mupen `6517cb6c` trials
with the SCW1 retirement-overlap change match their own retained
and write arms at the pre-JR tap within the two Count halves. In
the written arm they take 31
and 30 Count ticks respectively from pre-JR to the old-epoch
landing, where original hardware takes 45. The discrepancy is
already visible before the Count write, persists in both arm
orders, and is distinct from the two clocks measured from the seed.
Both models preserve the projected late residue in this synthetic
scope. The startup game's reported late-reply displacement remains
outside this post-boot fixture.

SCW1 `0x178`, SRT1 `0x174`, both SCB1 scopes, #2871 `0x03`
and #559 Default passed their scoped controls. The compact menu
pass uses the unscoped release ROM. The forward SNC1 ROM SHA-256
`72cadd6396efe86a50891f7c4e2b27e68c739fbee7d58cdd9f20f0c8e9aa0e49` identifies the archive and exact native replays.

## SPP1 instruction before a direct PIF read

SPP1 changes the predecessor while keeping the direct-load PC
`0xa4001290` or `0xa4000290` and the warm SRT1 return fixed.
The captured DPC origin and the opening Count triplet identify
each of the six opening phases. The rising RI BANK bracket
precedes the first cached dependent PIF reply. The return
and the matching late PIF reply use the same Count epoch.
Every pair retains the measured reference slot and opening age.

The register-copy sham takes 434, 436 or 435 CPU clocks at
opening phases zero, one or two modulo three. Reading idle
SI_STATUS costs exactly 21 clocks over that sham. Neither
result changes with predecessor or OR spacing.

The PIF return residue is 47 modulo 96 CPU clocks after the
PFR1 reference-slot correction with an adjacent OR.
Changing NOP to ORI or moving MFC0 Count into either
predecessor slot preserves the residue at each matched phase.
Whole serial periods can differ between paired visits.

| Cached reference slot modulo 3 | Adjacent OR residue | OR one word later |
| --- | ---: | ---: |
| 0 | 47 | 47 |
| 2 | 47 | 44 |

The initial forward exact grade assumed the slot-2 spacing
effect applied to every visit. Its valid slot-0 packet came
back three clocks later than that prediction while keeping
the same predecessor contrasts, data, cache tags and device
guards. The scout and the initial reciprocal capture selected
slot 2 and agreed. The graded spacing contrast now uses the
observed reference slot. PFR1's independent-successor
control shows the same conditional displacement. The spacing
effect at slot 1 remains observational.
[PFR1 original-console measurements](#pfr1-pif-load-return-from-halted-sp-memory)

Both corrected direct-SC64 traversal orders and an independent
forward control passed all 288 visits. All three selected slot
2. Regrading the retained slot-0 packet with the corrected
rule matches all 48 PIF spacing pairs. The cold SNC1 `0x180`,
SRT1 `0x16c`, and #559 Default controls passed with their
original grades.

On the exact forward ROM, ares `557c46fc` and Mupen
`6517cb6c` both shorten the PIF return by 29 CPU clocks
modulo 96 when MFC0 is immediately before LW. Moving MFC0
one word earlier restores the NOP predecessor's timing.
The change is already visible at the first post-consumer
Count stamp. Both trials retain the sham duration and the
independent +21-clock SI_STATUS contrast.

The archives include the addressed request
`3f7240b79046e4719a82d5be4e29b80df3c97b0b4b347aed92e8b71b42b50997`,
exact ROMs, EEPROM seed, raw packets and provisional failure.
They are in `Accu64Validation/runs/sp-serial-predecessor-3f7240b79046-scoped`.

## DLH1 direct PIF admission from a known local history

Both direct-SC64 orders passed all 18 vectors each on the original NTSC
console. Every one of the 180 observed closes lay exactly on the predicted
96-CPU-clock boundary. The outcomes at all three DPC-relative phases
agreed. Acquisition took 1,460–6,938 guard intervals and the measured RI pause
was 7,514–7,663 Count. Both known position-76 signatures occurred
in each traversal.

Offers to 79 and 80 closed at position 81, as did the direct control at 81.
At each matched phase and incoming signature in the forward packet,
position 80 waited exactly 48 Count longer than position 81. Offers at
77 or 78 reached the same blocked pair during recovery. The position-75
control reached the blocked pair a read later than the offer from
position 76 to 77.

The exact ROMs agreed on local ordered closes with ares `0414c192` and
Mupen64Plus core `8e70ec8f` in both directions. The grade uses timing relative to each acquired
guard. The broader arbitrary-visit SPP1 timing remains observational.

The SPP1 `0x188`, PXS1 `0x100` and compact #559 Default holdouts passed.
The original forward ROM SHA-256
`27e417a7225e72f1d27ad3010dbb7813f15a084168d7e7f1caaf8afbb28339ef`
identifies the scoped archive and exact native replays.

### DLH1 with automatic refresh enabled

During GSO1 qualification a cold `0x190` holdout booted and
timed out before returning a packet. An earlier cold run of
the paused fixture had passed. Its copied worker disabled
refresh just after the final PIF guard without independent
BANK clearance. DLH1 version 3 keeps refresh enabled and
records RI at the train endpoints. Both orders pass all 18
five-close paths with the same expected positions and timing
allowances. The measured word vectors agree with the prior
paused receipt. BANK changes between those endpoints in
eight forward and five reverse visits.

The archive retains the timed-out transcript, the passing
paused packet, and the two refresh-enabled captures. The
ROM grader replay rejects a disabled endpoint and wrong
first-read data in 18 of 18 visits of each order. The existing
#559 Default path returned `TIMING_MATCH`. USB command to
test-end took 267.586 ms, above the 200 ms host cutoff used
for this run. The Default path does not dispatch to DLH1.

## IFA1 absolute first PIF slot from halted IMEM

`RUN 559 1a0` and `RUN 559 1a4` cross both DLH1 histories
at positions 75 and 76 with a cached LW, an IMEM LW and a
register-copy sham in opposite orders. The PFR1 IMEM worker stays
at `0xa4001200`, its cached counterpart at `0x8020f380`, and the
warmed return at `0x8020f180`. The same dependent OR consumes
the ordinary data word at `0xbfc007c8`. The dispatch Count triplet,
the worker's entry Count and the closing triplet are retained
separately. The single worker-entry stamp is checked against the
launch timing measured with the dry worker. Count half decoding
uses the VR4300 Count increment and the dependent-use boundary uses
the integer load interlock. See the
[VR4300 User’s Manual, §§4.6.5, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf).

The DPC phase witness comes before warming on each visit. Two consecutive PIF
guard replies bracket a BANK change with VI stopped and H_SYNC set
to 2047. The sampler checks that the bounded refresh-disable store
fits after settling and before the next opportunity. It holds
refresh paused for the sampled replies and restores it before
checking the SI, SP, PIF and cache controls. No RI reads occur
between measured replies. A read-only BANK poll between guard
offers brackets the projected horizontal phase independently of
the test worker. The scheduler seeks a quiet phase for the opening
and predicted return sequence. After a bounded search it retains
the next valid history and reports the timing observationally if
the BANK witness cannot establish quiet. The local PIF history is rebuilt from
the retained 32 dependent-use closes. The last guard reply is the
time origin of the five measured closes.

The CPU advances the dispatch opening one CPU clock at a time.
The cached worker starts 16 CPU clocks later. The IMEM worker
takes 101–103 clocks as the opening rotates through the measured
RCP phases. The sham closes 63 clocks after worker entry.
Several dispatch openings can reach the same IMEM entry. The
adjacent unblocked slot accepts a worker entry through +1019
CPU clocks in the resolved phases. The cached worker reaches
+1019 and +1020. The IMEM worker steps across this cutoff in
three clocks. The blocked and later unblocked position-76
controls reach the same first eligible position 81.

For a witnessed quiet phase, the guest chooses the first eligible serial slot from the measured
history and realized worker-entry phase, then checks the first
absolute close and all four recovery closes against that path.
The first IMEM close uses the corresponding PFR1 dependent-return
offset. The absolute active IMEM vector at an unqualified reference
slot and the post-sham recovery remain observations. The decoder
retains their raw stamps. The scope runs on demand.

~~~sh
python3 -B tools/check_si_imem_admission.py mailbox.bin
~~~

Both direct-SC64 boots passed all 102 visits. At reference slot 2
the IMEM dispatch crosses at +916/+917 CPU clocks, realizing
worker entry +1017/+1020 and first close +3036/+3132. The cached
dispatch crosses at +1003/+1004 and closes at +2978/+3074.
Both first-close shifts are 96 CPU clocks. The physical slot-0
fine scout observed the IMEM crossover at dispatch +918/+919,
entry +1019/+1022 and close +3035/+3131. The verified reference
ares replay of the final ROM matched that slot-0 path.
The ROM, raw packets, capture guards and archived scouts are
in `Accu64Validation/runs/si-imem-first-read-slot-797aa668fdcc-scoped`.

### IFH1 horizontal phase of the first IMEM fetches

`RUN 559 1a8` and `RUN 559 1ac` visit the original IMEM load
and register-copy workers in reciprocal order. Each order samples
both sides of the original serial admission cutoff in three BANK
phase windows. The entry at `0xa4001200`, the warmed dispatch at
`0x8020f140` and its return at `0x8020f180` are the same as IFA1.
VI is stopped with H_SYNC set to 2047.

A read-only BANK poll in the idle interval between cached guard
replies brackets an edge. The search can project from a recent
bracket and checks BANK parity against the current guard pair.
A known position-75 or position-76 history anchors the opening.
A fresh DPC phase witness precedes
each search. The guest samples the worker and its four recovery
replies with refresh paused and takes the read-only BANK marker
series after restoration. The quiet control requires the projected
edge to start at least 102 Count after dispatch and checks the
original absolute reply or dry-return grade. The overlapping phase
windows score acquisition, refresh safety, decoded opening phase,
data and cleanup, with the absolute timings preserved for diagnosis.
The guest takes one independently bracketed opening per visit when
the requested overlap window is unavailable in the bounded search.
The decoder labels each such opening by its measured phase.

~~~sh
python3 -B tools/check_si_imem_horizontal.py mailbox.bin
~~~

A slot-0 scout measured a +3 CPU-clock dry-worker delay at the
nominal +1019-clock opening with history `0950215`. The BANK
projection bracketed the edge at −49.50 to −27.59 Count from
nominal entry. The ROS1 phase model narrowed that interval to
−46.75 to −40.00 Count. The final reverse boot reproduced +3 CPU
clocks at nominal entry +1017, reference slot 2 and the same
history. The two final IFH1 boots passed 24/24 visits. Five forward
and seven reverse openings reached their requested BANK windows,
including all eight quiet controls. The repaired IFA1 orders
passed all 204 visits, including exact timing in 44 forward and
38 reverse witnessed-quiet cases. The active visits kept the
predicted PIF slots. The slot-0 active visit at the same launch
age reached a different BANK phase, so a missed slot at the dry
visit's phase remains unresolved. The archive is
`Accu64Validation/runs/si-imem-launch-horizontal-1d60dfaebab2-scoped`.

### IFA1 acquisition and the early active launch

An exhausted guard search stops before RI_REFRESH is written or the
worker is dispatched. `1a0` and `1a4` retry only that outcome. The
replacement attempt takes a fresh DPC witness, rebuilds the full PIF
history and reads BANK once per guard. The first attempt retains the
32,760-guard limit. The replacement has a 131,072-guard limit, with a
full-width unsigned counter and limit comparison. The sparse cadence
keeps the original guard-pair deadline for the refresh-disable store.
RMB1 showed that a read can suppress a BANK transition, so the packet
retains the cadence, work count, last guard and last rejected suffix
timestamp and reason for each attempt. The sparse path still checks acquisition, data and
cleanup. It can apply an exact timing grade only with a quiet witness.
Exhaustion reports an incomplete `OBSERVED` result with value `0x20`
when every performed check passes. Measured failures retain their
failure verdicts.

`RUN 559 1b0` and `RUN 559 1b4` alternate the original active IMEM LW
and register-copy workers in reciprocal visits. They focus on the
early side of the slot cutoff with position-75 and position-76 guards.
The first pair for each history keeps the unshifted launch. Other pairs
can select a later launch from the independent pre-dispatch BANK
bracket. The position-75 alternative adds 96 CPU clocks. Position 76
uses 384 because a 96-clock shift lands next to blocked PIF words.
Both alternatives retain the three-clock entry residue and make the
next eligible reply exactly one 96-clock slot later if entry slips by
three clocks. The worker, warm return and reply observer retain their
placements. The packet records the dispatch and close halves and the
worker's original single Count stamp. The decoder retains both possible
worker-entry halves when that stamp alone leaves them ambiguous.
The cutoff comparison uses [the VR4300 Count definition and load interlock](https://hack64.net/docs/VR43XX.pdf)
in §§6.3.3 and 4.6.5.

The early series targets a projected BANK midpoint from −56 through
−29 Count relative to nominal entry. After the bounded phase search,
a fallback visit still collects and checks state, payload and the raw
opening, reply and BANK stamps. A fallback outside the window carries
the incomplete bit. Four independent quiet controls retain the original
exact timing grade. The decoder compares each active reply to the
nominal path and the path implied by a three-clock entry displacement.

~~~sh
python3 -B tools/check_si_imem_horizontal.py mailbox.bin --raw
~~~

The two direct-SC64 early-series boots completed all 32 visits and
matched their eight exact quiet controls. Fifteen of the 24 early
visits reached their requested windows. The other nine retained
their raw visits and produced `OBSERVED 0x20` in both series.

The forward active fallback at nominal entry +1017, position 76,
history `12a042a` and reference slot 2 returned one Count later at
the worker's entry stamp. Its five closes were
`3132/6240/9216/12192/15264` CPU clocks from the serial guard.
They match the prediction for a three-CPU-clock entry displacement.
A same-ROM active visit with the same history, dispatch +914, and
opening half 1 recorded the nominal
`3036/5952/9120/12096/15072` vector. The first reply therefore
moved by +96 CPU clocks. The delayed worker entry stamp admits
either +2 or +3 CPU clocks before using the reply observations.
The delayed visit's ROS1 BANK interval was −13.50 to −4.75 Count,
outside the earlier dry-delay interval. That earlier phase remains
an independent comparison.

The Mupen replay with the recorded components reproduced the old
reverse packet byte for byte. The updated ROM completed both orders,
including six dense searches recovered by the sparse retry in
48 to 11,394 guards. It retained the same timing expectations for
all witnessed quiet visits. The evidence is archived at
`Accu64Validation/runs/si-imem-guard-coverage-0d460ed63eaf-scoped`.

### IFL1 history-independent dry entry and late active comparison

`RUN 559 1b8` and `RUN 559 1bc` use the original warmed dispatcher
at `0x8020f140`, return at `0x8020f180` and dry PFR1 worker at
`0xa4001200`. A fresh rising BANK bracket and the bounded
refresh-disable store start each visit with VI stopped and H_SYNC
set to 2047. The gate selects DPC-relative phases 1 and 4, covering
both Count halves with the same 103-clock nominal dispatch-to-entry
interval. The Count gate uses the two-clock increment documented in
§6.3.3 of the [VR4300 User’s Manual](https://hack64.net/docs/VR43XX.pdf).
The dry worker copies the sentinel throughout this path.

Each order programs 65 offsets from −56 to +8 Count and four quiet
controls, two before and two after the measured opportunity. The
extra offsets give the coarse pre-pause bracket room to place
realized samples around the requested −48 to +2 region. The packet
contains the raw guard, both dispatch and return Count halves, the
first worker Count stamp, cache tags and RI restoration. An
exhausted guard can be acquired again before dispatch. Missing
required observations remain incomplete.

Two read-only BANK marker groups run after restoration, 1,024 lines
apart. The raw visibility brackets constrain the local period and
phase. H_SYNC identifies the line ordinals. The optional ROS1
return-shape fit tightens the enclosure independently of the SP
stamps and reports its own period interval. The exact quiet grade
uses an independently bounded interval. The near-edge rows score
the opening, data and state guards and retain the two timing deltas
as observations. In particular, the single worker stamp admits both
possible halves even when the warmed return delta is exact.

`RUN 559 1c0` and `RUN 559 1c4` alternate the active read and dry
copy using position 76 and history `12a042a`. They keep reference
slots 0 and 2 and target two neighboring pre-BANK windows around
the earlier late displacement. The first pair at each window
uses the original boundary. Other pairs can also select the
position-76 age 384 CPU clocks later, where a three-clock entry
displacement still moves the reply one eligible slot.
The active path retains the original first response and four
recoveries. The longer BANK train follows RI restoration. Only
pre-dispatch guard exhaustion allows a fresh acquisition. Every
fallback is retained and unresolved target coverage is incomplete.
The active gate uses the programmed line cadence to select visits.
Its post-restoration BANK fit independently estimates the realized
aperture. Near-edge response timing is observational.

~~~sh
python3 -B tools/check_si_imem_entry.py --raw dry/mailbox.bin
python3 -B tools/check_si_imem_horizontal.py --raw active/mailbox.bin
~~~

Both direct-SC64 dry orders completed all 268 visits and passed
all eight exact quiet controls. The following BANK intervals are
relative to the nominal first stamp. The two timing columns use
the worker's Count stamp and the warmed caller's exact return.

| Boot and visit | DPC phase | BANK interval (Count) | Entry excess (Count) | Return excess (CPU clocks) |
| --- | ---: | ---: | ---: | ---: |
| Forward 47 | 4 | −39.531 to −39.027 | +2 | +3 |
| Reverse 62 | 4 | −24.283 to −24.020 | +2 | +3 |
| Forward 101 | 4 | −15.045 to −14.798 | +2 | +3 |
| Forward 103, 111, 117 | 4 | −9.541 to −9.305 | +1 | 0 |
| Forward 112 | 1 | −8.804 to −8.544 | +1 | +3 |
| Reverse 34 | 4 | −8.782 to −8.523 | +2 | +3 |
| Reverse 6 | 4 | −0.034 to +0.225 | 0 | +3 |

The initial dry scout also placed entry delays at −45.040 to
−44.791 and −30.051 to −29.791 Count. The roughly 15-Count
recurrence appears in the measured launch path alongside phase
regions with distinct entry and return behavior. These stamps
identify which part of the path moved. The individual SP bus
fetch remains unobserved. The independently measured ROS1
period enclosures across the final dry visits span
1971.996 to 1972.021 Count per line.

The two late active orders completed all 32 visits and passed the
eight corresponding exact quiet controls. Three active visits met
their target guard and all five replies in each visit agreed with
its quiet vector. The reverse visit at nominal entry +1403 CPU
clocks put BANK at −10.035 to −5.706 Count. This interval spans the
dry transition. The active visits had no dry partner with the same
realized phase, slot and nominal age in that neighborhood. Both
packets report incomplete coverage. The earlier +96-clock first
reply remains independent evidence.

The ROMs, raw packets, decoders' outputs and requested revision are
archived under
`Accu64Validation/runs/si-imem-entry-apertures-b30408b540b4-scoped`.

### IFL1 focused stamp and turn boundary

`RUN 559 1c8` and `RUN 559 1cc` reuse the dry IFL1 dispatcher,
register-copy worker and warmed return. In each order 48 near-edge
visits cross Count halves 1 and 0 (DPC phases 1 and 4) with six
quarter-Count targets and four delays of 0, 2, 18 and 65 programmed
line intervals before the fresh guard. Refresh stays enabled
through the two pre-launch BANK marker trains and the programmed
delay. The fresh rising BANK bracket still protects the
refresh-disable store. The scored visit uses the next line
opportunity and restores refresh before the post-launch markers.

The marker trains start 31 lines apart. The second train uses a
two-Count stagger and the other opening half. A third train after
the launch starts 1,024 lines from the first and independently
bounds the line period. The pre-launch ROS1 read shape aims the
visit using BANK observations only. The raw and shaped post-launch
fits retain their own intervals. The packet also retains the pre
markers, scheduled and actual openings, RI snapshots, both Count
triplets, the single worker stamp, and all misses. Use
`tools/check_si_imem_entry.py` to decode packet version 3.

The ROM checks both exact quiet paths with a conservative raw
BANK clearance. The focused launch also checks the relationship
between the stamp and the return. On the fixed 103-clock dispatch
and 63-clock return path, the return excess is nonnegative. The
first stamp's two possible clock ages must overlap the interval
from zero through the returned excess plus one CPU clock. This
keeps the established one-clock publication allowance and admits
a delay that appears only after the first stamp. The grade applies
independently of the modeled boundary. Count's two-clock increment
is documented in §6.3.3 of the
[VR4300 User’s Manual](https://hack64.net/docs/VR43XX.pdf).

Both direct-SC64 orders passed all 104 visits, including eight
exact quiet controls, on the cartridge with the compact setup
repair below. The following intervals use the ROS1 shape and are
relative to nominal entry.

| Boot and visit | DPC phase | BANK interval (Count) | First stamp excess (Count) | Return excess (CPU clocks) |
| --- | ---: | ---: | ---: | ---: |
| Forward 38 | 1 | −9.7040 to −9.4290 | 0 | 0 |
| Forward 13 | 4 | −9.5569 to −9.4178 | +1 | 0 |
| Reverse 21 | 1 | −9.7040 to −9.3123 | 0 | 0 |
| Reverse 32 | 4 | −9.7980 to −9.6718 | +1 | 0 |
| Reverse 19 | 1 | −9.0612 to −8.9114 | +1 | +3 |
| Reverse 22 | 4 | −9.1701 to −9.0581 | +2 | +3 |

The early intervals overlap within each boot. Their first stamps
admit a common one-CPU-clock publication shift with zero extended
return. The later intervals exhibit a three-clock return delay.
A reciprocal capture before the compact setup repair puts the
phase-4 stamp-only result at −9.4153 to −9.3084. The two nearest
resolved opposite-state intervals lie on either side of −9.25.
Some other independent brackets still span that point. On the
final ROM, the raw post-marker enclosures have median widths
of about 18.3 Count on both boots. The optional shaped medians are
0.151 and 0.146 Count. The active IFE1 reply-slot mechanism
remains unresolved. No phase-matched active pair was acquired.

#### Compact PUC1 read clearance

The first compact #559 preflight exposed a settled phase-24 idle
+1792 LW of 1,109 Count against its 1,104-Count ceiling. Its opening
and return brackets from the sampled BANK transition were
14,065 to 14,093 and 15,177 to 15,205 Count. The nominal fifth
refresh opportunity was at 14,895 Count, inside the load. The
archived pre-change ROM returned in 1,013 Count at the same BANK
bracket, Count half, upload age and read age. The two paths can
differ inside the same coarse refresh aperture. Their comparison
leaves the cause of the extra two serial turns unresolved.

Compact PUC1 now temporarily programs the existing parked
4095 H_SYNC and matching LEAP. Its settled SW clears the third
projected BANK opportunity, and the last settled read tap must
precede the next opportunity by 128 Count even at the earliest
end of the BANK bracket. The fixed SW/LW worker, serial ages,
payload, IRQ checks and original latency ceiling are retained.
Restoring H_SYNC and LEAP precedes WRF1 and the rest of Default.
Compact cold and warm qualification passed with a demonstrated
613-Count minimum clearance in the first boot. The independent
PUC1 selectors keep their previous scanout setup.

The exact ROMs, raw packets, failure trace and qualification
are in
`Accu64Validation/runs/si-imem-stamp-turn-boundary-1ff671d176c3-scoped`.

### IFM matched launch and serial admission

`RUN 559 1e0` and `RUN 559 1e4` traverse the same 33 visits in
opposite orders. The four-port neutral fixture runs on direct-SC64
NTSC Expansion Pak hardware. Each triplet includes an IMEM word
load, a dry word copy, and a cached word load. The cached launch
uses 87 more guard-relative CPU clocks to compensate for its
shorter dispatch. The IMEM worker's offer and dependent OR use
the IFH1 PCs, with the post-dependency Count stamp in the original
return delay slot. Count increments every second CPU clock.
[VR4300 User’s Manual, §§4.6.5, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

The guarded DPC witness precedes code warming on each attempt.
The 32-close PXS history identifies the final guard and its serial
residue. A read-only BANK poll between guard offers can supply the
refresh-store bracket when a fresh RI read confirms its polarity
and the store still meets the original settle and deadline checks.
The packet retains the tight projection bracket, the store bracket
and the fresh confirmation tap. No RI read runs during the measured
train. Post-restoration marker groups at 0, 31 and 1024 lines retain
an independent raw enclosure and support the optional ROS1 fit.
All phase estimates use BANK and Count measurements, independent
of the active reply.

The guest scores the full final guard, data, restoration, independent
entry and return order, an exact quiet first close where the entire
path clears BANK, and the earliest legal active close from the
independent first worker stamp elsewhere. It anchors the serial grid
to a guard whose close clears BANK. The last three validated guard
intervals distinguish a delayed final guard from a whole serial word.
An active visit with an unresolved grid retains its reply observations.
A stamp bracket that spans the acceptance cutoff leaves both slots
possible. The four later
word reads exercise immediate recovery and preserve their raw
timings. Insufficient history yields `OBSERVED 0x20` in the absence
of hard failures. The host compares visits with equal history,
guard slot, nominal worker entry age and half, and BANK polarity.
Raw overlap bounds phase comparability. The optional narrower fit
remains a separate observation.

Forward visit 12 overlaps the earlier IFH1 reverse dry visit 10.
Both use position 75, history `0950215`, reference slot 2,
nominal entry `+1017`, entry Count half 0 and the same BANK
polarity. Relative to nominal entry, the raw phase intervals
overlap from −52.00 to −30.77 Count and the optional ROS1 fits
overlap from −48.85 to −45.70 Count. The archived dry first stamp admits
a +2 or +3 CPU-clock delay and its warmed return is +3 clocks
later than quiet. The active first stamp admits zero or +1
clock and its first close remains `+3036`, the earlier legal
reply from this guard. The individual fitted enclosures have
different endpoints. The pair leaves a narrower collision
window and the order of the internal fetch and offer unresolved.

A pre-repair reverse capture exposed a delayed final guard in visit
20. A passing active control with the same history had a 3,072-clock
final guard interval. The failing visit's first six preceding guard
intervals also matched that control. The last interval grew to 3,075
clocks with BANK bracketed at −29 to +1 Count relative to the final
guard. The previous guard cleared BANK and anchors the serial grid
three clocks earlier. Thus the nominal +1017 opening
is +1020 relative to the serial grid. The first close was +3129
relative to the measured guard, and the following four replies also
agreed with the later-slot vector after subtracting the three-clock
guard offset. The repaired scorer accepts the original packet and
rejects an earlier first reply in that visit.

The short-search slot-0 controls report IMEM first closes of `+3035`
at scheduled entries `+1016` and `+1019`, and `+3131` at `+1022`.
The cached controls report `+2978` at `+1019` and `+3074` at `+1022`.
Their BANK intervals differ across the cutoff. The displaced
position-76 forward controls at `+1401` report `+3420` from IMEM
and `+3362` from cache at different BANK intervals. These controls
identify the scheduled serial turn and retain the displaced reply
vectors independently of the narrow horizontal comparison.

The repaired ROM completed 12 forward and three reverse visits on
original hardware. Both orders return `OBSERVED 0x20` for the 51
unacquired visits. All acquired controls pass, including eight exact
quiet first closes and six earliest-close bounds. At slot 0 and
nominal entry `+1019`, forward visits 28 and 29 share the same guard
and a raw BANK overlap from 1177.31 to 1190.17 Count. Their shaped
intervals are separate and both first stamps allow zero or +1 CPU
clock. The phase-61 ares and Mupen replays each completed 15 visits
and report `OBSERVED 0x20` for the others.

The source and original-console captures, pre-repair failure,
verdict challenges, and legacy control receipts are archived in
`Accu64Validation/runs/si-imem-matched-turn-804d3902282f-scoped`.

### PUI1 settled idle read admission

Reciprocal NTSC Expansion Pak boots ran #559 selectors `0x1d0`
and `0x1d4` from direct SC64. The position-45 qualification visits below have the
same guard history `0x04a04094`, Count half, +10632 Count opening and
+1792 Count dependent read age. BUSY and MI.SI put the upload-ready
age at 6040–6073 Count in all three visits.

| Cold boot and visit | H_SYNC / read aperture | Dependent LW, Count | Admission delay, PIF words |
| --- | --- | ---: | ---: |
| Forward, crossing | 3093 / crosses BANK | 1109 | 2 |
| Forward, clear | 4095 / at least 763 Count before BANK | 1109 | 2 |
| Reverse, crossing | 3093 / crosses BANK | 1109 | 2 |
| Reverse, clear | 4095 / at least 823 Count before BANK | 1061 | 1 |

The two-word clear visit had a prompt WR64B and all 17 guard closes
and words. The recurrence matches the local PXS1 exchange continuation
with the read seeking eligibility at position 231. A separate forward
scout also captured the two-word delay in a clear/crossing pair steered
from position 44 after a one-word upload deferral, with the opening
shifted to +10680. An earlier position-45 crossover at the same prompt
upload age returned in 1013 Count with a BANK crossing versus 1109
Count with BANK clear. The 1109-Count return persists with BANK
clear. The guard history alone leaves the choice of exchange
continuation open.

The terminal selector and some neighboring arms reached the search
limit or missed the requested BANK aperture. Their packets retain the
raw results as observations. The guest recognized the 1109-Count
clear visit with the same 17-read check used by compact #559, and the
scored service remained 1013 Count against the existing 1104-Count
limit. Full PUC1 selectors retain their original raw grade.

An initial compact preflight reproduced the older m263 phase-0
settled-store miss at +960…1001 Count to BUSY clear and +972…1007
to MI.SI. A history-selected SC64 diagnostic kept the same WR64B,
SW and polls and reproduced +961…999 and +972…1005 with the first
guard closing 5,568 CPU clocks after the opening. The common
terminal and recovery train qualified the two-word correction.
An adjacent one-word visit had the same first guard close with
earlier BUSY and IRQ brackets. The original SW bounds remain in
force with admission accounted for. The repaired compact test
passed two cold starts and all 15 dithered warm dispatches.

The TAS-Mini Accu64 validation archive
`si-puc-idle-double-admission-62ba6426fa4c-scoped` retains the exact
request revision, cartridges, packets, analysis and earlier failure
reference.

## SPG1 command-free packet service and a short SP request

Test 4030 parameters `01` and `02` passed 304/304 visits on
independent direct SummerCart64 NTSC Expansion Pak cold boots.
Each packet contains both visit orders. The compact Default
row returned MATCH in 55.863 ms from USB dispatch to test end.
The independent #1041 publication row matched, #559 PFD1
`0xf8` passed 384/384 and #559 WRF1 `0x54` passed 28/28.
[Fixture and address layout](../si.md#command-free-si-packet-service-against-one-sp-qword)

The installed worker at `0x801a8000` uses the guarded DPC
origin at its precursor offer. The RI rising BANK bracket is
50–53 Count wide with refresh enabled. The main SI offer brackets
span +3,059…+3,205 Count from that RI bracket and +2,837…+2,930
from the precursor's offer. The stopped beam and RCP register
snapshots are included in the packet. The same assembly controls
both directions and the compact row. The precursor WR64B, main
SI and SP offers, word and qword observations, and terminal load
are installed at `0x801a8294`, `0x801a836c`, `0x801a8384`,
`0x801a8398`, `0x801a83a8` and `0x801a8418`.

### Inbound packet

The independently sampled CPU destination changed in order
across the three observed qwords. The table pools both cold boots
at each cut. Each actual interval is relative to the timed SI
offer and includes the dependent CPU read. Crossover rows report
both settled SP words in DMEM and the actual SP RD_LEN bracket.

| Qword | CPU stable old cut (Count) | CPU stable new cut (Count) | SP old offer (Count) | SP new offer (Count) |
| --- | ---: | ---: | ---: | ---: |
| 0 | +5,564…5,585 | +5,604…5,625 | +5,570…5,575 | +5,588…5,592 |
| 3 | +6,149…6,170 | +6,189…6,210 | +6,148…6,152 | +6,163…6,167 |
| 7 | +6,909…6,932 | +6,959…6,983 | +6,918…6,922 | +6,933…6,937 |

The intervening parked CPU cuts included both old and new data.
The independent +6,880 Count cursor cut already returned +56
bytes while the later qword-7 data tap could still see old data.
The Count-only parked terminal visits separately bracket
BUSY clear at +6,924…6,954 and raw MI.SI at +6,927…6,955 Count.
The adjacent-page SP arm always reads its independent tag.
These measurements constrain external visibility and sampling
order. The precise SI grant and the instant the last beat becomes
visible within a narrow observation remain unresolved.

### Outbound packet

The source cursor steps in the quiet outbound control. At
programmed +106 and +800 Count it reads +8 bytes. The +1,160,
+1,400, +1,580, +1,820 and +2,140 cuts read +16, +24, +32,
+40 and +56 bytes respectively. The complete drained PIF
packet matches the tagged source in both orders and all placements.
Parked Count-only visits put BUSY clear at +2,574…2,615 and
raw MI.SI at +2,588…2,655 Count. The public cursor and both
terminal observations have distinct apertures.

For both directions, comparisons require intersecting SI-to-SP
offer and RI brackets and the same measured Count residue. In
the available same-placement live-minus-SP-only cohorts, the
local observer returned +1…+2 Count later inbound (two
comparisons) and −1…+1 outbound (six). Most matched
same-qword-minus-adjacent-page terminal intervals include zero.
The signed intervals extend from −77 to +56 Count inbound and
−66 to +87 outbound, with raw cohorts retained separately.
The observed cursor steps and publication gaps are compatible
with SI service at separated opportunities. Contested grant
order for the two outbound readers and any RDRAM reservation
between transitions remain unresolved.

Both selected native references passed all 304 in-ROM visits
per ROM. Both match 32/32 quiet inbound cursor taps across the
two ROMs. At the outbound +800, +1,160, +1,400, +1,580 and
+1,820 cuts, both engines report +24, +32, +40, +48 and +56
bytes, ahead of the physical +8, +16, +24, +32 and +40.
The native reports preserve the individual signed timing and
value differences. In-ROM grading covers the stable controls.

| Scope ROM | SHA-256 |
| --- | --- |
| SPG1 `01` | `377b73fa28e005b33858fb723176903206c289da1c2bf609c050f7a1b1767f10` |
| SPG1 `02` | `e6e23a9d00b9fd9647ea44c48d39209e931e0422b5e88d88161423434db90f95` |
| Compact preflight | `c79519c8d4cbb7e3e548c8c0d7c5eef79838c41ac3b13ef3a918aec6c1730a54` |

The exact addressed request SHA-256 is
`bfcf3cc32cad4fb898c1f7fed04a655f75a1adc291b0e14d931eefad229623b6`.
The qualification archive is
`Accu64Validation/runs/rdram-si-packet-service-grants-0955a3f34504-scoped/`.

## PDA1 direct PIF access versus SI DMA

#4035 uses an aligned 64-byte SI destination at physical `0x20ec40`
and a separate guarded WR64B source at `0x20ebc0`. The two packets
terminate before the first Joybus channel. Their control byte stays
zero throughout the measured operations. The word-1 tags are
`b8972df1` for the old packet, `3e85ca67` for the WR64B upload and
`7d4b2a69` for the direct store. The neighboring PIF word keeps
its separate tag unless selected as the ordinary store target.

The dependent word-6 read of PIF RAM supplies the serial reference.
Count triplets record the three actual issue and dependent-use
brackets as applicable. The worker is installed at `0x801ea000`,
with the warmed live record at `0x801eb000`. The operations issue
at `0x801ea0f4`, `0x801ea1fc` and `0x801ea2a4`. The guarded DPC
origin labels the CPU/RCP phase of the compact and full paths.
The worker acquires the serial reference after all dynamic
instruction patching and staging. On the original console VI was
stopped with H_START zero, V_START `03ff0000` and H_SYNC `c15`.
RI kept stock REFRESH `7e3634` apart from BANK, MODE `e`,
CONFIG `20` and SELECT `14`.

The first cold collision scout entered with SI error clear. At
+96 CPU clocks from RD64B issue, a direct SW retired at the CPU
without changing the PIF word. The RD64B destination retained the
old tagged word and the complete guarded packet. A separate
one-shot SI_STATUS aperture in the same schedule reported
`0x149`. Raw MI.SI was still clear at the corresponding early
cut. ACK cleared MI.SI after DMA completion, and SI error
remained set after restoration of the PIF data. The scout packet
retains this clear-to-set transition. The final test protects a
clear latch with a one-shot busy interlock before the second
offer. An independently inherited error latch makes the
DMA-first collision eligible without changing the saved state.

Both protected reciprocal cold boots passed all 607 visits. Each
withheld 36 direct SW offers behind a busy DMA and 12 DMA offers
behind a busy direct SW. The early matched dependent load took
16,224–16,416 CPU clocks more than its quiet control after RD64B
and 6,048–6,336 more after WR64B. In the read-first visits whose
original deadline fell within the load, the DMA issued 248–296
CPU clocks after the load's dependent-use stamp.

These per-visit bounds use CPU clocks from the issue instruction
for the first DMA, at SI guard phase 0 and the matched RCP phase.
The lower limits come from a negative one-shot observation and
the upper limits from a positive one on an independently staged
visit. The first RD64B destination word bounds publication of
the block containing it.

| Observable | Forward | Reverse |
| --- | ---: | ---: |
| RD64B first tagged RDRAM word | (10,560, 10,691] | (10,656, 10,787] |
| RD64B first idle SI_STATUS | (13,056, 13,465] | (13,056, 13,465] |
| RD64B first raw MI.SI | (13,056, 13,454] | (13,056, 13,454] |
| WR64B first idle SI_STATUS | (4,608, 5,305] | (4,608, 5,305] |
| WR64B first raw MI.SI | (4,608, 5,294] | (4,608, 5,294] |

The first RD64B word was visible at least 2,269 clocks before a
matched cut that still saw MI.SI clear. The WR64B cursor already
read source +56 at the 4,608-clock cut, while the separate status
and MI reads still saw busy and no IRQ. The early focus-word LW
returned the upload tag only after the endpoint released the CPU
access. The cursor and data changes leave room between RDRAM
service, terminal SI state, and the CPU reply. The packet cannot
place the exact wire sample or the moment the PIF word changed
inside the blocked LW. Idle and raw MI.SI brackets overlap for
both DMA directions.

Two supplemental powered-off boots each ran #502 before dispatching
one reciprocal schedule. Both finished 607 visits with SI error
set at entry and still set at exit. The offered direct store left
the old RD64B word in both PIF RAM and the destination at +12,864
CPU clocks and earlier sampled cuts. At +18,432 clocks the PIF
word changed to the direct-store tag and the earlier RD64B result
stayed old. The WR64B focus word kept the upload tag at +4,608
clocks and admitted the direct-store tag at +5,472. In the reverse
order, the busy interlock withheld DMA behind the posted write.
Once idle, RD64B copied the posted store tag and WR64B replaced
the ordinary PIF words with its upload packet.

Both cold and warm compact runs passed all 40 visits. After #1041
and SIPR, USB dispatch to PDA1 test end took 94.007 ms. SIPR
`559/14` passed its 42 visits. PSP1 `2433/06` passed its 512 visits,
and 74 cohorts retained an interior RSP progress witness.

The ares `a487` executable SHA-256 is
`1e374f868219c0596d64b518b4ca020989e73090deb598e37bd80ec97e8d8ebf`.
The Mupen64Plus `m487` manifest SHA-256 is
`eaf4e6a16e7e6ab271d967f33157ca888515f9358fef5f35937ed0c48d6bb3b3`.
Both replays of each direction returned all 607 visits. Both
engines failed the eight early read-delay checks. They returned
tagged PIF reads during active SI DMA in about a dozen CPU clocks
on those cuts. The original console held the dependent LW until
after DMA service. The emulator timings remain reference
diagnostics.

The addressed request SHA-256 is
`5bc96c4aa046ef82c937e0c84ca1e645caf3c8535dd6ff0f3d29111fe8891a15`.
The unselected qualification ROM SHA-256 is
`4f4bf4938f28f0e23e70d8a05ef8665ce392fa3ba5cec4e58bb66f50d8ffae6f`.
ROMs, reciprocal captures and signed apertures are under
`Accu64Validation/runs/si-pif-direct-versus-dma-priority-scoped/`.
[Fixture](../si.md#direct-pif-access-versus-si-dma)

## SPX1 outbound source sampling with one SP write

SPX1 (#4047) separates the public SI_DRAM_ADDR cursor from outbound
source selection. Every precursor qword has a tag distinct from either
target version. The final ordinary RD64B reads the complete retained
PIF packet after the tested transaction drains. Only the selected
RDRAM qword can change. Both of its words, the rest of the packet,
the local and external sentinels, and the restored PIF packet are checked.
[Fixture and selectors](../si.md#tagged-outbound-si-source-sampling)

Both reciprocal direct SummerCart64 NTSC Expansion Pak boots passed
141 visits. CP0 Count is relative to the target SI offer. The guarded
precursor used the DPC origin and a rising RI BANK bracket 50–52 Count
wide. The target offer followed that edge by +3059…3214 Count with
VI stopped and beam zero. The installed SP WR_LEN PC was `0x801a8384`.

The directed visits at qwords 3 and 7 obtain a dependent cursor
read before offering the eight-byte SP write. The cursor already
identifies the target qword when the later write supplies two fresh
words to the drained packet. The no-observer data visits retain the
same fresh tags at those directed cuts. This establishes source
selection after public cursor arrival at the target qword under
the tested write. It leaves the quiet load's exact sampling clock
and outbound read/read priority open.

| Outbound qword | Cursor value | Directed cursor read | Directed SP write offer |
| --- | ---: | ---: | ---: |
| 3 | +24 bytes | +1423…1439 | +1473…1478 |
| 7 | +56 bytes | +2201…2216 | +2243…2248 |

| Outbound qword | Last quiet new-tag offer | First quiet old-tag offer |
| --- | ---: | ---: |
| 0 | −16…−12 | +16…21 |
| 3 | +1504…1509 | +1534…1539 |
| 7 | +2291…2299 | +2301…2309 |

The table uses cuts where both boots selected the same pair of words.
Measured offers near zero collapsed onto either side of qword 0 when
the SP and SI stores shared the issue path. The qword-0 cursor commonly
showed +8 at the first measured tap, leaving that cursor-to-sample
ordering unresolved. No split qword occurred on either final boot.

The shortest SP_STATUS visitors use the same WR_LEN PC and issue
one local status read before logging. The later read uses an
independent visit. The backing LD and the directed cursor are
also isolated. The detected old/new transitions therefore retain
separate offer, CPU response and data selection apertures.
Direct SP_STATUS was `0x05` at +0…18 Count from the write and
`0x01` at +46…64 in the late visits. Separate outbound polls
bracket BUSY clear at +2572…2616 and raw MI.SI at +2594…2651 across
the two boots.

Matched backing visits saw the new external words after an old PIF
selection. Comparison with unobserved writes in the same Count
residue and overlapping SI-to-RI apertures bounds a qword-3 to
qword-7 sampling interval at +618…1003 Count in a forward cohort
and +678…973 in a reverse cohort. These are signed intervals for
the tested read and write. No matching three-qword cohort bounded
the qword-0 to qword-3 sample gap. The offer brackets above remain
available independently.

Inbound qword 0 changed between an old SP offer at +5580…5584
and a new offer at +5585…5590. For qword 7 the corresponding
repeatable cuts were +6918…6922 and +6928…6935, with both outcomes
at intervening cuts. In the reverse boot a local DMEM tap in that
region changed the final SP selection even with matching Count
residue and intersecting offer and SI-to-RI apertures. An outbound
qword-3 backing tap likewise changed a matched PIF result. The
paired comparison retains such visits independently.

The compact calibration exposed the physical +1160 Count cursor
boundary. Its dependent +1161…1177 bracket still returned +8 bytes
while the reciprocal sweep observed +16 there. The +1160 cut remains
observational. In a separate calibration the +2140 qword-7 cursor
tap still saw +48 once, with fresh data from the later write. SPX1
keeps that visit observational and checks the qword-7 cursor after
the transition. The final compact scorer checks the +800 plateau
with the original #4030 test and bound intact.

Both pinned native engines advanced the +800 cursor to +24 bytes.
In the directed qword-3 visit the cursor had advanced beyond +24,
and in the qword-7 visit it agreed at +56. Both native stacks preserve old
words at the directed late-new offers for qwords 3 and 7. Each exact
native replay completes all 141 visits and fails five graded visits.

| Scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| #4047/1 | `70e3ad0fa854a317fb5f826268e1dd9c8ae2147e7b3b8c3f9b28037205bf1db5` | `ac17b753a0e77eb2a7fdafdc63c710357a7ebc34fb04445b6025d4db7864b92b` |
| #4047/2 | `618f154f70e5ead1385c7fd77cfd7523835b6b5dbe2c4d05b31f6774ba43fe37` | `fefcd5e038c21565614b8029c8f8882bc692a892da1a5c2844656a758e8af26d` |
| #4047/3 | `72289059a05356a3a8327814b193d7ac9c13df385c2da4e8eecee73668b601b8` | `ed990b2e862f532406aeae853c69c1688224957472dc3d42cb749447fec3046e` |
| #4030/1 | `9e99b383572b989e180260fbc49b178972418632fb800e09db72df21e8cd9a0d` | `77abba01400cef9f47d0df929b7582167d64cd77c59a6e062c6441df2a2f0f4b` |

The #4047/3 compact scope passed 14 visits and the parent #4030/1
passed all 304. The warm Default row returned MATCH in 63.829 ms
from USB RUN to test end. The original grade is unchanged. The
host suite ran 481 tests with 42 optional skips. The exact addressed
request SHA-256 is
`dc832a602481c61116184648b39807f036f3eef4c76a88c9dcdff9d7ab67acee`.
The scoped receipt is in
`Accu64Validation/runs/spg1-outbound-source-sample-crossover-1144261cc98e-scoped/`.

## PTR1 PIF endpoint release at SI turnaround

PTR1 `4052/01` and `4052/02` passed all 447 visits per boot on
two independent direct SummerCart64 NTSC Expansion Pak cold boots.
Two more direct cold boots ran #502, then the corresponding PTR1
schedule. Each passed 559 visits and preserved SI error bit 3
from entry through restore. The compact `4052/00` passed all 34
cold visits and its warm Default dispatch reported MATCH in
96.7 ms from USB dispatch to test end. The unchanged PDA1 grade
passed all 607 visits of the `4035/01` control.

The guarded DPC origin and dependent ordinary PIF read set the
opening. The two schedules shift serial phase by 24 CP0 Count
with the same installed worker and data placement. The report
retains the realized Count brackets, RCP phase and RI bank sample.
The in-ROM check requires idle SI and a set raw MI.SI latch on
independent visits at the +7,680 Count RD64B and +2,736 Count
WR64B cuts. At those openings the matched dependent PIF load must
take at least 512 CPU clocks more than the quiet load. The
phase-matched clear-latch pairs add 960–1,152 CPU clocks for
RD64B and 768–864 for WR64B. The first tagged RD64B destination
word precedes raw MI.SI. The idle and raw MI.SI apertures
still overlap for both directions.

The inherited-error runs resolve a separate store outcome. The
table uses CPU clocks from the DMA offer. In each row a store
to the neighboring ordinary PIF word leaves its tag, and the
independent load at that opening still exceeds its quiet control.
The joins match the actual opening, serial and RCP phases and
RI bank sample within each boot.

| DMA | Serial offset, Count | Opening | SW close | LW excess, forward / reverse |
| --- | ---: | ---: | ---: | ---: |
| RD64B | 0 | +13,824 | +13,826 | +2,592 / +2,592 |
| RD64B | 24 | +16,128 | +16,130 | +288 / +288 |
| WR64B | 0 | +5,568 | +5,570 | +576 / +672 |
| WR64B | 24 | +5,472 | +5,474 | +864 / +864 |

Across the sampled phases, the last delayed and first
quiet-duration loads vary by placement and RI cohort. In some
cohorts there is no quiet-duration cut within the dense sweep.
A retained store tag proves visibility by the later observation.
The CPU close stamp cannot date the PIF write. An earlier WR64B
visit that retains the upload word also leaves overwrite as a
possible explanation. The early posted-store-first interlock
withheld the DMA at +96 Count and admitted it at +3,072 Count.
The load-first visits record the actual DMA offer after the
dependent CPU return when the scheduled second slot has passed.

Both reciprocal ares and Mupen64Plus replays returned all 447
visits. Each replay failed four early dependent-load delay
checks inherited from PDA1. Exact components are in the receipts
pinned by reference lock SHA-256
`54e651edc0cf9c971eb3f29062b8928a17a0d104f2bca1e643d5e719b79c7e6e`.

The addressed request SHA-256 is
`a8070d63f4ca48377e23e664aef444fcad384424120e73b5b8a7be3a79ab9f32`.
The unselected qualification ROM SHA-256 is
`956e6211eeb47e64dfe3308542c8a08982be36273bb8596a14a86db922c0664f`.
[Fixture](../si.md#pif-endpoint-release-around-si-dma)

### Shared PDA1/PTR1 launch grid

A warm ALL run flagged PTR1's early neighboring-word RD64B load.
The word-6 guard returned one CPU clock later than in its quiet control,
so the first offer and the dependent load moved to the other Count half.
The read returned the expected word in 18,327 CPU clocks. The quiet
control took 2,008 clocks. Matching pre-change hardware evidence showed
the same one-clock guard shift on an unpaired late visit.

PDA1 and PTR1 keep each raw guard stamp and place both offers on the
48-Count grid from the first guard of the dispatch. A same-address
duration comparison still requires matching issue phase. The original
1,024-clock early and 512-clock post-completion excess checks still apply.
Both reciprocal PTR1 schedules passed 559 visits with inherited SI
error set, including two one-clock guard shifts that the launch grid
absorbed. Eight compact PTR1 dispatches and PDA1's compact and reciprocal
profiles also passed with the same initial latch state.

## SI four-instruction loop release and direct-word recovery

SLR1 #4059 passed both 96-visit selectors on independent NTSC direct-SC64
boots. Mupen m534 passed the same functional checks and the ROM's cadence
grade for both exact cartridges. The grade includes the four-versus-one
idle-poll contrast and the live loop's elapsed time relative to its
phase-matched single-poll control. The absolute busy and reply edges remain
observational.

The warmed reference is a dependent LW from `0xbfc007c8` after a fresh
rising RI BANK bracket. Its Count triplet resolves the phase relative to
the guarded DPC origin. The store, polling LW and reply LW PCs are at
offsets `0x004`, `0x020` and `0x140` from `0xa4001800` for IMEM and
`0x80278400` for cached RDRAM. Polling tests IO_BUSY even when DMA_BUSY
also appears in the raw first status. No SI DMA is offered during the
visit. A separate post-drain MI.SI observation verifies a fresh interrupt
before acknowledgement.

Both console boots give the same marker-relative Count endpoints below
with 22 NOPs before the reply. The opening is the Count sample immediately
before the SW. The status marker follows the last status read.

| Requested history | First poll issue distance | Polls | Store opening | Last status marker | Reply opening | Reply close |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 156 | 3 | 18 | 148 | 1479 | 1854 | 3211 |
| 156 | 7 | 17 | 148 | 1468 | 1843 | 3211 |
| 384 | 3 | 15 | 376 | 1495 | 1870 | 3211 |
| 384 | 7 | 14 | 376 | 1485 | 1861 | 3211 |
| 8400 | 3 | 13 | 8392 | 9370 | 9745 | 11131 |
| 8400 | 7 | 13 | 8392 | 9430 | 9805 | 11131 |

The extra four launch slots move the settled status observation by +60
Count with the same poll count. With the recent reads they move the
status observation by −10 or −11 Count and save one poll. The reply
still closes at the same absolute Count in these pairs. Removing all
polls moves the reply opening earlier by hundreds of Count. Its close
either stays fixed or arrives one 48-Count period later. The adjacent
21- and 23-NOP comparison also exposes one-period alternate outcomes.
The exact electrical BUSY edge and the first idle sample's individual
Count half are unresolved.

The phase-matched reciprocal m534 replay agrees on all six IMEM
22-NOP poll counts and status-return markers. Only the settled
seven-slot reply differs, closing 48 Count later in m534. The forward
replay has a different recorded reference phase. Its short-history
three-slot arm uses one extra poll and reaches the status marker 70 Count
later. The post-boot data isolate a poll-count change from a later
reply slot. The calibrated bounds apply to the post-boot fixture.

The independent #559 PXR1 selector `0x38` passed its existing ROM and
host checks on the same candidate build.

[Exact ROMs, two console packets and signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-si-loop-release-634f63cad2c0-scoped/README.md>)

## Two direct PIF word writes after visible idle

DWP1 #4059 passed all 43 visits in each order on independent NTSC
direct-SC64 boots. At the earliest sampled second offer of +960 Count,
the +864 admission tap still saw IO_BUSY and held the offer in both
orders. The +896 tap saw idle in both orders. After acknowledging the
first MI.SI in the same timed worker, both +960 writes were accepted
and published the guarded second word.

The intervals below are CP0 Count relative to the first offer opening,
except the last two columns. The last column subtracts the matched
sham-first IO_BUSY-clear bracket from the paired one.

| Offer gap | Selector | Pair IO_BUSY clear | Pair raw MI.SI | Pair IO_BUSY clear after SW2 | Paired minus sham |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 960 | both | 2552–2595 | 2533–2571 | 1592–1635 | +681…+767 |
| 1200 | both | 2540–2584 | 2553–2590 | 1340–1384 | +429…+516 |
| 1392 | both | 2543–2587 | 2556–2593 | 1151–1195 | +240…+327 |
| 1632 | 2 | 2532–2575 | 2544–2582 | 900–943 | −44…+42 |
| 1632 | 3 | 2594–2638 | 2607–2644 | 962–1006 | +51…+138 |
| 1680 | both | 2579–2623 | 2592–2629 | 899–943 | −12…+75 |
| 4080 | both | 4948–4991 | 4960–4998 | 868–911 | −43…+43 |

The independent first-only IO_BUSY bounds were 869–913 and 868–911
Count. Subtracting those phase-matched brackets from the +960 second
clear gives 1,639–1,726 and 1,641–1,727 Count between clears, compatible
with roughly 35 serial periods. The early second clear clusters near
the same age from the first write as the second offer moves. Both
orders have overlapping paired and sham brackets by +1,680. The
differing +1,632 outcomes leave the exact serial eligibility boundary
unresolved. The separate IO_BUSY and MI.SI brackets overlap at the +960
offer, leaving their edge order unresolved too. The ROM scores the
positive paired delay at the two interior cuts, +1,200 and +1,392.

Pinned ares a541 and Mupen m541 pass both ROM timing checks when the
experimental pair gate is enabled. With it disabled the paired and sham
brackets overlap at both scored cuts. The gate still leaves an early
admission difference in ares at +960 and a +1,632 phase difference in
both engines. The unmodified SLR1 selector `0` also passed all 96 visits
with its existing cadence grade on the same release build.

[Fixture](../si.md#direct-pif-word-write-pairs-after-visible-idle)
· [Exact ROMs, console packets and native comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-direct-write-pair-969081a21b63-scoped/README.md>)

## DWP1 admission edge and reciprocal recovery

#4059 selectors `4`–`7` passed all 115 visits on each cold direct-SC64
boot. The forward-zero and reverse-one profiles also passed an
independent repeat each. Legacy selectors `2` and `3` passed all 43
visits on the same build.

The earliest *sampled* SI_STATUS opening to admit a second write or
load was +879 CP0 Count on all six boots. Every active tap through
+878 showed BUSY. At 170 of those 180 busy taps, the independent
+924 read already saw MI.SI set. The twelve later held visits still
showed BUSY and had MI.SI clear at +924. All twelve +896 second-write
and dependent-load visits were admitted. The admitted ACK opened
at +934 and closed at +945 or +946, with the second slot at +960.
Overlapping status-read brackets leave the exact BUSY transition
unresolved.

The +895 paired store was held in `5` and admitted in the `7` repeat
with the same 2/3 reference and offer residues and the same status
and MI apertures. The RI BANK-relative opening brackets were
9,556–9,586 and 9,597–9,627 respectively. The CPU residue alone
does not identify the first transfer's service state.

Accepted +960 IO_BUSY-clear brackets clustered at 2,528–2,574
Count from SW1, with individual later brackets at 2,591–2,637.
Several phased comparisons against +1200 or +1392 separated beyond
their polling brackets. All six phase-matched +1632 pair/sham
brackets overlap with signed limits within −14…+75, as do the
same-build legacy visits. The +1536 contrast stayed positive and
the +1680 brackets overlap. The controlled issue and ACK schedule,
settled data checks and original interior timing grades are scored.
The exact serial phase, recovery knee and early service window remain
observational.

The enabled ares a541 replay first admits the pair at +876 across
the four profiles. Enabled Mupen m541 first admits it at +880
forward and +879 reverse, and holds both reverse +896 paired stores.
Ares separates the +1632 reverse brackets by +51…+138 while Mupen
and the console overlap. The two disabled forward controls fail the
existing interior timing grade with their functional guards intact.
[Fixture](../si.md#direct-word-admission-and-reciprocal-recovery) ·
[Exact ROMs, raw packets, and signed comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-write-admission-edge-587654f12374-scoped/README.md>)

## SCT1 cached PIF saved-word turn

#4065 selectors `0x04` and `0x08` each passed 840 visits on independent
direct-SC64 NTSC boots. Each boot matched all 420 pairs by actual serial
opening. Each also matched 419 by actual CPU/RCP phase within the pair.
The exceptional cells remain in the raw packet and are excluded from
the phase-matched contrasts below. Both boots retained the saved first
PIF word `fe000000`, unchanged command bytes, fresh SI IRQ for each
post and restored SI ownership. The first stamp after SW or NOP was
one CPU clock after the slot on every visit.

| LW spacing (Count) | SW minus sham, forward (CPU clocks) | SW minus sham, reciprocal (CPU clocks) |
| ---: | ---: | ---: |
| 64 | +3,168…+3,456 | +3,072…+3,360 |
| 1,248 | +768…+1,056 | +864…+960 |
| 1,416 | +384…+672 | +384…+672 |
| 1,632 | 0…+288 | 0…+288 |
| 1,728 | 0…+96 | −96…+96 |
| 4,096 | −96…+96 | −96…+96 |

The +1,440 Count cut also holds the CPU/RCP phase fixed across the
step within each boot. Moving the store opening by six CPU clocks
changes the LW opening residue from 7 to 13. The sham interval changes
from 2,009 to 2,003 clocks and the posted interval changes from 2,489
to 2,579 on both boots. The signed delay changes from +480 to +576
with the same zero return residue.

At +1,248 Count, three nearby store phases open the LW at serial
residues 13, 18 and 23. On both qualified boots, the sham LW-to-use
intervals are 2,003, 1,998 and 1,993 CPU clocks. The posted intervals
are 2,867, 2,958 and 2,857. The signed delay goes from 864 to 960 and
back to 864, with an unchanged return residue. This is a step in the
absolute return slot with no SP execution, DMA, or new PIF command.
The pilot tapes show that a matched opening does not uniquely
determine which background eligibility path the PIF follows. At some
cuts the extra period originates in the sham. At +1,368 Count, for
example, moving from store phase 2 to 6 changes the sham interval by
+92 clocks and the posted interval by −4 clocks on both qualified boots.

Ares a747 and Mupen m747 pass both final images. At a +64 Count
opening they show +3,072…+3,456 clocks across both orders and retain
the zero return residue at all cuts. On the CPU/RCP-matched reverse
ares packet, +1,248 phase 11 gives +864 versus +960 on the console.
Native comparisons with different realized CPU/RCP phases are retained
as serial-phase comparisons. Neither native pair reproduces the
qualified console's +1,248 phase 11 step. Ares reproduces the
+1,440 Count step in both orders, including the matching reverse RCP
phase. Mupen measures +480 at both openings at its own fixed RCP phase.
The grade uses the physical
early-delay distinction and the serial lattice. The exact eligible background word and the
corresponding IPL Reset state remain unresolved.

The 48-visit Default case passed every phase and restoration check.
Its cold scoped packet records 43.283 ms inside the test and the
unselected-ROM USB preflight passed in 82.252 ms from RUN to TEST END,
including dispatch and cleanup. The unchanged SNW1 /15c holdout
passed all 896 visits on the same candidate.

[Fixture](../si.md#cached-read-after-an-unchanged-pif-data-word-post) ·
[ROMs, packets, native pins and paired observations](</Volumes/TAS-Mini External/Accu64Validation/runs/ipl-first-store-grid-271b5a21eb5a-scoped/README.md>)

## SLP2 absolute SI polling phase and single-read release

The eight #4059 selectors `8`–`0xf` passed 2,288 visits on independent
direct-SC64 NTSC cold boots. The original SLR1 `0` and `1` holdouts
also passed all 192 visits. Each counted visit opens against a
same-slot SW-PC Count replacement, a no-store loop, and a first-status
visitor. The full settled IMEM sweep takes about 422 ms inside the
test. The sweep and the short recent-read control use cold selection
with the neutral PIF packet and clear SI state.

The 96 programmed ages in each order resolve into fewer distinct
IMEM issue brackets. The main 13-to-14 poll boundary is between
projected SW phases 56–57 and 60–61 in forward order and 57–58 and
59–60 in reverse. The late guard at phase 66 through 89 contains
24 visits per order, all with 14 polls. Several early openings see an
additional poll, and one forward visit at phase 26–27 sees 15. The ROM
grades a minimum of 14 polls in the settled late window, along with
the 141-clock recurrence and matched opening. The recent-read scopes
take 14 or 15 polls and retain their own history.

At projected SW phases 77–79, both single-read physical visitors see
IO_BUSY set near absolute issue 18,651–18,653 CPU clocks and clear near
18,681–18,683. These times are from the dependent PIF reference, with
the issue slot bounded by a same-PC Count replacement. The native
forward visitors bracket SW issue at 77–78 and see clear already at
18,559–18,560. Their resolved CPU/RCP reference phase differs from
the physical phase. The native loops also take 13 polls versus 14 on
both consoles. That release shift survives an isolated status read.
MI.SI has its own bracket and can follow a later opportunity than
the observed status transition. Independent visits bound the request
and dependent return, leaving the exact latch instant unresolved.

The forward IMEM and reverse cached-SW packets share 32 distinct
absolute SW brackets at the same CPU/RCP reference phase. At SW phase
78–79 the two paths share their first-poll and exit brackets and take
14 polls. The exact cached-SW ares replay also shares all 96 physical
forward cached SW brackets and the CPU/RCP reference phase. At the
phase 67–68 example it takes 13 polls versus 14, exits 144 CPU clocks
early, and closes the dependent reply one 96-clock slot early. Mupen
exposes a shorter cached redirect in the SW-PC cut and does not pass
the 29–30 Count redirect grade. Preserve that opening discrepancy
separately from its later SI timing.

[Fixture and selectors](../si.md#absolute-poll-count-across-the-serial-period) ·
[Exact request, ROMs, raw packets and native comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/si-poll-release-absolute-phase-00bc6bd5159b-scoped/README.md>)

## SWE1 independent SI word release and read recovery

#4059 selectors `0x10` and `0x11` passed all 624 visits per
order on independent NTSC Expansion Pak direct-SC64 cold boots.
The existing cached SLP2 selector `0xc` passed its 384 visits
on the same base ROM. Each full SWE1 scope took about 0.710
seconds inside the guest. The scopes use the saved neutral cold
PIF context and run on demand.

The preceding dependent word-2 read, guarded DPC Count origin
and fresh RI BANK bracket identify each visit. The table uses
CPU clocks after the scheduled +16,800-clock reference marker.
At the settled higher opening, the SW-PC cut is at projected
serial phase 61–62 in forward order and 62–63 in reverse.

| Observation in the settled higher opening | Forward SC64 | Reverse SC64 | Phase-matched ares |
| --- | --- | --- | --- |
| Raw SI_STATUS at +1,907 | `0xbb3` | `0xbb3` | `0x1000` |
| Raw MI at +1,907 | 0 | 0 | 2 |
| Last busy → first idle issue | +1,949 → +1,951 | +1,949 → +1,951 | idle at +1,907 |
| Last MI.SI clear → first asserted issue | +1,955 → +1,967 | +1,955 → +1,967 | asserted at +1,907 |
| PIF dependent close at the +1,707 offer | +5,568 | +5,568 | +5,568 |
| Posted-minus-sham PIF close at the +3,497 offer | +96 | +96 | 0 |
| Posted-minus-sham PIF close at the +4,307 offer | 0 | 0 | 0 |

The status load issued at +1,951 returns at +1,976. The MI load
issued at +1,967 returns at +1,980. Their read apertures overlap.
These are CPU observation boundaries. The lower-to-higher settled
SW translation adds one 96-clock period to the early PIF close
on both boots with the same read offer. Moving the preceding
read later adds multiple periods in several histories, with a
separate change at the register observations. The newest history
retains busy or clear-MI samples as late as +2,367 and the settled
guards pass at +2,607. The intermediate transition in that history
remains bounded by those observations. The phase-matched ares
sample shares the early PIF close while exposing both completed
register values early. One common uniform displacement cannot
account for the three observations. Mupen has a distinct 29-Count
early SW-PC cut and fails the isolated status and IRQ guards.

The addressed request SHA-256 is
`11ed47308529ef1ca4bce07b5024b53efc8a9ddb9ad79856ea8e6c45baf344bf`.
[Fixture](../si.md#independent-si-word-release-irq-and-read-recovery) ·
[ROMs, packets, signed comparisons and native pins](</Volumes/TAS-Mini External/Accu64Validation/runs/si-word-admission-versus-completion-11ed47308529-scoped/README.md>)

### Settled SWE1 interior

The revised #4059 `0x10` and `0x11` each passed 624 visits on
separate NTSC Expansion Pak direct-SC64 cold boots. The forward
run resolved DPC-relative phase 0. The reverse resolved phase 5
and placed the slot-114 SW-PC cut at +173–174 CPU clocks. In both
runs slot 114 kept IO_BUSY set and MI.SI clear at +1907. The
dependent posted read issued at +1707 closed at +5568. The paired
no-store visit closed at +3744. Hardware slot 94 closed at +5472
in phase 0 and at +5568 in phase 5, so it remains a control.

The a755 research executable fails both selectors on the revised
ROM. In the phase-3 comparison against the retained hardware, slot
96 shares the prior opening at 11429–11430, prior return at
13439–13440, pre-SW stamp at 16897–16898 and SW-PC substitution at
16957–16958. Its status and MI observations close at +1931 and
+1920 in both captures. The console still has `0xbb3` and clear
MI.SI. The emulator has `0x1000` and asserted MI.SI. The console
reply closes at +5568 and the emulator reply at +5472. The exact
pairs use the measured prior-return class, guarded DPC phase and
independent SW-PC cut. Across the two candidate boots and the
retained console observations, slot 114 supports the interior
bound, including the observed one-period prior-read deferral.

[ROMs, receipts, retained scout and exact phase comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/si-settled-interior-release-d52457240dd8-scoped/README.md>)

## RSC1 cached SI store and redirect timing

#4059 `0x12` and `0x13` each passed 504 visits on independent
NTSC Expansion Pak direct-SC64 cold boots. The SLP2 `0xc` and
SWE1 `0x10` holdouts passed 384 and 624 visits. The legacy
compact #4059 row passed in 164.849 ms. The new comparison
requires the cold neutral fixture and remains on demand.

At settled slot 86 in phase 2, the SW-first and delay-slot IMEM
routes share the scheduled SW bracket at 16890–16891 and the
prior return at 13440–13441. Their SW replacements differ by
56 CPU clocks and both dependent reads close at +5472. At slot
100, the matched scheduled SW bracket is 16904–16905. The
SW-first and delay-slot IMEM replacements are 16904–16905 and
16962–16963. Their replies close at +5472 and +5568. The reverse
phase-5 slot 100 reproduces the reply separation with a matching
prior return and a 58-clock difference in the replacements.
Occasional later replies by a whole period remain legal.

At the phase-2 slot 114 control, the independent status and MI
taps have the same openings on both routes. The delay-slot
route sees IO_BUSY and clear MI.SI. The SW-first route sees idle
and asserted MI.SI. These observations precede any polling and
give a serial-service contrast without assigning an internal
acceptance or latch timestamp. m773 fails the two late register
checks in both orders with valid SW replacement timings. Its
forward reply is also one period early. The new console captures
used DPC phases 2 and 5, and m773 used phase 3. The retained SLP2
capture remains the exact phase-3 hardware/m773 poll comparison.

[Receipts, measured route pairs and scorer challenges](</Volumes/TAS-Mini External/Accu64Validation/runs/si-release-redirect-control-58efeaf833bc-scoped/README.md>)

## SUL1 cached target supply and SI response

#4059 `0x14` and `0x15` passed 486 visits each on independent
NTSC Expansion Pak direct-SC64 cold boots, at realized phases 0
and 5. The reciprocal scouts also include matched phase-2
measurements in both visit orders. An additional 486-visit
reverse boot passed at phase 3, exercising the late grade in
both orders. The neutral cold fixture remains on demand.
RSC1 `0x12` and SWE1 `0x10` passed all 504 and 624 holdout
visits. The compact #4059 row passed in 154.875 ms.

In the phase-2 forward scout, the delay-slot reply with only the
second line cold changes between slots 98 and 100. At slot 100,
the matched warm and first-cold delay-slot replies close at
+5472 CPU clocks. The second-cold reply closes at +5568, with
the same prior-return bracket [13440,13441], pre-SW bracket
[16902,16903] and observer issue at 18507. The second-cold
SW-first control stays at +5472. The target tags show the
entry line valid and the next line refilled. A phase-2 reverse
scout also sees +5568 at slot 100 with a different prior-return
class. At slot 102 the matched phase-2 comparisons admit both
+5472 and +5568.

At the final phase-0 slot 114, the second-cold reply moves from
+5472 to +5568 with either SW placement. The before-JR sham SW
replacement stays two clocks after the pre-SW Count. The
before-JR no-store reply stays at +3744 with the same prior
history and observer issue. Its first target bracket
[16964,16965] moves to [16974,16975] in the posted reply visit.
The independent +1907 MI tap stays asserted with SW first and
is clear with the second line cold in the delay-slot route.
This control leaves shared return traffic and the posted path
as possible contributors. The guest grades the late delay-slot
guard and retains the middle of the sweep as observations.
In the final phase-3 reverse boot at slot 114, warming both
lines or moving SW before JR gives +5472, idle, and asserted
MI.SI in the matched prior-return class [13439,13440].
The second-cold delay-slot visits give +5568, IO_BUSY, and clear
MI.SI.

The first scored reverse boot exposed two previous replies
deferring by two whole serial periods. Both pre-SW brackets,
target brackets, and observer cuts agree with their phase-0
scout controls. The final grade accepts whole-period returns
with the verified aperture and restricts the late guard to
its calibrated prior-return classes. Replay of those two
original rows and the reciprocal scout controls verifies the
repair. The wrong-tag, missing-stall, moved-aperture, sham
replacement, early-reply and early-register counterexamples
reach failing ROM verdicts.

The phase-2 m783 and a784 RSC1 replays reproduce the original
slot-100 IMEM discrepancy. Both subsequently pass the final
SUL1 forward scope at phase 2, including the late guard. Their
slot-100 second-cold delay replies both close at +5472 with
the nominal prior return. The matched phase-2 console scout
with the +5568 reply is retained with its full target brackets.

[Scoped ROMs, raw receipts, matched visits and scorer challenges](</Volumes/TAS-Mini External/Accu64Validation/runs/si-target-supply-ladder-92eba18fae57-scoped/README.md>)

## SCX1 SI reply and release across reference delays

#4059 `0x16` and `0x17` passed 498 visits each at realized
phases 5 and 3 on separate NTSC Expansion Pak direct-SC64 cold
boots. SUL1 `0x14` and `0x15` both passed all 486 holdout
visits. Compact #4059 passed in 159.846 ms. The test keeps
the cold neutral context and the SUL1 slot-102 write.

In the forward second-cold delay-slot treatment, the no-write
reply at +3515 closes at +5472 with the original reference
delay and at +5568 with the shifted delay. The two visits
share serial residue 95 relative to the DPC origin, prior
return [13439,13440], pre-SW bracket [16903,16904], both
target brackets [16951,16952], and cache tags. The reference
load opens 349 and 1116 CPU clocks after the upper BANK
stamp and takes 1968 and 2049 clocks. The +3509 no-write
replies both close at +5472, and the +3521 no-write replies
both close at +5568.

In the reciprocal second-cold SW-before-JR treatment, the
no-write reply at +3509 gives the same one-period separation
at serial residue 63. The following +3515 no-write replies
both close at +5472. That reversal leaves the exact
read-admission transition unresolved. Across strict pairs, 7
of 60 forward and 5 of 57 reverse no-write replies change.
The posted replies change in 10 of 59 pairs in each order,
with a two-period gap in one forward warm pair.

At +1707 in the forward second-cold delay-slot pair, the
posted reply moves from +5472 to +5568 and both no-write
replies close at +3744. Separate matched visits at +1847 see
IO_BUSY set and MI.SI clear under both reference delays. At
+1887 both see idle and asserted MI.SI. Other register cuts
vary, including MI.SI at +1923 in that forward treatment.
The no-write data establish that the reply can move without
delaying a write. The independent register visits do not
identify the hidden admission state of a particular posted
reply. SCX1 scores the verified apertures, data, controls and
clock bounds while allowing either whole-period response.

The earlier SUL1 reciprocal pair at slot 102 matches the
six-clock DPC phase and the reported local apertures. Its PIF
reference ages have residues 20 and 80 modulo 96 relative to
the per-boot DPC origins. The SCX1 paired comparison uses
the two delay treatments within each boot and matches the
full recorded residue against their common origin.

The pinned phase-2 a790 and m786 builds pass the final scope.
Changing only their background-origin option also moves
matched no-write replies in both directions. The native and
original-console packets retain their separately realized
phases and absolute ages.

[Scoped ROMs, raw receipts and scorer challenges](</Volumes/TAS-Mini External/Accu64Validation/runs/si-supply-context-25ec5a1879bb-scoped/README.md>)

## GSO1 SI store after a recognized PIF guard

#4059 `0x18` and `0x19` passed all 108 visits per order
on separate NTSC Expansion Pak direct-SC64 cold boots.
Each visit acquired a known position 75 or 76. The final
forward and reverse guard phase/residue pairs were 0/30 and
5/83. The earlier register-graded forward capture realized
3/63, also seen in the original SCX1 comparison. The store
gate targets DPC phase zero. The guard ring, both target
stamps, tags, independent SW cut, BANK brackets and five
dependent closes are retained.

The table gives the first posted close in serial words from
guard 76, for the nominal skew in both orders. It agrees
with PST1's prompt candidate and the path from moving it
one word later for the cold delay-slot store. The first
reply at candidate 77 changes by three serial periods
because the following read encounters the two blocked words.
At candidate 79, nominal and one-word-late write candidates
both reach eligible word 81.

| Nominal candidate | Warm delay slot | Second-cold delay slot | Second-cold SW before JR |
| --- | ---: | ---: | ---: |
| 77 | 66 | 69 | 66 |
| 78 | 69 | 70 | 69 |
| 79 | 70 | 70 | 70 |
| 81 | 70 | 71 | 70 |

The no-write visits at candidate 77 all follow the five
closes at words 48, 79, 110, 141 and 172. In the earlier
reverse capture the second-cold delay reply and its early
register visits share
the position-76 suffix `12a042a`, scheduled SW bracket
[1010,1011] and target brackets [1054,1055]. The visits at
+1867 see IO_BUSY and clear MI.SI. The +1937 visits see idle
and asserted MI.SI. The warm and SW-first controls already
see idle and asserted MI.SI at +1867. These independent
cuts distinguish a later write terminal in the guarded
fixture from a delay limited to the following read.

The posted recovery sequence alone can still fit an extra
observation deferral in the cases where it fits a late SW.
The original unguarded SCX1 visits do not carry the suffix
needed to select their active background word. In the
guarded forward comparison, both research builds reproduce
the nominal candidate distinctions. At candidate 78 with a
+6-clock skew they also take word 70 on two paths where the
console takes word 69. Phase-3 captures retain their
different full reference residues.

The short, second-cold delay controls retain a 46-clock
pre-store-to-target interval with an unchanged BANK bit in
both orders. The changed-BANK control in the reverse order
also has 46 clocks. The scout's shorter sham missed the
observer gate twice on changing-BANK SW-first visits. Its
longer final window keeps these conditions measurable,
while passive BANK brackets leave exact refill overlap
unresolved.

The final ROM also passed all 498 visits in the reciprocal
SCX1 `0x17` holdout. Its unchanged #4059 Default row ran
the SLR1 check in 161.028 ms from USB command to test end.
The guarded sweep stays on demand. It reacquires a full
history for each treatment and uses independent boots for
the reciprocal order. The TAS-Mini validation archive
`si-guarded-cold-offer-c685f035c227-scoped` retains the scoped
ROMs, raw receipts, exact phase comparison and grader challenges.

## SLW1 RSP competition at a settled SI word

All 3,438 new original-console visits pass across ten reciprocal
direct-SC64 NTSC scopes.

The two traversal orders cover a frozen empty DPC register offer and a
one-qword SP DMA. In separate visits the CPU observes DPC_END, DMA busy,
or the destination word at the matched SW PC. The RSP-local cuts also
observe busy and data separately. At DMA runway 218, the forward
same-row cut changes between programmed slots 12 and 13. The adjacent
row changes between slots 17 and 18 with the same request and release
bracket. Both orders give a five-slot displacement, or 7.5 CPU
clocks in the programmed RSP schedule.

The adjacent-row DMA near the IMEM SW moves the last poll marker six
CPU clocks later in both orders at equal measured SW and CPU/RCP
phase within each comparison. The poll count stays fixed. A dependent
reply can still return in the same serial slot. The matched cached
visit at phase 60–61 also adds six clocks to the last poll marker
with the same reply slot in both orders. The earlier cached DMA overlap
can move the SW-PC cut itself. Independent SI and MI observations keep
their own read windows. Single-serial-slot differences also occur in
controls at the same measured opening. The measurements distinguish a
downstream timing contribution from opening displacement. The separate
SI command and data deadlines remain unresolved.

The pinned native builds retain the local DMA payload and restoration
checks. Both report status and IRQ endpoint differences in the new
cached scopes. Their cached SW-PC replacement intervals differ from
the original console, and Mupen also retains the shorter redirect in
the unchanged parent. These are separate comparisons.

[Fixture and selectors](../si.md#rsp-command-and-data-competition-at-a-settled-si-word) ·
[Qualification, ROMs, raw packets and timing sets](</Volumes/TAS-Mini External/Accu64Validation/runs/si-word-command-payload-competition-01bc509cb28f-scoped/README.md>)
