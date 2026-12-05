# Serial Interface

The [SI tests](../src/si.c) use two guarded RDRAM destinations and a 64-byte
PIF packet whose first byte is the `0xfe` terminator. The PIF sees no
Joybus channel commands. These cases run with no controller or EEPROM.
The earlier `si-busy-read-n64-01` and `si-busy-extent-n64-01` captures used
three controllers with known replies. Those captures establish the DMA
admission, interrupt and destination behavior. Accu64 checks the same
effects with an independent payload. The comparison leaves controller
reply widths and elapsed transfer time open.

`SI_STATUS` bits `0x01` and `0x02` indicate DMA and I/O busy. Bit `0x08`
is DMA error and `0x1000` is interrupt status. MI.SI is bit `0x02` in
`MI_INTR`. Writing `SI_STATUS` acknowledges the interrupt. A DMA error
caused by a busy write remains set across acknowledgement and persists
until reset. A rerun can start with the bit already set and still test
rejection, data integrity and the absence of an extra interrupt.

## Cases and controls

| ID | Treatment | Expected result |
| --- | --- | --- |
| 500 | Single idle read to A | One interrupt and one complete packet at A. `SI_DRAM_ADDR` retains A+56, the address of the final eight-byte burst. |
| 501 | Write B to `SI_DRAM_ADDR` while A is busy | The busy write sets DMA error. A receives the only packet, with one interrupt and B intact. |
| 502 | Write `SI_PIF_ADDR_RD64B` again while A is busy | The repeated start sets DMA error. A receives the only packet and only one interrupt occurs. |
| 503 | Attempt both the address change and the restart while A is busy | Both writes are rejected. The original transfer finishes once at A. |
| 504 | Wait for and acknowledge A, then address and read B | Both locations receive complete packets, with one interrupt each. |
| 505 | Read again without rewriting the address after A | The second packet starts at A+56, overwriting the last eight bytes of the first. The final cursor is A+112. |
| 506 | Attempt a busy retarget to B before the unaddressed read | The second packet still starts at A+56 and B stays intact. |
| 507 | Read A, issue a separated read to B, then read without an address | The third packet starts at B+56 and A retains its first packet. |

The busy arms wait 512 CP0 Count before the attempted write and check
that SI is still busy. The interval positions the write within the DMA.
After acknowledging an interrupt, the test keeps listening for another.
This can expose a queued duplicate even when it writes the same bytes.

## Read the mismatch word

| Failure bit | Meaning |
| --- | --- |
| 0 | PIF packet preparation or its IRQ acknowledgement failed |
| 1 | SI was already idle at the attempted busy write |
| 2 | The busy write did not set DMA error |
| 3–4 | Interrupt count for the first read or the final A address differed |
| 5–6 | Interrupt count for the separated B read or the final B address differed |
| 7–8 | Interrupt count for the unaddressed read or its final address differed |
| 9–10 | A or B bytes and guards differed, respectively |
| 11 | Final sticky error state differed |
| 12 | Busy or interrupt status remained set after the test |

The expected bitmap is zero. A setup failure can end the test before
later checks run. `SKIPPED 1` means SI was busy or already had an
interrupt pending. A skip word of `0x200 | byte` gives the saved PIF
control byte in its low eight bits. The test leaves that packet intact
because restoring active command flags can repeat a PIF operation.
`SKIPPED 0x100` indicates that the SDK queue did not drain in time.

The cold tests run before Joypad initialization. An empty SDK transaction
prepares the PIF for raw access after boot. On a runtime rerun the runner
suspends the VI Joypad producer before the same queue-drain transaction.
Each test masks MI.SI, acknowledges its own transactions and restores
the PIF RAM bytes, SI_DRAM_ADDR and interrupt mask when the device drains.
Joypad prepares its own packet when it resumes. A device stuck busy
stays masked so a late raw-test interrupt cannot reach the SDK's idle
handler.
## Controller detection and PIF replies

The controller tests re-identify their selected ports each time they run.
P1 through P4 map to mask bits 0 through 3. Individual tests skip all
other channels, and the batch test issues four commands in one PIF
packet. The neutral button/stick checks are on-demand. Default rapid
polling and timing cases accept live input; an absent controller is an
ordinary test condition for those default cases.

| IDs | Result |
| --- | --- |
| 510–513 | INFO. The upper byte is the complete PIF RX header and the low three bytes are the ID or untouched guards. A full reply uses `0x03` and an absent port uses `0x83`. |
| 514–517 | On-demand neutral READ. A present N64 pad must return header `0x04` and four zero bytes. An absent port must return `0x84` and leave all four reserved response bytes untouched. |
| 518 | On-demand four-port neutral READ. Check the same contract independently on every lane in one transaction. |
| 519 | INFO batch masks. Bits 3:0 identify present ports and bits 7:4 identify devices with a non-N64 controller type. |
| 520–524 | Minimum read-window Count endpoint for P1 through P4, then the batch. |
| 525–529 | Maximum read-window Count endpoint for P1 through P4, then the batch. |
| 530–534 | Bounded READ timing (`0x01`) for P1 through P4, then the batch. |
| 535–539 | Bounded INFO timing (`0x00`) for P1 through P4, then the batch. |
| 540–544 | Bounded reset/identify timing (`0xff`) for P1 through P4, then the batch. |
| 547–551 | 256 consecutive READs for P1 through P4, then the batch, reusing one uploaded command list. |
| 570–574 | On-demand 3 µs READ timing for P1 through P4, then the batch. |
| 575–576 | On-demand fixture integrity: 64 sequenced CRC32 replies, one 60-byte reply on P1 or four 12-byte replies. |
| 577 | On-demand PIF RX-size boundary checks; no special responder needed. |
| 580–584 | On-demand 2.3 µs READ timing for P1 through P4, then the batch. |

The INFO type must begin `05 00` for the N64 pad state test. Other
types remain visible in INFO and cause the corresponding READ and timing
cases to skip with `0x400` plus their port mask. Timing and overlap fixtures
send an untimed INFO exchange before establishing which ports respond.
Reset/identify waits 131,072 Count after preflight or the preceding sample
before staging the next reset. The wait stays outside the measured window.
Keep the stick centered because `0xff` can reset its origin.

The rapid READ cases upload the READ packet once, then issue the next read
as soon as the previous reply has been checked. There is no frame wait,
extra write DMA or INFO between reads. Each read sets its destination
explicitly because SI retains the final burst address. These cases check
presence flags, packet and destination guards, the final
DMA cursor, interrupt acknowledgement and preservation of the inherited
DMA error bit. They impose no elapsed-time bounds. The low failure bits
use the controller bitmap below; bits 31:16 give the first failing READ
number (1–256). An initial INFO failure sets bit 10 without a READ number.
Connected pads may return any button or stick state. A stable controller
configuration is required for the duration of each case. The neutral-state
checks (514–518) retain their stronger zero-data assertion when selected
explicitly. [Optional fixtures and timing references](si-fixtures.md)

Rows 520–529 pack the detected presence mask in bits 27:24 and report
CP0 Count in bits 23:0. All controller timing rows measure from immediately
before issuing SI_PIF_ADDR_RD64B and sample four new, verified transactions.
A lower endpoint comes from before the last poll that
saw no MI.SI. An upper endpoint comes from after the first poll that
saw MI.SI. The two rows are independent samples and carry their own mask.
Each successful timing row also emits one text line per sample in the form
`ACCU64-SI/1 <id> <zero-based sample> <lower> <upper>`. Both endpoints
are decimal Count ticks from the same read request. The lines appear inside
the enclosing result batch on USB and ISViewer.
Timing remains observable during nonneutral input if the reply flags
and packet guards are valid. Use the same ROM, controller configuration and
protocol for each timing comparison. `check_text.py report.txt
--timing-reference silicon.txt` reports signed Count offsets and distances for
matching masks. Repeat `--timing-reference` to use several physical captures.

The NTSC timing checks use the connected controller count for the ports
addressed by the command. A case passes when all four sample brackets fit
inside the inclusive bounds. A bracket wholly outside the bounds fails.
If a bracket straddles a boundary and none are wholly outside, the case
records an inconclusive observation. Other TV modes record an observation.

| Request | Responding controllers | READ (`0x01`) | INFO (`0x00`) | Reset/identify (`0xff`) |
| --- | ---: | ---: | ---: | ---: |
| One port | 0 | 40,900–41,755 | 41,812–42,720 | 41,560–42,693 |
| One port | 1 | 43,240–44,166 | 42,748–43,521 | 42,436–43,201 |
| Four ports | 0 | 70,732–71,251 | 74,494–74,755 | 74,498–74,754 |
| Four ports | 1 | 72,928–73,552 | 75,021–75,487 | 75,021–75,247 |
| Four ports | 2 | 75,508–75,810 | 75,789–76,279 | 75,256–76,095 |
| Four ports | 3 | 77,440–78,199 | 76,559–77,258 | 75,928–76,384 |
| Four ports | 4 | 80,066–80,322 | 77,330–77,826 | 76,610–76,821 |

The references are in CP0 Count ticks. Three cold boots on the NTSC
console with the Teensy replay board covered all 16 presence masks.
Each command and layout cohort requested 128 delays before packet upload.
The bounds include 64 ticks of margin beyond the reference endpoints.
At a fixed count, the READ and reset/identify batch medians varied by
at most six ticks between layouts in any sweep. INFO repeatedly completed
about 240 ticks sooner with an active port 2 on the replay board. Layouts
without port 2 reproduced the slower timing, which also appeared with
port 2 active. The four-port INFO lower bounds include both groups by
extending the original slower-group lower bounds downward by 240 ticks
when at least one controller responds. The zero-controller range and upper
bounds are unchanged. This covers the archived four-controller early brackets
at 77,396–77,427 and slower bracket at 77,636–77,655 Count.
An additional user-supplied capture from a JP console with a 64drive
(563 rows, generation 3, result page 41/57) reports ID 539 at 75,123 Count
with one responding controller; neighboring reset/identify rows locate it on
P1 with P2–P4 absent. This extends the evidence beyond the P2 replay fixture;
the controller model, ROM hash and raw polling brackets were not supplied.
The capture's reset/identify result at ID 544 is 75,101 Count, inside its
existing range. READ and reset/identify bounds remain unchanged.
The single-port INFO lower bound includes the isolated early replies
on ports 1 and 3, which overlap the replay board's fast port 2 timing.

| Failure bits | Meaning |
| --- | --- |
| 3:0 | Incorrect RX length or flag byte, by port |
| 7:4 | Incorrect or unmodified INFO bytes on success, changed bytes on absence, or nonneutral READ data, by port |
| 8 | Changed command header, terminator, skipped slot, padding or guard |
| 9 | DMA, interrupt, acknowledgement or final SI_DRAM_ADDR failed |
| 10 | The failing phase was INFO |

## SI read destination visibility

IDs 545–546 use one private RDRAM buffer for both directions. The
guest sends a command with SI_WR64B, waits for completion, and
acknowledges it. It then primes a clean KSEG0 copy of the first two
command words and writes the distinct sentinel `0x8ba7dce1` and its
per-word variants through KSEG1. The CPU samples KSEG1 before and
immediately after writing `0x1fc007c0` to SI_RD64B.

ID 545 skips all Joybus channels, exercising the PIF and both DMA
directions without wire traffic. ID 546 detects a standard pad on
port 1 with INFO, then sends READ to that port. It accepts live button
data when present and requires the no-response flag and untouched
response bytes when absent. Both cases check untouched destination
guards and the final SI_DRAM cursor.

The poll brackets the first changed backing word and the first MI.SI
read, sampling SI_STATUS between the word and MI reads. The first changed
word must be visible while SI is still busy and before MI.SI. The
first MI.SI sample must show the completed header. The raw status in
that sample may still show BUSY if the interrupt arrived after the
status read. A fresh pre-ACK sample checks that BUSY cleared and both
interrupt bits are set. After ACK the
cached alias must still contain the original command, including its
first response word. A cache invalidate and reload must then agree
with backing RAM. Any inherited sticky SI error bit must be preserved.
The Count origin is immediately before the trigger write, and the
brackets include the guest's own polling and MMIO traffic.
[Raw report format](results.md#text)

| Failure bit | Meaning |
| --- | --- |
| 0 | Port 1 INFO failed |
| 1–2 | Write DMA completion/cursor or ACK/error preservation failed |
| 3–5 | The pre-trigger idle sentinel, immediate sentinel, or immediate BUSY/pending state differed, respectively |
| 6–8 | The first changed word, MI.SI assertion, or post-ACK state differed, respectively |
| 9–10 | The cached command alias or the invalidate and refill differed, respectively |
| 11 | The final cursor, reply or guard bytes differed |
| 12 | The read changed the inherited SI error bit |
| 13 | The first change was not observed while SI was busy and MI.SI clear, or the change and IRQ brackets overlapped |

The same-ROM stock-game journal found `0xff010401` on N64 and
`0x000000ff` on sealed Mupen v22 at the uncached sample immediately
after SI_RD64B. The v23 cache-storage candidate restored
`0xff010401` with the same ROM, movie, and save image. Of the emulator
components, only the core changed. The trigger bracket stayed at
+60,378–60,379 Count and the callback at +122,074 Count. Both emulator
runs reached the same observer limit. The game capture provides no
independent pre-trigger sentinel, so the standalone probe establishes
its own backing history and checks the cached alias and SI visibility
separately.

The v22 game receipt SHA-256 was
`061c9769fe93b79a043a8d1af6a347af8c2ef295de277085deae4d76b7bdef27`.
The v23 receipt SHA-256 was
`89c0b03c6d8da4bff59098e6e1e0c5c6eb0bb881336f6146cae52548363bf293`,
with candidate manifest SHA-256
`a92e1843a9af1ded5c3de3e2a88e9b77343243e8000b2d2f361a9c8559400881`.
[Console qualification](qualification.md)

## SP DMA progress at SI completion with prior RDP work

ID 1020 submits a private RDP fill and FullSync. The control waits
for and acknowledges that FullSync before the fixed VI launch
line. The treatment submits the same list immediately before
launch, with the prior work still outstanding. Both arms keep
the same VI timing and zero horizontal scanout window. An RSP
startup loop gives the prior list time to drain after launch.
The RSP then starts a 125-row, 4 KiB strided read into DMEM. After it drains,
a short scalar delay precedes a second 64-row read of 32 bytes
per row. The RSP ends with an explicit BREAK and interrupt-on-BREAK
enabled.

The CPU identifies controllers, stages an ordinary four-channel
Joybus READ, and issues SI_RD64B at the matching Count offset in
both arms. An empty port exercises the ordinary no-response path.
The CPU polls raw MI bits and acknowledges each source separately.
At the first MI.SI sample it brackets SP_MEM_ADDR with two
SP_DRAM_ADDR reads, and records SP_STATUS and SP_PC. The active
PC is diagnostic. The halted PC is scored at the later BREAK.
The final controller headers, SP payload and RDP framebuffer
corners check that the requested work completed.

The qualified order is SI then SP BREAK in the drained arm and
DP, SI, then SP BREAK in the outstanding arm. Both arms require
BUSY and matching local/source progress inside the first SP
transfer at MI.SI. The raw trace retains signed paired SI and
DMA differences. [Raw report format](results.md#text)

The low 12 bits of a differing value describe the drained arm.
The next 12 bits describe the outstanding arm.

| Bit within an arm | Check |
| ---: | --- |
| 0–2 | SI staging, drained FullSync setup or VI phase wait |
| 3 | Launch beam or SI trigger window |
| 4 | Prior RDP work at launch, old DP ordering or final DP cursor |
| 5 | SI and SP ordering or interrupt acknowledgement |
| 6 | Controller reply, SI completion or final SI cursor |
| 7 | First SP descriptor active with matching local and source progress |
| 8 | Terminal SP cursor, halted BREAK PC or status |
| 9–10 | Final SP or RDP payload |

The bit-3 value in raw SI_STATUS remains visible in the trace.
The SI completion check uses interrupt, busy, controller and
cursor witnesses. [Console qualification](qualification.md#sp-dma-progress-at-si-completion-with-prior-rdp-work)

## SP DMA progress and normal completion with an AI FIFO

ID 1024 repeats the drained-RDP setup from 1020 in both arms. The
VI depth and launch halfline are fixed, with the horizontal scanout
window closed. The control keeps AI disabled. The FIFO arm queues two
512-byte blocks of silence from private AI buffers at DACRATE 1520.
The launch and checkpoint reads verify that the FIFO is busy and full
during the measured work. Pair order alternates over three repeats.

The RSP starts a 125-row incoming DMEM DMA, with 4,096 bytes per row
and eight skipped source bytes. It waits for BUSY to clear, then
copies 64 tagged bytes to an unused IMEM region. This preserves the
last DMEM row so both descriptors' payloads can be checked after drain.
The RSP sets SIG1, SIG2, MI.SP and HALT with a status write. The terminal
check expects BROKE clear.

The CPU schedules SI_RD64B at +1,024 Count using ordinary controller
identification and READ commands. It samples the SP at +16,384,
+32,768 and +45,056 Count and at the first MI.SI. Each sample
brackets SP_MEM_ADDR with SP_DRAM_ADDR reads and brackets both
addresses with SP_STATUS reads. The check requires advancing,
consistent cursors in the long descriptor and MI.SI before MI.SP.
The accepted launch-relative MI brackets are +44,000 through +62,000
Count for SI and +72,000 through +76,000 Count for SP. The three fixed
checkpoints accept 30,000–42,000, 165,000–185,000 and 265,000–296,000
bytes of progress respectively. All three checkpoints precede the
earliest observed SI completion, including with no controllers.
The raw Count brackets include the polling and MMIO sampling traffic.
The guest checks both terminal payloads and the short DMA's terminal
cursors. The active SP_PC samples are diagnostic.

The failure value uses the same 12-bit sections as ID 1020. The low
section is AI idle and the high section is FIFO active. Bit 8 scores
normal HALT, SIG1 and SIG2 with BROKE clear, the halted PC and the final
cursors. Bit 11 scores the fixed checkpoints, the AI state during the
measured windows and FIFO drain. [Raw report format](results.md#text)

### Matched DMA onset runs

Test 1024 repeats its 125-row descriptor with 2,048 and 4,096 iterations
of the RSP's three-instruction startup loop. Both variants use the same
code location, DRAM source, DMEM destination, drained RDP, disabled AI and
VI halfline 192. The CPU leaves SI idle during these runs. The original
SI and AI arms exercise the same long descriptor with their own sampling
schedule.

Each loop length runs once with early reads and once with quiet
checkpoints, in alternating order over three pairs. The early run
records the Count bracket around the CPU's HALT-clear write. It polls
SP_STATUS for the first HALT-clear and BUSY observations, then brackets
SP_MEM_ADDR with two SP_DRAM_ADDR reads and takes a second SP_STATUS.
The first confirmed progress needs both status reads busy and a local
cursor consistent with the source bracket. The last unconfirmed sample
bounds the observation window. These are CPU-visible milestones. The
brackets include polling and register access costs. RD_LEN retirement
and the first bus grant have no separate timestamp in this fixture.

The quiet run omits the early status and address reads and samples the
same +16,384, +32,768 and +45,056 Count checkpoints as the SI/AI arms.
Both runs check normal completion and both descriptor payloads. The
onset check accepts first BUSY at +5,800–6,600 and +11,800–12,800 Count
for the short and long loops, with a paired increase of
+5,700–6,600 Count. It allows up to 768 Count from the BUSY bracket's
lower edge through the first confirmed cursor bracket. The two quiet
intervals each accept 8.0–9.2 payload bytes per Count using the outer
brackets. The first quiet checkpoint is checked separately so an
offset in those later samples cannot pass on slope alone.

The earlier low 24 result bits retain their SI and AI meaning.
Bits 24–26 and 27–29 describe the short and long onset loops.
Within each section, bit 0 denotes launch phase or terminal failure,
bit 1 denotes an onset witness outside the accepted range, and bit 2
denotes a quiet checkpoint or slope outside range. Bit 30 scores the
paired BUSY difference. [Raw report format](results.md#text)

## Audio FIFO, prior graphics and SI ordering

ID 1026 reuses the private fill and ordinary four-channel Joybus
packet from the overlap family. Both arms stage the same packet and
two 512-byte AI silence descriptors. SP stays halted. The paired
launches use VI halfline 192 with the horizontal scanout window
closed. The drained arm acknowledges FullSync before launch. The
outstanding arm submits the same fill at launch and requires an
active DPC range with MI.DP still clear.

The CPU polls raw MI and acknowledges prior DP independently of the
SI schedule. Both arms issue SI_RD64B at +8,192 Count, regardless
of the time of the DP observation. The outstanding arm requires a
DP bracket within +2,000–3,600 Count before SI issue. The drained
arm requires no DP event in the measurement window. The raw SI edge
must be 44,000–62,000 Count after issue, and the paired latency
difference must fit ±512 Count. The trace separately brackets the
SI write, raw MI.SI, and software service through ACK and packet
validation. Both arms check the AI launch state, RDP framebuffer
corners, SI replies and terminal SI state.

The bottom two bytes of a differing result contain the drained
and outstanding arm checks. Bits 0–2 identify setup failures.
Bits 3–5 cover launch phase or AI state, prior DP, and SI respectively.
Bit 16 covers the paired SI latency. [Raw report format](results.md#text)
[Console qualification and Y79 controls](qualification.md#ai-fifo-prior-dp-and-si-ordering)

## SI, prior DP and the second VI notification

ID 1033 stages a four-slot Joybus READ using the detected standard
controller mask, including a valid all-missing reply. The fixture uses
blank scanout and a VI interrupt at half-line 2. SP stays halted and AI
length is zero. A separate VI pair and SI read measure the field period
and the SI latency used to schedule the matched arms.

Each trial records the first VI post to a private one-entry mailbox.
The same legal RDP fill is submitted early enough to drain or close to
the following VI with prior graphics outstanding. Both DP schedules
are crossed with SI near that VI and SI well before it. The consumer
takes its first token once SI and DP have been acknowledged. Clearing
that token starts the second receive. A VI post to a full mailbox is
dropped and the next accepted token carries its original field number.

The raw VI, SI and DP brackets use one CP0 Count origin and the same
raw MI read before each service pass. The software processes VI, SI,
then DP when several bits are observed together. Each acknowledgement,
mailbox post or drop, and consumer take is recorded separately. Full
Joybus reply validation runs after both takes. The framebuffer corners,
DP terminal cursor and raw ACK states are checked. The score
requires the console-qualified DP and VI order and the delivered
token. Signed Count brackets are retained with the raw events.
[Console qualification](qualification.md#si-prior-dp-and-the-second-vi-notification)
[Raw report format](results.md#text)

## SI read burst timeline

| ID | Command | Ports sent a command |
| --- | --- | --- |
| 552 | No wire | None |
| 553 | READ (`0x01`) | Port 1, including the no-response control |
| 554–556 | READ (`0x01`) | First two, three or four present standard controllers |
| 557–558 | Reset/identify (`0xff`) | First one or four present standard controllers |

Each case detects all four ports with INFO and reports both the
detected mask and the selected command mask. The multi-port READ and
reset cases skip with reason `0x800 | connected` when too few standard
controllers are available. Unselected slots in the command packet
advance the channel without a wire transaction. The reference runs
use neutral reports. Each repeat uploads a fresh command,
acknowledges WR64B, initializes sixteen distinct uncached sentinel
words and starts RD64B into the same aligned receive address.
Reset repeats have the recovery spacing used by #540–544.
The final packet, guards and retained cursor are checked separately
from the timing witnesses.

The eight repeats alternate two observers. The endpoint observer
issues a pair of ordered uncached 64-bit loads at offsets 0 and
56 with no SI MMIO polling before the first change. The full observer
reads all eight bursts in increasing address order and samples
SI_DRAM_ADDR, SI_STATUS and raw MI after each sweep. A first burst
read as new followed by a last burst read as old is an ordered
split witness. Different times for first observation in a scan
alone can include sampling skew.

The text retains each watched burst's last-old lower bound, first
changed data, and final data. It also retains signed Count brackets
for sampled cursor, DMA_BUSY, READ_PENDING and IRQ changes, with
separate drain and ACK records. The two endpoints are sampled
again after the first observed raw IRQ. A state record brackets
three sequential MMIO reads. [Raw report format](results.md#text)
[Multi-port qualification](qualification.md#multi-port-si-burst-timeline)
[Original qualification](qualification.md#si-read-burst-timeline)

The score requires an ordered split and an intermediate eight-byte
cursor step sampled with DMA_BUSY set and MI.SI clear, each at least
once across the repeats. Absolute Count values remain observations.
