# Research coverage

The unified ROM runs independent, first-party reimplementations. The original
SM64-workspace fixture identifiers below identify the provenance of the silicon
expectations. Accu64 builds without that workspace. Existing machine profiles
or baselines do not become physical screenshots or observations of this ROM
until it has been run under those conditions.

| Accu64 IDs | Physical fixture or scope | Hardware behavior |
|---|---|---|
| 1 | Accu64 recovery control | Ordinary CPU breakpoint, recovery trampoline, per-test cleanup and continuation |
| 10–13 | `pif-icache-chip-n64-01` | Actual SP DMA update behind a warm I-cache line, mismatched and matched Hit and Index Invalidate controls |
| 16–18 | [COP1 conversion exceptions](cpu.md#cop1-conversion-exceptions) | Signed word conversion bounds, NaN and infinity conversions, and masked and enabled Inexact behavior |
| 20–31 | `count-read-cost-n64-01` | Six warm cached CPU Count producer/consumer arms, two extremes per arm |
| 32–35 | [D-cache index writeback and invalidate](cpu.md#d-cache-index-writeback-and-invalidate-timing) | All 512 indices resident with four dirty populations, signed timing, exact writeback/refill checks and RCP activity witnesses |
| 40–56 | [Wide integer and control flow](cpu.md#wide-integer-and-control-flow-checks) | Exact 64-bit ALU, compare, shift, multiply and divide results, paired byte walks, and delay-slot and tail-jump controls |
| 100–199 | [Boot measurements](boot.md) | ELF entry and first C statement, boot metadata, runtime init and raw CP0/RCP state. Early open-IPL3 capture is optional |
| 200–201 | SP DMA skip/stride | CPU launch, both directions, two aligned rows, untouched gaps and final cursor/LEN |
| 204–207, 260–274 | SP BREAK status/control ordering | 19 physical arms, including immediate or padded INTR_BREAK changes, pending MI, branch delay slot and immediate SP_STATUS reads |
| 210–228 | SP MEM_ADDR selector behavior | All nineteen existing selector/target arms with actual SP local/DRAM changes |
| 229–232 | After-HALT SP latch, short read and immediate operands | Destination, cursor and bus poll observations. Adjacent COP1 and canonical operands have reciprocal controls |
| 233 | [RSP scalar store aliases](rsp.md#scalar-store-opcode-aliases) | Aligned, unaligned and wrapping DMEM footprints with a separate tagged BREAK and raw SP IRQ |
| 240–259 | RSP-issued SP DMA stride matrix | All twenty hardware width/count/skip combinations, both directions, with data, untouched guards, cursors and residual LEN |
| 275–276 | IPL3 RDRAM clear source | CPU-issued 8-byte DMA into halted SP IMEM. The in-range control verifies the source pattern. The above-8-MiB case records zeroes, mirrored low RAM, unchanged IMEM, or other data |
| 277–278 | [Long SP DMA visibility](rsp.md#progressive-long-reads) | RSP-issued 64-row strided reads into DMEM and IMEM, with CPU Count brackets for both cursors, an early RSP DMEM marker and full final-bank verification |
| 279–281 | [CPU-to-RSP cache publication](rsp.md#cpu-to-rsp-cache-publication) | KSEG1/KSEG0/KSEG1 brackets and RSP DMA payload checks around D-cache writeback, with uncached-store and neighboring-line controls |
| 282–284 | [RSP-side MEM_ADDR during IMEM DMA](rsp.md#rsp-side-mem_addr-during-imem-dma) | RSP-issued short, long, and boundary-crossing IMEM reads followed by RSP BUSY/DRAM/MEM/DRAM/BUSY brackets |
| 285–288 | [IMEM DMA address alignment](rsp.md#imem-dma-address-alignment) | RSP-issued IMEM reads with independently varied source and destination low bits, exact payload and guards, and final cursors |
| 289–291 | [D-cache Hit Writeback tag and eviction](rsp.md#d-cache-hit-writeback-tag) | TagLo after fresh fill and across Hit Writeback D, plus separate same-index eviction checks with and without writeback |
| 292–294 | [SP interrupts during RSP DMA](rsp.md#sp-interrupts-during-rsp-dma) | Two RSP assertions separated by CPU ACK, with immediate and delayed ACK arms and a single-assertion control |
| 295–297 | [DP FullSync with two SP interrupts](rsp.md#dp-fullsync-with-two-sp-interrupts) | Matched SP assertions with no DP or DP pending before or after SP2, raw MI/SP samples, and callback order |
| 298–299 | [CPU timing with a resident RSP or SP DMA](rsp.md#cpu-timing-with-a-resident-rsp-or-sp-dma) | Matched hot compute and cached load/store workloads, paired signed Count differences, and witnessed SP read/write overlap |
| 300–304 | `dpc-start-gclk-n64-01` | Empty, NOP and FullSync controls, settled cursor/clock and MI.DP behavior |
| 305 | [Wrapped low-RDRAM FullSync](rdp.md#wrapped-low-rdram-fullsync) | Independent second raw MI.DP during SP execution, low-address fetch, masked opcode and queued START |
| 306 | [Covered COPY triangle and FullSync stall](rdp.md#covered-copy-triangle-and-fullsync-stall) | Manual-only COPY16 stall with pre- and post-triangle FullSync, raw MI.DP and DPC state, raster markers, and independent control arms |
| 307–308 | [COPY32 rectangle](rdp.md#standalone-copy32-rectangle-and-fresh-start) | Two exact pixel patterns, post-copy marker, acknowledged FullSync and fresh START. [CRF1](rdp.md#copy-rectangle-footprint-and-packing) crosses span length and X alignment with a matched COPY16 control. |
| 309 | [Queued START and END behind a wrapped range](rdp.md#queued-start-and-end-behind-a-wrapped-range) | Bounded low wrap with both pending flags, START-only and NOP controls, separate RSP notification and DP acknowledgements |
| 310–377 | `dpc-status-pairs-n64-01` | All 68 CPU and RSP clear/set combinations, repeated readback and unchanged cursor |
| 380 | [VI queue across graphics receive](rdp.md#one-entry-vi-queue-across-graphics-receive) | Matched graphics completion before and during a VI deadline, separate raw VI and handler brackets, and independently varied title-style work around a ready graphics receive |
| 388 | [Scalar operand visibility within a wrapping IMEM row](rsp.md#rsp-operand-visibility-within-a-wrapping-imem-row) | Row-tagged LUI results at a taken call target and a return delay slot, with resident and drained controls |
| 392 | [DMEM FC0 and RSP completion timing](rsp.md#scheduler-timing-with-scratch-data-at-dmem-fc0) | Identical RSP instructions and DMA with a changed scratch word after launch, raw MI.SP and signed paired timing |
| 393 | [Queued successor during a maximal IMEM read](rsp.md#queued-write-during-a-maximal-imem-read) | Active BUSY/FULL and row/cursor brackets, queued write promotion and data, and raw MI.SP before and after a separately requested BREAK |
| 394 | [Fetch position and DPC offer before a queued write](rsp.md#fetch-position-and-dpc-offer-before-a-queued-write) | Copied versus resident instruction from the same active row, DPC offer before successor admission, and raw MI.DP and MI.SP |
| 395 | [Sequential DMA START-to-NOP timing](rdp.md#sequential-wrapping-dmem-and-imem-reads-before-dpc-admission) | Signed Count result for the immediate zero-spacing arm, with separate drained and first-DMEM witnesses in 390 |
| 396 | [RSP cursor at the queued write offer](rsp.md#rsp-cursor-at-the-queued-write-offer) | Paired RSP pre-WR_LEN cursor with early CPU SP polls or Count-only waiting, plus an equal-PC NOP control and a register-only CPU observer at the same VI phase |
| 397 | [Adjacent scalar producers at one IMEM boundary](rsp.md#adjacent-scalar-producers-at-one-imem-boundary) | Resident and DMA-copied operands at the same instruction addresses, with the selected DPC START and queued successor |
| 398 | [RSP retirement under the ID 396 IMEM transfer](rsp.md#retirement-under-the-id-396-imem-transfer) | Matched taken and straight-line scalar schedules, halted DMA, and separate offer, observer and bandwidth measurements |
| 399 | [Same-address branch during wrapping IMEM DMA](rsp.md#same-address-branch-during-wrapping-imem-dma) | Taken versus untaken at one BNE address, positive redirect control, DMA-idle control, opposite fetch lane and signed cursor and completion brackets |
| 400–411 | `ai-final-beat-physical-01` | Twelve descriptor controls at two rates, BUSY vs LEN, first and queued IRQs, drain |
| 412–417 | `ai-dac-clock-physical-01` | Five silent absolute-period observations and the even/odd divider relationship, with sustained and replenished buffers |
| 500–507 | SI busy read and input-independent overlap | Eight empty-command reads, busy register rejection, interrupt count, sticky error and eight-byte overlap |
| 510–544 | Live PIF and controller detection | Individual and batched INFO, neutral READ, and reset/identify. Check absent response flags and retained bytes. Compare NTSC completion brackets for each command and controller count |
| 545–546 | [SI read destination visibility](si.md#si-read-destination-visibility) | Known physical sentinel, cached command alias, BUSY and MI.SI brackets, both DMA directions, and detected controller presence |
| 559 | [Direct PIF write completion ownership](si.md#direct-pif-write-completion-ownership) | Single, adjacent and idle-and-ACK stores, WR64B drain and raw IRQ, bounded late-IRQ check |
| 585 | [Cartridge EEPROM write timing](si.md#cartridge-eeprom-write-timing) | Isolated EEPROM scratch, paired write-reply gaps and packet shapes, readiness bounds, 12 ms pacing, and verified restoration |
| 586–587 | [SI completion during CPU polling](si.md#si-completion-during-cpu-polling) | Matched bounded waits for an SI callback, with a NOP or a Count read in the polling loop |
| 588–590 | [Default cartridge EEPROM observations](si.md#default-cartridge-eeprom-observations) | EEPROM capacity, single-block read timing, and verified writeback of the original block |
| 591–595 | [Cartridge EEPROM bulk timing](si.md#cartridge-eeprom-bulk-timing) | On-demand 512-byte read and independent 8-, 16-, 32-, and 512-byte writeback measurements |
| 596–597 | [Cartridge EEPROM busy probes](si.md#capture-a-retail-eeprom-run) | Raw READ and second WRITE, paired controls, surrounding status timing, and verified restoration |
| 600 | IPL3 compressed-loading prerequisite | PI RDRAM address readback during a cartridge DMA launched with a KSEG0 destination |
| 601–610 | [Cartridge ROM header](boot.md#cartridge-rom-header-observations) | Title, product code, region, revision, CRC1, and CRC2 from the boot cartridge |
| 699 | [Paired FR modes for COP1 packing](cpu.md#paired-fr-modes-for-cop1-packing) | Identical hot packing kernels under FR=0 and FR=1, signed dependency and operand contrasts, packed words and COP1 state restoration |
| 700–763 | `reference-cache-cop1-n64-01/02` | Integer and COP1 memory timing with invalid, hot, clean-conflict and dirty-conflict lines, plus load, store and dirty-victim checks |
| 764–780 | `reference-fpu-issue-n64-01/02` | Matched NOP, independent and dependent single-precision issue timing with register and FCSR checks |
| 781–795 | [`reference-cache-refill-n64-01`](cpu.md#lw-refill-history-and-load-use-timing) | Isolated and streamed integer LW refills, shuffled same-address stream, and adjacent load-use timing at fixed instruction addresses |
| 800–853, 860–889 | [Concurrent gameplay peripherals](contention.md) | VI with RDP/audio/SP/PI/SI combinations, marginal-cost controls, scanline and CPU phase sweeps, refresh-anchored variants and per-device overlap/data witnesses. Eight-coordinate PI, SI and refresh-anchored cohorts run by default. Full sweeps run on demand |
| 900–998 | [Memory access timing](memory.md) | Sixteen paired cache/load/store/fetch/address-locality and SP/VI/RDP/AI/PI/SI contention probes; fine/coarse phase sweeps, refresh-bank synchronization with measured polling uncertainty, data and overlap controls |
| 1021–1023, 1035–1037 | [CPU and wrapping DMEM DMA](rsp.md#reciprocal-cpu-and-wrapping-dmem-dma-bandwidth) | Reciprocal bus contention, DPC command admission and fetch brackets, maximal progress and bank placement, matched descriptor length and source |
| 1027 | [Ordinary DMA prefix to BREAK](rsp.md#ordinary-dma-prefix-to-break) | Matched no-DMA, serial read, serial write and mixed BUSY/FULL arms with cached CP0 Cause timing, drain, terminal cursors and full payload guards |
| 1028 | [Single-row DMA page splits](rsp.md#single-row-dma-page-splits) | One and 32 serial reads, no-DMA and matching address-alignment controls, two page pairs, signed Count, terminal cursors and payload guards |
| 1029 | [DMA-idle branch release phase](rsp.md#dma-idle-branch-release-phase) | Eight release offsets with paired cached Cause and three SP_STATUS schedules, raw Count brackets, work and ACK |
| 1030 | [DMA-idle BREAK and branch loop length](rsp.md#dma-idle-break-and-branch-loop-length) | Immediate BREAK and two loop lengths at eight release offsets, cached Cause edges and signed length contrasts |
| 1031 | [Single-row DMA page seam](rsp.md#single-row-dma-page-seam) | Identical 320-byte parcel-size controls, signed quiet BREAK and one-shot joint active cursor samples |
| 1038 | [Serial 512-byte SP DMA rounds](rsp.md#serial-512-byte-sp-dma-rounds) | Isolated read and write BUSY apertures, quiet matched no-DMA, read/read and read/write rounds, in-page and split geometry, raw IRQ and guards |
| 1039 | [RSP-side 512-byte DMA visibility](rsp.md#rsp-side-512-byte-dma-visibility) | Single reads and writes, in-page and seam geometry, two fixed BUSY samples, repeated wait reads, matched NOP and CPU BREAK brackets |
| 1040 | [CPU DMEM read during queued RSP DMA](rsp.md#cpu-dmem-read-during-queued-rsp-dma) | Single uncached progress load at two offsets, one DMA vs queued chain, independent BUSY/FULL and BREAK/ACK. On-demand DLG1 sweeps matched local-port, guard, payload and cursor taps. |
| 1041 | [SI publication at a later SP source row](si.md#si-publication-at-a-later-sp-source-row) | Real neutral SI commit before/after a live source marker, disjoint control, exact DMEM word and resident/updated IMEM instruction |
| 1042 | [SI publication after RSP BREAK](si.md#si-publication-after-rsp-break) | Matched running and halted wrapping IMEM DMA, exact final-row readback with early, after-drain and disjoint SI publication |
| 1043 | [CPU DMEM read at DMA ownership rollover](rsp.md#cpu-dmem-read-at-dma-ownership-rollover) | One queued successor at the same local address, reciprocal Count sweep, matched no-load promotion observations and exact returned patterns |
| 1044 | [Eight-byte DMEM write behind a maximal IMEM read](rsp.md#eight-byte-dmem-write-behind-a-maximal-imem-read) | Queued cross-bank write, primary cursor ownership, post-offer source stores, guarded visibility and independent BREAK |
| 1045 | [Wrapping IMEM DMA at paired refresh phases](rsp.md#wrapping-imem-dma-at-paired-refresh-phases) | Matched BANK-edge release offsets, native clocks, rows 4/128/250, and independent outgoing publication and BREAK |
| 1048–1049 | [RSP retirement with VI running](rsp.md#retirement-with-vi-running) | Empty vertical window and active scanout at three matched beam phases |
| 1050 | [Autonomous second wrapping READ](rdp.md#autonomous-second-read-timing) | CPU-handoff and autonomous arms, separate second admission/drain and BREAK, fixed Count cursor cut and payload |
| 1100 | [Texture-load completion](rdp.md#texture-load-completion) | Matched NOP, LoadSync and LoadBlock timing, RGBA16 COPY control and TMEM publication |
| 1101 | [SIG2-clear BREAK with graphics pending](rsp.md#sig2-clear-break-with-a-graphics-completion-pending) | Prior DP ACK and normal SP notifications, later graphics retirement, and SIG2-clear BREAK with IRQ and no-IRQ controls |
| 1102–1105 | [COPY16 opcode 0D geometry](rdp.md#copy16-opcode-0d-and-edge-step) | Empty and straight-sided controls and a depth-compare cross, with separate fetch, framebuffer, final marker and raw IRQ checks |
| 1106–1107 | [Queued wrapping IMEM DMA across HALT](rsp.md#queued-wrapping-imem-dma-across-halt) | CPU and RSP silent HALT, BREAK and explicit task interrupt, with independent DMA drain, copied instruction, SI and blocked DPC checks |
| 1108 | [Mixed incoming IMEM and DMEM FIFO](rsp.md#mixed-incoming-imem-and-dmem-fifo) | Early and after-drain strided incoming successor, aligned placement, both LEN aliases, BREAK and raw MI.SP ordering |
| 1109 (manual) | [Frozen and blocked COPY16 ranges](rdp.md#frozen-and-blocked-copy16-ranges-with-pending-start-and-end) | Accepted and stalled predecessors, START/END pending, separate SP ACK and successor raster witness |
| 1119–1120 | [Multi-row LoadTLUT and FullSync](rdp.md#multi-row-loadtlut-and-fullsync) | Manual forward stall and reversed-S no-op, prior list and single-row controls, raw DP and END, tagged TMEM and framebuffer guards |
| 1121–1123, 1148–1150 | [LoadBlock history before LoadTile](rdp.md#loadblock-history-before-loadtile) | Signed-span and before/after FullSync controls, retained texture state, ordinary and bounded wrapped RDRAM ranges |
| 1124 | [Deferred FullSync with an unread FIFO tail](rdp.md#deferred-fullsync-with-an-unread-fifo-tail) | Bounded equal END, empty and unread tails, raster versus direct delivery, CMD_BUSY and raw DP with recovery |
| 1126 | [Tagged COPY16 render line pitch](rdp.md#tagged-copy16-render-line-pitch) | Matched LINE=2 and LINE=3 render tiles, two pixel rows, decoded TMEM tag addresses and stall controls |
| 1145, 1151 | [Graphics RSP yields with a live list wrap](rdp.md#graphics-rsp-yields-with-a-live-list-wrap) | Reciprocal linear and wrapped ownership, two yields and audio interleaving, independent successor and renderer drain timing |
| 1147, 1152 | [Shade-only framebuffer read and force-blend timing](rdp.md#shade-only-framebuffer-read-and-force-blend-timing) | Two covered widths, zero-width control, early CURRENT, separate color and signed DP contrasts |
| 1153 | [CPU work at paced END deadlines](rdp.md#cpu-work-at-paced-end-deadlines) | Cached and register shadow schedules, real END writes, bulk polling controls, separate CPU issue and device timing |
| 1154 | [Short SP DMA at matched END deadlines](rdp.md#short-sp-dma-at-matched-end-deadlines) | Read-only and read/write DMA against actual idle-SP END replays, reciprocal draw order, signed cursor and DP timing |
| 1155 | [Drained whole-command ring restart](rdp.md#drained-whole-command-ring-restart) | ACKed old whole-command range, same-START shorter and lower-START restart, two distinct fill markers and raw DP acknowledgements |
| 1156 | [Short single-row SP DMA at matched END deadlines](rdp.md#short-single-row-sp-dma-at-matched-end-deadlines) | In-page/split 320-byte reads and 176-/8-byte writes, blank/visible VI, signed cursor/CURRENT/DP by matched END. On demand, [MRH1](rdp.md#medium-single-row-sp-dma-visibility) adds head/tail visibility and BUSY brackets for 72-/200-byte reads and 112-byte writes. [MRH2](rdp.md#paired-busy-and-tail-publication-for-72-byte-sp-reads) pairs RSP-local BUSY and tail samples on the same 72-byte reads. [MRQ1](rdp.md#queued-rsp-issued-medium-dma-successor) samples admission and successor publication for reciprocal 200-/72-byte pairs. [MRQ2](rdp.md#predecessor-tail-and-queued-dma-admission) adds isolated and adjacent predecessor-tail and cursor observations. [MRQ3](rdp.md#third-sp-read-during-predecessor-drain) checks where a third read writes during admission. [MRQ4](rdp.md#third-sp-read-source-length-and-local-address) crosses third read size with the address-write slots. |
| 1157 | [Command fetch and raster work under the same SP DMA](rdp.md#command-fetch-and-raster-work-under-the-same-sp-dma) | Matched learned ENDs for padded NOP and textured draw streams, signed cursor and separate terminal CURRENT and DP |
| 1158 | [Mapped backlog across visible graphics yield and resume](rdp.md#mapped-backlog-across-visible-graphics-yield-and-resume) | Incremental mapped END, SIG0 yield and resume, continuous and drained controls, signed audio-relative SP/DPC/DP apertures |
| 1163 | [START/END ownership before the old FullSync IRQ](rdp.md#startend-ownership-before-the-old-fullsync-irq) | Successor ownership and fetch while old raw DP is clear, completed control, two DP edges and guarded pixels. [RSE2](rdp.md#lower-successor-while-the-predecessor-owns-fetch-or-paint) crosses the terminal paint window and queued END-only extensions with old CURRENT retained. [RSE3](rdp.md#successor-start-and-the-first-fifo-fetch) pairs START admission and the first data beat with short and loaded predecessor tails. |
| 1240–1300 | [CPU and DMA memory-map probes](memory-map.md) | Read-only stores, RDRAM register apertures and broadcast, unpopulated RAM and DMA destinations, PI open bus and routing, RCP mirroring, access widths, TLB segments, posted writes, ROM access, and separate canonical IMEM and DMEM load-stall probes |
| 1320–1330 (manual) | [I4 FillRect and vertical scissor bounds](rdp.md#i4-fillrect-and-vertical-scissor-bounds) | Inverted, equal and ordered Y, horizontal clipping and one-, two- and four-row coverage, FullSync and successor IRQ, and color/depth guard hashes |
| 1331–1338 (manual) | [RGBA4 FILL triangles](rdp.md#rgba4-fill-triangle-writeback-and-fetch-backpressure) | Matched opcode, scissor and width controls, terminal fetch and DP, successor and color/depth guards |
| 1340–1345 (on demand) | [Fixed-admission cache history](memory.md#fixed-admission-cache-history) | Timed primary eviction and independent demand, clean/dirty and hot/cold controls, signed reciprocal RDRAM placement and a matched third-row refill |
| 1350–1352 | [Cold DPC START without END](boot.md#cold-dpc-start-without-end) | Saved ELF-entry state, matched NOP and controlled RSP canonical and aliased START, unchanged END/CURRENT and raw MI |
| 1353 | [Cold boot phase and drift](boot.md#cold-boot-phase-and-drift) | Shared ELF and first VI/SI observations, raw MI.VI, first controller read and eight VI callbacks |
| 1354 | [Cold VI mailbox and first Joybus reads](boot.md#cold-vi-mailbox-and-first-joybus-reads) | VI enable and raw phase, route registration, SI DMA, first-token retention and two consecutive takes |
| 1355 | [Count write and deadline](boot.md#startup-captures-in-the-default-rom) | Passive IPL3/ELF Count observations, controlled runtime write-zero and retain arms, and deadline behavior |
| 1356 | [RDRAM before the Stage 1 clear](boot.md#rdram-before-the-stage-1-clear) | Cold pre-clear base-memory and Expansion Pak contents, loaded-image and initialized-data controls, and SDK clear |
| 1357–1359 | [Automatic RDRAM MODE readback](memory-map.md#automatic-rdram-mode-readback) | Two raw MODE reads per automatic seed, reciprocal sweep and delayed history arms, quiet SP-local observer and RAM restoration |
| 1360 (on demand) | [Full VI cadence](boot.md#startup-captures-in-the-default-rom) | Recreated VI startup, 4,352 callback timestamps and twelve Joybus anchors |
| 1361 (on demand) | [Short indexed writeback admission spacing](memory.md#short-indexed-writeback-admission-spacing) | Phase-matched CACHE 0x01 bursts and ordered suffixes, with a [fixed-first-index three/four-line control](memory.md#fixed-first-dirty-index) |
| 1362 (on demand) | [Short-spacing third-row refill](memory.md#short-spacing-third-row-refill) | Independent cached LW service after short and aged predecessors with reciprocal 1 MiB placement, selected uncached row touches, queued AI and tag witnesses · [sustained dirty-refill control](memory.md#sustained-dirty-refill-control) |
| 1403 | [Two RGBA16 uploads before COPY readback](rdp.md#two-rgba16-uploads-before-copy-readback) | Individually tagged TMEM suffix, matched NOP and PipeSync, single uploads, uncached source and framebuffer guards |
| 1404 | [In-flight LoadBlock destination redirect](rdp.md#in-flight-loadblock-destination-redirect) | Indexed tags in both banks, SetTile versus SetTextureImage and distinct load tile, matched NOP and three sync controls |
| 1405 | [Paced END-only LoadBlock redirect](rdp.md#paced-end-only-loadblock-redirect) | Bulk and paced two-bank redirects, same-extent image and tile controls, signed END and completion brackets |
| 1406 | [Late FullSync after an acknowledged list](rdp.md#late-fullsync-after-an-acknowledged-list) | Matched FullSync/TileSync tails, short and mixed ranges, independent drained STATUS and IRQ timing through an 80 ms hold |
| 1421 | [Cached zero-fill across a VI H_START write](memory.md#cached-zero-fill-across-a-vi-h_start-write) | Matched blank, visible and closing arms, resident clean/dirty victims, fixed-size store cuts, closure cursor and separate cache drain |
| 1422–1424 | [First-pass cache timing under VI scanout](memory.md#first-pass-cache-timing-under-vi-scanout) | 0/16/48 independent issue slots per line, 8/16/24 KiB Count cuts and signed scanout/victim contrasts |
| 1425 | [Staged addresses on a drained RD_LEN reload](rsp.md#staged-addresses-on-a-drained-rd_len-reload) | All four CPU/RSP initiator pairs, independent address rewrites, decoy stage, architectural cursors and exact DMEM payload |
| 1431 | [Matched post-yield DPC wrap checkpoint](rdp.md#matched-post-yield-dpc-wrap-checkpoint) | Fixed CPU offers and early CPU polling, independent SP yield/resume, matched successor entry, terminal CURRENT and raw DP, with [full-batch primer reproducibility and isolated timing](qualification/rdp-commands.md#full-batch-primer-and-isolated-timing) tracked separately |
| 1431, parameter 0x30 | [Frozen command words](rdp.md#frozen-command-words-in-the-pending-wrap) | Separate rewrites before and beyond held CURRENT, with a same-value sham and rendered color/depth witnesses |
| 1433 | [Incremental RSP END offers under scanout](rdp.md#incremental-rsp-end-offers-under-scanout) | Authored RSP-owned linear and wrap offers, local work log, fixed-phase unread cuts, signed last END/BREAK to raw DP and independent render controls |
| 1437 | [VI scanout across a pending RDP wrap](rdp.md#vi-scanout-across-a-pending-rdp-wrap) | Identical mapped draw backlog, linear and wrapped successors, wide/half-width `0E` paired with `0F` and FillRect, signed admission, terminal CURRENT and raw DP · [live DPC after mid-field VI writes](rdp.md#mid-field-vi-writes-with-live-dpc-traffic) · [12/24-draw transition sweep](rdp.md#live-vi-writes-with-different-amounts-of-draw-work) |
| 1438 | [MI INIT_MODE command readback](memory-map.md#mi-init_mode-command-readback) | Bare and length-carrying zero, DP ACK, selector set and prearmed selector clear, with independent INIT/selector restoration |
| 1439 | [Short Joybus READ replies](si.md#short-joybus-read-replies) | Four standard pads, matched `0x7`/`0xF` and `0x4`/`0xC` short masks, retained fourth bytes, and raw SI/ACK Count brackets |
| 1442 | [Phased cached workload across VI and SP delivery](memory.md#phased-cached-workload-across-vi-and-sp-delivery) | Raw VI/SP brackets, real IRQ entry and ERET, deferred delivery, and first original-worker continuation after peer work |
| 1444 | [CPU and graphics deadlines at a one-slot VI mailbox](rdp.md#cpu-and-graphics-deadlines-at-a-one-slot-vi-mailbox) | Crossed CPU start and RSP release deadlines, independent CPU and raw DP timing, each VI post and consumed field |
| 1445 | [Raw DP and graphics publication at the VI mailbox deadline](rdp.md#raw-dp-and-graphics-publication-at-the-vi-mailbox-deadline) | Matched early/held graphics publication, late raw DP control, waiting owner and old VI token |
| 1446 | [Active DPC at the VI mailbox deadline](rdp.md#active-dpc-at-the-vi-mailbox-deadline) | Matched offered bytes and raster work, DPC cursor at a VI post, terminal fetch, natural FullSync and one-slot mailbox outcome |
| 1449 | [Cached byte stores under AA scanout](memory.md#cached-byte-stores-under-aa-scanout) | Four-slot byte loop, dense and 96-NOP word loops, clean/dirty aliases, fixed beam, separate RDRAM devices and signed AA0/AA1 contrasts |
| 1451 | [Opaque RGBA16 width and END cadence](rdp.md#opaque-rgba16-width-and-end-cadence) | Span and width controls, near and far depth, read × Z contrasts, paced cursor cuts and separate raw DP tail |
| 1452 | [RGBA16 framebuffer word alignment](rdp.md#framebuffer-word-alignment-companion) | Six versus seven words at fixed coverage, image-read off/on, signed cursor and raw DP intervals, and framebuffer guards |
| 1457–1459 | [Uncached RDRAM opcode timing within a VI line](memory-map.md#uncached-rdram-opcode-timing-within-a-vi-line) | Tight loop, branch, warm and Count controls, inner and cached outer stamps at lines 114/192, reciprocal VI_ORIGIN shifts, separate refresh and vertical-window crossings, scoped edge sweep with eight-Count steps |
| 1460 | [Fixed-layout first-fetch phase sweep](rsp.md#fixed-layout-first-fetch-phase-sweep) | Neutral launch delay, adjacent and same-qword tagged producers, resident and drained controls, and RSP and CPU cursor brackets |
| 1461 | [Self-overwriting IMEM wait loop](rsp.md#self-overwriting-imem-wait-loop) | Last resident BUSY read and first copied execution at one PC, near-seam DMA, and idle and outstanding mapped DPC controls |
| 1462–1463 | [Running SP interrupt and BREAK during queued DMA](rsp.md#running-sp-interrupt-and-break-during-queued-dma) | MI.SP and IP2 through two ACKs, interleaved and deferred CPU message consumption, maximal IMEM read and queued DMEM payload, quiet HALT |
| 1464, 1466 | [Paced LoadBlock and PipeSync](rdp.md#paced-loadblock-and-pipesync) | Reciprocal single/repeated uploads with matched ENDs, 2,048/3,200-byte pre-second CURRENT and TMEM, and separate FullSync, raw DP and tagged readback |
| 1465 | [Two-upload END spacing](rdp.md#two-upload-end-spacing) | Short and long gaps, first-load NOP and PipeSync controls, pre-second CURRENT/STATUS/TMEM and independent final CURRENT and raw DP |
| 1467 | [Two-upload TMEM_BUSY and GCLK](rdp.md#tmem_busy-and-gclk-around-the-two-end-offers) | Single cuts, reciprocal STATUS/CURRENT order and separate CLOCK/TMEM readings |
| 1468–1469 | [Indexed D-cache writeback placement and ordered reads](memory.md#indexed-d-cache-writeback-placement-and-ordered-reads) | Matched dirty-line placement, VI phase, store-count and backing-base contrasts, first KSEG1 read versus SYNC |
| 1471–1472 | [Reciprocal VI origin and CPU cache placement](memory.md#reciprocal-vi-origin-and-cpu-cache-placement) | Four-way phase-matched placement, 8/64-line cuts, and warm/closed controls |
| 1473, ring | [Repeated uncached loads under fixed-aperture VI](memory.md#repeated-uncached-ring-at-the-fixed-aperture) | Matched 64-node KSEG1 ring and register sham, first/eight/full Count cuts, retained store and single-load controls |
| 1473, parameter 5 | [Paced and dependent reads after an H_START close](memory.md#paced-and-dependent-cpu-reads-after-an-h_start-close) | Same eight KSEG1 addresses with 48-Count deadlines or a dependent train, one landmark per visit, and an unchanged 64-load holdout |
| 1473, parameter 7, and 2417 | [First cached store across the horizontal line end](memory.md#first-cached-store-across-the-horizontal-line-end) | Fixed H_START with H_END on both sides of the line and at 812, reciprocal first-store timing, vertical-onset and settled controls |
| 1474 | [Cached-store crossing with H_START closed](memory.md#cached-store-crossing-with-h_start-closed) | Independent refresh and vertical-window controls, Count and beam cuts |
| 1485 | [Long mapped RDP tail after final SP](rdp.md#long-mapped-rdp-tail-after-final-sp) | RSP END and tagged BREAK, live shaded backlog, matched scanout and signed terminal fetch and raw DP intervals |
| 1486 | [Long post-SP tail with far and near depth clears](rdp.md#long-post-sp-tail-with-far-and-near-depth-clears) | Identical draw and texture bytes, near rejection versus far update, closed versus stopped VI and comparable in-flight cursor intervals |
| 1487 | [Mapped RDP backlog before the first graphics yield](rdp.md#mapped-rdp-backlog-before-the-first-graphics-yield) | Accepted mapped bursts, pre-request and yielded-SP unread bytes, matched scanout controls and separate terminal CURRENT and raw DP timing |
| 1488–1490 | [Cached word-pair issue](memory.md#cached-word-pair-issue) | Matched adjacent and spaced LW/SW pairs, address and data dependencies, same-word LW/LW timing, mixed hit/miss pairs, and backing guards |
| 1491 | [CPU opcode fetches and dependent loads in idle SP memory](memory-map.md#cpu-opcode-fetches-and-dependent-loads-in-idle-sp-memory) | Identical cached and uncached RDRAM and SP opcode streams, cached-code dependent LW control, signed timing and halted SP witnesses |
| 1492 | [Dependent SP-local CPU accesses by instruction issuer](memory-map.md#dependent-sp-local-cpu-accesses-by-instruction-issuer) | Cached RDRAM, SP DMEM and SP IMEM issuers, paired LW/SW/sham and two lengths, exact data and raw Count/SP/MI/DPC witnesses |
| 1493–1494 | [Absent RDRAM loads from SP DMEM](memory-map.md#absent-rdram-loads-from-halted-sp-dmem) | Reciprocal matched fixed-PC LW/sham, installed canaries and MI/RI context. SAM1 crosses absent LW and gated absent MODE with SP and cached issuers |
| 1495 | [Cached halfword publication across a conflict](rsp.md#cached-halfword-publication-across-a-conflict) | Cached SH, old and new backing and DMA payload, real SI edges and two normal SP completions |
| 1499 | [Live RSP cursors during wrapping IMEM DMA](rsp.md#live-rsp-cursors-during-wrapping-imem-dma) | One versus 256 incoming rows, canonical RSP MEM/DRAM parcel brackets, complete final IMEM and independent SP callback timing |
| 1500–1502 | [Sustained wrapping DMEM DMA](rsp.md#sustained-wrapping-dmem-dma-under-cpu-and-vi-load) | Fixed source and local offset, visible and blank VI, cached and uncached CPU buffers, late coherent cursor rates and device state |
| 1503 | [Dirty D-cache victims during wrapping DMEM DMA](rsp.md#dirty-d-cache-victims-during-wrapping-dmem-dma) | Matched 48 cached loads, resident and clean/dirty victim arms, backing updates, and signed payload at common Count |
| 1504 | [Manual RDRAM current and bit survival](memory-map.md#manual-rdram-current-and-bit-survival) | Quiet SP-local sweep, two scratch placements, per-word immediate masks, delayed readback after AUTO restore, and original RAM guards |
| 1505 | [Sustained four-word clean refills](cpu.md#sustained-four-word-clean-refills) | Fixed-PC immediate/spaced word consumers across 65,536 lines, resident control, bounded refresh pauses, paired near/remote page order and a two-line return-to-demand spacing sweep |
| 1506 (on demand) | [Strided cached stores at a fixed VI aperture](memory.md#strided-cached-stores-at-a-fixed-vi-aperture) | Matched 768-store/line-footprint controls, two origins and beam ages, warm/clean/dirty preparations, SYNC and ordered-read tails, and untouched-word guards |
| 1507 | [Mapped NOP fetch during a single SP read](rdp.md#mapped-nop-fetch-during-a-single-sp-read) | Phase-relative END, single/repeated/parked SP, separate CURRENT, cursor, LEN and DMEM tags, with raw DP and SP ACK controls. [CPU SP_DRAM_ADDR aperture](contention.md#cpu-sp_dram_addr-sample-aperture) adds dependent and dry reads alongside independent RSP samples. [The empty-END crossover](contention.md#empty-dpc-end-at-the-sp-cursor-aperture) isolates setup START and pre-release END. [The END-to-release sweep](contention.md#empty-dpc-end-to-sp-release-spacing) pairs CPU SP-register reads with an independent Cause marker. [The RSP address crossover](contention.md#dpc-start-address-and-start_valid-at-the-rsp-launch-edge) compares START, STATUS and END in independent visits. [The CPU DPC response crossover](contention.md#cpu-dpc-response-before-an-incumbent-launch) pairs a pre-launch register read and dry control at INC1 and DIP1 cuts. [CWW1](contention.md#dpc-fetch-during-a-176-byte-sp-write) pairs command consumption with split SP write visibility. [CWW2](contention.md#command-placement-during-the-split-sp-writer) crosses overlapping and disjoint command placements with ordered local CURRENT and BUSY. |
| 1508 (on demand) | [Incoming SP DMA response without cache work](rsp.md#incoming-sp-dma-response-without-cache-work) | Single RSP BUSY, cursor, RD_LEN or DMEM samples at fixed instruction gaps, adjacent, intermediate and long DRAM_ADDR write spacing, no-DMA and no-read shams, halted-RSP CPU offers, and [CPU SP_PC around BREAK](rsp.md#cpu-sp_pc-reads-while-running-and-at-break) |
| 1509 (on demand) | [Equal-dwell VI origin and vertical window](memory.md#equal-dwell-vi-origin-and-vertical-window) | Same-page prime and matched single KSEG1 LW, ring and sham cuts across two VI origins and vertical windows |
| 1510 (on demand) | [Final-row publication after second yield](rdp.md#final-row-publication-after-a-live-second-yield-handoff) | Distinct MI, CURRENT, color and depth visits across wrapped and linear RDP lists · [halfword placement and cadence](rdp.md#cpu-halfword-read-placement-and-cadence) · [raster service by footprint and burst](rdp.md#raster-service-across-draw-footprints-and-bursts) · [textured depth placement and footprint](rdp.md#textured-depth-placement-across-draw-footprints) · [narrow textured spans and split FullSync](rdp.md#narrow-textured-spans-and-split-fullsync) · [shaded edge framebuffer lanes](rdp.md#shaded-edge-raster-x-and-framebuffer-lanes) · [cached CPU pressure](rdp.md#crp1-cached-cpu-pressure-during-mapped-raster-service) · [triangle startup and drain](rdp.md#tpd1-triangle-startup-sustained-service-and-drain) · [isolated fills under raster service](rdp.md#ifr1-isolated-cpu-fills-during-mapped-raster-service) · [terminal END phase](rdp.md#teb1-terminal-end-phase-after-long-draws) · [short sloping depth service](rdp.md#szs1-short-sloping-depth-service) |
| 1511 (on demand) | [Late post-yield DPC wrap observer](rdp.md#matched-post-yield-dpc-wrap-checkpoint) | Same held, live, and empty-old command schedule with polling deferred to the successor or completion window |
| 1513 (on demand) | [I-cache collision at a helper return](memory-map.md#i-cache-collision-at-a-helper-return) | Fixed tag collisions before warm execution, an in-line JR delay slot, relocation and explicit rewarming |
| 1514 (on demand) | [CPU posted stores at matched DPC phases](rdp.md#cpu-posted-stores-at-matched-dpc-phases) | Reciprocal Count halves, high-range DPC and idle controls, and a scoped 1/2/4/7-store sweep with separate ordered backing reads |
| 1516 (on demand) | [Resident RSP deadlines under CPU foreground work](rsp.md#resident-rsp-deadlines-under-cpu-foreground-work) | Cached compute, hot and conflict loads and sparse MI polling, one-read SIG0 and raw BREAK IRQ brackets, with fixed CPU and RSP code |
| 1524 (on demand) | [I-cache index-invalidate timing](cpu.md#i-cache-index-invalidate-timing) | CACHE 0x00 versus equal-count sham, indexed TagLo checks, disjoint and same-length self-index sweeps, full 512-index control, stopped and closed VI |
| 1528 (on demand) | [Explicit I-cache fill timing](cpu.md#explicit-i-cache-fill-timing) | CACHE 0x14 versus equal-layout NOP, resident and conflicting tags, repeated and successive-line bursts, stopped NTSC VI |
| 1525 | [Long refresh-bank progress](refresh.md#long-refresh-bank-progress-scope) | Two matched observers reach 512 transitions on opposite sides of the 14 ms deadline on NTSC |
| 1526 | [Short SP DMA and BREAK](rsp.md#first-cpu-status-after-a-short-dma-break) | Independent CPU STATUS and raw MI observers, DMA overlap with HALT+BROKE, dry BREAK and settled DMA controls on NTSC |
| 1527 | [Four-word refill across a refresh edge](cpu.md#four-word-spacing-across-an-ri-refresh-edge) | Reciprocal live and paused refresh at three launch ages, with same-page, crossing and resident controls on Expansion Pak |
| 1529 | [Reserved KSU on a cached data load](cpu.md#reserved-ksu-on-a-cached-data-load) | Same mapped instruction PC and private KSEG0 word under KSU 0 and 3, exact AdEL frame and destination, normal continuation and TLB/Status restoration |
| 1530 (on demand) | [Cacheable TLB aliases with different virtual bit 12](memory.md#cacheable-tlb-aliases-with-different-virtual-bit-12) | KSEG0 and two 4 KiB C=3 aliases at both physical bit-12 placements, indexed tags, dirty peer visibility, guarded writeback and signed Count |
| 1531 | [CPU response to a DPC CURRENT read](rdp.md#cpu-response-to-a-dpc-current-read) | On-demand cached-issuer read latency, six phase positions, independent CPU and RSP cursor cuts, with mapped fetch and SP DMA controls |
| 2437 | [Warm doubleword loads and context return](qualification/cpu.md#warm-doubleword-loads-and-context-return) | Exact CPU-clock LD, LW and NOP throughput, load-use and same-destination pairs, and a fixed-PC EPC/Status restore crossover |
| 2438 | [PI register returns after completion and ACK](qualification/memory.md#pi-register-returns-after-completion-and-ack) | Separate PI address and status reads, consecutive restart reads, MI and no-read controls, immediate-use pairs, and six fixed-PC Count phases |
| 2439 | [Same-index SW allocation and LW return](qualification/cpu.md#same-index-sw-allocation-and-lw-return) | Local and cross-2-MiB dirty replacement, isolated store and pair cuts, eight-iteration trains, and live backing and flush witnesses |
| 2440 | [First refill word and successor use](qualification/cpu.md#first-refill-word-and-successor-use) | Independent first cut, warm and replacement loads at +0 and +4, dependent ALU and base, and same-line and resident cache successors |
| 2441 | [Cross-region dirty successor train](qualification/cpu.md#cross-region-dirty-successor-train) | XDS1 four-slot dirty train with fixed-length arithmetic, resident, and same-line successor controls |
| 2442 | [PI register pairs after DMA ACK](qualification/memory.md#pi-register-pairs-after-dma-ack) | Slot-aligned singles, reciprocal PI address and PI/MI pairs at four gaps, and a triple control at all six CPU phases |
| 2443 | [Dirty refill pairs during mapped raster service](qualification/rdp-raster.md#crp3-dirty-refill-pairs-during-mapped-raster-service) | Fixed-count resident, clean and dirty cache pairs with same-region and crossed controls, separate CURRENT and DP IRQ bounds, and writeback witnesses |
| 2444 | [Resident word loads before register jumps](qualification/cpu.md#rlj1-resident-word-loads-before-register-jumps) | Same-PC JR/JALR target-use latency, four-hop throughput, both Count halves, and link, ALU and direct-store controls |
| 2445 | [Interleaved pointer reads and dirty refill pairs](qualification/cpu.md#ipd1-interleaved-pointer-reads-and-dirty-refill-pairs) | Fixed-slot warm/cold pointer and dirty-replacement crossover with one-pair and eight-iteration cuts and a four-slot phase sweep |
| 2446 | [First dirty pair history](qualification/cpu.md#fdh1-first-dirty-pair-history) | Fixed SW and LW PCs, separate store and pair cuts, one- and two-iteration comparisons, and crossed RDRAM primer and VI history |
| 2447 | [Dirty refill and cold pointer recurrence](qualification/cpu.md#dwr1-dirty-refill-and-cold-pointer-recurrence) | Matched prefix timing at two loop periods, two SW phases, and independent dirty and cold-walk controls |
| 2448 | [Dense word stores and VI origin](qualification/cpu.md#dwo1-dense-word-stores-and-vi-origin) | Three video origins with fixed dirty cache operands, phase-matched closed and visible windows, and separate issue and drain stamps |
| 2449 | [Dirty pointer walk across a VI line edge](qualification/cpu.md#dlc1-dirty-walk-across-a-vi-line-edge) | Three fixed-layout iterations, both Count halves, and separate signed resident, walk-only, dirty-only and combined waits for a line crossing |
| 2450 | [First dirty pair and VI framebuffer origin](qualification/cpu.md#fdo1-first-dirty-pair-and-vi-origin) | Fixed A/B addresses, four origins, passing and empty vertical windows, a B-page primer, and signed SW, LW and recurring costs |
| 2451 | [PI delivery across VI origin and window](qualification/memory.md#pdv1-pi-delivery-across-vi-origin-and-window) | Fixed four-block PI train with held Cause and warm vector timing, crossed VI origin and vertical window, and matched launch and ACK observations |

The [instruction and short-DMA matrices](instruction-semantics.md) add CPU
integer/exception checks (1600–1613), LL/SC (1640–1643), cache tag operations
(1660–1664), TLB matching and faults (1700–1709), COP1 numeric/mode checks
(1800–1808), RSP vector arithmetic (selected IDs 1900–1955), short PI DMA
(2000–2003), vector memory routing (2100–2131), and divider/transfer checks
(2140–2147). Further CPU matrices cover merge loads/stores (2200–2211),
Random/Wired/TLBWR (2220–2223), coprocessor usability and the shared COP2
read bus (2240–2243), reverse-endian privilege/address lanes (2260–2266),
and an exact arithmetic COP1 corpus (2280–2289).

The research regression registry covers many additional behaviors. Its cases
include exact-engine launchers, raw archive validation, destructive or
experimental boot experiments, timing classifiers, host transport and firmware
tests, and retail SM64 movie checks. Those cases continue to run in their
original workflows. A stock game's poll counts and full-game traces require
that exact game and controller movie. Accu64 preserves the independent causal
checks that can run without them. Existing independent behaviors still to
port include instrumented SI reply widths, RDP FIFO and
pixel-retirement timing, the remaining CPU bus/refresh and contention matrices, and the
remaining scalar, cache, exception and boot matrices.

Ports with more than one permissible physical response should report the raw
response or an inclusive bound. A changed program location or competing bus
load can invalidate an old timing bound. Record matching hardware samples
before applying a new bound to a redesigned guest.


## Parked Y79 scalar state before DPC START

The same parked trap ROM reached post-BREAK PC `660` on both the N64
and selected ares v15. The N64 had r3=`99990000` and r10=`99996D00`.
Ares had r3=`33330000` and r10=`33336D00`. Both had r9=`99990000`.
The matched receipts are `upper-q3903-y79-r2-grant-trap-n64-02.json` and
`upper-q3903-y79-r2-grant-trap-ares-01.json`. A separate hardware
boot skipped the trap. Another recorded pending START `996D00`.
The ares operand history traces its r3 to the instruction at IMEM
`1E0` after the first wrap. The corresponding N64 writer remains unknown.

Use [#388](rsp.md#rsp-operand-visibility-within-a-wrapping-imem-row)
to isolate scalar instruction visibility upstream of DPC. Its
hardware-qualified RSP guest saves both LUI results across one active
row, with separate resident and drained controls. Use
[#394](rsp.md#fetch-position-and-dpc-offer-before-a-queued-write)
to follow an earlier or later slot's scalar load through a bounded
DPC offer and observe it before the successor DMA and raw MI.SP.
[#389](rsp.md#successive-break-notifications-during-imem-dma-with-prior-and-later-dp)
covers the interrupt sequence, and
[#390](rdp.md#sequential-wrapping-dmem-and-imem-reads-before-dpc-admission)
covers the sequential DMA gate and DPC admission. Silicon expectations
for each case come from its own synthetic schedule.


## Title parser fetch and data-cache pressure

The stack-preserving parser companion measured 23,064,144 Count
on N64, 23,551,960 on selected ares v15 and 23,123,529 on selected
Mupen v23. The same-ROM measurements are in the
`head-dynlist-parser-{n64,ares-v15,mupen-v23}-01.json` receipts.
The ares host counters describe the mix of instruction fills, data
misses and writebacks in that run. The later head-load stage probe
repeated the physical parser bracket within four Count. Its
separate traversal phase is tracked in the
[head-load comparison](#early-head-load-retrace-deadline).

| Accu64 IDs | Isolated control |
|---|---|
| [936–941](memory.md#memory-access-timing) | Execute the same authored 1 KiB body with warm I-cache or all 32 body lines invalidated. The timed body contains NOPs and a return branch. IDs 940–941 give the signed paired cold-minus-hot extrema. |
| [906–917](memory.md#memory-access-timing) | Compare warm dependent loads with cold fills, then compare clean and dirty same-index victims under matched loads. |
| [1010–1017](memory.md#repeated-dependent-d-cache-conflicts) | Measure sustained clean and dirty pointer-ring conflicts, intervening-line placement and a shifted synthetic stack index. Validate both pre-flush backing words and eventual writeback. |
| [1018](memory.md#cpu-parser-and-weighted-pointer-traversal) | Cross instruction-cache preparation with data placement in a record parser. Separately measure a weighted dependent walk with matched addresses and two link orders. |

The [integrated fetch capture](landing-reference.txt#L58) recorded
131 Count warm and 822–864 cold, with paired differences of
+691 to +733 Count on that ROM. The
[dependent-conflict qualification](qualification/memory.md#repeated-dependent-d-cache-conflicts)
retains the separate data geometry and timing ranges. ID 1018
retains the paired fetch and data-pressure effects in the same
parser body, alongside the weighted traversal results.


## R21 audio launch and SI precursor timing

The direct-SI R21 observer used the same ROM, movie and formatted
save on the N64 and the selected Mupen v23 and ares v15 builds.
The three runs saw the intended P3 omission and retained bytes
with prior graphics idle. StartGo to inbound SI issue was 79,151
Count on N64, 60,400 on Mupen and 61,526 on ares. AI_LEN and the
command cursor already differed at StartGo. The receipts indexed
by `r8-r21-direct-sp-export.md` motivate independent observations of
audio state, task submission and the software interval before SI.
The source of that interval difference remains open.

| Accu64 IDs | Independent control |
|---|---|
| [400–411](ai.md#descriptor-admission-final-beat-and-interrupt-delivery) | Verify AI admission, promotion, stable BUSY/LEN, the last beat and drain with private silent DMA descriptors. |
| [412–417, 421](ai.md#dacrate-and-sample-clock) | Measure AI sample cadence with sustained and replenished descriptors. The default divider check times LEN edges. Long-buffer observations and the full divider check run on demand. |
| [1024](si.md#sp-dma-progress-and-normal-completion-with-an-ai-fifo) | Launch a synthetic RSP producer and DMA with graphics drained, compare idle and active AI, and verify the separate Joybus command and normal SP completion. SI issue is fixed at +1,024 Count. |
| [1026](si.md#audio-fifo-prior-graphics-and-si-ordering) | Match the FIFO and PIF command across drained and outstanding graphics controls. Bracket SI issue, raw MI.SI and software service independently, with SP halted. |
| [1032](rsp.md#prior-rdp-completion-at-sp-release) | Acknowledged versus aged outstanding legal draw at matched SP release, raw DP and BREAK brackets plus separate ACKs |
| [1033](si.md#si-prior-dp-and-the-second-vi-notification) | Near and early SI crossed with outstanding and drained prior DP at a common VI edge, with raw IRQs, ACKs and one-slot token delivery |
| [298–299](rsp.md#cpu-timing-with-a-resident-rsp-or-sp-dma) | Time matched hot compute and cached load/store work with SP idle, executing a resident loop or transferring data. |

A combined case that brackets AI drain and task submission with
graphics idle, then times CPU precursor work through verified SI
issue, remains an open standalone workload. The existing fixed-Count SI arms
give controls for SI service and RSP progress under a known schedule.


## Early head-load retrace deadline

At P1 polls 95→96, two authenticated N64 boots of the six-VI
diagnostic took 1,370,684 µs across 82 fields. A later same-ID
stage probe recorded 82 fields and 64,252,389 Count on hardware,
83 fields on selected ares v17 and 84 on selected Mupen v24.
Both emulator runs used the exact stage-probe cartridge and
matched all 420 full-width controller replies.

| Stage | ares v17 minus N64 Count | Mupen v24 minus N64 Count |
|---|---:|---:|
| Entire head load | +780,259 | +1,566,797 |
| Measured PI total | +14,862 | −35,014 |
| `load_dynlist` | +534,771 | +56,504 |
| Largest nested parser call, included in `load_dynlist` | +488,055 | +58,407 |
| Remaining `makehead` work | +320,516 | +1,361,932 |

The physical nested parser interval was 23,064,140 Count. An
earlier finite run localized much of the Mupen remainder to
weight-list traversal. The experiment index `cursor-q95-head.md`
links both sets of receipts. The same-ROM stage comparison is
`cursor-q95-head-comparison-01.json` (SHA-256
`daf9231118189e96c2574e5ba0630e71dcb976e2ca26efcc199b1505fd436aae`).
The earlier opening witness is indexed by `upper-y79-r8d1-phase.md`.

| Accu64 IDs | Independent control |
|---|---|
| [1018](memory.md#cpu-parser-and-weighted-pointer-traversal) | Measure the parser and weighted pointer walk separately, with signed fetch, traversal order and data placement contrasts. |
| [1010–1017](memory.md#repeated-dependent-d-cache-conflicts) | Change the synthetic stack index and size of the pointer ring, including clean and dirty eviction witnesses. |
| [380](rdp.md#one-entry-vi-queue-across-graphics-receive) | Separate prior graphics completion, CPU work, raw VI, handler delivery and one-slot queue consumption at the deadline. |
| [600](boot.md#check-pi-readback-used-by-compressed-loading) | Bracket PI read progress and verify range endpoints for the smaller measured PI component. |

The [completion matrices](instruction-semantics.md#decoder-and-control-flow-completion)
add reserved CPU/COP0/COP1/COP3 decoding (2300–2304), nested and mapped
control flow plus reverse HI/LO hazards (2320–2325), self-modifying code
(2340–2342), non-TLB CP0 state (2360–2363), scalar RSP instructions
(2380–2389), and COP1 register modes (2400–2404). Twenty additional vector
function numbers use the existing 1900-based table. Fifteen optional stress
rows (1970–1982 and 2148–2149) extend operand coverage without increasing
the Default/ALL/FAST workload.

## Numeric coverage and blender results

[Default rows 2650–2673](rdp-alpha-coverage.md) cover subpixel sample masks,
coverage storage and alpha admission, exact alpha comparisons and controlled
one/two-cycle blender arithmetic. Every frame word is graded in the ROM.

## VI source and physical filter output

[Rows 2700–2707](vi-output.md) grade RDP-generated RGBA16/RGBA32 coverage
charts, hidden-coverage witnesses and VI state/restoration. Explicit capture
profiles provide settled analog output with visible identity codes for host
filter comparisons. USB framebuffer screenshots do not pass through the VI.

## LoadTLUT packing and boundaries

[Default rows 2800–2802](rdp-tlut-load.md) check the complete TMEM footprint
for source/tile size mismatches, nonzero S, overflow and source base offsets.

## Palette upload layout and reinterpretation

[Default rows 2810–2812](rdp-palette-reinterpretation.md) compare LoadBlock
and LoadTLUT palettes with RGBA4/8/16/32 tile sizes, both lookup types,
RGB/alpha output and fractional palette-lane/neighbor filtering.

## Eight-bit COPY framebuffer

[Default rows 2820–2823](rdp-ci8-copy.md) grade raw palette-byte packing,
all byte alignments, partial COPY bursts and per-byte threshold admission
into an 8-bit color-index framebuffer.

## RGBA16 alpha, coverage and depth

[Default rows 2830–2837](rdp-alpha-depth.md) cross alpha modulation, coverage
selection, color-on-coverage, AA and blender modes with active depth compare
and update. The ROM scores two full color/depth checkpoints, hidden coverage
and a farther-draw occlusion witness.
