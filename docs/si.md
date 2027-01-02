# Serial Interface

[Serial Interface qualification](qualification/si.md)

The [SI tests](../src/si/si.c) use two guarded RDRAM destinations and a 64-byte
PIF packet whose first byte is the `0xfe` terminator. The PIF sees no
Joybus channel commands. The core SI cases run with no controller or EEPROM.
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
SI cleanup also configures an empty Joybus channel list. A 64-byte SI
read executes the currently configured channels even if the PIF command
byte in RAM is zero. Cleanup configures an empty packet, then restores
the saved bytes with the configure bit clear. The second upload also
restores the last written word visible through unused SI offset
`0x08`. SI contention cases such as ID 867 establish that idle
configuration before performing their own reads.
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
| 577 | Default PIF RX-size boundary checks. No special responder is needed. |
| 580–584 | On-demand 2.3 µs READ timing for P1 through P4, then the batch. |

The INFO type must begin `05 00` for the N64 pad state test. Other
types remain visible in INFO and cause the corresponding READ and timing
cases to skip with `0x400` plus their port mask. Timing and overlap fixtures
use untimed INFO to establish which ports respond. The timing preflight
confirms an unsupported type with a second matching type reply. An
unstable type after confirmation is a preflight failure. The timed
transactions and their bounds use the original setup.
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

### Shorter controller response experiment

On 2026-12-04, the NTSC console with Expansion Pak and X7 volatile USB
upload passed all five rapid READ cases at boot and on individual reruns
with four neutral Teensy controllers. The same ROM also passed with
nominal response bit cells reduced from 4 to 3 microseconds. The experiment
scaled data low pulses from 1/3 to 0.75/2.25 microseconds and the wide stop
low pulse from 2 to 1.5 microseconds. Receive timing and reply turnaround
were unchanged. These are programmed durations, not oscilloscope measurements.

| Firmware | Rapid READ cases | READ Count, P1 | READ Count, four ports |
| --- | --- | ---: | ---: |
| Standard, 4 µs cells | 5/5 at boot and 5/5 on rerun | 43,709 | 80,141 |
| Experimental, 3 µs cells | 5/5 at boot and 5/5 on rerun | 42,278 | 74,390 |

The board reported zero recovered READ replies on every port in both
runs. The 558-row suite had no functional failures beyond the documented
EverDrive boot difference at ID 139. Standard firmware missed the INFO
batch timing lower bound by 144 Count; experimental firmware completed
all 15 bounded controller timing cases early. The original timing bounds
remain unchanged. Standard firmware and the neutral movie were restored,
and the console was powered off.

ROM SHA-256: `456ac7f4310b0241e2dcda266549787a5e708fa9a31470529bef783aba13f8d7`.
The Teensyduino 1.62.0 identified-read standard image was
`b1188f42e910f175293d5f76738c531ca6f81ad791a048ae45b2c74eb6cc36e3`;
the experimental image was
`e19a3cba272a2534352a0ba05221fffdf07be1087825beee84d5598c3a248fc7`.
Source inputs, firmware, ROM and USB transcripts are retained locally in
`/Volumes/TAS-Mini External/Accu64Validation/runs/controller-rapid-poll-456ac7f4310b`.

### Response speed limit and CPU payload delivery

A separate diagnostic ROM extended the experiment on the same console and
four-port fixture. READ replies contained `0xa55a3cc3` XOR a per-port
16-bit incrementing sequence number. Each verified read had to advance
that number, so a stale reply could not pass. INFO stayed at standard
speed. Only READ data cells and their stop pulse were shortened, retaining
the 1:3 duty ratio. Each setting used one cold boot and three complete
diagnostic batches: 256 rapid reads and 32 payload-visibility reads for
P1, then the same counts for a four-port packet.

| Nominal READ cell | Result | P1 verified payload | Four-port verified payload | Transmitter payload rate |
| --- | --- | ---: | ---: | ---: |
| 4 µs | All batches passed | 8.68 kB/s | 12.87 kB/s | 243.85 kbit/s |
| 2.5 µs | All batches passed | 9.65 kB/s | 15.11 kB/s | 388.26 kbit/s |
| 2.375 µs | All batches passed | 9.77 kB/s | 15.40 kB/s | 408.68 kbit/s |
| 2.25 µs | Intermittent failures in every batch | — | — | 431.34 kbit/s |
| 2 µs | First measured read failed in every case | — | — | 483.63 kbit/s |

The payload rates use decimal units and the median of the three rapid
loops. P1 returns four bytes per read; the four-port packet returns 16.
Elapsed CP0 Count includes destination setup, completion polling, IRQ
acknowledgement and validation. The command list is uploaded once before
the timed loop. At 2.375 µs this gives approximately 2,442 single-port
reads/s or 963 four-port batches/s. These are measured verified READ
throughputs, not a maximum for arbitrary Joybus commands or reply lengths.
The transmitter rate divides 32 bits by the Teensy's measured first-LOW
to final-stop-release duration, including stop and software overhead.
It uses the board's 600 MHz cycle counter, not an external edge capture.
Cell durations are quantized to integer CPU cycles.

The visibility cases poisoned every destination payload word, primed a
clean cached copy, and sampled the uncached words and MI.SI. At 2.375 µs,
P1's payload change brackets covered 323.46–348.63 µs after SI_RD64B,
while IRQ brackets covered 352.60–376.98 µs. All four payload words were
visible at 969.22–998.98 µs for the batch, before IRQ at
987.56–1,014.95 µs; these are ranges over separate samples, not one
combined transaction. In every passing sample, the payload was visible
before its own IRQ bracket. The cached copy retained the poison until
invalidation; refill then returned the correct fresh sequence.

Failure did not prevent CPU delivery. At 2 µs the PIF returned RX header
`0x44` on all four ports and corrupted words, for example P1
`0xa2d1f44c`. Both an uncached CPU read and a cached refill saw those
corrupted bytes, and SI still completed and interrupted normally. At
2.25 µs, P1 failed after 24, 19 and zero successful rapid reads in the
three batches. Thus 2.375 µs was the fastest error-free setting tested,
with failures at 2.25 µs on this fixture; it is not a general electrical
timing guarantee. Standard firmware, neutral playback and power-off were
restored after every boot.

Diagnostic ROM SHA-256:
`24b7d0ee88446a533580c1a934c56d01179e768e41df47a0a9fd79eab3c98ef2`.
The complete source, tested firmware, raw transcripts and per-sample
analysis are retained in
`/Volumes/TAS-Mini External/Accu64Validation/runs/controller-pulse-limit-24b7d0ee8844`.

### Larger replies and software integrity checks

A follow-up diagnostic used Controller Pak READ (`0x02`, two address
bytes, 32 data bytes and the native CRC byte) and custom one-byte
commands with 12–60-byte replies. The Teensy generated sequenced data;
this measures the Pak command protocol, not a physical Controller Pak's
storage latency. Custom replies included a two-byte sequence and four-byte
CRC32. Pak data included a two-byte sequence. The CPU checked the full
known payload as well as its checksum, rejected stale sequences, and
continued after corrupted responses and PIF error flags.

The primary comparison used one firmware binary and one continuous boot,
changing the nominal response cell over USB: 4, 2.375, 2.3, 2.25, 2.2,
2.15, 2.1 and 2 µs. Each of 16 layouts performed three batches of 128
timed requests per setting. A request addressed one, two or four ports;
all addressed responses contribute to the aggregate rate. The table
shows correct application bytes divided by total elapsed time, including
unsuccessful attempts and validation. Decimal kB/s excludes sequence and
checksum bytes. At 4 and 2.3 µs every reply in these batches was correct.

| Layout | Useful bytes per SI read | 4 µs | 2.3 µs |
| --- | ---: | ---: | ---: |
| Pak READ, P1 | 30 | 19.01 kB/s | 26.55 kB/s |
| Custom 60-byte reply, P1 | 54 | 23.14 kB/s | 35.74 kB/s |
| Custom 28-byte replies, P1/P2 | 44 | 18.75 kB/s | 27.77 kB/s |
| Custom 12-byte replies, four ports | 24 | 10.10 kB/s | 13.99 kB/s |
| Pak READ, new write DMA per request | 30 | 16.57 kB/s | 21.99 kB/s |
| Custom 60-byte reply, new write DMA per request | 54 | 21.03 kB/s | 30.95 kB/s |

The 60-byte custom response occupies PIF bytes 3–62 after its TX length,
RX length and command bytes. Byte 63 remains the control byte; this
full packet has no terminator. All 60 bytes reached RDRAM correctly.
The ordinary SDK helper reserves space more conservatively; these
diagnostics use raw SI. A Pak reply is too large to fit two complete
requests in one PIF packet.

Without subtracting the diagnostic metadata, P1 Pak data throughput was
20.28 kB/s at 4 µs and 28.33 kB/s at 2.3 µs. The corresponding 60-byte
custom reply rates were 25.71 and 39.72 kB/s. P4 tolerated a 57-byte
custom reply at 2.25 µs: 39.83 kB/s including metadata, or 35.64 kB/s
of useful data. P4 Pak data reached 28.72 kB/s at 2.2 µs, or 26.92 kB/s
after its sequence field. No single port/command-independent timing
limit follows from these results.

Accepting PIF errors did not improve the best goodput in this sweep.
Of 61,440 response attempts, 31,994 carried unexpected PIF RX headers;
none of those contained a correct fresh payload. At 2.25 µs P1's
60-byte custom reply was correct in only 90 of 384 attempts, reducing
useful goodput to 8.15 kB/s. At 2 µs it was correct in zero of 384.
Every timed SI request completed; destination guards and cached refills
matched backing RAM throughout. Thus the corrupt bytes were available
to the CPU, but treating the PIF status as advisory did not make them
usable.

The native Pak CRC accepted 16 incorrect payloads over the lossy
settings; the known-data check rejected them. No incorrect custom
payload passed CRC32 in this sweep. Errors were often spread over many
bytes: P4's failing 57-byte replies at 2.2 µs differed in 12–14 bytes,
and none of P1's failing 60-byte replies at 2.25 µs differed in only
one or two bytes. A small byte-error-correcting code would therefore
not repair these observed frames. No FEC encoder/decoder or complete
acknowledgement/retransmission protocol was tested. The rates include
discarded-attempt time; a reliable transport must also account for its
parity, buffering, acknowledgements and retransmission requests.

These are finite measurements on this fixture, not guaranteed link
rates. The ROM SHA-256 is
`db8033070bcd4a67445d6f7685a50581b7e043badfb8af4f43e46e2a63bde6d6`;
the adjustable firmware SHA-256 is
`35792bacd3225650a86743dcb916681e7e78a22f307d446557c5bf106d135f48`.
Sources, per-setting results, mismatch histograms and the complete USB
capture are retained in
`/Volumes/TAS-Mini External/Accu64Validation/runs/controller-large-replies-db8033070bcd`.
Standard firmware, neutral playback and console power-off were restored.

### Continuing past the requested 480 bits

A further diagnostic kept the PIF RX length at 60 bytes while the Teensy
transmitted 60, 61, 62, 63, 64, 65, 96, 120, 128, 256, 512, 1024 or
2048 bytes. One boot covered stock 4 µs and 2.3 µs cells. Each setting
ran a single-read case and a four-read case with immediate retriggers.
The first 60 bytes had an independent CRC32; each following 60-byte
source block used a different known pattern. Device counters identified
how many long responses were actually transmitted.

With one SI read, transmitting beyond 60 bytes did not enlarge or wrap
the DMA. For all tested lengths through 1024, the first 60 bytes reached
RDRAM intact and the RX header remained `0x3c`, even though transmission
continued. At stock speed, the 1024-byte transmission lasted 33.084 ms,
while the first SI interrupt arrived at 2.435–2.436 ms. The final DMA
cursor remained +56 and destination guards were intact. After waiting
89.5 ms for the tail, both RDRAM and a direct PIF RAM snapshot still
contained the same packet. No post-DMA change appeared in either snapshot.

Immediate SI reads could, however, receive later windows of the ongoing
stream. For a 512-byte transmission at 2.3 µs, the four readbacks were:

| Read | Source bits in its 60-byte payload | RX header | Outcome |
| --- | --- | --- | --- |
| 1 | 0–479 | `0x3c` | Original prefix, CRC32 valid. |
| 2 | 605–1084 | `0x3c` | Exact later 480-bit window. |
| 3 | 1209–1688 | `0x3c` | Exact later 480-bit window. |
| 4 | 1209–1688 again | `0x7c` | Stale duplicate of read 3. |

Only one long response was sent during that four-read case: all these
windows matched its sequence-2 source stream. The other recorded long
response was the preceding single-read case. The later windows were
verified independently with bit-string reconstruction, including their
non-byte-aligned offsets. Reads 2 and 3 completed in about 1.40 ms each;
this is not a sustained stream-goodput measurement.

Thus repeated reads can sample a continuous controller transmission,
but there are unsampled gaps (125 then 124 bits in this example), bit
alignment changes and stale/error windows. There is no automatic
larger-buffer transfer. A streaming protocol would need synchronization,
freshness and integrity checks, plus a way to recover omitted data.
Some partial/error readbacks retained old packet bytes. No streaming
framing, FEC or recovery protocol was implemented in this diagnostic.

All 52 cases completed their requested DMAs, preserved guards and
accepted a normal fresh command after the tail had ended. The 2048-byte
case initially returned `0xbc` and untouched response guards before
later reads captured the stream. The fixture constructs the complete
outgoing buffer before transmitting; this case does not establish a
hardware receive-length limit or isolate response-turnaround timing.
The experiment did not increase the requested PIF RX length above 60.

ROM SHA-256:
`b347969fa20ee7080e1656a694591c2394bb329733f9d3b33a6097898b487892`.
Firmware SHA-256:
`2ff1cb5c624a0d3f39b246e63dd98ac412f102e539c9fec89e064c4598bb75d4`.
Complete sources, raw USB, RAM snapshots, device TX durations and
bit-window reconstruction are retained in
`/Volumes/TAS-Mini External/Accu64Validation/runs/controller-overrun-b347969fa20e`.
Standard firmware and neutral playback were restored with the console off.

### Requesting a response beyond the packet boundary

Two stock-speed diagnostic boots varied the RX header independently of
the transmitted response. The initial boot tested 13 raw RX values
against replies of 60, 61, 62, 63, 64, 65 and 128 bytes. The control
boot used one fixed opcode for all RX values, added ordinary 0-, 1-,
2- and 59-byte receives, and shifted the command by one `0xff` padding
byte. That boot used actual replies of 60, 64 and 128 bytes. Device
logs recorded each accepted command and its transmission duration.

For an unpadded single-byte command on P1, RX=60 worked. RX=61, 62
or 63 caused no command to reach the fixture's handler and no response
bytes to change. SI still completed a normal 64-byte DMA in about
0.15 ms, copying the unchanged PIF packet and its `0x69` response
guards. The RX header also stayed unchanged: a plain `0x3d` request
returned `0x3d`, without adding a no-response flag. This is a silent
skipped operation, not a larger or truncated successful receive.

The padding control established that the boundary follows packet
position: with one leading `0xff`, RX=59 worked and RX=60 was skipped.
The observed condition is that the two length bytes, TX bytes and RX
bytes must end before PIF byte 63, which is the control byte. Thus
`2 + 1 + 60 = 63` fits without padding, while one padding byte reduces
the available reply by one byte. No packet wrap or expanded DMA appeared.

The upper two RX bits did not extend the count. Tested values behaved
as follows in the unpadded packet:

| Raw RX header | Command sent? | Received data | Returned RX header |
| --- | --- | --- | --- |
| `0x00`, `0x40`, `0x80`, `0xc0` | Yes | Zero bytes | `0x00` |
| `0x01`, `0x41`, `0x81`, `0xc1` | Yes | One byte | `0x01` |
| `0x02` | Yes | Two bytes | `0x02` |
| `0x3b`, `0x3c` | Yes | 59 or 60 bytes | Same value |
| `0x3d`, `0x3e`, `0x3f` | No | Guards unchanged | Same value |
| `0x7f`, `0xbf`, `0xff` | No | Guards unchanged | Same value |

In these cases the PIF used the low six bits as the length. Input
status bits were cleared for executed operations; oversized operations
were skipped before that update. Zero length did not underflow into a
larger receive count. All 148 combinations completed their DMAs with
cursor +56, preserved destination guards, and accepted a fresh normal
command afterward. Full before/after PIF and RDRAM images matched the
expected received prefix or unchanged packet exactly.

Initial ROM SHA-256:
`b7821edc372ec70f95cf18e193f939ecb08e1c34f5a63f90a879ab899b81c679`.
Control ROM SHA-256:
`9f5285ca99361c5607cf9d6194cc5960842eab1de76429abe96df30b436a0066`.
Both used firmware
`ea587e4c60728542a4f7322a7bd1488f9d8ad47755f09455b2b0e39cf302e743`.
Sources, packet images, raw USB and device command logs are retained in
`/Volumes/TAS-Mini External/Accu64Validation/runs/controller-rx-length-9f5285ca9936`.
Each job restored standard firmware, neutral playback and console power-off.

The verify-on-absence pattern follows earlier physical PIF captures
that distinguished a missing response flag from the stale bytes that
remain in the reserved response area. The standalone guest uses its
own payload and clocks.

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
[Console qualification](qualification/si.md#si-destination-visibility)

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
cursor witnesses. [Console qualification](qualification/si.md#sp-dma-progress-at-si-completion-with-prior-rdp-work)

## SI publication at a later SP source row

ID 1041 uses the same 120-row RSP-issued incoming transfer
in a DMEM data arm and an IMEM instruction arm. Each 4 KiB
row starts 4,104 bytes after the previous one. Row 64
contains a 64-byte SI destination at offset `0xA00`, seeded
with a distinct old packet. The SI uploads a neutral PIF
READ program for the detected controller mask and performs
a real PIF-to-RDRAM transfer. With no controllers it uses
a terminated no-wire packet through the same DMA path.

The three schedules publish to a disjoint destination,
publish to row 64 before its marker is fetched, or publish
to row 64 after the fetch. An idle SI transaction measures
latency from the start of the PIF upload through raw
MI.SI for the controller configuration. The guest
schedules the complete upload and read because PIF work
can begin during WR64B. The disjoint
run measures the crossing and drain used to space the two
overlap schedules. The guest independently brackets the
first new backing word, raw MI.SI and the SP source/local
cursor while DMA is active. It requires unambiguous observed
order and retains the signed Count intervals.

The RSP first samples a resident marker immediately after
its LEN write. Later it samples the row-64 marker after the
source cursor advances another 1,024 bytes, with a second
cursor reading before the corresponding slot in the next
row. The DMEM arm records the exact marker word and P1
reply word. The IMEM arm executes the marker as a safe
`ORI` beyond the PIF terminator and records its operand.
The instruction driver is identical in every IMEM row.
The two arms check the old/new data and resident/new
instruction behavior independently of the later SP IRQ.
Both verify the complete final DMA bank, SI packet and
guards, terminal SP cursors, and raw SI and SP ACK.

[Raw report format](results.md#text) ·
[Console qualification](qualification/si.md#si-publication-at-a-later-sp-source-row)

## Command-free SI packet service against one SP qword

SPG1 (4030) transfers a 64-byte PIF packet whose first byte
terminates the command list and whose final control byte is zero.
Distinct old and new qword tags fill the ignored byte positions.
The packet has a guarded RDRAM destination or source at
`0x1b57c0`. The adjacent-page comparator at `0x1b5fc0` keeps the
same low eleven address bits and uses an independent tag. The
SP reads qwords 0, 3 or 7 into DMEM `0x180` with the RSP halted.
The installed sampler runs at `0x801a8000`, with its schedule and
trace warmed at `0x801fc000`.

The fixture closes the vertical window across a field and then
stops VI. PI, AI and DP activity are checked before launch.
The sampler brackets a fresh rising RI BANK edge with refresh
enabled. The guarded DPC origin aligns the command-free precursor
WR64B. Its last negative and first positive MI.SI reads bracket the
precursor IRQ. The target transaction's schedule is relative to
the positive read, with actual SI and SP write apertures retained.
Count increments every other CPU clock. The dependent load closes
after using the value. [VR4300 User's Manual §§4.6.5, 6.3.3](https://hack64.net/docs/VR43XX.pdf)

In the PIF-to-RDRAM direction, a CPU qword read witnesses external
publication in its own visit. Early and late SP visits separately
check which version of a qword reached DMEM. In the RDRAM-to-PIF
direction, the CPU sees SI's public source cursor and status in
separate visits. The final PIF contents are checked using a
completed, separately acknowledged RD64B. An SP-only visit uses
the same source, timing scaffold and DMEM read with a sham at the
target offer slot. The two readers in the outbound race share the
same source bytes. Ordering evidence comes from their independent
service witnesses.
[RCP SI registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Status, cursor, qword, local SP data and register-only visits
retain individual apertures. The terminal poll observes either
BUSY clear or raw MI.SI. A terminal poll that starts after the
event retains only its positive read. The in-ROM grade includes
both known-order data controls, full payloads, guards, legal
cursor values, settled interrupts, ACK and restoration. The
short apertures remain observations. All PIF accesses, including
backup and restoration verification, go through SI DMA.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spg1.z64 4030 1
python3 -B tools/check_si_packet_grants.py --check mailbox.bin
```

### Tagged outbound SI source sampling

SPX1 (#4047) retains the command-free SPG1 packet, the guarded
precursor WR64B and the quiet serial phase. The two tags both end
the command list in the first byte and keep the last control byte zero.
The precursor fills PIF RAM with a third tag so an untouched word
fails either target selection. The source at `0x1b57c0` starts with the old
tags. A short CPU-issued SP write changes just qword 0, 3 or 7 from
DMEM `0x180`, with the RSP halted. The same-value write preserves
both source words, and the disjoint write targets the corresponding
qword at `0x1b5fc0`. That moves the write by 2 KiB and preserves
the low address bits. The WR_LEN write admits a linear eight-byte
transfer with zero count and skip.
[RSP Programmer’s Guide, DMA Interface Registers, pp. 82–84](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)

The cached sampler gates the precursor from the guarded DPC origin
after a fresh RI rising BANK. Closed VI, the precursor IRQ and the
actual target SI offer bracket give the phase reference. The guest
waits in registers through primary selection visits. It drains the
outbound transaction before reading the full ordinary packet by
RD64B and checks the ACK and the restored idle packet. Each word of
the tagged qword is classified independently so a split survives
the grade. Other words and guards must match exactly.

The directed cursor visits for qwords 3 and 7 use cursor taps at
1,457 and 2,233 Count and later SP writes at 1,488 and 2,264 Count,
respectively. Each has a matching write visit without the cursor tap.
The earlier cursor cuts could still return the previous qword on valid
openings. The later cuts retain the exact target-cursor check and the
requirement that the cursor read finish before the SP write opens.

Backing LD, SP_STATUS, SI_DRAM_ADDR and terminal SI polls each have
their own visits. The fast SP_STATUS tap enters immediately after
the same WR_LEN instruction and records both accesses after it
returns. The backing LD retains both 32-bit words and the Count
bracket through dependent use. A separate inbound control
reads the first or last target qword into DMEM and compares against
quiet cursor and raw IRQ visits. Count advances at half PClock.
[Nintendo 64 Programming Manual, Ch. 8, serial I/O](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=102) ·
[VR4300 User’s Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM scores known-order selections, data and device guards,
restoration and stable controls. Parameters 1 and 2 run the
reciprocal schedules. Default and parameter 3 run the compact
controls. The ordered data test measures the tested SI read and SP
write. An independent pair of competing reads would be needed to
infer their order. See the
[console qualification](qualification/si.md#spx1-outbound-source-sampling-with-one-sp-write).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spx1-forward.z64 4047 1
python3 -B tools/scope_mailbox.py select accu64.z64 spx1-reverse.z64 4047 2
python3 -B tools/check_si_packet_source.py --check mailbox.bin
```

## SI publication after RSP BREAK

ID 1042 reuses #1041's 120-row incoming IMEM transfer and neutral
PIF command for the detected controller mask. It places the guarded
SI packet in the final row at offset `0x48` so the exact copied
bytes survive until readback. The two RSP launch programs differ at
one resident instruction immediately after the RD_LEN write. One
executes BREAK and the other executes a NOP and waits for DMA_BUSY
to clear before BREAK. Every source row carries identical code in
the two modes.

The disjoint control measures DMA drain with SI publishing to a
different address while SP DMA is busy. The early arm uses that
measurement and a separate SI-only latency measurement to schedule
a fresh WR64B and RD64B. It requires raw SP BREAK first in the halted
mode and new backing data and raw MI.SI while DMA is still busy in
both modes. The late control starts its fresh SI upload after observed
DMA drain and a 4,096-Count wait. Both modes must copy the exact new
packet in the early arm and the exact old packet in the late and
disjoint arms. The test also checks the rest of terminal IMEM, SI
guards, terminal BREAK PC and the two raw interrupt acknowledgements.

The CPU samples Count, an uncached backing word, raw MI, SI_STATUS
and SP_STATUS during DMA. The halted arm has no ongoing RSP
instruction issue. The fixture reads IMEM and SP_PC after drain.
Two visits reverse the order of the paired modes and of the overlapping
schedules. Timing is reported as signed intervals with the CPU sampling
aperture retained. The independent #1041 case measures publication
against a live source-row crossing.

[Raw report format](results.md#text) ·
[Console qualification](qualification/si.md#si-publication-after-rsp-break)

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
After the checkpoints and SI acknowledgment, the CPU polls only for MI.SP
until it can capture the terminal SP state.
Both 1024 and 1026 measure SI from the actual RD64B write to raw
MI.SI. They subtract opposite bracket endpoints and select by the
verified number of responders to READ. The zero through four responder
bands are 46,800–47,200, 49,050–49,475, 51,300–51,750, 53,550–54,000
and 55,800–56,300 Count. Launch-relative MI.SP must fit 73,500–74,900
with AI idle or 73,900–75,050 with the FIFO active. The three fixed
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
DP bracket within +2,600–2,900 Count before SI issue. The drained
arm requires no DP event in the measurement window. The raw SI edge
uses the same responder bands as 1024, and the paired latency
difference must fit ±200 Count. The trace separately brackets the
SI write, raw MI.SI, and software service through ACK and packet
validation. Both arms check the AI launch state, RDP framebuffer
corners, SI replies and terminal SI state.

The bottom two bytes of a differing result contain the drained
and outstanding arm checks. Bits 0–2 identify setup failures.
Bits 3–5 cover launch phase or AI state, prior DP, and SI respectively.
Bit 16 covers the paired SI latency. [Raw report format](results.md#text)
[Console qualification and Y79 controls](qualification/si.md#ai-fifo-prior-dp-and-si-ordering)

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
[Console qualification](qualification/si.md#si-prior-dp-and-the-second-vi-notification)
[Raw report format](results.md#text)

## SI read burst timeline

| ID | Command | Ports sent a command |
| --- | --- | --- |
| 552 | No wire | None |
| 553 | READ (`0x01`) | Port 1, including the no-response control |
| 554–556 | READ (`0x01`) | First two, three or four present standard controllers |
| 557–558 | Reset/identify (`0xff`) | First one or four present standard controllers |

Each case detects all four ports with INFO and reports both the
detected mask and the selected command mask. The shared timing
preflight confirms an unsupported controller type outside the burst
window. The multi-port READ and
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
[Multi-port qualification](qualification/si.md#multi-port-si-burst-timeline)
[Original qualification](qualification/si.md#si-read-burst-timeline)

The score requires an ordered split and an intermediate eight-byte
cursor step sampled with DMA_BUSY set and MI.SI clear, each at least
once across the repeats. The NTSC no-wire test #552 also grades the
first and last burst publication, their separation, and the raw MI.SI
completion brackets. The controller-dependent timings remain available
in the report.

### Reset/identify preparation before RD64B

`RUN 557 00000004` and `RUN 558 00000004` scope the existing one-
and four-controller padded `FF` reset packets. They detect and verify
the required standard controllers before scoring. The ordinary
#540–544 timing and #557/558 burst cases keep their original apertures.

Each scope waits 0, 512, 8,192, 16,384, 30,720 or 49,152 Count
from the first observed raw WR64B MI.SI before issuing RD64B. The
zero arm includes the WR64B drain, ACK and CPU setup. Each arm
retains the actual issue aperture. Reset recovery is held outside
the timed exchange. The scope reverses the visit order and pairs
a raw-MI-only read observer with the existing first/last burst
observer. The burst arm verifies an ordered publication and both
witness words. The IRQ-only arms check that the 8,192-Count delay
reduces RD64B service relative to the immediate arm.

Use `RAW 557` or `RAW 558` for the SIS1 packet. It includes the
two issue, IRQ, drain and ACK brackets, backing packet, final cursors,
guard verdict and burst timestamps relative to RD64B issue.

`RUN 558 00000008` uses the same four addressed slots with standard
controllers on P1–P3 and no responder on P4. The INFO preflight must
see exactly that setup. All six waits retain reciprocal raw-IRQ and
first/last burst visits using the original observers. The ROM checks
the three replies, the P4 no-response flag and untouched reply bytes,
packet and backing guards, cursors, drain, ACK, and the preparation
contrast.

Two extra visits in each direction sample P4's direct PIF header
before and after RD64B at the 30,720 and 49,152 Count waits. The
pre-read is scheduled 4,096 Count before the usual gate, and both
read brackets and the actual RD64B issue are retained. Separate
raw-IRQ and burst visits omit those reads. The 28-row SIS1 packet
includes the header samples and final DMA bytes. Use
`tools/check_si_startup.py` for signed comparisons, or select the
scope with the [cold-run mailbox](development.md#cold-run-scope-mailbox).

[Console qualification](qualification/si.md#startup-si-reset-and-read-only-eeprom)

### Steady RD64B streaming

`RUN 551 00000010` selects SST1 on NTSC. It uses the
#547–551 padded READ packet, controller INFO detection and
guarded buffers. Each arm uploads once with WR64B. One complete
priming read checks the replies before the 500-read loop starts.

The loop resets SI_DRAM_ADDR, offers RD64B, polls both low
SI_STATUS busy bits, and reads the uncached P4 word before
the next offer. Its instruction image executes from fixed
warmed scratch at `0x8020f000`. It retains the first, penultimate
and last offers, final busy-clear and P4 consumption brackets,
and an accumulated data check in registers until it returns.
CPU interrupt delivery and MI.SI delivery are masked, and VI
scanout is stopped during the run.

The matrix uses zero, one and four addressed READ commands
with reciprocal visits. The single-port arm uses P4 when it
is present, otherwise the first available standard pad. An
absent addressed port must keep its no-response flag and
unchanged bytes. Present pads should return neutral words.
The sticky arm keeps MI.SI pending from the priming read.
The ACK arm clears it after every read. A quiet control
uses the same loop and P4 load with the SI stores and status
loads replaced by register-only slots.

Separate state and publication visits each run a 16-read
prefix and one instrumented transfer. The state visit
records the first observed BUSY and first idle, the raw
MI.SI edge when the arm starts clear, and the retained
MI.SI level in the sticky arm. The publication visit reads
the first and last eight-byte beats of a second guarded
destination whose backing starts with distinct sentinels.
The sampled prefix offer, successor offer and terminal
cursor remain separate. The main 500-read loop has no
publication or MI polling in its iterations.

The decoder reports the state visit's offer-to-BUSY-clear bracket
and first-idle-to-next-offer bracket separately. It also reports
the next offer relative to the closing idle timestamp, after all
three MMIO reads have returned. The tight train retains the final
offer-to-clear and clear-to-consume brackets for comparison.

```sh
# USB commands on accu64.z64: RUN 551 00000010, then RAW 551
python3 -B tools/scope_mailbox.py select accu64.z64 si-stream.z64 551 00000010
python3 -B tools/check_si_read_stream.py capture.bin --check --reference other-boot.bin
```

[Console qualification](qualification/si.md#steady-rd64b-streaming)

### Repeated RD64B idle dwell

`RUN 551 00000014` selects SST2 on NTSC with four neutral
standard controllers. It uses the same two padded READ packets
as SST1, with zero and four addressed controllers. Each visit
uploads once, waits for the WR64B interrupt, and acknowledges it
before RD64B number one. There is no priming read. The measured
ordinals are 1, 2, 3, and 16, with a fresh upload for each visit
and acknowledgements throughout the train.

The SST1 image at `0x8020f000` retains its issue, STATUS polling
and uncached P4 load slots. The scope adds fixed scratch hooks
for the terminal observer and for work between completed reads.
Requested dwell from the preceding first idle STATUS timestamp
is 0, 512, 1,024, 2,048 or 781,250 Count. The short arm incurs
the normal loop, P4 and ACK overhead. At 1,024 Count a paired
arm reads all sixteen uncached result words, checks their sum,
and waits to the same deadline. The decoder compares actual
elapsed idle brackets as well as the programmed gates.

The terminal read always targets the separately guarded right
destination. Its tight STATUS poll captures BUSY independently
of the single-purpose MI.SI and last-beat polling visits. Each
tap retains its last negative and first positive Count stamps.
The first-read arms retain WR64B-return-to-offer as their opening
history. Later arms retain previous offer, previous idle, dwell
work, final cursor and ACK guards. Forward and reverse visits
cover the same command bytes and all three observers.

```sh
# USB commands on accu64.z64: RUN 551 00000014, then RAW 551
python3 -B tools/scope_mailbox.py select accu64.z64 si-read-dwell.z64 551 00000014
python3 -B tools/check_si_read_dwell.py cold-b.bin --check --reference cold-a.bin
```

### Repeated RD64B with a short CPU copy

`RUN 551 00000018` selects SST3 with the SST2 zero- and
four-addressed neutral READ packets and stopped NTSC VI. Each
visit performs the same acknowledged WR64B upload and five
RD64B offers. The installed assembly repeats a BUSY poll,
one uncached P4-word load, one aligned store, and SI ACK.
It keeps the fourth offer, last BUSY, first idle, and both
CPU access brackets in registers until the fifth offer and
its terminal observer. The fifth read has separate BUSY-clear
and raw MI.SI visits. No sample data is written during the
timed train.

The paired instruction slots use the loaded value, a known
independent value or register-only work. The 350-Count arms
include a 192-Count delay before the load with the same reoffer
deadline. The other requested reoffer ages are 128, 512 and
4,096 Count after the preceding idle observation. Additional
350-Count arms move the store by one 2 KiB row or execute
the same aligned offer thunk through its KSEG1 alias. The
polling and copy body remains cached. The reply LW uses
physical `0x20ebbc`. The two result stores target `0x20ec24`
and `0x20e424`.

The guest checks warmed I-cache tags, reply data, destination
guards, final SI cursor and ACK. The scored timing check
requires the bounded 350-Count service interval to exceed the
rested interval in the cached dependent control. The decoder
retains actual apertures and signed contrasts for the other
arms. It reports overlap relative to the observed idle
bracket and to the wider last-BUSY/first-idle interval separately.

```sh
# USB commands on accu64.z64: RUN 551 00000018, then RAW 551
python3 -B tools/scope_mailbox.py select accu64.z64 si-repeat.z64 551 00000018
python3 -B tools/check_si_repeat.py cold-b.bin --check --reference cold-a.bin
```

[Console qualification](qualification/si.md#repeated-rd64b-with-a-short-cpu-copy)

## Short Joybus READ replies

The probe detects standard controllers with INFO before
running the four-port sequence. It uploads one normal four-byte
READ command per port, then reads the same parsed command list
three times. The first exchange seeds four distinct fourth bytes.
In the second exchange only P3 replies short. The final exchange
pairs three short replies and a full P4 with four short replies.
An external fixture plays the same literal reports in both arms.
Arm the fixture after startup INFO, during the guest's two-second
pause. The tape generator and the archived RX2 capture script
record the report order and actual widths.

The ROM accepts the following input words, in controller port order.
Each word is the four bytes of an ordinary controller report before
the replay board applies the short-reply mask.

| READ | P1 | P2 | P3 | P4 |
| --- | --- | --- | --- | --- |
| Seed | `00000321` | `00000732` | `00000B43` | `00000F54` |
| Middle | `00001231` | `00001742` | `00001B53` | `00001F64` |
| Final | `000021A1` | `000026B2` | `00002BC3` | `00002ED4` |

The short-reply masks for the three reads are `0/4/7` or `0/4/F`.
The mixed controls use middle P4 word `00001F54` and masks
`0/4/F` or `0/C/F`. A mask bit selects a three-byte reply on
that port. The ROM checks the detected input, receive flags,
PIF framing, retained fourth bytes, and raw MI.SI timing against
the original-console reference for the detected schedule.

An omitted byte must retain the preceding PIF value. In particular,
P4 changes from flag `04` and fourth byte `D4` to flag `44`
and fourth byte `64`. The checker verifies all 64 PIF bytes and
the surrounding RDRAM guards, the final SI cursor, and ACK.
WR64B, RD64B busy clear and first raw MI.SI have separate Count
brackets. The copied sampler warms its instruction lines and holds
the brackets in registers through the last SI and MI reads. The
result row carries the signed timing error separately from packet
and device failures. The probe runs without game or save data.

A normal controller layout needs no shortened-reply stimulus for
the default Accu64 batch. The probe reports the actual
detected mask and stops after INFO when four standard controllers
are unavailable. With four unmodified replies it reports missing
width stimulus. Requiring a particular replay makes either
condition a setup failure for that replay.

```sh
# USB commands on accu64.z64: RUN 1439, then RAW 1439
python3 tools/check_joybus_short_reply.py four-short.bin --mask 15 --pair three-short.bin --check-timing
```

The decoder reports signed errors for absolute MI.SI and the
four-minus-three contrast. Its optional timing check applies to
the qualified NTSC direct-boot setup and authored tape.

[Physical qualification and emulator comparisons](qualification/si.md#four-port-short-joybus-replies)

### Mixed widths with a common final four-short READ

The main ROM also accepts a paired RX2 schedule of
`0/0x4/0xF` and `0/0xC/0xF`. The timed READ is the middle
exchange, with all four ports present. P3 returns three bytes in
both arms. P4 returns four in the control and three in the `0xC`
arm. Both schedules use `movie(mixed=True)`. Its middle P4 report
has the same fourth byte, `54`, as the full seed. The checker
verifies that the `0xC` reply retains that byte and that the final
four-short exchange produces identical 64-byte PIF readback.

```sh
python3 tools/check_joybus_short_reply.py mixed-c.bin --mask 0xC \
  --pair mixed-4.bin --check-timing
```

The decoder compares raw MI.SI for the middle READ separately
from BUSY clear and the shared final READ. With automatic width
selection, detected controller or replay limitations skip the
shortened-width timing comparison after the ordinary SI and PIF
checks. `--mask` requires the specified stimulus for a qualified
replay. [Mixed-width qualification](qualification/si.md#mixed-width-joybus-read-with-a-common-final-packet)

## Direct PIF write completion ownership

ID 559 runs in Default alongside memory-map IDs 1265 and
1266. The CPU writes two synthetic words in PIF RAM in three
reciprocal arms. The first arm writes only word zero. The
second uses #1266's adjacent store sequence across an IO_BUSY
status read. The third waits for the first write to complete,
acknowledges it and issues the second write from idle. The
second word must remain at its original value in the adjacent
arm and update in the spaced arm.

All arms issue WR64B to restore the saved command-free packet.
On NTSC, each direct-store arm runs with both a recent and a
settled PIF read, then the whole sequence runs in reverse. The
fixture crosses an empty VI field and stops scanout. Each visit
uploads the same seeded PIF packet, executes the ownership
sequence, acknowledges its last direct-store IRQ, and checks
both words. A dependent use of the second word supplies the
PIF serial phase. WR64B opens 144 or 8,400 Count after that
reference, both whole multiples of the 48-Count serial period.
The opening must fall within eight Count of the programmed delay.

The parked VI uses a 4,096-clock blank line with refresh still enabled
throughout the NTSC ownership sweep. The fixture lets the new cadence
settle before the first arm. A BANK bracket precedes each guard train.
The warm-up poll can suppress a transition, so the guard projects from
the subsequent witnessed edge without counting opportunities from warm-up.
The first guard read must close within 32,768 Count of the direct
ACK. The warmed worker then observes prompt and deferred PIF reads
within the existing 2,048-read PXR1 acquisition limit. The recent offer
uses the first close after a witnessed deferral or 11 uninterrupted
prompt reads. The settled offer uses three prompt reads after a
witnessed deferral or 37 uninterrupted prompt reads. Both apply the
PXR1 model to exclude a two-word deferral at the respective offer.
The selected guard projects WR64B 128–896 Count after a refresh
opportunity for the recent restore and 128–1,024 Count after one for
the settled restore. Both apertures leave time for retirement before
the next opportunity.

The ROM checks the realized opening and post-ACK BANK state before the
next opportunity. The recent
adjacent arm anchors its direct predecessor to BANK after the setup
upload. Its copied worker fills the instruction and report lines before
the next BANK-relative aperture and keeps the first status/MI sample
and ACK in the warmed path. The restore then uses the same guard train
as the other arms. The original line timing is restored before the
follow-up sweeps. SOW1 version 2 appends the restore BANK brackets
after the trial array.

The copied sampler warms every instruction line before that read,
including the polling line on the first restore. It keeps state
in registers through ACK. Separate SI_STATUS and raw MI.SI
reads supply the last-negative and first-positive timestamps,
and the first poll must see DMA busy with raw MI.SI clear.
The worker waits in registers until shortly before each retirement
window. It then adds an MI.SI observation between SI_STATUS reads
while both completion signals are pending.
Each terminal bracket must be at most 64 Count wide and
intersect the corresponding NTSC service window. Both recent
edges use 2,616–2,712 Count and both settled edges use
2,280–2,376 Count. The settled center matches the quiet 8,400-Count
WRF1 launch. Moving the recent offer one serial period earlier
preserves its phase and increases the history contrast. Each
same-arm comparison in each traversal must place the recent edge at
least 192 Count later, including polling and offer uncertainty.
The earlier grade of 2,300–3,350 Count applies on the legacy path
outside NTSC.

The NTSC first poll also checks raw mask `0x460` at its fixed
warmed aperture. Bit 3 must survive the restore and ACK, and
the adjacent direct-store visit must have set it. The raw
phase-dependent `0x100` bit remains visible in the packet.

The test checks all 16 restored words. SI stays masked through
the final ACK and the 131,072-Count window that checks and
acknowledges any duplicate completion. Select #559 with parameter
zero for a cold `SOW1` mailbox, or use `RUN 559` and `RAW 559`
to retain the same packet alongside the Default verdict.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
[Console qualification](qualification/si.md#si-completion-ownership)

### Direct PIF write error and raw WR64B states

`RUN 559 0000003c` and `RUN 559 00000040` select SWS1. The two
orders start with command-free WR64B and no-DMA visits, a fresh
single direct PIF SW and an explicitly acknowledged separated
pair. The first short retrigger after those controls captures
the transition from clear to sticky error on a cold boot. The
remaining direct visits sweep the second store gap and compare
the original and replacement values of the second PIF word.
The test restores the original packet and checks all 16 words.

The direct worker bracket records the first SW and its first
status result, then the second SW and the next status result.
The WR64B worker uses a dependent PIF guard read as its serial
phase reference, as in SOW1. It samples seven ordered, separate
SI_STATUS reads with Count endpoints and no intervening MI
reads or trace stores. Before that reference, the RI observer warms
through an edge search. Two subsequent BANK transitions establish the
refresh cadence, allowing a whole number of refresh opportunities
between visible transitions. Each retained bracket must fit within
96 Count. The copied worker warms
before the projected next opportunity and gates the guard read after
it has settled. The ROM checks the gate and that the entire train
clears the following refresh. The v3 packet preserves the BANK
brackets, warmup completion and realized opening. The no-DMA visits
use the same read instructions and report their actual opening
brackets. Raw MI.SI is captured separately at completion and ACK.
A STATUS write of `8`, an idle dwell, later writes and an RD64B data
control test the lifetime of the latched error. SI is masked
and VI is stopped throughout the measurement.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks data ownership at the short gaps and in the
acknowledged, separated control. The intermediate gaps retain
the realized outcome and raw status. It checks the bit 3
transition and its retention through all later controls. The active
WR64B train must fill seven Count windows measured against the
bracketed offer. With bit 3 scored separately, the raw values in
these windows are `0x561`, `0x671`, `0x681`, `0x681`, `0x691`,
`0x691` and `0x691`. The opening and closing bounds account
for Count quantization and the CPU/RCP phase. The no-DMA controls
must remain idle and preserve the incoming error bit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-write-status.z64 559 0000003c
python3 -B tools/check_si_write_status.py mailbox.bin --check
```

### Direct PIF read during a posted write

Send `RUN 559 00000004`, then `RAW 559`, for the SIPR packet.
The original unparameterized #559 remains the completion-ownership
control. The scope claims idle SI, masks its CPU delivery and installs
the same guarded PIF packet. It stages an aligned write to word zero
or executes the matched idle path. The first status sample witnesses
whether SI accepted the write.

Two visits reverse a sweep of immediate, +512, +896, +1152, +1536
and +4096 Count read targets. The anchor is the first Count stamp
after the store slot. The hardware store issue is bracketed by two
stamps. The same warmed LW reads the written word, its untouched
neighbor, or SI_STATUS. Idle arms read the same addresses at the same
scheduled offsets. An independent write-only arm per visit brackets
the DMA idle and raw MI.SI edges without issuing a PIF read.

The packet preserves the CPU read interval, accepted status and actual
issue offset. SI_STATUS and raw MI.SI samples bracket the read. Each
active arm records and acknowledges completion. The test verifies
the read word, all PIF RAM guards, absence of a late duplicate IRQ,
and restoration of the saved idle packet. NTSC timing checks score
the original write-only interval and the independent read paths.
The active PIF reads use signed excess against their same-visit,
same-offset idle controls. The raw packet retains both absolute
intervals and their actual opening times.

```sh
python3 tools/check_si_posted_read.py scope.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/si.md#direct-pif-reads-during-a-posted-write)

### Direct PIF access versus SI DMA

**#4035 PDA1** uses terminated, command-free 64-byte packets. A PIF
guard word has the same value in both packets. WR64B changes one
ordinary focus word and leaves its neighbor intact. RD64B copies
all words into a private destination with leading and trailing
guards. A direct SW targets either ordinary word. A separate
posted-write arm pairs that SW with a later LW or state probe.

The copied CPU worker warms its complete code and live record
before the dependent PIF guard read. The guard's close triplet
supplies both Count halves and a serial reference. The worker
gates the subsequent operations from that close. If a blocking LW
consumes the delay to a second offer, the worker advances the
second slot by whole serial periods and records its realized
opening. The guarded DPC origin in the packet supplies the CPU/RCP
residue. The fixture stages both packets before the guard, stops VI
after an empty field, and keeps stock refresh enabled.
[VR4300 User's Manual §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The two reciprocal scopes reverse the visit list. DMA-first
visits test a PIF LW, a direct SW, or an independent one-shot
observation of SI_STATUS, raw MI.SI, the cursor or RDRAM data.
Different visits sample PIF return and RDRAM visibility. An SI_STATUS
check withholds DMA during a preceding posted write. When SI error
starts clear, it also withholds the direct SW during an already active
DMA. This preserves the sticky latch. The same SW collision remains
available when the latch is already set by an earlier test. The SW
close brackets CPU issue. Terminal idle, PIF word visibility and the IRQ
each have their own observations.

The ROM checks the phase, the entire guarded packet, the final SI
cursor and interrupt state, and the restoration of the saved PIF words
and SI state. An early dependent LW in each DMA arm must exceed its
same-phase idle control by 1,024 CPU clocks. Later timings remain in
the packet. A single IRQ sampled while a direct SW and DMA are both
outstanding allows either access as its source.

[Console qualification](qualification/si.md#pda1-direct-pif-access-versus-si-dma)

#### PIF endpoint release around SI DMA

PTR1 (#4052) uses the installed PDA1 worker, terminated packets
and protected store interlock. The first dependent PIF word-6 read
establishes a common 48-Count serial phase for the dispatch. Each visit
records its own word-6 return taps and selects the nearest first-offer
slot on the common grid. The second schedule moves that slot 24 CP0
Count later, half the serial period, with the same tagged words,
addresses, and timing instructions. Both schedules record the guarded
DPC origin, the realized Count halves, and the RI and stopped-VI state
outside the timed path.

Separate visits read SI_STATUS, raw MI.SI, the first tagged RD64B
destination word, or the ordinary PIF word through dependent use.
The same and neighboring PIF words take the same fixed LW path
in the DMA and quiet cohorts. The trace retains the actual opening
and dependent return, plus the full guarded data after drain. Count
increments at half PClock. An uncached SW can close at the CPU
while the request is still buffered. A CPU LW that blocks must
finish before the next instruction can issue.
[VR4300 User’s Manual, §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf) ·
[Nintendo 64 Programming Manual, Ch. 8, SI](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=102)

A clear SI error latch keeps the original interlock at its guarded
early and settled store cuts. The wide DMA-first store sweep
requires an already-set latch at entry. The ROM checks the same
error state, unchanged lock and control bytes, and full PIF
restoration afterward. Independent later PIF reads and the
settled packet distinguish a store that leaves a retained tag.
With no retained tag, WR64B leaves an alternate explanation
because its upload can overwrite the same ordinary word.
The posted-store-first path keeps the original bus interlock.

Parameters 1 and 2 run reciprocal full schedules. Parameter zero
uses the compact controls and is also the Default row.
[Console qualification](qualification/si.md#ptr1-pif-endpoint-release-at-si-turnaround)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ptr1.z64 4052 1
python3 -B tools/check_si_pif_turnaround.py --check mailbox.bin
```

### Posted PIF data-read return aperture

Use `RUN 559 00000014` followed by `RAW 559` for version 5 of the
`SIPR` packet. The same warmed load and store-relative brackets used in
version 1 sample the written word and its guard at +1536, +1792, +2048,
+2304 and +4096 Count. Each offset has a same-address idle control. The
two visits reverse the complete order and each has a separate write-only
sample with the original polling loop. The scope reports the realized
issue and return offsets, accepted SI_STATUS, raw MI.SI and SI_STATUS around
the load, and completion and ACK brackets. The ROM checks the read data,
full packet guards and quiescence after the ACK. On NTSC, all data-read
closes must share the 48-Count residue of the first idle control in that
dispatch. At the +1536 opening, both posted arms must see SI idle and raw
MI.SI pending before the LW. The return must take at least 192 Count more
than the same-address idle control in the same visit. The qualification
retains the absolute timing across different upload histories.

```sh
python3 tools/scope_mailbox.py select accu64.z64 pif-return.z64 559 00000014
python3 tools/check_si_posted_read.py scope.bin --reference cold-b.bin --json decoded.json
```

Version 1 provides the original timing grade, and version 2 retains the
one-shot write-edge and WR64B upload-history comparisons.
[Console qualification](qualification/si.md#posted-pif-data-read-return-aperture)

### PIF store completion and read eligibility

`RUN 559 0000002c` selects PWC1. Each visit uploads a command-free
packet and waits 8192 Count before a warmed direct load of the guard
word. The dependent-use close supplies the PIF clock reference as in
SIR1. The ordinary data store goes to the preceding word. The three
histories issue the store 8256 Count after the reference (quiet),
288 Count after it (recent read), or 7296 Count after it with a
second command-free upload at +4032 (recent upload). The upload IRQ
is acknowledged before the ordinary store. All three store ages
differ by whole 48-Count periods.

The write-only arm sweeps all 96 CPU clocks in the period. It
brackets SI busy clear and the raw MI.SI rise separately without
accessing PIF RAM after the store until both have been seen.
Separate visits issue one dependent LW at +1024, +1792, +1920,
+2048, +2112, or +4096 Count from the store's opening triplet.
These cuts use both Count halves at four phases in the period.
The second traversal reverses the matrix. Stack traffic, code
warming, packet stores, and the tag and guard readbacks stay
outside the store-to-read interval.

The ROM checks the realized half-Count openings, the
predecessor-relative read-close cadence, and the early and settled
returns. It scores write-completion brackets and the longer
completion after a recent read in the first 48 CPU clocks of the
issue-period sweep. The later write phases and intermediate read
returns retain their additional periods for diagnosis. The write
and read witnesses expose separate CPU-visible events.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4, uncached accesses](https://hack64.net/docs/VR43XX.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-clock.z64 559 0000002c
python3 -B tools/check_si_store_clock.py --check mailbox.bin
```

[Console qualification](qualification/si.md#pif-store-clock-qualification)

### PIF read-to-write terminal crossover

The NTSC #559 Default row also checks when a preceding PIF read
stops setting the completion time of the next write. Default
runs the +144, +480, +528, +576 and +8,400 Count nominal cuts
for both widths and phases in both orders. The half-period phase
includes the realized +504 and +552 Count crossover offers.
Parameter `0x38` runs the
full crossover matrix in isolation and exports `PXR1`.
Each visit seeds all 16 PIF RAM words from a command-free
upload. A data-word store and WR64B publish the same new word
with the same guard and remaining payload. Each visit checks
the full packet, its separate SI busy and raw MI.SI brackets,
and IRQ acknowledgement. The experiment restores and verifies
the original idle packet before releasing SI.

The prefilled sampler observes a rising RI BANK edge in the
forward order and a falling edge in the reverse. Refresh stays
enabled, and the RI reads leave idle clocks for refresh service.
The final dependent guard LW supplies the serial phase
for the exact half-Count gate. The span from the closing BANK tap
to the first guard reference tap includes three posted stamp SWs
and the dependent PIF LW. Explicit PXR1 and Default require at
least 960 Count for that span, in addition to the 4,096-Count
setup ceiling. The offer stamps span +144 to +624 Count in
48-Count steps and include the +8,400 Count settled control.
Each runs at two phases a half-period apart. The reverse order
shifts opening by one CPU clock and starts polling 28 CPU clocks
later than the forward path. The first status read witnesses BUSY.
The worker then leaves the register bus idle and resumes polling at
+640 Count for direct writes and +1,900 Count for WR64B, relative to
the offer. Both starts precede the earliest graded completion window.
The packet retains three Count taps
at the guard reference, offer, and store close, plus the
last-negative and first-positive reads for each terminal edge.
The store slot follows the opening triplet's first tap by seven
CPU clocks in both arms.
CPU interrupts stay disabled, VI is stopped after an empty field,
and the offer-to-terminal path uses only registers and MMIO.

The ROM checks the absolute bracket around the later of the
guard-relative plateau and the phase-specific settled duration
from the offer. One serial period of service uncertainty is
allowed on each side of that center, with one additional late
period for WR64B commands and the forward half-period direct
cut at +552 Count. At that cut, independent original-console
captures put the IRQ edge between +1,499 and +1,535 Count from
the PIF reply, with the usual offer and first busy sample. The polling aperture
must fit within 48 Count and intersect the service window.
Both earliest edges must be at least four serial periods slower
for the word or three periods slower for WR64B. Each compares
with its same-width settled control in the same visit and phase.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-crossover.z64 559 0x38
```

#### Interrupt phase and recovery

A quiet command byte leaves the PIF running its background program.
A guard return fixes the phase of a 96-CPU-clock word time (48 Count).
It does **not** identify the next interruptible word. The earlier
[SIR1 sweep](#direct-pif-read-recovery-edge-sweep), PWC1 and PUR1
measure the serial period and directional recovery. Here a train
of guard reads also resolves progress through the background program.

The timing model follows the
[annotated interrupt handler and NTSC loop](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/69dfe40baeb806271e55a3bb69733ce08b1390c3/pif.sm5.asm#L356-L548)
and its [I/O delays](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/69dfe40baeb806271e55a3bb69733ce08b1390c3/pif.sm5.asm#L304-L354).
The related [Sharp SM5K3/4/5 data sheet, pp. 17, 23–24](https://ultra64.ca/files/other/CIC/n64_cic3.pdf#page=17)
describes interrupt masking, return and skip instructions. The specific
admission rules below are inferences from NTSC hardware. The PIF PC is
not visible to the VR4300.

* A sufficiently early dependent LW closes 30 word times plus one
  background advance after the preceding LW. Normally the advance
  is one. A skipped word, a continuation byte or the word just after
  an executed LAX can defer entry. Repeated immediate reads expose
  the eligible positions. Encode 31, 32 and 33 periods as `0`, `01`
  and `011` respectively, oldest first. A zero denotes the previous
  eligible word. The current guard is the next eligible word.
* Two successive blocked words arise at the skipped two-byte jump
  after the reset test, or at the I/O test following LAX when that
  test skips the next word. Other skips can depend on the path.
  This model assumes ordinary post-boot execution with no reset,
  challenge, parser or Joybus work in the aperture.
* For PXR1's nominal ages in Count, let `k = max(1, age/48 - 9 + m)`,
  where `m` is one only for WR64B at phase 48 or 49 CPU clocks.
  Starting k words after the guard, advance d more positions to
  the next eligible word. The BUSY-clear and MI.SI brackets must
  both cover `48 × (27.5 + k + d + 30 × dma)` Count from the
  guard, allowing two Count for endpoint displacement. These are
  CPU observations. The common half-period point inside the
  apertures does not establish simultaneous electrical edges.
* The first immediate guard read after that write closes a further
  `48 × (36.5 + e)` Count after the notional half-period write edge,
  where e is the advance to the next eligible position, starting at
  one. A prompt first read therefore takes 1,800 Count.
  Subsequent closes add `48 × (30 + e)`. At each step e is
  recomputed. A delay can
  migrate from the write to the next read with no change in the
  total. Measuring just the combined interval misses that effect.

PXR1 v3 starts the train after the same RI BANK edge. The original
960–4,096 Count setup check applies to the **first** dependent
read. Its closing Count is stored separately. Every following
interval must land within two Count of 31, 32 or 33 periods. A
short sequence selects a guard from which d cannot exceed one.
The ROM offers the write once, at the original CPU gate, and
retains all the earlier absolute and signed checks.

| k | Prompt intervals since a deferred read | Or uninterrupted prompt intervals |
|---|---:|---:|
| 1, 2, 5 | 0 | 11 |
| 3 | 2 | 11 |
| 4 | 1 | 11 |
| 166 | 3 | 37 |
| 167 | 2 | 37 |

The early +480 Count WR64B cut in both traversals requires the
first guard after a witnessed deferred read. A cold Default run
observed a two-period delay after eleven consecutive prompt replies
with the same opening, BANK-to-guard span and first BUSY witness as a
passing visit. The recent-deferral requirement preserves the original
offer and terminal limits. Its search uses the existing 128-read budget.

The [path tests](../tests/test_si_pif_admission.py) check both
double blocks backwards over all possible predecessors, including
arbitrary repetitions and independent optional skips. They also
bound forward acquisition. For example, k=3 can reach a double
block only with 0, 1 or 8 prompt intervals after the last deferral.
The sampler can stop at 2 or 11. No skipped write, retry, observed
frequency or particular distribution is required.

#### Targeted PIF interrupt admission

NTSC #559 parameter `0x100` (PXS1) deliberately targets the late
paths. The identical copied worker warms the prefix and the timed
body. The store and poll remain at `8020f1cc` and `8020f260`.
It recognizes either 28-word history before each chosen position.
The 12,288-read limit covers a whole loop plus the history even at
six calls of sixteen 97-word blocks and fifteen I/O exchanges.
A missing trigger fails setup. Waiting for these specific positions
takes several seconds for the complete matrix, so it is explicit.

Count positions 75–78 from the first blocked word of the last
exchange. Position 79 is the first skipped jump byte. Each line
below uses both widths, then the reverse traversal shifts the
opening by one CPU clock and the polling start by 28 clocks.
Each predicted pair gives d for the write and e−1 for the next
read, in periods. The ROM also checks the next 16 cumulative
return times against the selected path.

| Direct / WR64B opening, Count | k | Guard positions | Predicted extra periods |
|---|---:|---|---|
| 600 / 552 | 3 | 75, 76, 77 | 0/2, 2/0, 1/0 |
| 552 / 504 | 2 | 76, 77, 78 | 0/2, 2/0, 1/0 |
| 408 / 168 | 1 | 76, 77, 78 | 0/0, 0/2, 2/0 |

The remaining 16 visits alternate positions 63 and 64 within an
exchange and use WR64B at +8,424 Count (k=167). For WR64B in
both PXR1 and PXS1, the guard search projects the offer from the
BANK bracket at 17,875 sixths of a Count per opportunity. It
selects a guard at least 192 Count from the projected refresh at
the store. The ROM checks the realized store and allows 32 Count
for bracket and phase uncertainty. PXR1 can search up to 2,048
guard reads to find both conditions before making its first offer.
PXS1 DMA may take an adjacent guard with the corresponding
changed dwell when the primary guard would put the upload near
refresh. The alternate projects the same candidate PIF word.
Its distance to the terminal and every recovery close is
measured from the actual guard. The RAW fields retain the
nominal treatment and the actual signature and Count opening.
Position 63 gives a prompt
write in this aperture. At position 64,
`64 + 167 = 3 × 77`. If
three further exchanges execute, the write lands on the inhibited
test and slips one or two periods. Otherwise it arrives on a
different, eligible path. The ROM retains only paths consistent
with **all** observations in order. Each traversal checks four
pairs. No branch outcome is required to occur.

Both v3 profiles retain the 14-word header and first 33 words of
each v2 row. The 220-byte row adds the two selector values, first
guard Count, number of intervals, low 32 history bits (newest in
bit zero), and 17 recovery Counts (PXS1). An off-grid acquisition
stops before the offer and saves the prior tap in recovery[0] and
the offending triplet in the reference. The [decoder](../tools/check_si_pif_admission.py)
also identifies delays in complete v2 traces while preserving their
original guest flags.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-admission.z64 559 0x100
python3 -B tools/check_si_pif_admission.py mailbox.bin --check
```

[Console qualification](qualification/si.md#pif-read-to-write-terminal-crossover)

#### First variable PIF interrupt offer

NTSC #559 selectors `0x1d8` and `0x1dc` run PXV1 with opposite
starting orders. Each cold scope covers both traversals, both store
widths, and the terminal histories at positions 76 and 75. It uses
the warmed PXS1 worker, the same quiet direct SW and WR64B packets,
and the same BANK guard for the upload. The packet control byte is
zero. The dependent guard LW and its Count triplet establish the
serial phase. Both terminal status brackets and the 17 dependent
recovery closes are retained with the measured offer and guard.

Position 79 starts the header and is the first blocked byte. The
existing PXS1 cuts from guard 76 at k=2 and k=3 reach eligible
position 78 and blocked position 79. PXV1 targets positions 158,
159 and 160, or header offsets 79, 80 and 81. These are k=82, 83
and 84 from guard 76. Using guard 75 adds one word to k and
preserves the targeted position.

| k from guard 76 | Direct / WR64B offer age, Count | Store excess, words | First LW excess, words |
| --- | --- | --- | --- |
| 82 | 4392 / 4344 | 0 | 0 or 1 |
| 83 | 4440 / 4392 | 0 or 1 | 0 |
| 84 | 4488 / 4440 | 0 | 0 |

The 34-word direct and 64-word WR64B occupancies advance background
execution by one admitted word. Each immediate dependent read takes
30 words of service, with additional time for the next eligible
background word. The guest tests the BUSY and MI.SI brackets and
every cumulative close against the same continuation. The variable
words later in the first block contribute possible paths to the
recovery verdict. Any complete admissible path passes.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pxv1.z64 559 1d8
python3 -B tools/check_si_pif_admission.py mailbox.bin --check
```

[Original-console qualification](qualification/si.md#pxv1-first-variable-pif-interrupt-offer)

### Direct PIF store after a completed upload

On NTSC, #559 parameters `0x44` and `0x48` start the upload-to-store
sweep in reciprocal orders. A settled guard LW and its dependent use
anchor PWC1's 48-Count serial cadence and identify the Count half.
The warmed worker offers a command-free WR64B 4,032 Count after
that reference. It brackets SI busy clear and raw MI.SI rise, then
acknowledges the upload and verifies that both interrupt indicators
are clear. It aligns the next offer to the first reachable instance
of phase 0 or 24, with an additional dwell of 0 through 960 Count
in 96-Count steps or 4,128 Count for the settled control. The report
retains the realized age bracket from both upload witnesses to the
direct SW.

The settled arm takes a BANK bracket before the guard read. Its
parked NTSC line cadence places the direct SW after the fourth
projected refresh opportunity, with time for retirement before the
next one. The fixture checks the realized opening against that
bracket. PUC1 version 2 retains the BANK timestamps and raw RI word.

Five independent visits at each setting cover a write-only poll,
a dependent LW at +1536 or +1792 Count after the opening stamp, and
a no-store control for each LW. The annulled SW control retains the
offer and load schedule.
The read visits execute no SI or PIF access between the store slot
and their fixed target LW. The worker keeps stamps in registers and
warms its fixed trace lines before taking the serial reference.
The ROM checks both busy bits, the IRQ rise and clear, the late
quiescent state, the dependent value, and all 16 payload and guard
words. The worker also verifies that the inherited sticky SI error
bit stays unchanged. The original packet, SI mask and quiet video
state are restored before returning to the suite.

The ROM scores the three CPU clocks through the store slot and the
read-close cadence. In the early interior, with the whole offer
age at most twelve serial periods after upload completion, the
write-only idle and IRQ brackets must overlap 33–37 periods from
upload completion. The dependent close must overlap 70–76 periods
from that same completion, for either read opening. From twenty
periods onward the write brackets use a 16–20-period window measured
from the SW, and the dependent read bands are tied to the SW and
their own phase. The transition between the two interiors remains
available in the raw packet. The shortest and settled controls also
grade the excess write time and the read delay against the
same-phase controls. The settled +1536 visit still scores a delay,
and the +1792 visit scores agreement within two periods.

The #559 Default row runs the earliest and settled cases at both
phases using the same worker and grade. The compact run temporarily
uses the parked 4095 H_SYNC and matching LEAP. The settled SW clears
the third projected BANK opportunity. Its dependent read must close
at least 128 Count before the next opportunity, including the BANK
bracket, and the original video programming is restored before the
remaining #559 checks. The SOW1 RAW packet remains available, and
the text diagnostics report the PUC1 opening,
Count half, upload and store edges, and read close.
[Nintendo SI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305)

```sh
python3 tools/scope_mailbox.py select accu64.z64 pif-upload-store.z64 559 00000044
python3 tools/check_si_upload_store.py --check mailbox.bin
```

### Settled idle PIF read across two blocked words

#559 selectors `0x1d0` and `0x1d4` run the PUI1 crossover in reciprocal
order. They select PXS1 guard histories at exchange positions 44, 45
and 46 and at terminal position 76. Each visit uses the same PUC1 WR64B,
annulled store and +1792 dependent LW. The two treatments park the VI
with H_SYNC 3093 or 4095. A BANK sample after the last recovery read
independently marks whether the measured read crossed an opportunity
or cleared it. The raw packet preserves incomplete acquisitions and
unresolved BANK apertures.

The upload's independent BUSY and MI.SI brackets resolve its admission
delay. PUI1 retains all three Count taps on the dependent read and each
of 17 consecutive guard closes. The decoder accounts for the 30 guard
and 64 WR64B foreground words and checks the observed stalls against
local PXS1 exchange and return paths. A deferred word advances the
background history. Comparisons use the same history, realized ages,
Count half and overlapping upload-ready brackets. The path comparison
is diagnostic. The guest checks the bracket, 48-Count cadence and data
in each completed visit without requiring a particular branch.

The final compact PUC1 visit keeps the parked 4095 setup and the same
LW. Compact starts guard acquisition 128 Count earlier than the full
PUC1 selectors. This leaves room inside the existing BANK opening
bracket when both the guard read and the upload are deferred.
The read grade subtracts a two-word admission delay from the existing 23-word
service bound only at the witnessed settled phase-24 openings, with
both matching WR64B terminal brackets and all 17 guard closes and
values present. The original BANK clearance, minimum latency and
same-phase contrasts still use their existing checks. `PUCREC` records
the terminal evidence and whether the correction applied.

The compact settled phase-0 direct SW has a separate recovery visit
after the original BUSY and MI.SI polls. Its two terminal brackets
must agree with PST1's 27.5-word service and the first guard close,
followed by the complete guard train, before the ROM accounts for two
blocked words. The scored SW brackets keep their original 16–20-word
range. `PUCSWREC` records this disposition and `PUCGUARD` retains each
triplet and value from the SW and LW trains.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-idle.z64 559 0x1d0
python3 -B tools/check_si_pif_idle_admission.py --raw mailbox.bin
```

[Console qualification](qualification/si.md#pui1-settled-idle-read-admission)

### PST1 settled PIF store admission

NTSC #559 parameters `0x198` and `0x19c` run the PST1
visits in opposite orders. The staged packet ends before the
first Joybus channel, and the measured upload writes it with
the control byte clear. Each operation uses a cached, warmed
worker. A PXS1 history identifies one of four successive guards
at the end of the last exchange, positions 75–78. The Count
triplet at the dependent guard return fixes the serial phase.
The gate shifts one whole word for each change in guard position,
keeping the planned PIF offer position fixed. The reciprocal
order shifts the first opening by one CPU clock.

The isolated SW and isolated WR64B each target positions 78,
79 and 80. Position 78 accepts the request. Positions 79 and
80 defer it to position 81 by two and one words, respectively.
The upload's direct-store successors include PUC1's settled
dwell at phase 0 and phase 24. Additional phase-0 controls
step the settled SW through positions 151, 152 and 153, with
the same three upload treatments. Position 152 is blocked
and advances admission by one word. Each chained store remains
at least 4,000 Count past the two upload completion witnesses.

The timed worker brackets two independently observed BANK changes before
the history search. With scanout parked, it programs H_SYNC
2335 and checks the resulting period of about 2,249 Count.
The raw brackets distinguish the ordinal when polling misses a flip.
Consecutive guard positions shift the absolute offer by 1,440
Count while preserving its PIF word. The first three guards
leave a largest nominal BANK-phase gap of about 810 Count.
The chained store uses a 920-Count acquisition window within
which the preceding upload also clears the refresh margin.
The direct-only control keeps the
same history and stamps and has no timed RDRAM transfer. The
worker reads only the SI status and raw MI witnesses between
the settled SW and completion. It then takes four consecutive
dependent guard closes before ACK. It retains both Count
halves and the separate upload, upload ACK, direct SW, terminal
and final ACK stamps. Payload, sticky error and interrupt
ownership are checked with the existing #559 rules.

After WR64B, the store prediction removes 64 occupied serial
words from the elapsed time and advances the same background
path to the first eligible word. The 64-word occupation follows
from the PXS1 upload terminal and immediate dependent guard
close relative to an ordinary direct read. A path is admissible
only if it accounts for both completion brackets of each
operation and all four recovery closes in order. The ROM
retains the admissible paths and reports an acquisition miss
separately from a measured timing disagreement.

The compact PUC1 grade retains its existing range. Its
`PUCLATEFAIL` text record identifies the failed settled row,
the failing witness bits (idle in bit zero, IRQ in bit one),
upload and SW stamps with Count halves, and both exact
SW-relative brackets. The existing SOW1 RAW packet format is
unchanged.

See the [original-console results](qualification/si.md#pst1-settled-pif-store-admission).
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Nintendo SI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

### Successors to a quiet WR64B

`RUN 559 00000158` selects PUS1 on NTSC. A settled quiet PIF
guard supplies the serial phase, as in PUC1. The first WR64B uploads a
guarded FE-only packet with command byte zero. Both successors ACK
that transfer, stage the same second RDRAM address, and issue at the
same store PC. WR64B uploads the second guarded packet. The reference
SW makes the identical change to one inert PIF word.

Each reciprocal visit runs the first reachable offer after ACK and
address setup, 16 and 17 serial words from the projected first
half-period, and a 4,128 Count settled control. The two middle cuts
straddle the proposed 16.5-word recovery floor. The quiet guard and
earliest joint terminal bracket select the projected half-period
for scheduling. The raw upper bracket, Count halves and guarded
DPC origin retain the actual phase and its uncertainty.

The copied worker records both offers, post-SYNC returns,
independent BUSY and raw MI.SI brackets, and both ACKs. Three
dependent PIF loads follow the second terminal observation.
The ROM checks their returned words, the final PIF packet and both
source buffers, including the untouched guards.
It checks the dependent-read recovery bounds and requires both early
terminal brackets to be at least eight serial words later from offer
than the corresponding settled brackets in each traversal.
The measured terminal intervals leave the internal acceptance
clock open. [VR4300 User's Manual §§4.6.5, 4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 upload-successor.z64 559 158
python3 -B tools/check_si_upload_successor.py --check upload-successor.bin
```

### Direct PIF load after a command-free write

**#559 PUR1** at `0xe0` compares a fresh WR64B upload, a direct
PIF SW, and a rested read. Each visit starts from a packet with
byte 0 set to `0xfe` and a zero command byte. Either write puts
the same value into PIF word 1, which is already present in the
rested arm. The final LW and its dependent OR use one warmed
instruction path and address in all three arms.

A quiet PIF reply anchors the 96-CPU-clock phase. Separate Count
brackets record the write offer, idle and MI.SI completion, ACK,
and the load opening and reply. The write arms start the requested
dwell from the later completion upper tap. The opening gate
allows time to drain and acknowledge the write, then selects the
requested phase. The packet retains the actual opening age from
the completion bracket and the guarded DPC origin.

The scope visits the first reachable opening after ACK, nominal
14–19-period dwells, and a 192-period rested control. Each dwell
crosses opening phases 0–5 and 48–49 in both visit directions.
The ROM checks exact openings, both Count halves, packet words,
SI state and ACK. For every load it checks the direct-read floor
and the close phase with three clocks of witness uncertainty. A
load after a write also needs 16.5 periods of recovery plus the
read floor, measured from the earliest possible write completion.
Whole-period delays stay in the raw packet.
[PIF read and command-free write return paths](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/main/pif.sm5.asm#L402-L470)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 upload-to-lw.z64 559 0xe0
python3 -B tools/check_si_upload_read.py --check mailbox.bin
```

[Console qualification](qualification/si.md#pur1-command-free-write-to-read-recovery)

### Empty-list parser delay on the first RD64B

**#559 PRD1** at `0xe4` runs 48 visits on NTSC. The full scope at
`0xe8` runs 72. Each visit uploads a fresh, aligned packet and
ends at its first RD64B or at the dependent direct LW used for the
CPU control. Byte 63 selects command 0 or 1. In the command-1
packets, FE follows 0, 1, 7, 8, 9, 15 or 16 FF bytes before the
parser reaches a device command. The full scope adds 23, 24 and
25 bytes, a 24-byte command-0 control, and two eight-byte packets
that put a single 00 channel skip at position 6 or 7.

The enabled RI BANK edge records refresh history. After 8,192
idle Count ticks, a quiet dependent load of PIF word 14 anchors
the 96-CPU-clock PIF phase. The copied, warmed sampler issues
WR64B 96 Count after that reference. The read offers follow the
WR offer by 2,880 or 27,648 Count. The zero- and eight-byte
packets also use 7,200/7,392 and 11,760/11,952 Count around the
expected transition. Count triplets check the realized half-clock
phase for each offer. SI busy-clear, raw MI.SI and ACK are recorded
separately for each DMA. The CPU control uses separate visits.

The ROM checks both transfer states, both ACKs, the RD64B cursor,
the resident PIF bytes, the received data and the source and
destination guards. The fixture restores the original idle PIF
packet. First destination visibility would require an independent
memory observer. PRD1 verifies destination data after completion.

The timing model uses a 48-Count serial period. The command-1
FE-only parser adds 79 periods over command 0. An FF advances the
parser by 11 periods and each eighth byte adds a further seven.
The read waits for its offer and the ready slot, then takes its
own service time. The ROM gives both sampling boundaries a full
period of margin on the lower edge. It retains extra whole periods
and the skip-path differences as observations. The Default row
and the SIR1 repeated RD64B scopes use their existing paths.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 parser-rd64.z64 559 0xe8
python3 -B tools/check_si_parser_rd64.py --check mailbox.bin
```

### Idle RD64B with two parser histories

**#4199 JID1** compares identical final PIF RAM images after two
different parser histories. Each visit uploads a command-1 image,
waits for it to settle and verifies the cleared control byte. The
command-1 image is either an immediate terminator or the final image.
A second, command-0 upload sets the exact same final bytes in both
arms. The layered controls use an immediate terminator, five zero
channel skips followed by FF, and the same skips with FF interleaved.
The packet grammar excludes Joybus device transactions.

A dependent read of quiet PIF word 14 anchors the 96-CPU-clock serial
period. A guarded DPC origin and opening triplet check the CPU phase
before that read. The fixed sampler offers RD64B at eleven periods
plus a selected phase after the reference. The first completion poll
starts 144 periods after the reference for every offer phase. The
sampler brackets BUSY clear and raw MI.SI separately, then gates a
dependent LW at a fixed phase after both positive samples. The packet
retains the raw Count taps,
both control-byte readbacks, the DMA cursor and all downloaded words.
Source and destination guards, SI state and restoration of the idle
PIF RAM also contribute to the ROM verdict.
The setup records the inherited SI DMA-error bit and requires it to
survive both uploads, the measured read, the ACK and packet restore.

The grade uses the idle retirement slots conditioned on the offer's
phase. It allows the guard's sampling aperture around the observed
phase transition and up to two unavailable background slots. Each
completion bracket must support a common serial slot. The BUSY
aperture extends into the following serial word. The following LW
must return on the serial grid after both the absolute recovery
floor and the minimum RDS1 interval from the candidate slot.
Both parser histories fit the same idle windows on the console.
Those bounds distinguish additional parser service from the observed
background variation. The trace retains the exact phase-conditioned
samples and raw edge intervals for both histories.

Default runs four phases in both directions. Parameters 1 and 2 run
all 96 CPU clocks in forward and reverse order respectively.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 idle-descriptors.z64 4199 1
python3 -B tools/check_joybus_idle_descriptors.py mailbox.bin --check
```

### Settled first RD64B offer and polling phase

**#559 PRF1** at `0xec` runs 208 visits concentrated around the
transition and the half- and full-period boundaries. The full
`0xf0` case runs 824 visits and covers every CPU clock in a
96-clock PIF period. Both use fresh FE-terminated uploads at zero
padding with command 0 and command 1. Every visit offers its
first RD64B after the upload. The same ascending schedule and its
reverse cover both commands and observation offsets.

The sampler shares PRD1's enabled RI BANK reference, quiet
word-14 reply, addresses, WR64B gate and ACK checks. A half-rate
Count triplet anchors the RD64B offer 27,648 Count from WR64B
plus the selected offset from 0 to 95 CPU clocks. The sampler
starts the first RD64B poll 160 or 198 CPU clocks from the first
offer tap. Selected phases add a 179-clock start. Both the offer
and poll instructions have fixed PCs across the sweep. The trace
includes three taps before the first poll and the first poll's
Count tap. The 13 clocks from the first witness tap to the poll's
first tap are fixed in the warmed instruction path.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks the realized offer and sampling phases, both SI
and MI states, both ACKs, the DMA cursor, the packet and guards,
and restoration of the saved PIF bytes. It reports the busy-clear
and raw MI.SI brackets separately. The decoder expresses each
bracket relative to both the quiet reply and the offer, including
the possible Count halves at each endpoint. Data is checked after
the transfer completes.

The slot grade intersects the two guard-relative brackets after
allowing each latch up to three CPU clocks of publication delay.
A separate three-clock allowance moves the shared word-14 reference.
The intersection must admit the same multiple of 96 clocks for both
witnesses. The earliest eligible slot is 717 through phase 56 and
718 from phase 57 onward. This leaves three clocks around the warm
crossover at phase 54. Later whole slots pass without a frequency
check or an additional upper-slot limit. PRF1 version 2 records the
first eligible slot and flags visits with no common eligible slot.
[Reference skew qualification](qualification/si.md#pif-store-clock-qualification)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-phase.z64 559 0xf0
python3 -B tools/check_si_parser_phase.py --check mailbox.bin
```

[Console qualification](qualification/si.md#prf1-joint-serial-response-slot-grade)

### First RD64B boundary against the SI and DPC clocks

The PRF1 `0xf4` scope covers offer phases 49–56 with both
zero-padding commands and the 160, 179 and 198-clock first-poll
offsets. The reciprocal schedule has six groups of 16 exchanges.
Every exchange uses the same PRF1 scratch sampler, addresses,
enabled RI BANK window, word-14 guard, transfer edges and ACKs.
The joint-slot grade also applies to the compact alignment scope.

Before each group, the shared DPC sampler establishes a Count
origin. A separate copied worker measures one quiet SI_STATUS
load at each of the three CPU-clock residues relative to that
origin. Each load has the same PC and an immediate dependent
OR. The ROM checks the realized opening and the two 24-clock
returns and one 25-clock return. The 25-clock load identifies
the local SI residue. Both witnesses run before preparation and
warming of the transfer sampler.
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The capture retains the witness triplets, DPC origin, guard
triplet and relative WR64B and RD64B stamps. The decoder uses
elapsed Count and each triplet's half to label the guard and CPU
offer against the quiet SI witness, including across Count rollover.
The labels describe CPU clocks relative to a physical bridge
response. SI's internal acceptance edge is outside the observation
window. The comparison keeps later response slots separate.
Any qualified bridge residue can pass.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-bridge.z64 559 0xf4
python3 -B tools/check_si_parser_phase.py --check mailbox.bin
```

[Console qualification](qualification/si.md#prf1-independent-si-and-dpc-phase)

### First destination word and RD64B retirement

**#559 PFD1** at `0xf8` runs 384 settled exchanges at offer phase 72,
away from the PRF1 phase boundary. The original NTSC console runs
with scanout stopped after an empty field. Each visit uploads the
same FE-only command-1 packet to the same source and destination
addresses. FE ends the list before channel zero. A DPC Count
origin gates the opening of the dependent PIF word-14 guard read.
The guard return and the Count halves place WR64B and the first
RD64B using the same relative clocks as PRF1.

Each round pairs three paths under enabled and paused refresh. One
reads the first guarded destination word uncached. One reads an
untouched word in the same RDRAM row. The third waits in registers
through the early window. Consecutive rounds reverse the order.
The word's initial sentinel and uploaded payload identify a data
transition independently of the SI cursor. The worker retains the
last sentinel and first payload load brackets in the same visit.
The dependent use precedes the closing Count tap.
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The shared SI_STATUS and MI.SI loop starts 12,800 CPU clocks after
the RD64B offer tap in the matched window. A late first-word
observation moves that visit's terminal poll past its last load.
Each bracket retains the last negative read and first positive
read. RI BANK is bracketed before the worker and sampled again
after it returns. The refresh helper restores automatic refresh
outside the loops. The worker keeps the timed code and trace in
fixed scratch and uses registers between observations.

The ROM checks the guard and offer phases, refresh state, first
destination word and its ordering before the terminal witnesses.
It also checks the neighbor sentinel, both ACKs, the complete
payload, the destination guards and restored PIF bytes. The timing
of later slots and the split between time to first data and time
from first data to terminal publication are observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-first-data.z64 559 0xf8
python3 -B tools/check_si_rd64_first_data.py --check mailbox.bin
```

### Steered first RD64B admission and recovery

**#559 RDS1** at `0x104` uploads an FE-only command-0 packet and
settles the transport before reading PIF word 14. The PXS1
history at position 76 identifies a guard three words before
the two blocked positions. The packet retains the last 32
guard-close taps, the history code, and the final Count triplet.
An independent DPC/quiet SI_STATUS witness labels the shared
Count epoch. The same pre-RD64B tap phase is used in both orders.
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The five offers are 9 through 13 whole words plus 72 CPU clocks
after the final guard tap. Phase 72 stays beyond the PRF1
transition even with guard skew. The earliest eligible dispatch
candidate advances one word per offer, starting one word after
the guard. History determines the extra admission delays of
0, 0, 2, 1 and 0 words. The ROM requires BUSY clear and raw
MI.SI to bracket the same resulting slot, 148 words plus the
advance from the guard to admission. The ordinary unsteered
control checks the minimum slot and permits later full slots.

Paired visits use an uncached dependent load to bracket the
first destination change, or start directly at the same terminal
poll. The two-word case must place the first destination change
after the prompt arm's first-data bracket at the same SI residue.
The one-word data displacement and exact onset remain observations.
Five consecutive dependent PIF reads precede ACK. The steered
recovery grade follows the next eligible background position for
every read. The first close uses a 200-word base from the guard
plus the background advance, and subsequent closes add 30 words
plus their own advance. Unsteered recovery stays observational.

Each visit starts from the shared refresh sweep procedure.
Automatic refresh stays enabled throughout history acquisition.
The final guard can fall anywhere in a horizontal period. Disabling
refresh immediately can coincide with a BANK transition and stall
the console even when the RD64B is omitted.

Selectors `0x104`, `0x108` and `0x14c` use the collision sweep's
six-edge BANK calibration and take a fresh edge before each search.
The legacy and aperture workers project the phase of guard +70 Count
and place the RI read-modify-write in the 164–868 Count interior.
The posted worker projects guard +62 Count and uses the 158–854
Count interior. Each waits for the next interior if necessary.
Only the refresh pause moves. The offer stays relative to the PIF guard. The ROM checks
that the disable stamp clears the preceding and following projected
edges by at least 94 and 40 Count respectively, with at least 94
Count left to the offer. It checks the RI echo, verifies the period
against a post-visit edge and makes no RI reads during the exchange.

After recovery and ACK, or on a bounded exit from the pause,
the worker restores its saved registers, enables refresh and waits in
registers for 512 BANK changes plus a two-microsecond drain. RDS1
versions 11, 12 and 13 respectively include the calibration, both
edge brackets, period bounds and upload ACK in the version 8 layout.
The legacy and aperture workers keep their saved return frame in
prewarmed scratch. The decoder also accepts archived formats.

The long targeted search requires explicit selection. The
unsteered control uses the existing PFD1 observation approach.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-steered.z64 559 0x104
python3 -B tools/check_si_rd64_steered.py --check mailbox.bin
```

#### Steered RD64B successor offers

`RUN 559 00000154` selects the RDS1 version-14 successor comparison.
The first FE-only upload, position-76 guard, phase-72 offer and terminal
sampler come from RDS1. The first offer uses either the prompt +432 Count
opening or the two-word deferred +528 Count opening. The quiet DPC and
SI reference, BANK projection, guard history and first retirement
brackets remain in each packet.

After observing BUSY clear and raw MI.SI, the worker acknowledges the
first request and stages a second physical RDRAM address. At one slot
it executes either a dependent PIF LW, RD64B to the guarded second
buffer, or WR64B from that same buffer with the identical FE packet.
The first and second destinations are physical `0x20ec20` and
`0x20e800` in the same 2 KiB page.
The earliest slot follows address setup. The remaining slots target
the predicted first retirement plus 32 serial words −9 Count,
32 words +9 Count, and 48 words. These three scheduled offsets
preserve DPC/SI residues relative to the visit's guard.
The fresh Count triplets record the
actual opening and return through the dependent use or SYNC
([VR4300 User's Manual §§4.6.5, 4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)).

Every DMA successor has separate raw BUSY and MI.SI brackets and an
ACK after three dependent PIF reads. The LW arm uses the same three
reads after its slot. The ROM checks the first retirement against the
acquired history, the scheduled openings, transitions, payload and
guards. The second RD64B must retire 171 words after the first
retirement at the first three cuts and 187 words after it at the long
cut. Where the actual opening and DPC/SI residues match, the three
follow-up closes must move by 140 words for RD64B or 34 for WR64B
relative to LW, with the combined uncertainty of the two visits.
The WR64B terminal brackets remain observations. Both position-76
history encodings are retained. The worker
acquires history with refresh enabled, uses the existing bounded BANK
pause and restores refresh after the exchange.

#### Steered RD64B slot boundary

Selector `0x108` uses the same RDS1 copied worker and
position-76 history. It offers RD64B at +480 and +528 Count
plus each CPU phase from 49 through 56, in both orders.
The aperture sweep polls BUSY and MI.SI without early RDRAM
loads. An additional visit at each endpoint and age captures
first data through the same uncached load as `0x104`.

At +528 Count, the earlier candidate enters two words after
the guard. The later candidate starts at the first blocked word
and advances two more before admission. Retirement is at word
150 or 153 from the guard, and the first recovery close is at
word 205 or 206. The +480 Count control retires at word 149 or
150, with first recovery at word 202 or 205.

The score requires one candidate to account for both terminal
brackets and all five recovery closes. It reports the miss
in CPU clocks for the closest complete path when both fail.
The packet keeps a bit for each matching path in the row and
retains the actual Count halves, guard history, independent
DPC origin and quiet SI_STATUS witness. The transition phase
and the endpoint first-data times remain observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-aperture.z64 559 0x108
python3 -B tools/check_si_rd64_steered.py --check mailbox.bin
```

#### First-beat collision sweep

**#559 RDS1** at `0x10c` through `0x134` in steps of four keeps the
FE-only upload, position-76 history, paused refresh, DPC and SI_STATUS
references, and five recovery reads. The main offer is +528 Count +72
CPU clocks from the last PIF guard. The copied worker waits for one
load-opening tap, then reads either the guarded first destination word or an
untouched word in the same RDRAM row at the same PC. A third arm
waits for the terminal poll without a load. Each selector runs
up to three openings with their paired controls, then repeats
them in reciprocal order. The last two selectors use the +432
Count prompt transfer and measure both words at six CPU/RCP
phases after its first beat. The dispatcher restores SI between
selectors so the complete sweep can run in bounded scopes.

The delayed offer sweeps +5412 through +5448 Count from the
offer tap with one-CPU-clock steps from +5421 through +5430.5
Count. Both CPU halves are recoverable from the Count triplets
before and after the dependent load. The WR64B ACK keeps the
existing MI readback and uses the settled SI_STATUS snapshot.
The trace keeps the returned word, both ACKs, SI and MI state
before the guard train, the RI BANK brackets and pause endpoints, and
the terminal and recovery witnesses. With the VI stopped, the fixture
bounds the horizontal period using progressively longer BANK baselines.
A fresh bracket before each guard train projects a quiet refresh window
from position 76. The worker pauses in that window and keeps RD64B at its
original guard-relative opening. The ROM checks the projected clearance
on both sides of the pause store and checks the projection against a
fresh bracket after refresh resumes. The packet retains both brackets
and the horizontal-period bounds in Q16 Count. The timed load, terminal
and recovery paths contain no RI reads.
The SI_STATUS probe labels the bridge
independently of the transfer. [VR4300 User's Manual §§4.6.5 and
6.3.3](https://hack64.net/docs/VR43XX.pdf)

The ROM checks the realized openings, disjoint load and terminal
windows, legal data, unchanged neighbor, both ACKs, packet and
guard integrity, and the existing RDS1 terminal and recovery
trajectories. The exact onset of CPU contention, the result of
the race, and its relation to the proposed +5436 Count grant
remain observations. A dependent CPU load measures delivery of
its own data. It bounds visibility of the SI write in that visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-collision.z64 559 0x110
python3 -B tools/check_si_rd64_steered.py --json --check mailbox.bin
```

### RD64B row primer and CPU return

NTSC #559 selectors `0x138` through `0x148` in steps of four run RDR1.
They use the RDS1 FE-only upload, the position-76 guard history and a
`+528 Count +72 CPU clocks` guard-to-offer distance. One cached DPC
origin and the three quiet SI_STATUS samples label the offer in each
visit. The worker pauses automatic refresh after a settled RI BANK
edge. The copied image and the live trace stay cache-resident through
the PIF guard, offer, CPU load and terminal poll.

At offer tap `+2048` CPU clocks, a dependent read at a common PC
accesses either a cached sham, the destination's untouched guard word,
or a clean conflicting row in the same bank at guard address
`+0x2000`. Each treatment has separate first-word and same-row guard
visits. The uncached observer uses a common PC and a fresh Count gate
at `+10842`, `+10843`, `+10844`, `+10845` or `+10850`. Those
offsets refer to the first Count tap. The LW follows seven CPU clocks
later and its dependent consumer precedes the retained close triplet.
Two additional visits pre-open a row on the other RDRAM device. One
reads it at the collision opening and one reads it 96 CPU clocks earlier,
at the same CPU/RCP residue. The terminal-only arm includes neither
primer traffic nor an observer. All visits run in both orders.
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The history window ends after at most 6,144 intervals. A visit that
reaches that limit brackets BANK and runs the same offer and observer
with a fresh ordinary guard. The capture identifies that visit and
retains the last attempted history mask. The ordinary arm checks the
terminal slot with the RDS1 unsteered rule. A verified position-76
visit checks the steered terminal slot and all five recovery closes.
Both paths check primer and guard values, realized openings, RI state,
BUSY and MI.SI, ACK, final destination and restoration. Terminal and
load timing stamps are available with their Count halves. Compare
collision data and closes only between visits with compatible history,
phases and observer addresses. The collision outcomes are observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rdr1.z64 559 0x13c
python3 -B tools/check_si_rd64_row.py --check mailbox.bin
```

#### Posted SI_DRAM_ADDR predecessor

Selector `0x14c` repeats the +528 Count terminal-only schedule at
phases 49–56 in both orders. Every visit starts with the same valid
SI_DRAM_ADDR, idle SI and the same FE-only upload. The shared copied
worker uses four equal-length instruction windows. These issue an
isolated RD64B or repeat the existing SI_DRAM_ADDR store 24, 6 or 1
CPU clocks before the RD64B store slot. The RD64B store and terminal
poll keep their original scratch PCs. The launch gate compensates
for the added runway in all four treatments.
[VR4300 User's Manual §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The independent DPC and SI_STATUS witness labels the Count epoch.
The paused-refresh packet retains the preceding guard interval, the
opening Count half, the first post-SYNC Count, the first SI_STATUS
and MI values at the terminal poll, both retirement brackets, all
five recovery closes and the packet and ACK checks. The pre-offer
taps identify the scheduled instruction slots. The post-SYNC tap
bounds CPU return through the sequence. Delivery of each write to
SI remains unresolved inside that sequence.

The copied worker reloads its saved registers after ACK, then
re-enables refresh and waits through the shared 512-edge BANK
sweep and a two-microsecond drain before returning to the caller.
The timed exchange ends before the sweep. The posted scope retains
the enable and sweep-completion stamps and checks the recovery deadlines.

The ROM uses the `0x108` legal-path grade. It requires the BUSY and
MI.SI brackets and all five closes to fit one path. The occurrence
of either path and the predecessor's effect on the switch remain
observations. The multi-visit position-76 acquisition stays on
demand. One acquisition can exceed the 200 ms Default budget.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rd64-posted.z64 559 0x14c
python3 -B tools/check_si_rd64_steered.py --check mailbox.bin
```

#### Fixed conflict guard return

Selector `0x150` keeps the +10850 CPU-clock opening tap from `0x148` and
always loads the untouched destination-row guard. A clean conflict
primer at +2048 CPU clocks precedes the cached sham for BANK 0, then
the same order runs for BANK 1. The selector repeats that four-visit
sequence with a directly bracketed transition near the historical BANK
age. Both arms use the same uncached load PC, destination address,
FE-only upload, guard phase, offer and recovery train.

The quiet DPC/SI_STATUS witness labels the CPU/RCP phase. With scanout
disabled, a measured horizontal period and a fresh rising BANK edge
project the BANK at a pause lead of 356 Count. The worker accepts a
position-76 guard only when the planned pause falls inside the
requested BANK's quiet interior. The direct pass instead brackets the
transition and aims to pause 112 Count after its upper tap. It keeps a
356-Count lead when this fits the historical BANK-age window. An edge
that arrives later shortens the pause while the RD64B offer stays fixed.
The worker confirms the live BANK and gates the pause and RD64B
independently. A visit that exhausts its
bounded history search runs the ordinary exchange after a settled
transition into the requested BANK. The ordinary visit is captured
with its own history label and is excluded from position-76 comparisons.

The capture retains the first guard close and every exact Count
interval in the pre-offer acquisition, the realized pause lead, and
the first Count tap after the RD64B store's SYNC. The primer and
dependent load retain both halves of their open and close taps
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf).
The ROM checks the fixed openings, BANK, untouched guard, upload,
retirement, recovery and final state. The close alternatives remain
observations. A matching offer and primer bracket can locate the first
observed divergence at the dependent load. The sampler does not expose
the internal RDRAM arbitration and return stages individually.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rdr-fixed.z64 559 0x150
python3 -B tools/check_si_rd64_row.py --check mailbox.bin
```

### Settled direct PIF word latency

`RUN 559 00000018` followed by `RAW 559` selects SIL1 on NTSC.
The scope snapshots all 16 PIF RAM words before and after the
matrix. It reads the current packet in place. Both SI busy bits,
SI_STATUS interrupt and raw MI.SI must be clear around each arm.
[Nintendo SI and PIF register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Two reciprocal visits cover quiet intervals of 8,192 and 32,768
Count after the preceding SI_STATUS sample. Every target uses
the same warmed LW and dependent instruction. The first,
penultimate and final PIF words each run with a register-only
predecessor and with a direct read of PIF word 1 immediately
before the target. Independent controls read SI_STATUS and
issue SI_STATUS followed immediately by the final PIF word.
Two further arms wait 256 or 8,192 Count after the same direct
PIF predecessor before reading the final word.

The trace keeps each predecessor and target's Count bracket and
value, the quiet anchor, and the SI and MI state on both sides.
Each target's bracket encloses its own load and dependent use.
The status checks and packet stores run outside those brackets.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-idle.z64 559 00000018
python3 -B tools/check_si_idle_read.py capture.bin --check
```

[Console qualification](qualification/si.md#settled-direct-pif-word-latency)

### Direct PIF read recovery edge sweep

**#559 SIR1** uses a direct predecessor read to establish the PIF
return phase for each pair. Select parameter `20` to pause refresh
within each bounded visit and `24` to keep it enabled under the
same rising RI BANK bracket. The fixture crosses an empty VI field
and parks scanout. It waits 8,192 quiet Count after SI_STATUS,
then issues a warmed direct PIF RAM LW followed by a dependent OR.
The target uses the same load and dependent-use PCs as SIL1.
The interval between reads contains only register operations and
Count observations.

The final-word to final-word pair sweeps gaps of 486–533 Count
around the predicted recovery crossover near 509. A settled
control covers gaps of 8,192–8,239 Count. Two further sweeps use
word 1 as the predecessor and read the first or final PIF word.
Both visits cover every phase in the 48-Count service period,
and the second visit reverses the complete schedule. Count triplets
retain the absolute stamps and recover the half Count at both ends.
The ROM checks the realized gap from the predecessor close to
the target's last opening stamp and scores the PIF return cadence
in CPU clocks. It anchors the run to the first predecessor close
and grades each target against its own predecessor. The earliest
allowed target return is the first 48-Count edge at or beyond both
1,488 Count after the predecessor close and 979 Count after the
target's last opening stamp. Extra periods remain in the trace.

Each pair checks SI_STATUS, raw MI.SI, the contents of both addressed
words, and the refresh mode. The 16-word PIF packet must match its
initial snapshot. The scope performs reads without sending a Joybus
command. The tested setup uses four neutral controller ports.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4, uncached accesses](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-recovery.z64 559 20
python3 -B tools/check_si_read_recovery.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sir1-direct-pif-read-recovery-edges)

### Consecutive direct PIF reads

**#559 SITR** uses eight final-word reads at the same warmed
`0x8020f0c4` LW. Select `0xa8` for bounded refresh pauses or `0xac`
for enabled refresh. Each train begins with a settled read. Its
measured close anchors a lead-in of 8,237 or 8,285 Count, followed
by six repeats of a 509, 510, 557, 558 or 8,237 Count gap. The
48-Count extensions retain the programmed issue residue. The two
lead-in lengths are crossed with forward and reverse gap order.

The worker brackets each LW and dependent OR with Count triplets.
It keeps every timestamp and PIF word in registers through the
last reply. Only Count reads and register operations occur between
PIF reads. It verifies the gaps against the preceding close and
checks SI, raw MI, RI and the full PIF packet outside the train.
Refresh is restored between trains through the shared bounded fixture.

SIR1 retains its exact 48-Count pair grade. The train retains that
cadence as its reference and reports each signed phase displacement.
The earliest eligible returns accumulate from the last on-grid close
until the train rejoins that cadence. This accounts for an observed
short return interval after a displaced close without discarding
either timestamp. The ROM grades the lower bound on the accumulated
time. Counts, recurrence, and any upper delay remain observational.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4, uncached accesses](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-train.z64 559 0xa8
python3 -B tools/check_si_read_recovery_train.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sitr-consecutive-direct-pif-reads)

### Direct PIF read at the single-CPU-clock boundary

**#559 SIHE** uses the same warmed LW, dependent OR, and quiet
PIF final word as SITR. Select `0xb0` for bounded refresh pauses
or `0xb4` for enabled refresh. Each train starts with a quiet
reference reply. The worker schedules every later opening from
the first Count tap after the preceding dependent OR to the
last Count tap before the next LW. The Count half from each
triplet resolves the gap to a single CPU clock. The LW follows
the final opening tap by one instruction clock.

Eight forward and eight reverse visits cover each gap in
1,015–1,023, 16,471–16,479, and 16,567–16,575 CPU clocks. The
longer settled sweep holds the opening residue and adds one
96-clock PIF period. The packet preserves the DPC phase origin,
both triplets and returned data for every read, and SI, MI, RI,
and PIF guards. The assembly holds all live timestamps and
words in registers and makes no intervening memory accesses
between the measured loads.

The ROM checks a minimum opening-to-reply interval of 1,957 CPU
clocks. A continuation can return no earlier than the first
96-clock slot at or after both recovery (2,976 clocks from the
anchor) and the opening plus 1,957 clocks. For example, a gap
of 16,475 clocks can return at 18,432. A gap of 16,476 moves the
earliest reply to 18,528. A displaced reply keeps the existing
cadence anchor until the train rejoins it. The lower bound
accumulates through the excursion, and the load latency check
still applies to each reply. Extra periods and signed cadence
displacements remain visible in the capture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-half-edge.z64 559 0xb0
python3 -B tools/check_si_read_recovery_train.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sihe-single-cpu-clock-direct-pif-edge)

### Cold direct PIF reads with the IPL3 Count origin

**#559 SBP1** runs at cold NTSC startup when the ROM selects
`0x28`. It records the IPL3 Count ledger and uses the warmed
final-word LW at `0x8020f088`. The triplets resolve the opening
immediately before the load and the close after its dependent OR
to individual CPU clocks.

The first close brackets the reply phase. After at least 8,192
Count of recovery per read, the scope visits six adjacent opening
residues in both orders. The sweep covers the opening for a
1,957-clock reply even when the first close is displaced by up to
three CPU clocks. Each measured opening must match its programmed
CPU clock. Version 2 stores these exact gates in CPU clocks. The
decoder also accepts version 1 captures with Count-based gates.

Every reply must satisfy the 1,957-clock floor and fit one shared
96-clock cadence. For each possible phase in the first close's
three-clock bracket, the grade rounds the floor up to the next
eligible slot, then compares the close with that slot. Whole
periods and up to three CPU clocks of witness displacement are
allowed. The phase must fit every reply. The packet preserves all
stamps and the SI, MI, RI and VI guards.

The observer runs after the RDK IPL3 cleanup has signalled PIF
boot completion. The stock US game's compared read occurs before
the game's boot-end write, under a different PIF firmware loop.
Keep its observations in a separate population.
[PIF firmware transition](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/main/pif.sm5.asm#L697-L719)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-boot.z64 559 0x28
python3 -B tools/check_si_boot_phase.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sbp1-direct-pif-boot-bound)

### Direct PIF reads with and without a middle access

**#559 SIM1** selects bounded refresh pauses at `0xb8` and enabled
refresh at `0xbc`. It uses the SITR quiet setup, the same warmed
`0x8020f0c4` LW, and the same final PIF RAM word. After the initial
settled read, the next read comes 8,237 or 8,285 Count after its
dependent close. This second reply anchors the target comparison.
Both lead-ins run in both traversal orders.

With the middle read present, the worker waits 510 or 557 Count
after both the reference and middle replies. The earliest middle
return is +1,536 Count. A prompt middle therefore opens the target
at +2,046 or +2,093 Count, with an earliest target close of +3,072.
The omitted arm waits directly to those same openings using only
register operations. Two additional omitted arms open at +3,582 and
+5,118 Count, adding 32 or 64 PIF periods to the +2,046 opening.

Both paths take the same Count triplets and use the same dependent
OR after the target LW. A delayed or off-grid middle changes the
realized target opening and stays in the raw packet as its own case.
The decoder keeps the initial and reference durations, signed
interval changes, and the target's actual opening and close. The
ROM grades the realized gaps, reply and SI/MI/RI guards, and the SITR
elapsed floor through any displaced close. Slip rates remain
observational. The existing #559 Default workload remains the
compact control for this fixture family.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4, uncached accesses](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-middle.z64 559 0xb8
python3 -B tools/check_si_read_recovery_train.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sim1-omitted-middle-comparison)

### Fixed-opening direct PIF reads

**#559 SIFO** uses the SIM1 reference read and crossed settled lead-ins.
Select `0xc0` for bounded refresh pauses and `0xc4` for enabled refresh.
Each 384-visit scope interleaves middle and omitted visits. It reverses
the full arm order on alternate passes and crosses each order with both
lead-ins. The target always opens at +2,046 or +2,093 Count from the
reference close. The middle LW opens at +510 or +557 Count, respectively.
The sampler uses the existing warmed `0x8020f0c4` LW, the same dependent
OR, and the final word at `0xbfc007fc`.

The worker holds the reference close in a register as a CPU-clock stamp
and subtracts the realized middle close before waiting for the target.
The Count triplets resolve both halves. Both arms use the same gate and
the same final issue sequence. No memory access other than the selected
PIF loads occurs before the final close. The packet includes every read,
the original SI/MI/RI guards, and the full unchanged PIF RAM witness.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4, uncached accesses](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305)

The ROM checks the exact target opening, then grades the response floor
from the prior read and the target's own load latency. Prompt and
one-period-late middles on the reference grid both admit a +3,072-Count
target return. With a middle two periods late, its 31-period recovery
raises that floor to +3,120 Count. For displaced phase, the guard uses
the preceding grid point for the middle recovery bound and the
unrounded latency floor for the displaced reference. The decoder
retains the signed intervals and their calculated floors. Slip counts
remain observational. The #559 Default test remains the existing
completion-ownership workload.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-fixed-opening.z64 559 0xc0
python3 -B tools/check_si_read_recovery_train.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sifo-fixed-target-opening)

### Direct PIF reads with mixed period gaps

**#559 SIMT** uses the SIHE final-word LW and dependent OR at
`0x8020f0c4`. Select `0xc8` for bounded refresh pauses or `0xcc`
for enabled refresh. Each train takes a quiet reference reply,
waits 16,474 CPU clocks before the lead-in read, and then takes
six continuations. The gap before each continuation is
`1018 + 96 * (periods - 31)` CPU clocks from the actual preceding
close. Period counts 31 through 35 run as homogeneous trains.
Two more schedules alternate 31 and 32, starting with each gap
in turn. Each scope takes 32 visits in each traversal order for
384 continuations per schedule.

The gate keeps both gaps, timestamps, and the read words in
registers. Every opening is measured from the first post-reply
Count tap to the last pre-LW tap on the next read. The quiet
reply anchors the PIF cadence and the packet retains the DPC
phase origin for comparison. The rising RI BANK bracket and
SI, MI, RI and PIF guards apply in both refresh modes.

The ROM checks the realized gaps, returned word, guards, and
the SIHE lower bounds on individual read latency and elapsed
reply time. The floor accumulates from the last on-grid reply
until the train rejoins the cadence. Delayed middles and
displaced replies stay in sequence in the packet.
[VR4300 User's Manual §§6.3.3 and 12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

The host report compares one- and two-gap continuations for
each preceding and intermediate reply class. A provisional
30-period occupancy puts one 33 and the two orders of 31 and
32 at three nominal spare slots. One 34 and two 32s give four.
These counts and the reply distributions are observational.
The existing #559 Default workload remains the compact control.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-mixed.z64 559 0xc8
python3 -B tools/check_si_read_recovery_train.py --check mailbox.bin
```

### WR64B status and source ownership at a refresh edge

On NTSC, #559 selectors `0x4c` and `0x50` take the WRF1 sweep
in opposite orders. Selector `0x54` takes the compact schedule.
Default runs the same compact checks after the existing ownership,
crossover, and upload-to-store checks.
The fixture stages a terminator-only PIF packet and prepares a
guarded 64-byte WR64B source. It crosses an empty vertical window
before stopping VI output. The RI refresh configuration stays
enabled and unchanged throughout the sweep.

Each visit brackets an earlier RI BANK transition and projects
four refresh opportunities ahead to position the dependent PIF
guard read. It primes the complete BANK observer before retaining any
opening bracket. The observer leaves idle clocks between RI reads
for the controller to service refresh. The returned guard word
anchors the exact WR64B offer at one of two serial phases. The
guarded DPC origin and Count
triplets identify the realized CPU/RCP opening. A later BANK
bracket supports a separate line-period fit. The interval from
the guard through the early observation contains register-only
scheduling and the single selected observation.
[VR4300 User's Manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RCP SI and RI registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

For each tap, the warmed code uses the same launch and probe
locations across refresh treatments. Independent visits take
one SI_STATUS read, read the SI_DRAM source cursor, race a store
to the ignored source tag, or substitute a NOP for the WR64B
offer. The tag result witnesses which value the DMA obtained.
The CPU's posted store leaves its exact RDRAM acceptance time
unresolved. MI.SI polling starts after the early observation.
The fixture verifies retirement on the serial grid, the final
cursor, sticky error, ACK, the complete PIF packet and both
sets of RAM guards. A separate completed RD64B supplies readback.
[VR4300 User's Manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)

Quiet visits at +48 CPU clocks and later read a source cursor eight
bytes beyond the start. Both sweep orders found refresh-adjacent
visits that still read the starting address at +66 clocks. Their
quiet controls had the same serial and CPU/RCP phase and the same
MI.SI retirement bracket. Some near-edge visits retained the starting
address at +102 clocks. Early status can read
`0x461` at refresh and `0x561` on the quiet flank, masking the
sticky error. The ROM requires `0x681` at the quiet +36-clock
tap in both the full and compact schedules. The dense store
probes bracket tag ownership between −2 and +1 CPU clocks in both
treatments. The near-edge status and cursor apertures remain
observations. The ROM checks the quiet status and cursor
witnesses and the two stable tag outcomes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrf1.z64 559 0x4c
python3 -B tools/check_si_wr64_refresh.py mailbox.bin --check --rows
```

### First dependent SI return after WR64B

On NTSC, #559 selectors `0x58` and `0x5c` run the WRR1 sweep in
opposite orders. Selector `0x60` exports the eight-visit compact
schedule used in Default. The full sweep crosses both quiet BANK
polarities with six guard openings relative to the calibrated DPC
origin. The returned PIF guard anchors the offer at one of the two
WRF1 serial ages. The ROM checks the realized phase of that return
and uses the same warmed WR64B store PC throughout.

Each visit makes one early SI_STATUS or SI_DRAM_ADDR load with a
dependent OR in the next instruction slot. The full sweep includes
the immediately adjacent load, the SWS1 `SYNC; MFC0; MFC0` prefix,
6, 9 and 12 intervening instructions, a single-slot sweep from
+28 through +37 CPU clocks and a +148-clock control. A NOP replaces
WR64B for the status sham. Active and sham clock visits replace the
load at the same PC with a Count triplet. The load visits use a
triplet immediately after the dependent OR. These report the CPU
instruction opening and close to one CPU clock. The interval includes
waiting behind the posted store, the read response and the dependent
use. The status word reports SI progress at the response. MI.SI
polling begins after the observation.
[VR4300 User's Manual §§4.6.5, 6.3.3 and 12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

The adjacent active read takes seven CPU clocks more than the sham
in the slow-at-one quiet phase and nine more in the other two. The
SWS1 prefix adds four or six clocks. All three phases have added
latency at +10 and +13. The +28-clock active read matches its sham
and returns `0x561`. The +148 control reads `0x691`. Sticky error is
checked separately. The
DRAM-address visits return the starting cursor at +1 and +13,
and the cursor advanced by eight bytes at +33 and +148. The ROM
checks the raw values, matched return intervals, still-idle shams,
guarded upload and readback, IRQ retirement and ACK.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrr1.z64 559 0x58
python3 -B tools/check_si_wr64_return.py mailbox.bin --check --rows
```

Selectors `0x70` and `0x74` also move the WR64B offer by zero,
one or two CPU clocks from the existing PIF-return schedule. The
six guard openings pair these shifts with both serial ages. The
independent offer and opening triplets check the realized shift and
keep the observation at the same instruction after the offer.
No-store visits identify the SI response phase from the gap residue
that takes 25 CPU clocks. The other two take 24. This reference
comes from the quiet SI read itself. The packet also keeps the
independent DPC-relative label and RI bracket.

| Slow sham gap modulo three | `0x661` starts | `0x671` starts |
| --- | ---: | ---: |
| 0 | +30 | +32 |
| 1 | +30 | +31 |
| 2 | +31 | +32 |

The ROM scores each active read against the phase selected by its
matched no-store visits. At residue zero, `0x661` persists across
two adjacent openings and the +10 and +13 reads each still wait
three clocks. The later `0x681` check also uses the PIF-to-offer
shift. Residue one first sees `0x681` at +34 in the original
schedule and +33 after the one-clock shift. Residue zero still
reads `0x671` at +37 after the two-clock shift. The compact path
retains the adjacent and late cuts and can qualify the fine phase
when one of its two sham cuts sees the slow read. The full scopes
include the +10 and +13 cuts and all three sham residues.
A group without a recognized sham
pattern retains the shared bounds and guards. The WRR1 version 3
decoder explicitly marks that group as unqualified for the fine
grade. It also marks offer-shift and sham-phase combinations without
an exact late transition check.

### SI status after a preceding read

On NTSC, #559 selectors `0x64` and `0x68` run the WRH1 sweep in
reciprocal orders. Selector `0x6c` runs one guard opening and BANK
direction. Every visit launches WR64B in the same quiet interval
as WRR1. The PIF guard anchors the offer and the calibrated DPC
origin identifies its CPU/RCP phase.

One arm reads SI_STATUS or SI_DRAM_ADDR at +4 CPU clocks with the
SWS1 store prefix. A register-only arm takes a timed branch path
to reach the same second-read PC. Separate clock visits retain
the first opening and close and check the second opening to one
CPU clock for each arm. The second sample is a dependent SI_STATUS
read. The program takes the reachable cuts from +31 through +37
CPU clocks, starting at the close of the first read. Separate
visits sample the cursor at +30 through +33. [VR4300 User's Manual
§§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The copied worker warms both paths before acquiring the serial
reference. The first word stays in a GPR through the second
observation and the IRQ poll. Trace stores follow retirement.
The scope retains both BANK brackets, the exact sampled PCs
relative to the offer, the two returned words and their close
timestamps. The ROM checks the matched clocks and phase, raw
status and sticky error, source and destination guards, transfer
completion, IRQ and ACK.

The qualified pairs returned the same second status word and closed
on the same CPU clock after either first read or the register-only
path. The second read takes 24–25 clocks. At DPC residues 3 and 5
the +4 prefix closes at +33 and +34, respectively. A reachable
+33 read reports `0x671`, and +34 through +37 report `0x681`.
For the single cursor probes the first eight-byte advance is
visible at +31 in residue 3 and +32 in residue 5.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrh1.z64 559 0x64
python3 -B tools/check_si_wr64_history.py mailbox.bin --check
```

### Register contention after WR64B

On NTSC, #559 selectors `0x78` and `0x7c` run WRC1 in opposite
orders with opposite quiet BANK polarities. Each runs every opening
from +1 through +28 CPU clocks at all three offer shifts. Selector
`0x80` exports the compact Default schedule. It covers +1, the
second rise at +11 on both endpoints, and the existing +36 SI idle
timing and status anchor.

The warmed WR64B store uses the same PC for all visits. The fixture
keeps the 96-Count BANK brackets, the dependent PIF reference, and
the calibrated DPC origin from WRR1. The register-only clock visit
marks the load slot at the same PC and the load visit closes with
a Count triplet after its dependent OR. The quiet SI_STATUS sham
locates the residue with a 25-clock return. Its other two residues
take 24 clocks. VI_WIDTH has a separate same-opening sham and holds
a programmed value of 320 with scanout stopped.
Default reuses the preceding WRF1 DPC origin. Its +1 clock witnesses
check the launch paths, and its later openings follow from the fixed
offer PC and the warmed NOP runway.

The ROM grades the added clocks for each endpoint and the quiet
sham duration. SI_STATUS and VI_WIDTH have the same added delay in
each matched cell. The delay holds at three clocks around +7 through
+9, rises again around +10 through +12, and ends at +15 for slow-sham
residues 0 and 1 or +16 for residue 2. Both reads match their shams
at every later opening through +28. SI_STATUS still reports 0x561
with sticky error graded separately.

At six openings, a separate visit posts a new value to SI_DRAM_ADDR
at the same store PC and checks its readback at retirement. Its +1
read takes four or six extra clocks according to the quiet phase.
Its reads at +7, +10, +13, +19 and +28 match their endpoint shams.
The ROM checks the raw register values, guarded uploads and readbacks,
IRQ and ACK ownership, and restoration. The endpoint comparison
identifies which reads share the delay and leaves the internal
arbitration path unresolved.
[VR4300 User's Manual §§4.6.5, 6.3.3 and 12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrc1.z64 559 0x78
python3 -B tools/check_si_wr64_contention.py mailbox.bin --check
```

### SI status at the serial latch edge

On NTSC, #559 selectors `0x84` and `0x88` run the WRL1 sweep
in reciprocal orders. Selector `0x8c` uses one BANK direction
and one PIF guard opening for each offer age. The full scopes
also gate the recent offers at all six guard openings, with
opposite BANK directions for the added openings.

Each visit warms the copied worker before taking the dependent
PIF guard return. The WR64B offer is clocked at +393 or +394 CPU
clocks for the recent SWS1 window and at +16800 through +16805
or +16896 for the settled window. Adjacent ages span the CPU/RCP
residues. The two settled triplets offer matched residues three
clocks apart, and +16896 repeats +16800 after one full PIF serial
period. Pre- and post-visit RI reads bracket the quiet transfer.
Changing the guard opening within the six choices retained the
same realized PIF return phase in the recent sweep.

The SWS1 prefix after the posted write is `SYNC; MFC0; MFC0;
LW; OR; MFC0`. One visit places a Count triplet at the second
load slot. The other puts the dependent load there and stamps
its close. The first read, original Count stamps and second word
stay in registers until after the IRQ poll. Isolated load and
clock pairs sweep +29 through +40 CPU clocks and +148. Three
no-store controls identify the quiet residue by their 24, 24 and
25-clock load durations. The guest checks the independently
clocked second opening, both Count brackets and the matched
isolated word and close. It also checks the payload, guards, IRQ
and acknowledgement. [VR4300 User's Manual §§4.6.5 and 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

The first isolated opening that returns `0x681` is the first
slot at or after +33 for which the offer age plus the opening is
4 modulo 6 CPU clocks in this fixture. The guest grades the
whole sweep across that edge. In particular, +16800 and +16803
have the same quiet phase and first return `0x681` at +34 and
+37, respectively. The +16896 control returns to the +34 edge.
The recent +393 and +394 ages first report `0x681` at +37 and
+36. At the exact second opening in the SWS1 prefix, their
matched isolated reads still return `0x671`.

The archived hardware second read at Count `(16,31)` constrains
the opening to +35 or +36 CPU clocks and the close to +60 or
+61. WRL1 observed +35/+60 with the +393 offer in the slow-at-two
quiet phase. The Count bracket can differ with the Count half
even for the same CPU-clock interval, so the precise timing
grade uses the independent clock visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrl1.z64 559 0x84
python3 -B tools/check_si_wr64_latch.py mailbox.bin --check --rows
```

### First SI upload beat with a source-row conflict

NTSC #559 selectors `0x90` and `0x94` run the WRB1 sweep in
reciprocal orders over both BANK directions. Selector `0x98`
uses one BANK direction. At each of the +16800, +16801 and +16802
CPU-clock PIF-to-offer ages, the worker primes the first upload word
or a row 8 KiB away in the same RDRAM bank. Both use the same
64-byte source inside one row. The second Count gate runs after
the dependent uncached primer and places WR64B at the same PC and
offset from the PIF return. Only register instructions execute
between that gate and the offer. A separate source read replaces
WR64B at the offer PC to confirm that the two row states survive.
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf) · [OKI MSM5718B70](https://dtsheet.com/doc/514665/oki-msm5718b70)

The guest identifies all three quiet phases using store-free
24/25-clock SI_STATUS replies. Independent clock visits mark each
opening from +18 through +40. A visit then reads either status or
cursor and stamps its dependent close. Both endpoints retain their
quiet reply duration in both row treatments. The CPU witness,
however, takes 34–35 clocks with the row open and 42–43 clocks
with it displaced. Matched differences are seven or eight CPU
clocks, depending on the measured quiet phase.

| Slow sham gap modulo three | Open first `0x661` | Open first `0x671` | Displaced first `0x661` | Displaced first `0x671` |
| --- | ---: | ---: | ---: | ---: |
| 0 | +23 | +24 | +30 | +32 |
| 1 | +22 | +24 | +30 | +31 |
| 2 | +23 | +25 | +31 | +32 |

The cursor first advances eight bytes at the same opening that
reveals `0x671`. The first `0x681` moves from +34 to +28 at
PIF age +16800, from +33 to +27 at +16801, and from +38 to +26
at +16802 when the row is open. The advance can span two six-clock
latch intervals. Both treatments retain the WRL1 residue of four
for the sum of offer age and first `0x681` opening, modulo six.
The ROM checks each register sample, the paired source-read
contrast, the PIF and BANK guards, payload, IRQ, ACK and recovery.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrb1.z64 559 0x90
python3 -B tools/check_si_wr64_first_beat.py mailbox.bin --check --rows
```

### First SI upload beat after a modified RDRAM row

NTSC #559 selectors `0x9c` and `0xa0` run WRM1 in opposite visit
orders and BANK polarities. Selector `0xa4` runs the clean and
modified conflicts in one BANK direction. All three selectors sample
cursor, status, and no-store shams at every opening from +29 to +42
CPU clocks at PIF-to-offer ages +16800, +16801 and +16802.

The warmed prelude reads the source row, then opens the conflicting
row through its uncached alias. The modified visit writes an adjacent
word in that conflicting row. The negative control writes scratch
in a different bank. The clean visit reads the same local word after
a NOP in the write slot. The dependent readback and a Count gate
complete the preparation before the common primer opens. The
second gate keeps the offer PC and PIF-to-offer age fixed. Between
the primer and the WR64B offer the worker executes register-only
scheduling. The CPU source witness replaces the WR64B store in its
own visit at the same PC. The fixture checks the source, scratch
restore, dependent register durations, BANK brackets, and SI
completion and ACK.
[VR4300 User's Manual §§4.9 and 12.5.4](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf)

The original N64 takes 42–43 CPU clocks for the source witness
after a clean conflict and 45–46 after a modified conflict. The
cursor and first `0x661` and `0x671` replies move three clocks
later at every age. PCH 8 stays on the six-clock serial aperture.
The different-bank control matches the clean conflict.

| PIF age | Clean first `0x681` | Modified first `0x681` |
| ---: | ---: | ---: |
| +16800 | +34 | +40 |
| +16801 | +33 | +39 |
| +16802 | +38 | +38 |

The targeted compact sweep retains all three ages and both local
row treatments. Default continues to exercise the shared SI
ownership, refresh, and register-return checks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrm1.z64 559 0x9c
python3 -B tools/check_si_wr64_modified_row.py mailbox.bin --check --rows
```

### Direct PIF load and an SP return to cache

#559 profiles `0x16c` and `0x170` run SRT1 in opposite
orders. A settled, dependent cached LW of `0xbfc007c8`
establishes the serial reference after the rising RI BANK
bracket. The guarded DPC origin and half-rate Count triplets
select all six opening phases. The worker executes in halted
IMEM at `0xa4001200`. Its second PIF read has an adjacent
dependent ANDI or OR. The no-read control copies the saved
word at the same PC.

The successor paths compare an ALU delay, a not-taken BNEL
with an annulled sentinel, and an independent SI_STATUS read
with an adjacent ANDI and the same BNEL. The ALU control
uses a filled skip to retire the same number of instructions
and reach the same register jump. The jump and filled delay
slot land at offset `0x280` in IMEM or DMEM. Both landings
use the same Count stamp, two ALUs and filled return slot.
The sham can enter one instruction earlier to add exactly
one SP fetch while keeping the remaining instruction PCs.

The ROM checks the entry stamp, landing stamp, warm cached
return, PIF data, annulment and delay-slot witnesses, idle
SI_STATUS, terminal IRQ and halted SP state. The later cached
PIF read uses the original reference load and dependent OR
after recovery. The packet retains the reference, opening,
return and late-read Count triplets, so an extra 96-clock serial period
can be distinguished from a different SP return slot. The
sham grades exact elapsed clocks. The serial-load paths
grade the response position within the 96-clock period.

Cold selector `0x174` keeps the annulled branch and SI_STATUS
paths and adds one matched landing slot after the two ALUs.
One arm executes NOP and the other writes Count zero. Each
pair uses the same SP and cached instruction addresses. The
worker retains the old-epoch landing and the first new-epoch
return triplet. The ROM reacquires the guarded DPC origin
for each arm and compares landing stamps on the serial axis.
The paired NOP supplies the bridge to carry the later cached
PIF reply back to the original epoch. The original Count epoch
is restored on scope exit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srt1.z64 559 0x16c
python3 -B tools/check_si_sp_transition.py mailbox.bin --check
```

[VR4300 User's Manual §§4.6.5, 6.3.3 and BNEL](https://hack64.net/docs/VR43XX.pdf) ·
[N64 RCP interfaces](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=102) ·
[Original-console qualification](qualification/si.md#srt1-pif-successor-and-return-through-halted-sp-banks)

### PIF admission across a witnessed IMEM fetch turn

#559 selectors `0x1e0` and `0x1e4` run reciprocal settled scopes.
Each treatment crosses an IMEM LW, a register-copy control at the
same IMEM PCs, and a cached LW with the same nominal worker-entry
age and Count half. The original call, offer, dependent copy, and
return stay at fixed offsets. The return delay slot stamps Count
after the dependent copy. A warmed caller records the closing
triplet and four subsequent reads from the same PIF word.

The guarded DPC origin, complete 32-reply history, final guard
Count triplet, and read-only BANK bracket set the opening before
the worker starts. Position 75 covers the nominal +1019 and +1017
CPU-clock entries and their ±3-clock neighbors. Another start a
whole serial word later keeps the launch residue where the history
allows adjacent replies. Position 76 supplies a displaced history.
The capture retains both opening halves, quiet controls, and the
actual BANK bounds of fallback visits. It also keeps three BANK
marker groups after refresh resumes. The original guard gives the
time origin for the entire response train.

The guest checks the actual history and gate, the order of the
independent Count stamps, the data, and the restored state. With
enough BANK clearance it checks the exact first close. Otherwise
an active visit checks the earliest reply admitted by the first
worker stamp and the serial history. A recent guard with a quiet
close anchors the serial grid even when the final guard is late.
The host comparison groups visits by the actual history, nominal
entry age and half, reference slot, guard delay and BANK polarity.
It reports overlapping raw BANK enclosures
and the optional read-shape fit separately. Acquisition misses
have their own result and retain the last guard and rejection.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ifm.z64 559 0x1e0
python3 -B tools/check_si_imem_horizontal.py forward/mailbox.bin --raw --compare reverse/mailbox.bin
```

[Original-console qualification](qualification/si.md#ifm-matched-launch-and-serial-admission)

### Count write position before the warm SP return

Cold #559 profiles `0x178` and `0x17c` run SCW1 in reciprocal
orders. They reuse the SRT1 warm caller, dependent PIF reply,
DPC phase gate and rising RI BANK bracket. The caller enters
halted IMEM or DMEM at offset `0x280`. Each pair copies a
fixed-length body to the same address and changes one NOP to
`MTC0 Count` with seed zero. The final register jump and its
filled delay slot stay at fixed offsets.

The sweep covers a first-in-SP write and zero through five
ordinary words between the write and the final jump. Each
placement runs with and without an early in-SP `MFC0 Count`
at word three, followed by two independent words. For late
writes this read samples the old epoch. In the first-in-SP arm
it follows the write by two words. Two additional placements
put the write immediately before a taken local branch or
immediately before the final jump. The local branch skips a
sentinel, with the original tail moved one word to preserve
the number of instructions executed in SP.

The cached return triplet measures clocks from the seed.
To obtain a physical difference, the test carries the later
dependent PIF reply through the matched retained return and
accounts for the measured difference in opening ages. One
three-clock shift in reference-relative opening age can select
the same physical SP phase. The physical write cost is the
negative of the carried phase error modulo 96 CPU clocks.
The two late read triplets also retain any whole serial periods
in the read duration.

On original hardware the retained return takes 434, 436 or
435 clocks at DPC opening residues zero, one and two.
The straight path and the early-read path give these matched
results in both SP banks.

| Ordinary words before the final jump | Physical write cost (CPU clocks) | Warm return from zero seed (CPU clocks) |
| ---: | ---: | ---: |
| 0 | 1 | 1 |
| 1 | 0 | 2 |
| 2 | 0 | 32 |
| 3 | 0 | 62 |
| 4 | 0 | 92 |
| 5 | 0 | 122 |
| First SP instruction | 0 | 302 |

With the local branch, the write immediately before that
branch retains the same physical time and reaches the warm
stamp 92 clocks after the seed. The write immediately before
the final jump still adds one physical clock and reaches the
warm stamp one clock after the seed. The original SCB1 and
SRT1 Count profiles keep their separate placements.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scw1.z64 559 0x178
python3 -B tools/check_si_sp_count_window.py mailbox.bin --check
```

[VR4300 User's Manual §6.3.3 and Chapter 19](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/si.md#scw1-count-write-position-before-the-cached-return)

### A neutral serial chain through halted SP memory

Cold #559 selectors `0x180` and `0x184` run SNC1 through
all six DPC-relative opening phases in DMEM and IMEM. SRT1's
fixed cached caller uses a rising RI BANK bracket and a
settled dependent PIF read before entering the SP stream.
The first SP load reads the same word and immediately
feeds OR and the first likely branch. Three independent
ALUs lead into SI_STATUS and its ANDI consumer. The second
likely branch checks the filtered idle state.

The posted SW writes the saved value of the first PIF data
word at `0xbfc007c0`, as in the SFE1 fixture. Two independent
words lead into a resolved JR and its filled delay slot.
The target has the same alignment as the fall-through block.
Distinct tail witnesses verify the path. The retained arm
stamps Count on landing and executes a NOP. The other arm
replaces that NOP with a zero-seed Count write. Both execute
one independent ALU before the cached return jump. The warm
triplet measures return time and the caller waits another
8,192 Count ticks before using the original cached load and
dependency again.

The controls replace both likely branches by ordinary words,
the store by a register copy, and the local JR by linear
fall-through. The straight entry starts two words later so
both branch forms retire the same number of words and share
the SW and exit PCs. The load-only control keeps the dependent
PIF read and removes the SI_STATUS read, post, and local jump.
An extra chain arm replaces the second ALU after the store with
an old-epoch Count tap immediately before the local JR. The
reverse scope changes the order of cells and of the two epochs
in each cell.

The ROM checks the PIF values, idle pre-store status, completed
post and IRQ where applicable, unchanged packet and halted SP
state. It restores both SP banks and acknowledges the completed
SI operation. The scoring separates the exact phase of the
return and of the later reply from whole 96-clock serial periods.
Both categories remain visible in the raw old and new epochs.

On original hardware, the unchanged store adds three CPU
clocks, and the complete chain adds 24 clocks over the load-only
control. Replacing the likely branches or the local JR preserves
the phase. The pre-JR and landing taps are 45 Count ticks apart
in both epochs. The zero-seed return takes two CPU clocks, and
the later dependent reply retains the original 96-clock phase.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 snc1.z64 559 0x180
python3 -B tools/check_si_sp_neutral_chain.py mailbox.bin --check
```

[VR4300 User's Manual §6.3.3, BNEL and Chapter 19](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/si.md#snc1-neutral-pif-serial-chain-through-halted-sp-memory)

### Cached read after an unchanged PIF data-word post

**#4065 SCT1** samples steady-state direct PIF service on NTSC after
normal boot. It reuses the SNW1 cached instruction image, installed at
`0x8020f000`. An ordinary dependent LW of `0xbfc007c8` supplies the
serial reference. At the fixed offer PC `0x8020f114`, SW writes the
saved SNC1 data word back to `0xbfc007c0`. The sham replaces that
instruction with NOP. Both arms read `0xbfc007c0` at `0x8020f168`
and immediately consume the result with OR. No PIF command write or SI
DMA occurs. Video is blanked across a field and then stopped, with
automatic refresh enabled and other requesters idle.

The Count triplets resolve the CPU-clock half of the reference, offer,
store close, LW issue bracket and dependent return. Relative to the
reference, the full sweep opens the store slot at +16,512 through
+16,603 CPU clocks, including the three consecutive starting offsets.
The read opens at the programmed spacing from that slot. Code and data
placement and the instruction path stay fixed within each pair. The
packet retains the guarded DPC origin, both RI snapshots, raw post-read
SI_STATUS and MI, and the idle, IRQ and ACK brackets. The decoder
reports the actual CPU/RCP and serial phases, absolute intervals and
signed whole-period changes.

Selectors `0x04` and `0x08` run the 840 visits in reciprocal order.
The compact Default path samples the early, overlapping, near-settled
and late regimes. The ROM scores the unchanged words and owner state,
the fixed issue spacing, the one-clock store-to-first-stamp interval,
the return lattice and a positive full-period delay at the two
earliest cuts. The 27-word direct-write service in PST1 puts both cuts
inside the outstanding write. The fine signed phase curve is
observational because the background PIF eligibility path can change
between visits even at a matched opening.

This isolates post-boot serial service from the SP instruction-fetch
path in SNC1 and from IPL. A one-period change can survive with a
constant return residue. The hardware acceptance clock of the SW and the natural poll
count in the Reset sequence remain unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sct1.z64 4065 4
python3 -B tools/check_si_cached_turn.py mailbox.bin --check --json decoded.json
```

[VR4300 User's Manual §§6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/si.md#sct1-cached-pif-saved-word-turn)

### Instruction before a direct PIF read in halted SP RAM

Cold #559 selectors `0x188` and `0x18c` run SPP1 in opposite
orders. The warmed SRT1 caller uses the guarded DPC origin,
the rising RI BANK aperture, and the same two cached dependent
PIF reads before and after the trial. Count remains in one
epoch. The caller enters halted IMEM or DMEM at offset
`0x280` and checks all six DPC-relative opening phases.
[VR4300 User’s Manual §6.3.3 and Chapter 19](https://hack64.net/docs/VR43XX.pdf#page=164)

At offset `0x290`, a direct LW reads the scratch PIF word or
idle SI_STATUS. The sham copies the saved PIF word at the same
PC. The immediately preceding instruction is a NOP, an
independent ORI or an MFC0 Count into an unused register. A
fourth arm moves MFC0 one word earlier. The spacing control
swaps the OR consumer and its neighboring NOP. The fixed
post-consumer Count stamp and filled JR lead to the same
cached return triplet in every arm.

The packet retains both SP banks, the opening age and phase,
post-consumer Count, warm return, cache tags, raw values, and
the late PIF reply. The ROM grades the sham duration and the
phase-matched register-read returns. The decoder reports
whole 96-clock serial periods separately from return residues.
[Original-console qualification](qualification/si.md#spp1-instruction-before-a-direct-pif-read)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spp1.z64 559 188
python3 -B tools/check_si_sp_predecessor.py mailbox.bin --check
```

### Direct PIF admission from a known local history

NTSC #559 selectors `0x190` and `0x194` run DLH1 in opposite orders.
The fixed cached sampler reads the same PIF scratch word as SPP1,
`0xbfc007c8`, with an immediate dependent OR and the same Count
triplet ordering. The RSP stays halted and SI stays idle. Every guard,
scheduled offer and recovery read executes at the same LW address.

PXS1's 28-bit signature selects position 76 or the position 75 control.
Either incoming I/O path can reach those positions. Their signatures
remain distinct in the capture, and their continuations agree across the
range exercised here. DLH1 version 3 keeps automatic refresh enabled
and checks the RI state at the read train's endpoints. The sampler gates
the offer from the final guard without changing Count. The DPC origin and the three quiet SI_STATUS
latencies independently label the CPU/RCP phases. Each position is
tested at all three phases, far from the 1960–1962 CPU-clock floor of the
PIF read aperture. The first opening is 960 CPU clocks after the selected
guard plus up to two clocks for the requested CPU/RCP phase. Moving
the base opening by 96 CPU clocks targets the next nominal word.

The ROM grades the five cumulative closes as one vector from the
acquired guard, in 96-CPU-clock words. A read occupies 30 words. Its
reply also counts the advance to the first eligible background word.
Four immediate dependent reads follow the same eligibility sequence.

| Acquired position | Nominal offer | First eligible word | Cumulative closes |
| --- | --- | --- | --- |
| 75 | 76 | 76 | 31, 62, 93, 126, 157 |
| 76 | 77 | 77 | 31, 62, 95, 126, 157 |
| 76 | 78 | 78 | 32, 65, 96, 127, 159 |
| 76 | 79 | 81 | 35, 66, 97, 129, 160 |
| 76 | 80 | 81 | 35, 66, 97, 129, 160 |
| 76 | 81 | 81 | 35, 66, 97, 129, 160 |

The offer to position 80 waits 48 Count longer than the later offer
to position 81 at the same CPU/RCP phase. At 79, the wait grows by
another word. Offers at 77 or 78 encounter the blocked pair on a
recovery read. The retained ring contains the last 32 guard triplets
and payloads. The DLH1 packet also includes every opening and close,
the signature, expected and observed vectors, the DPC and SI_STATUS
witness, RI pause endpoints, SI/MI state and both PIF RAM snapshots.
Setup, acquisition, phase and close-path failures have separate bits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dlh1.z64 559 0x190
```

[Original-console qualification](qualification/si.md#dlh1-direct-pif-admission-from-a-known-local-history)

### SI DMA across a Count write

SDC1 (#4072) offers an inert, tagged WR64 or RD64 on ordinary NTSC
hardware. The worker uses the same warmed MTC0 slot with a NOP or
three small Count displacements. It records the apparent Count on
each side of the interlock and uses independent DPC CLOCK samples
across the change. The guarded DPC origin, a rising RI BANK bracket,
and a same-row read locate the opening. Each trial reacquires the
DPC origin. VI stays stopped after crossing an empty field. The
worker compensates for the displacement before returning to the
caller and leaves Compare untouched.

The early WR64 cut sees the initial RDRAM cursor with SI busy. The
pickup cut sees the cursor eight bytes ahead while SI is still busy.
RD64 keeps its old destination word and cursor at the same two cuts.
Separate launches put the rewrite before the offer, during serial
transfer or publication, late before IRQ, and after completion.
The cut at the first RD64 publication records both the cursor and
the returned word. A destination load may wait for that word, so its
DPC return stamp bounds visibility at the return.

The guest checks the cursor at the early and pickup cuts, terminal
payload and guards, and the separate raw SI and MI completion and
acknowledgement states. It bounds completion in DPC ticks and polls
Cause with an instruction budget independent of Count. The expanded
scopes retain the intermediate publication observations and run both
orders with opposite starting order. Default includes the before,
early, pickup, late and after cases for both directions.
[VR4300 User's Manual §§6.3.3–6.3.4](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-dma-count.z64 4072 1
python3 -B tools/check_si_dma_count.py mailbox.bin --check
```

### Direct PIF reply across a Count write

Cold #559 selectors `0x30` and `0x34` run SCB1 in reciprocal
starting orders. A settled direct read of `0xbfc007fc` and its
dependent OR give each arm its own reply phase. A fixed warmed
caller saves the reply triplet, takes another Count triplet and
crosses zero through five warm NOPs before entering halted SP
IMEM at `0xa4001800`. The first instruction is either NOP or
MTC0 Count with seed zero or `0x40001234`. The other instructions
and their addresses are shared. The warmed return records the
first triplet after the call. After at least 8,192 Count of
recovery, the same guarded LW and OR run at the same PCs.
Before the first read, the caller waits for quiet and brackets a
rising RI BANK edge. The capture retains both edge stamps and
checks that both replies and the SP crossing fit in the same
BANK aperture. The old-epoch aperture check also uses the
matched bridge to bound the end of the write arm.

The first reply anchors the six gaps. The DPC sampler checks
the physical CPU/RCP residue in the old epoch. The two DPC
anchors are three CPU clocks apart, so the recorded DPC phase
can change by three when the opening Count half changes. The
reply-relative gap retains all six positions, including the
second group three clocks later.

The retained Count interval from the first reply to the
pre-call triplet is 22 CPU clocks. The NOP arm takes 251 plus the
gap minus the realized bridge residue from the pre-call triplet
through the return. The residue runs from zero to two and is
relative to DPC. For example, a boot whose gap-zero residue is
zero gives 251 clocks at gaps 0–2 and 254 at gaps 3–5. A
gap-zero residue of one gives 250 at gaps 0–1, 253 at 2–4 and
256 at gap 5. The write arm closes 122 clocks after its seed at
every gap. The effective new epoch is 151 plus the gap minus
the bridge residue after the first reply, in CPU clocks.
A second reply in the NOP arm must match the first reply's phase modulo
96 CPU clocks. In a write arm, the ROM projects the late reply
through the matched NOP aperture. Its phase must match the
first reply in that uninterrupted timebase. Additional complete
periods are allowed as in SIR1.
The independently launched first reply reached 1,957 CPU clocks
on both the submitted ROM and the integration ROM, with the same
paired bridge and phase checks. SCB1 uses that floor for the first
reply and retains 1,958 clocks for the recovered second reply.

The worker runs with VI stopped and reads SI_STATUS and raw
MI.SI at the guard boundaries. The fixture leaves PIF RAM and
SI registers intact, restores the SP code and saved Count epoch,
and checks Compare, pending CPU interrupt bits, Status and the
MI mask. The terminal scope permits discontinuous Count while
the normal #559 ownership check remains available from Default.
[VR4300 User's Manual §4.3](https://hack64.net/docs/VR43XX.pdf#page=95)
· [§§6.3.3–6.3.4](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-count-bridge.z64 559 00000030
python3 -B tools/check_si_count_bridge.py mailbox.bin --check
```

#### Dependent DMEM store before Count reset

Cold #559 selectors `0x31` and `0x35` run the SCB1 version 5
control in opposite orders. The warmed caller crosses the same six
launch gaps and executes the four consecutive boot instructions in
halted SP DMEM. The first `MFC0 Count` feeds a store into a disjoint
DMEM word. The next two instructions write zero to Count and read
Count again. Fixed-PC controls replace the write with NOP and each
store with an ALU operation that leaves the value live. The second
store measures the optional immediate consumer of the new Count.
An immediate store can receive an earlier Count through forwarding.
The ROM checks both destinations against their Count epochs and checks
the adjacent canaries and saved SP data after restore. The decoder
preserves the stored and eventual register values independently.

The warmed caller brackets a DPC CLOCK read in each Count epoch.
Both DPC reads occur outside the DMEM block. The free-running DPC
counter advances twice every three CPU clocks, so its two
samples bound the elapsed time independently of the Count write.
Each guarded PIF reply gives a serial phase. The ROM intersects
the DPC interval with that 96-clock lattice, allowing the qualified
three-clock reply witness displacement. The NOP arm also supplies
an exact interval from an uninterrupted Count. The raw packet
retains all endpoint taps, both interior values, and the remaining
interval to the effective zero epoch from both the stored Count and
the eventual register Count. The stored Count corresponds to the IPL3
ledger's old tap. Each interior tap has one clock of half-Count
uncertainty. The scope grades the
causal checks and leaves the width and absolute phase of the reset
interval diagnostic. The synthetic worker gives a matched bound
for its own launch phases and does not establish a boot residue.
For each visit, gap and new-store condition, the ROM also checks the
reset-minus-NOP DPC span at the same launch phase. The reset adds
exactly two DPC ticks with the old DMEM store and zero with the ALU
control. The two contrasts have independent exact checks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dmem-count-bridge.z64 559 31
python3 -B tools/check_si_count_bridge.py mailbox.bin --check --json bridge.json
```

[Original-console qualification](qualification/si.md#scb1-dependent-dmem-store-before-count-reset)

### Idle SI register return in CPU clocks

Compact #2529 compares KSEG1 reads of SI_STATUS, SI_DRAM_ADDR and
MI_INTR with the same NOP scaffold. Each load and closing timestamp
has one PC. An AND consumes the loaded word in the first or second
slot, or the close precedes all dependent use. Each arm issues one
independent integer operation. Count triplets resolve the half-Count
phase of the opening and closing stamps. The brackets include the
fixed issue slots and capture any CPU-visible interlock.
[VR4300 User's Manual §§4.3 and 4.6.7](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 SI register map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The ROM crosses an empty VI field and stops scanout. It enters the
installed assembly image after checking that DMA is idle and
measuring the CPU/RCP phase origin with the guarded idle DPC_STATUS
reference. The image loads that origin before warming all its code.
It brackets a rising RI refresh bank edge and selects the requested
phase relative to the origin. SI busy, SI interrupt, raw MI and the
loaded values are checked. No reads of the live record or stack occur
between the opening and closing stamps.

`RUN 559 0000001c` sweeps all six phases in both orders. It also
measures one final PIF RAM LW per arm after at least 8,192 quiet
Count. An SI_STATUS predecessor and a NOP predecessor use the same
fixed load sites, both refresh ages and gaps from zero to 64 extra
issue slots. The scope preserves absolute Count triplets immediately
before the PIF LW and after its dependent use. The 16 PIF words
are checked around the full matrix. The ROM checks the register
clocks at each phase, the programmed PIF issue spacing, and the
return residue relative to the first close in that run. The number
of periods taken by the PIF read stays in the raw timing record.
The compact case uses phases 0 and 3 relative to the guarded RCP
origin and exercises only the register controls. SIC1 version 2
records the origin alongside the raw Count stamps. The decoder also
accepts the archived version 1 packets with raw Count phase labels.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-word-clock.z64 559 1c
python3 -B tools/check_si_word_clock.py --check --json mailbox.bin
```

[Console qualification](qualification/si.md#sic1-idle-si-register-and-pif-return-clocks)

### PIF read history and one-shot completion

Send `RUN 559 00000008` and `RAW 559` for the version 2 `SIPR`
packet. `RUN 559 00000004` selects the original six-offset scope.
Unparameterized #559 and #1266 remain separate ownership and
posted-store controls.

The history visits read the same PIF word after either a fresh WR64B,
wait and ACK, or an idle interval with identical contents. Five scheduled
offsets start at the ACK or its sham. The trace keeps the actual WR64B,
ACK, and first direct LW brackets, including the most recent upload in
the idle arm. Subsequent reads verify every packet word.

The completion visits start with the same aligned direct SW to the
first PIF RAM word as the six-offset scope. Reciprocal visits use MI
first, SI_STATUS first, MI only, SI_STATUS only, and an SI_STATUS/MI
pair preceded by repeated register reads. Each register read has its
own Count bracket. The polling arm retains its last earlier sample.
The one-shot visits wait in cached code before the first register read.
The ordinary completion and ACK run after the last aperture. Both
assembly bodies warm their fixed instruction lines and keep observations
in registers through the samples.

The ROM scores data, bounded apertures, quiet state and the completion,
ACK and restoration guards. The decoder reports signed latency, actual
aperture intersections, and raw status and interrupt values. Compare IRQ
assertion and busy clearing within each observer mode and visit.
Overlapping bounds leave their relative order open.

```sh
python3 tools/check_si_posted_read.py probe.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/si.md#pif-read-history-and-one-shot-completion)


### Direct reads after a zero-command PIF control-word write

`RUN 559 0000000C` and `RAW 559` select version 3 of the `SIPR`
packet. The timed SW targets either the first PIF data word at
`0x1FC007C0` or the final word at `0x1FC007FC`. The final-word
store keeps the command byte at zero. The same payload is written
to the first data word in a separate visit, alongside the original
data tag. The final-word neighbor is `0x1FC007F8`.

The scope brackets the SW and the immediate same-word or neighbor
LW in a warmed leaf. SI_STATUS-first and MI-first visits substitute
that register for the data load at the same PC. A separate warmed
leaf inserts 16 NOP slots before its neighbor read. A write-only visit
starts with the common post-store status sample. Idle visits read
the same addresses with a register-only store slot. Each sample
keeps its value, Count stamps and the subsequent raw SI_STATUS
and MI. The packet also retains the later IRQ, idle and ACK
observations and the final backing words.

The setup and restoration uploads both carry command byte zero.
The original PIF packet must also have a zero command byte before
the scope claims it. A tag returned by the immediate neighbor read
must be present in the neighboring backing word, with the original
store target unchanged. When the read returns the original neighbor,
the tag must be present at the store address. The spaced and
write-only controls require the intended destination. The original
packet is then restored and verified. The IPL3 lockout command's
behavior remains open.

```sh
python3 -B tools/check_si_posted_read.py control.bin --reference cold-b.bin --json decoded.json
```

[Console qualification](qualification/si.md#direct-reads-after-a-zero-command-pif-control-word-write)


### Posted turn at the last two neutral PIF words

#559 selectors `0x15c` and `0x160` run the `SNW1` matrix in forward
and reverse order on NTSC. The same cached SW and LW cross physical
`0x1fc007f8` and `0x1fc007fc` in both directions, including both
same-word controls. The packet starts with an empty channel list and
distinct data in the last two words. The upload, timed zero stores
and restoration all carry a zero command byte. The test restores
the incoming PIF RAM, SI_DRAM_ADDR and interrupt-mask state.

The copied worker uses PWC1's prior dependent PIF return and the
three-stamp Count-half gate. Two reference ages, +8,256 and +288
Count, share eight programmed phases of a 48-Count period. The
13 LW cuts from +64 to +4,096 Count use the same instruction slot.
Only cached instructions and Count reads fall between the offer and
LW. A separate pair polls SI_STATUS until idle with its samples in
registers, then samples raw MI. No-store reads at +4,096 Count
measure both data addresses on the same path. The DPC Count
origin gives the actual CPU/RCP issue phases independently of the
serial phase.

The ROM checks the seeded and written values, post-read SI and MI,
and packet and ownership restoration. It checks the return against
the PWC1 serial lattice with its dependent-use aperture. At the
early cuts through +480 Count, the LW opens before the corresponding
STATUS-only visit's last busy sample and returns after its first
idle sample. At +4,096 Count the LW opens after that pair's idle
bracket. The recent-reference poll also clears at least one full
serial period later than the quiet poll at the same word and
programmed phase.

The packet carries the actual reference, store and LW Count
triplets, the post-read SI_STATUS and raw MI bounds, the first,
last-busy and first-idle STATUS observations, the raw MI bracket,
and the completion, ACK and backing words. The decoder pairs
actual CPU/RCP and serial phases and compares the full candidate
serial slots. It reports unmatched openings separately.

~~~sh
python3 -B tools/check_si_neutral_turn.py reverse.bin --reference forward.bin --check --json neutral-turn.json
~~~

[VR4300 User's Manual, §§4.6.7, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)
[SGI SI register and PIF RAM definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L803)
[Original-console qualification](qualification/si.md#posted-turn-at-the-last-two-neutral-pif-words)


### Posted PIF address selection across CPU and RCP phases

Use `RUN 559 00000010` followed by `RAW 559` on NTSC with the
Expansion Pak. The 504-visit version 4 scope runs the tagged data
write, zero-command data write and zero-command final-word write
in both visit orders. Each pairs same-word and neighbor reads
with 0, 1, 2, 3, 4, 8 or 16 executed NOPs between the common
offer and read brackets. The assembly prewarms one instruction
range and jumps into a NOP sled to keep both bus access PCs fixed.

A register-only slide selects six Count openings without writing
Count. The guest saves the actual half-Count witnesses and three
quiet RDRAM reference reads on each visit. The decoder marks the
RCP residue only when the 35/36-CPU-clock returns admit a unique
phase. It keeps the requested label and measured observations
separately. With a stalled or ambiguous reference, the data and
IRQ checks remain usable. The reported issue brackets are CPU
samples around the access, with device acceptance time unresolved.

The scope checks the read value and all 16 settled backing words
together, drains and acknowledges the fresh SI interrupt, and
checks quiet state after ACK. It restores and verifies the
original PIF packet. Control bytes stay zero in writes targeting
the final PIF word. Timing, inferred phase and either observed
write destination are exported for comparison.

```sh
python3 -B tools/check_si_posted_read.py phase-a.bin --reference phase-b.bin --json decoded.json
```

### Direct PIF load return from halted SP memory

`RUN 559 164` and `RUN 559 168` sweep opposing visit orders for an
ordinary idle PIF data-word load. The same short CPU worker runs
from warmed cached RDRAM, halted DMEM, and halted IMEM. Control
visits replace the load with a register move. The matrix crosses
an adjacent dependent consumer, zero to three padding instructions,
and six measured CPU/RCP opening phases.

PFR1 scores the caller return modulo the 96-CPU-clock serial period
and separately checks the register-only control. The raw packet
preserves the absolute clocks, the preceding refresh edge, and
the matched control's Count stamps. Decode it with
`python3 -B tools/check_si_pif_fetch.py raw.bin`.
[Qualification](qualification/si.md#pfr1-pif-load-return-from-halted-sp-memory)

## Cache refills while SI is serial busy

ID 2871 runs by default on NTSC. It compares SI idle, a direct word
write at `0xbfc007c0`, and a separate WR64B control. The word is
outside the PIF command byte. Each arm starts with the saved idle
packet. The direct arm restores the word after its drained completion.
WR64B offers the original command-free packet from a separately
rearmed RDRAM address. The guest verifies packet readback, ACK and
idle state before returning SI to the controller handler. Status
checks preserve the inherited sticky SI error bit across every arm.

The fixture stops VI after crossing an empty field and leaves refresh
enabled. It brackets a rising RI BANK edge, primes a selected row
through KSEG1, then waits until the quiet interval after refresh. The
same warmed offer PC executes SW or NOP. A register-only spacer lets
the direct write reach SI. In a separate replay, SI_STATUS is read at
the end of that spacer. The guest checks that this witness completes
before either timed opening relative to the offer. The original
VR4300 treats SYNC as an instruction slot.
[VR4300 manual, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

A DPC Count origin and the opening Count triplet resolve all six
CPU/RCP phases. Three phases run forward and three reverse the
visit order. The first and paired cuts close before reading SI or
RI. Subtracting their CPU-clock intervals isolates the second access
with the original intervening slots. The opening and closing status
witnesses show BUSY bits `0/3/1` for idle, the direct word, and WR64B.
The WR64B comparisons apply to this sampled DMA status window.

The data lines are at physical `0x1ad100` and `0x1ad110`, with
same-index victims on the `0x1af100` page. The row-hit control
primes the data row through its uncached alias. The cold I variants
fall through into an invalidated instruction line at `0x1a8800`.
The mixed case issues LW at the second word of that line, with
instructions and data on different pages in the same bank. The
guest verifies tags, returned words, and publication of the dirty
victim to backing RAM.
[VR4300 cache organization and line replacement §§11.2–11.3](https://hack64.net/docs/VR43XX.pdf#page=276)

The timed cuts for the same phase agree exactly across all three
arms on the original console. With a different-row prime and a
dirty victim, the first LW returns in 50–51 CPU clocks and the
second interval takes 70–71. The clean cross-page control retains
the same first interval and reduces the second to 38–39 clocks.
The ROM grades each phase's absolute intervals and the signed
direct-minus-idle and WR64B-minus-idle differences.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 serial-refill.z64 2871 0
python3 -B tools/check_si_serial_refill.py CAPTURE --check
```

### First LW dependency during dirty-victim drain

SFO1 extends the idle arm of #2871. Parameters 1 and 2 cover the
same six physical openings in reciprocal orders. They cross a clean
or dirty first victim with a resident first-line control. The second
load is always a cold miss at a different cache index in the same RDRAM
page as the first target. Its victim stays clean. VI is stopped and
refresh remains enabled. The unchanged different-row prime at
physical `0x1ae840` follows a bracketed RI BANK rise.

The two LWs remain at `0x801a8804` and `0x801a8820`. The adjacent
OR writes the same GPR with the same value in both arms. The
independent arm uses a prepared register and verifies the filled
line after saving its tag. First and total cuts use separate visits
and retain paired Count triplets, tags and victim backing. The
register-only delay after the first OR adds 0, 16, 20–29 or 32 CPU
clocks including any extra redirect slots. The delay goes through
warmed instructions and returns to the original second LW.
[VR4300 manual §4.6.5 and Figure 4-17](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Write buffer §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Data-cache refill §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

The dependent OR adds one CPU clock to the first cut. The second
miss absorbs that clock in the dirty arm through the +22 gap and
begins to expose it at +23, with a three-clock phase pattern.
After the floor, the dirty and clean successors retain distinct
second-access service. The test scores the first cut, the second
interval derived by subtracting the first cut, and the signed
total contrast. The measured drain floor marks a dependency in
the CPU intervals. The outgoing writeback grant is unobserved.

Default includes a 90-visit subset of the new comparison at gaps
0, 22, 23 and 32 in three RCP phases, in addition to all original
SSF1 checks. Parameter 3 exports the compact SFO1 samples followed
by the independent SFE1 sweep. Default exports the original SSF1 records
followed by the compact SFE1 records.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 refill-overlap.z64 2871 1
python3 -B tools/check_si_refill_overlap.py CAPTURE --check > decoded.json
```

### CPU instruction fetch during a pending PIF data write

SFE1 runs matched 8- and 40-instruction integer bodies at
`0x801a8800` (warmed cached RDRAM), `0xa4000200` (uncached DMEM)
and `0xa4001200` (uncached IMEM). Idle and posted arms use the
same call and return scaffold and the same body entry for each
placement. One direct PIF data-word SW replaces a NOP at the
warmed offer PC. The RSP stays halted and its DMA stays idle.
VI is stopped with an empty vertical window. The rising RI BANK
edge and guarded DPC Count origin align each visit with refresh
enabled.

The copied caller reads SI_STATUS before the opening Count
triplet and after the closing triplet. Both samples must show
BUSY bits 3 in a posted arm and 0 in its idle control. A separate
completion interval follows the measured body. It includes the
first idle-plus-MI.SI observation. Each visit verifies the return
signature, installed code and restored PIF packet. SP memory
returns to its original bytes before the test releases ownership.

The eight-slot poll stream alternates four SI_STATUS reads with four
dependent ORs. The eight-ADDIU visit supplies its same-length control.
The ROM grades each absolute body interval, both long-minus-short and
poll-minus-short differences within each SI arm, and each posted-minus-idle
contrast. The matched expectations repeat every three CPU/RCP phases.

| Placement | Opening phase modulo 3 | Eight ADDIUs | 40 ADDIUs | Four SI_STATUS reads | Poll minus eight ADDIUs |
| --- | --- | ---: | ---: | ---: | ---: |
| Cached RDRAM | 0 / 1 / 2 | 13 / 13 / 13 | 45 / 45 / 45 | 101 / 102 / 101 | 88 / 89 / 88 |
| DMEM or IMEM | 0 / 1 / 2 | 302 / 301 / 303 | 1262 / 1261 / 1263 | 386 / 385 / 387 | 84 / 84 / 84 |

The table gives CPU clocks including the fixed call and return. #1491
supplies the 30-clock slope for uncached SP instruction fetch. Default
runs all three bodies at phases 0 and 1 in reciprocal order. Parameter 3
covers all six phases. Both capture the guarded origin and the opening
triplet for every grade. The PIF write completion bracket remains a separate
diagnostic on the Count axis.
[VR4300 User's Manual §4.1.1](https://hack64.net/docs/VR43XX.pdf#page=92) ·
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-sp-fetch.z64 2871 3
python3 -B tools/check_si_serial_sp_fetch.py CAPTURE --check
```

### SI_STATUS consumer timing and posted-word retirement

#2871 argument 3 appends SPT1 after the SFO1 and SFE1 packets.
On halted SP IMEM and warmed cached RDRAM, twelve instruction slots
hold an integer sham or four SI_STATUS loads. The three load streams
keep the same issue slots and use the result immediately, one slot
later, or after the measured interval. The caller keeps every raw
load value. Idle and direct-store arms use both visit orders and
all six openings from the guarded DPC origin. The score uses
absolute durations, same-length increments and matched idle versus
posted pairs with intersecting RI age brackets.

For the adjacent and separated posted trains, each of the four raw
SI_STATUS reads must return `0x0b93` with the inherited sticky error bit
preserved. This intermediate-state check is independent of load-to-use
timing and of the busy and interrupt checks.

The timed four-load increment in IMEM is 84 CPU clocks in all
three streams. In cached RDRAM, consuming the result immediately
adds five or six clocks to the four-read train relative to the
matched independent control. Moving that use one slot later
recovers the independent timing.
[VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305)

The retirement arms use a finite IMEM sequence of four-instruction
polls with a load, mask, branch and Count stamp in the delay slot.
The first idle sample exits through a stub that identifies the
poll number. Alternating registers retain the raw last busy and
first idle statuses. Three rotating Count stamps bracket both
observations. The warmed caller reads raw MI.SI after the IMEM
return with its own bracket.

A fixed guard-word read anchors the store at +6240 Count in the
settled history or +288 Count in the recent-read history. Those
ages differ by whole 48-Count serial periods and preserve the same
offer half. The recent-read controls open polling earlier and
later at the same CPU/RCP phases. The caller checks the refresh
opportunity before the store and reads RI immediately after the
MI.SI bracket, before writing the captured stamps. Only an
ordinary PIF data word is changed. The fixture
restores the word, SP IMEM and the claimed device state.

```sh
python3 -B tools/check_si_serial_sp_fetch.py CAPTURE --poll-turn --check
```

[Original-console qualification](qualification/si.md#si_status-consumer-timing-and-posted-word-retirement)

### DPC and MI reads after a posted PIF write

#559 selectors `0x1e8` and `0x1ec` run SDT1 in reciprocal order.
The settled guard and Count-half gate come from SPT1. The neutral
PIF packet begins with a terminator, and the worker writes back the
unchanged ordinary word at `0xbfc007c4`. The fixture checks the
command byte and all 16 restored words. Halted IMEM and warmed
cached code use the same store, read and dependent-copy slots.
The idle and pre-drained controls keep their register-copy store
slots. A register-copy control also replaces each DPC_STATUS,
DPC_CLOCK or MI_VERSION load with the same dependent consumer.

Three immediate placements and the reciprocal phase rotation
cross all six CPU/RCP phases. The remaining gaps step through
the observed serial retirement window. Independent Count stamps
bracket the store instruction, first read and dependent use, and
the following branch target. A fixed store to guarded SP DMEM
has a same-length sham. The caller then bounds the SI_STATUS and
raw MI samples before publishing the trace. A separate terminal
poll observes idle SI with its interrupt asserted. The longer
parked NTSC line gives the measured sequence BANK clearance
with refresh running.

The guest grades the fixed-PC timings, DPC/MI values and dependent
copy, the next SP store and redirect, and the early IMEM busy
state. Implied store delivery and serial retirement are separate
measurements. The Count stamps bound CPU instruction execution,
and the public status and interrupt samples bound the visible
serial state. The packet retains the state near the retirement
boundary without assigning one exact internal strobe cycle.
[VR4300 User’s Manual §§4.6.5, 4.9, 6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdt.z64 559 0x1e8
python3 -B tools/check_si_posted_dpc.py mailbox.bin --check --summary
```

[Original-console qualification](qualification/si.md#sdt1-dpc-and-mi-reads-after-a-posted-pif-write)

### Fixed-slot first and successive SI_STATUS returns

On-demand #4017 SIQ1 runs the original idle SPT1 caller with
same-length control bodies at its original cached and halted IMEM
addresses. It also executes the cached body through the KSEG1 alias
of the same physical RDRAM instructions. Zero, one, two and four
SI_STATUS reads use the same four independent issue slots. The
one-read comparison moves the read from slot one to slot four.
Skipped loads execute the original integer sham. The returned words,
original integer count, idle SI_STATUS, raw MI and PIF packet are checked.

The fixed cached caller warms the complete code span. A fresh rising
RI BANK bracket selects the quiet window. The uncached arm uses the
unused SPT1 store slot for a read of the instruction row, and the
preloaded sample ledger stays in that row. The DPC origin selects the
same six phase openings in both traversal orders. The guest checks
that phase-matched openings have intersecting BANK-age bounds and
recovers the full elapsed clocks from the opening and closing Count
triplets. Scanout is stopped and the SP stays halted.

The cached perturbation moves the same DDIVU and MFLO from after
the SI slot to before it. A separate no-SI witness puts a Count tap
at the exact SI issue site. Complementary Count halves resolve the
68-clock displacement at that site, which rotates the opening
residue by two. The retained PI timing-register control has matched
integer and read arms at each issuer. All timing bands are exact at
the selected phase. The raw packet and decoder report absolute
clocks, successive differences and the first-versus-last comparison.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 siq1.z64 4017
python3 -B tools/check_si_first_return.py mailbox.bin --check
```

[VR4300 Count and load interlocks](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/si.md#fixed-slot-first-and-successive-si_status-returns)

### Single-shot SI_STATUS and MI.SI apertures

SSA1 follows SPT1 in the #2871/3 capture. Each visit uses the same
guard read, PIF store PC and +6240 or +288 Count guard-to-store
gate as the poll train. A sham replaces the PIF store with a NOP
at that PC. The rest of the path reaches a warmed cached RDRAM
copy or a halted SP IMEM copy of the same six-word body. Each
copy starts on a 32-byte boundary.

Each body takes a Count stamp, reads one register, uses the
returned value immediately and takes a second Count stamp. The
register is SI_STATUS or raw MI_INTR on a separate visit. Outer
Count triplets reconstruct the CPU-clock call and return interval
and locate the opening against the guarded DPC origin. The packet
retains both brackets, including the store close. There are no
trace stores or additional data reads between the store and the
witness. VI scanout is stopped after quiet field preparation. The
worker checks the RI opportunity before the store and samples RI
again after the witness. Completion, ACK and all 16 PIF words
are checked after the timed cut.

Each history and fetch location uses the same sweep for both
registers, with both visit orders. A run of nineteen consecutive
CPU-clock gates resolves the main edge; earlier and later gates
cover the settled controls and a later serial slot. The ROM
scores call duration and the stable early and late boundary
conditions separately. It retains every raw status in the
variable middle region. The inner Count taps bound the load
and dependent use, including instruction fetches in IMEM, and
identify an interval for the transition.

```sh
python3 -B tools/check_si_sample_aperture.py CAPTURE --check
```

The ROM also grades the first positive read in each complete sweep,
separately for both orders, guard histories, code mappings and registers.
The opening is the inner pre-LW Count tap measured from the post-SW Count
tap. SI_STATUS must reach idle by +884 Count in the settled history,
and MI.SI must reach pending by +888 Count. The recent guard shifts
both limits by +192 Count. A visit inside the earlier calibrated
aperture can still return the pre-transition state. Two earlier
one-shot gates capture the raw status before the dense edge sweep under
the same guard, offer and CPU phase checks.

[Original-console qualification](qualification/si.md#single-shot-si_status-and-misi-apertures)


### Direct PIF write slot and local MI.SI sample

SSL1 selects #2871 parameters `4` and `5` for reciprocal
ordinary post-boot visits. The guard is a dependent direct LW
from word 1. It supplies the 48-Count serial reference and its
Count half. The tested SW writes the unchanged word 0 in the
neutral packet. The store gate walks every CPU clock of a
serial period. A separate reader gate uses the same guard
reference, so shifting the store leaves the requested sample
age fixed. The opening triplet also records the CPU/RCP phase
against the independent DPC origin.

The first sweep uses early SI_STATUS reads and a subsequent
SI-only wait for a busy-to-idle bracket at each store phase.
The single-shot sweep independently selects SI_STATUS or raw
MI_INTR, with the same immediate dependent use in cached RAM
and halted IMEM. An SI_STATUS loop follows the closing Count
triplet before the trace stores. The loop records the final
busy and first idle apertures and then reads MI_INTR. Brackets
that identify a unique completion slot on the qualified
48-Count grid retain that slot. The wire register cadence
bounds the observable completion and leaves the internal
accept strobe unresolved.

The primary reader also has same-PC sham and pre-drained
controls. The pre-drained control completes and acknowledges
an unchanged-word direct write before running the same
sham store slot. Another control reads SI_STATUS before
reaching the timed single-shot gate. The ROM scores a late
sample when this earlier read already saw idle and SI IRQ
with time for MI delivery. It scores an early sample when a
later SI read still sees busy with the interrupt clear and
the intervals are sufficiently separated. A Count bracket
that can contain the transition remains observational
for the primary register value. Code placement, return
timing, guard and data checks apply throughout the sweep.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ssl-forward.z64 2871 4
python3 -B tools/scope_mailbox.py select accu64.z64 ssl-reverse.z64 2871 5
python3 -B tools/check_si_sample_late.py forward/mailbox.bin --check
```

[Original-console qualification](qualification/si.md#ssl1-direct-pif-write-and-local-mi-sample)

## SI completion during CPU polling

IDs 586 and 587 queue the same empty Joybus transaction. The SDK's normal
SI handler services both DMA directions and sets a completion flag through
the callback. The guest polls only that RAM flag for up to 131,072 iterations.
The second arm reads CP0 Count before checking the flag each time. The first
arm executes a NOP at the same point. Both report whether the callback ran
by the end of the loop.

The cleanup has its own bounded Count-based drain and restores SI_DRAM
once the callback has run. Any completion during cleanup comes after the
scored sample. The tests use an empty PIF command and need no controller.
[Test cases](../src/si/si_irq_wait.c) · [Polling loops](../src/si/si_irq_wait_program.S)

## Default cartridge EEPROM observations

The default suite reports the cartridge EEPROM capacity and timings in CP0
Count. The timing observations apply when the cartridge identifies as
4 Kbit or 16 Kbit EEPROM.

| Test ID | Observation |
| --- | --- |
| 588 | EEPROM capacity in eight-byte blocks. A value of zero indicates no recognized EEPROM. |
| 589 | One eight-byte read, from the write-DMA issue through the read-DMA interrupt. |
| 590 | One eight-byte writeback of the original bytes, from write-DMA issue through the poll that sees ready. A readback verifies the original bytes afterward. |

Tests 589 and 590 skip with reason `0x02000000` when a completed
STATUS exchange returns an unrecognized device type.

The initial STATUS failure word includes the original PIF
receive header in bits 8–15. Bits 16–17 identify an SI DMA failure
(`0x10000`), a completed exchange with no reply (`0x20000`), or another
receive-header error (`0x30000`). On a no-reply result, one read-only
STATUS retry sets `0x40000` if a recognized EEPROM answers. The ROM still
reports the first request as `DIFFERENT` and stops before attempting a
write. For example, `0x68301` records an initial `0x83` header followed
by a recognized reply. In #590, `0x101`, `0x201`, and `0x301` report
failure reading the original block, polling readiness after the write,
and reading the block back, respectively.

### Staged read-only 4 Kbit EEPROM pairs

`RUN 589 00000004` and `RAW 589` capture the padded channel-4
STATUS packet followed by an eight-byte READ of blocks
`0x30–0x32`. The first command bytes of STATUS are
`00000000ff010300fffffffffe`. The stock-shaped READ starts its
header after the four skipped channels and reserves eight zero
reply bytes. A matched READ control inserts one FF ahead of the
header. Only opcodes 0 and 4 are issued.
The scope checks the reply, cursor, fresh interrupts and ACKs,
and compares the complete 512-byte save before and after the run.
The unparameterized #589 timing and #585 write controls are
independent.

Every command uses a WR64B-IRQ-to-RD64B delay of 0, 8,192 or
30,720 Count. For each delay and READ shape, reciprocal groups
run back to back or pace each completed READ from its recorded ACK
by a 12 ms software Count wait. The guest stamps the pacing window separately
from each DMA aperture. The pacing arm measures a fixed delay
between pairs. Game scheduler delivery remains a separate measurement.

```sh
python3 -B tools/check_si_startup.py 589.bin --reference cold-2/589.bin --json decoded.json
```

[Console qualification](qualification/si.md#startup-si-reset-and-read-only-eeprom)

### CPU interrupt delivery for read-only EEPROM

Use `RUN 589 00000008` and `RAW 589` for the SED1 packet. It
contains 240 reciprocal STATUS and block-`0x30` READ visits.
Each visit records WR64B and RD64B independently. Six post-anchor
NOP delays vary CPU issue phase. The 12,288 and 34,816 Count
RD64B deadlines are relative to the closing WR64B issue stamp.
The packet retains the actual launch and both SW brackets.

- The raw arm holds CPU delivery disabled and brackets the last
  negative and first positive MI.SI reads.
- The hot arithmetic loop and Count wait each have an ACK-and-return
  arm with no handler MMIO reads. The general exception vector stamps
  Count and the handler records Cause, EPC, and both sides of the ACK
  store. The first instruction after ERET stamps Count before it
  replays the original EPC. A later stamp records foreground progress.
- Each loop has a separate ACK-observer arm. It brackets the first
  MI.SI read returning clear after the ACK. Its foreground time
  includes the additional observation.

Only SI is enabled in MI_MASK. CP0 timer delivery stays masked,
and Cause retains any masked pending bits. The scope checks the
delivered exception, EPC, foreground progress, settled cursor, PIF
reply and guards, and the same full EEPROM contents before and after.
The unparameterized #589 row, SIS1 raw deadline scope, and #586/#587
waits remain independent controls. The CPU resume stamp measures the
authored exception path. The game kernel and message receive path
have their own scheduling costs.

```sh
python3 -B tools/check_si_eeprom_irq.py 589-00000008.bin \
  --reference cold-2/589-00000008.bin --json compared.json
```

[Console qualification](qualification/si.md#cpu-irq-delivery-for-read-only-eeprom)

### EEPROM STATUS and the next WR64B recovery

**#4168 EPR1** measures the next WR64B after a completed RD64B.
Four separate SI transfers upload and download a predecessor
packet and then upload and download the same block-`0x30` READ.
The predecessor is padded STATUS, unpadded STATUS, or a channel-5
STATUS with untouched receive bytes. Full scopes add a READ
predecessor and a matched dwell that omits the STATUS download.
They also move the STATUS download and its ACK independently.
Only read-only Joybus commands run.

The assembly sampler warms its complete path before taking a fresh
rising RI BANK bracket. It gates each DMA offer to the guarded DPC
origin and retains the Count issue, raw MI.SI and ACK brackets, the
final cursor and both IRQ state reads. The four fixed buffers retain
the actual transmit and receive bytes and adjacent guards. Video is
quiet and refresh remains enabled. The signed spacing is measured from
raw completion before the ACK, with CPU interrupts masked.

EPR1 records the inherited SI DMA-error bit before preflight. It
checks that the bit is preserved at every DMA completion, after every
ACK, and after fixture restoration. Busy-write tests can leave this
bit set until reset.

Default crosses the three STATUS shapes at short and long gaps in
all six phases on direct NTSC SummerCart64 with 4 Kbit EEPROM.
Parameters 1 and 2 expand the matrix in opposite orders. Parameters
3 and 4 use the same orders with save emulation disabled. In those
scopes the channel-4 STATUS and READ return receive headers `83` and
`88`. Each profile checks the reply it is configured to receive.
The ROM scores the next WR completion aperture and retains final
READ service for inspection.

```sh
python3 -B tools/check_si_eeprom_recovery.py mailbox.bin --check
```

[Console qualification](qualification/si.md#epr1-eeprom-status-and-the-next-wr64b-recovery)

## Cartridge EEPROM write timing

ID 585 is an on-demand Joybus channel 4 test. It probes EEPROM
identity and reserves eight private blocks `0x30–0x37`. The two
neighboring blocks must contain the dedicated fixture markers
`ACCU64-E` and `EPROM-01` before the guest issues any writes.
The guest backs up all eight blocks, checks both markers, verifies
each study payload, and restores and rereads the original data.
The same cleanup path attempts restoration after a guarded fault.

For a flashcart, build a fresh cartridge with
`N64_ROM_SAVETYPE=eeprom4k`. Use
`python3 tools/eeprom_fixture.py ACC64EE.eep` to create an isolated
512-byte image and assign it to the test cartridge's save slot.
Select `RUN 585`. The row is intentionally skipped during ALL and
FAST. The hardware capture reads back the complete named save
after reboot. The X7's timing is recorded as a distinct backend
from a cartridge with a retail EEPROM device.

The single-block matrix crosses three RD64B issue gaps with two
command-5 packet shapes in forward and reverse order. The immediate
arm issues RD64B as soon as the WR64B interrupt is acknowledged.
The other arms wait in cached code until 8,192 or 49,152 Count
after observing raw MI.SI for WR64B. The Count brackets retain
the actual idle gap and each transfer's issue-to-IRQ time.

One packet places `FE` after the reply byte. The padded packet
places `FE` in the reply byte and sends zeros after it through
byte 62. Channel, opcode, block, payload, and the execute byte
match. Both packets use block `0x30` and the same replacement
value. The guest restores and verifies that block between
timed writes.

Each write logs the accepted reply, then sends separate status
commands after RD64B and ACK. The trace retains the first status,
last busy status if observed, first ready status, and poll counts.
A ready reply on the first poll gives an upper bound from the
write RD64B interrupt and leaves the earlier programming phase
unresolved.

Eight paced writes send two copies of a synthetic four-block
payload. They wait 12 ms in cached code after each write reply,
including the final quiet interval, and separately record the
first issue, final write IRQ and final status. The controller
receipts motivate the schedule. The guest uses only authored
blocks and packets. The score checks replies, readback and
restoration, with timing spans retained for the identified
backend.

[Raw report format](results.md#text) ·
[Console qualification](qualification/si.md#eeprom-reply-gap-and-packet-shape)
## RD64B contention with a dependent CPU load train

**#2517 (SBA1)** runs the terminator-only Joybus exchange on NTSC
with the Expansion Pak installed. The guest uploads `FE 00 … 00`
with the ordinary execute bit, then settles a separate first read
before measuring repeated RD64B service. VI crosses an empty
vertical window before stopping. Refresh stays enabled. SP, DP,
AI and PI are idle.

The cached scratch runner uses #997's 64-node KSEG1 ring at
physical `0x206000` and its 16-LW unroll for 4,096 dependent
loads. Each matched dry visit substitutes a NOP at the RD64B
offer PC. The guarded destinations are `0x206480` on the ring's
2 KiB page, `0x246480` on another page of the same 1 MiB region
and `0x3b6480` in another region. The destination page offset
stays fixed. These address relationships leave the hardware bank
mapping open. #997 remains the independent Default and menu control.
[VR4300 manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 Programming Manual, Chapter 8](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-01.html)

Independent visits record the first and last destination-word pairs
and SI state. The state visit records changes in the
public cursor, full SI_STATUS and raw MI.SI. The publication visits
bracket the old and new eight-byte values at one address each.
Arguments 1 and 2 use those apertures to schedule four-load windows around the two observed
edges and at three positions between them, with early and settled
controls. The second argument starts
with the opposite reciprocal order. The timed load windows contain
no SI or RI status polling. The guest checks the dependent chain,
every destination word, both guards, terminal cursor, IRQ and ACK.
It scores the two publication brackets and their separation along
with the dry 4,096-load interval.

The decoder keeps every dry/active pair, the signed Count delta and
actual opening and closing ages. Publication observations use their
own visits because observing the destination can change memory
service. Compare menu and cold packets separately.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 2517 1
python3 -B tools/check_si_bank_aperture.py raw.bin --check
```

## WR64B source read window

**#2523 (SWW1)** uploads a 64-byte packet beginning with `FE` and
ending with a zero PIF command byte. The two ignored tag locations
are word 1 at byte offset 4 and word 14 at byte offset 56. Each
visit changes one tag with an uncached word store. The source is
eight-byte aligned and guarded on both sides. The scanout crosses
an empty vertical window before stopping, and normal RDRAM
refresh remains enabled. The test uses NTSC.

The copied, warmed runner keeps the launch, marker and raw MI.SI
polls in one instruction-cache footprint. The before-launch
marker precedes the Count-only launch gate. After launch, MI polls
retain the last clear and first set brackets in registers. The
no-store row patches a NOP at the same marker PC. The settled
after-IRQ row schedules its store from the observed raw IRQ. The
packet records the actual Count brackets at the CPU's WR64B issue
and the marker, with a separate stamp after the marker's SYNC.
The timing concerns the sensitivity to the CPU store. The
VR4300's posted write buffer leaves exact RDRAM acceptance open.
[RCP SI registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)

The test observes PIF RAM with SI idle after the raw IRQ and ACK.
It checks every PIF word, the source and its guards, the prepared
cursor, the final cursor at source plus 56, and status before and
after ACK. The original and replacement values distinguish the
two outcomes. The packet uses no Joybus command, and the fixture
restores the previously idle PIF bytes.

Argument 1 walks the launch offsets and tags in both directions.
Argument 2 starts with the reverse order. The unparameterized
Default row tests both tags before launch, during the transfer
around +530 Count, and after IRQ, with a matched no-store control.
The ROM scores the distinct tag outcomes in the stable parts of the
sweep and checks the IRQ bracket. The decoder reports the last
replacement and first original tag in each sweep, with both
observed marker brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 2523 1
python3 -B tools/check_si_write_window.py --check mailbox.bin
```

[Console qualification](qualification/si.md#sww1-si-wr64b-source-read-window)

### PIF parser padding carries

**#559 PPC1** uses `0xd0` for the compact sweep and `0xd4` for
the full sweep. Each upload uses the same aligned RDRAM source.
The packet begins with a run of `ff` padding bytes and an `fe`
terminator before channel zero. The tail is constant and guarded,
and byte 63 is the only control byte. Command-0 visits use the
same byte layouts with zero or 24 padding bytes.

The sampler warms its full fixed image and uses a dependent PIF
tail-word load as the serial phase origin. It brackets the WR64B
offer, busy clear and raw MI.SI separately. After the upload it
acknowledges SI and opens a dependent read of the same tail word
at +128 or +24,576 Count from the completion observation.
The shared RI rising-edge bracket stays outside the timed
transfer. The reverse visit preserves the sampler and runs the
same cells in reverse order. The direct load exposes preparation
without adding the wire service of an RD64B transaction.
[VR4300 User's Manual §6.3.3](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164) ·
[§12.5.4, uncached accesses](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305)

The disassembled padding path suggests a double nibble advance
and additional work when the pointer carries. The guest requires
the first pre-WR Count tap to be 192 CPU clocks after the first
guard-close tap. The first eligible early close from that guard
is at SM5 word 96 for command 0 or word 175 for command 1, plus
11 words per padding byte and seven per eight-byte carry for
command 1. Each early close must reach that slot within three
CPU clocks of dependent-observer skew. The packet retains any
additional late periods. The guest also checks the realized
phase, raw IRQ, packet and upload restoration, and the settled
dependent LW latency floor.
[SM5 parser disassembly](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/main/pif.sm5.asm#L1062-L1096) ·
[Sharp SM5 instruction timing](https://ultra64.ca/files/other/CIC/n64_cic3.pdf#page=23)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pif-padding.z64 559 0xd4
python3 -B tools/check_si_parser_padding.py --check mailbox.bin
```

[Console qualification](qualification/si.md#ppc1-padding-and-pointer-carry)

### Four-instruction SI polling and direct-word recovery

On-demand #4059 (SLR1) keeps the PIF command byte untouched. It
uses an ordinary dependent read from `0xbfc007c8` as its serial
reference and changes only the data word at `0xbfc007c4`. The
guarded fixture preserves the other 15 words, SI_DRAM_ADDR, SI_ERROR,
and the incoming SI interrupt mask. It verifies fresh MI.SI on the
store visits, acknowledges the interrupt, and checks restoration.
The scope runs after boot on NTSC, with automatic refresh enabled,
VI stopped after an empty field, and the SP halted.

The same copied CPU worker runs from warmed cached RDRAM and from
halted SP IMEM. The store opening and SI_STATUS poll use fixed
offsets in each copy. Three or seven issue slots separate the store
from the first SI_STATUS load. The loop contains one load, the
IO_BUSY bit test, a branch, and a register-only increment in the
delay slot. A bounded signed counter protects against lack of
progress. Separate visits capture the first raw status, one already
idle poll, four forced idle polls, and a register-only no-poll arm.
The fixed-count visits preserve the four-opcode body.

The ROM grades the difference from one to four idle polls at 40–41
Count for cached code or 211–212 Count for IMEM. It uses the matched
single idle poll as the opening control for each active loop. Subsequent
polls are charged 27 CPU clocks in cached code and 141 in IMEM, with
an allowance for the first response and Count quantization. The phase
and opening must match before this comparison. Poll counts, reply
ages and the earliest raw status tap remain independent observations.

After the last status access, the direct reply is a dependent LW
with 21, 22, 23 or 64 register-only slots in the preceding train.
The reply has a fixed PC. Report the opening and close both from
the original data-word reference and relative to the last status
return marker. That Count marker follows status return. It leaves
the instant of IO_BUSY deassertion within the polling aperture.
Raw MI.SI is a separate post-drain observation.

Selectors `0` and `1` reverse the complete visit order. Selector
`1` also staggers the store target by one CPU clock. The packet
records the fresh RI BANK bracket, the original Count triplet
and its half relative to the guarded DPC origin, and the actual
store bracket. The individual uncached-worker Count samples leave
their halves unresolved. Treat the initial 156, 384 and 8,400
Count settings as requested ages. Use realized brackets to compare
arms and to distinguish a moved status observation from a moved
absolute reply. [VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) · [Uncached access, §12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 loop-release.z64 4059 0
python3 -B tools/check_si_loop_release.py mailbox.bin --table --check
```

[Console qualification](qualification/si.md#si-four-instruction-loop-release-and-direct-word-recovery)

#### Absolute poll count across the serial period

#4059 selectors `8` and `9` sweep 96 programmed CPU-clock openings in
reciprocal order. The dependent data-word read and rising RI BANK
bracket establish a post-boot epoch. A cached Count gate waits for the
selected age, with either Count half, then dispatches to fixed halted
IMEM. The SW and period use their measured clocks from that epoch.
The dispatch groups nearby programmed ages into the same observed
IMEM openings. Each group has an independent Count replacement at the
SW PC, a no-store visit, one visit that stops after the first status,
and one visit that counts until IO_BUSY clears.

Two register-only instructions follow the SW. The polling branch
increments a bounded count in its delay slot. The last status value
and Count are available directly. A taken penultimate branch proves
that the preceding read saw IO_BUSY. The calibrated 141-clock loop
spacing projects its return marker. The dependent reply supplies a
separate serial-slot observation. The ROM requires a common observed
opening and grades the loop extension from its no-store control.

Selectors `0xa` and `0xb` run independent SI_STATUS, MI.SI and Count
replacement visits through a register-only IMEM delay. Each visit makes
one observation at the fixed tap PC. The replacement bounds the issue
of that load, and the dependent Count close includes its return.
Selectors `0xc` and `0xd` issue the PIF SW from a cached branch delay
slot before entering the same IMEM spacers, polling body and reply. Use
overlapping SW-PC observations when comparing its results with the
ordinary IMEM store. Selectors `0xe` and `0xf` move the offer nearer the
preceding read with the original IMEM path.

Use cold selection with the neutral saved PIF packet and the clean SI
state used by the parent fixture. The period and independent tap
matrices are on demand. The command word, ACK, error, saved data and
SI_DRAM_ADDR guards apply to every scope. The CPU samples bracket
observable progress. They leave internal serial acceptance and exact
status latch time unresolved.
[VR4300 Count, uncached accesses and jump/branch instructions, §§6.3.3, 12.5.4 and 3.2.3](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 poll-phase.z64 4059 8
python3 -B tools/check_si_poll_phase.py mailbox.bin --check --compare
```

#### RSP command and data competition at a settled SI word

SLW1 extends #4059 with selectors `0x20`–`0x29`. Each pair uses
reciprocal visit orders. Selectors `20/21` observe the frozen DPC_END,
SP DMA busy and the destination word in separate CPU visits. Selectors
`22/23` and `24/25` sweep the cached SW against the RSP register offer
and the one-qword SP DMA respectively. Selectors `26/27` repeat the
comparison with the original IMEM offer. Selectors `28/29` sample the
DMA busy flag or staged destination from the resident RSP at one
programmed tap per visit.

The preceding dependent PIF read opens the serial axis. The guarded
DPC origin and Count triplet identify the CPU/RCP reference phase.
The warm caller primes RDRAM and releases the RSP from separate
Count gates. The final gate still dispatches to the original SLP2
SW PC and worker. The measured release stamps, CPU opening and
same-PC Count replacement are retained independently. The two DMA
primers read the delivery row or its adjacent row. They share the
same request position in the resident IMEM image. RSP instruction
memory, the DMA destination and the RAM qword remain disjoint.
The register-only competitor offers a frozen empty DPC range.
[VR4300 Count and uncached accesses, §§6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

Independent status and MI.SI taps enclose release. A separate counted
visit returns the dependent PIF word. Each visit checks the ordinary
word, all other PIF words, SI error, IRQ, ACK and SI_DRAM_ADDR. The
competitors check their terminal PCs, status, expected DPC cursors and
guarded DMA data. The ROM grades the far status and IRQ endpoints.
The interior observations retain each admitted phase and outcome.
The DPC and DMA probes are visibility witnesses for different RCP
traffic. The example SI block diagram motivates testing whether command
and data timing can be distinguished at the serial boundary.
[US6593929B2, Fig. 42](https://patents.google.com/patent/US6593929B2/en)

### Direct PIF word write pairs after visible idle

On-demand #4059 selectors `2` and `3` use two ordinary data words at
`0xbfc007c4` and `0xbfc007c8`. A dependent read from `0xbfc007cc`
supplies the serial reference after a fresh RI BANK bracket. The warm
cached sampler waits 8,400 Count from this reference before the first
store or its register-only slot. The second offer is programmed at
several separations from 960 to 4,080 Count, all whole multiples of the
48-Count serial period. The two traversal orders add a one-CPU-clock
stagger. The Count triplets retain both offers' actual ages and phases.

The early status and MI.SI taps precede the second offer by 96 Count.
A second 960-Count arm moves that admission tap to a 64-Count lead.
The second operation runs after the first write is visibly idle
and its raw MI.SI has been acknowledged. The no-first control uses the
same acknowledgement slot. An arm held by the admission check records
its first transfer only. The independent first-only visit supplies a
narrower baseline completion bracket. The direct-LW sibling uses the
same second instruction slot and records its dependent return.

Separate taps bracket IO_BUSY clear and the raw MI.SI observation, with
the initial status and first two polling starts retained. The timestamp
brackets capture the CPU's observations of these edges. At the
1,200- and 1,392-Count separations, the ROM grades the paired last-busy
tap later than the sham-first clear bracket. Each check requires equal
measured reference and offer phases. Data guards
verify both words, the remaining PIF RAM, and restoration after full
settlement. SI_ERROR, SI_DRAM_ADDR and the original interrupt mask are
checked separately. The PIF command byte is untouched. Scanout is
stopped and automatic refresh remains enabled.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Uncached accesses, §12.5.4](https://hack64.net/docs/VR43XX.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 write-pair.z64 4059 2
python3 -B tools/check_si_direct_write_pair.py mailbox.bin --table --check
```

#### Direct-word admission and reciprocal recovery

#4059 selectors `4`–`7` cross traversal order with the one-CPU-clock
stagger. Selectors `4` and `5` run forward at staggers zero and one.
Selectors `6` and `7` run the same matrix in reverse at those staggers.
Each row uses the existing dependent PIF reference and the guarded DPC
Count origin. Automatic refresh stays enabled and scanout stays stopped.

For a +960 Count second slot, the cached worker moves the pre-offer
SI_STATUS opening from +864 through +896, one Count at a time. It
independently gates the MI.SI load at +924 with the same Count half
as the first slot. ACK follows in the same instruction path whenever
the two observations admit the visit. The worker holds the MI and
ACK witnesses in registers through the second slot and then records
them along with that slot's Count triplet. The sham-first write and
dependent-load controls share this schedule.

The first-only control and the +1200, +1392, +1536, +1632 and +1680
anchors use the original DWP1 worker and adjacent pre-offer taps.
This retains the normal ACK schedule for the order and half-clock
crossover. Both workers use the same scratch address. The v3 header
identifies the +960 sampler PCs and the fixed-MI row flag identifies
its visits. The original decoder selectors expose the anchor worker
PCs.

The ROM checks actual SI and MI openings, ACK completion, second-slot
admission, settled data publication and the existing two interior
signed contrasts. At the edge, an idle SI_STATUS sample and a ready
MI latch are separate conditions. Compare both raw samples and their
brackets before assigning the cause of a held offer. Use the recorded
return phases and IO_BUSY brackets when comparing an accepted early
pair with the interior controls. The CPU reference fixes the issue
schedule, and the PIF's background service phase remains observational.
[VR4300 Count and uncached access, §§6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 write-admission.z64 4059 4
python3 -B tools/check_si_direct_write_pair.py mailbox.bin --table --check
```

### Independent SI word release, IRQ and read recovery

**#4059 SWE1** selectors `0x10` and `0x11` traverse the same
matrix in opposite orders. Cold-select with the neutral PIF RAM
packet, quiet NTSC video and the direct-SC64 controller fixture.
The PIF end marker, data words and zero command byte are checked
before the scope. The full matrix is on demand and uses that saved
cold PIF context.

The cached branch-delay SW at `0x80278410` and its first two IMEM
instructions use SLP2's placement. The shared caller warms the
fixed cached sampler before the fresh RI BANK bracket and dependent
PIF word-2 reference. A second word-2 LW moves by whole 96-CPU-clock
periods. The packet keeps its actual opening and dependent return.
The store opens on a separate gate in the same epoch, with a Count
replacement at the SW PC on an independent visit.

The final gate fixes one cached load PC and its absolute opening
while the store is translated. Each visit reads SI_STATUS, raw MI,
or the PIF data word, or executes the matching sham. There is no
status poll or acknowledgement between the store and the timed
load. The Count triplets and a dependent OR bracket the chosen
load. In-flight SI_STATUS exposes raw serializer fields. The scope
grades IO_BUSY at independent early and settled cuts and checks
error and idle after drain. It also grades the separate MI.SI
brackets at those endpoints, the cached SW cut, the dependent PIF
read floor, the saved packet, and acknowledgement and restore
guards.

For the 5376-clock settled history, slot 114 is the late-side guard.
Its independently substituted SW PC opens at least 173 CPU clocks
after the scheduled epoch across the two Count halves. Slot 96 also
grades the interior when the guarded DPC-relative phase is 0 or 3
and the matching SW-PC cut places it at +157 or +158. The phase-5
control has a different SW cut at slot 96. Slot 94 and other
near-transition openings remain diagnostic.

At each graded interior opening, independent loads at +1907 must
see IO_BUSY set and MI.SI clear. The dependent posted PIF read
issued at +1707 may close at +5568 or later, with the original upper
bound. The recorded prior opening and return distinguish the nominal
settled read from a one-period deferral. Both leave the timed SW and
tap gates anchored to the original serial epoch. Each traversed
opening is graded independently. The paired no-store read retains
the original data and timing checks. Later reply variation and the
order of the BUSY and IRQ edges remain diagnostic.
[VR4300 Count, branch delay slots and uncached accesses, §§6.3.3, 3.2.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 word-edges.z64 4059 10
python3 -B tools/check_si_word_edges.py mailbox.bin --check
```

#### Cached SI store before or in a redirect delay slot

**#4059 RSC1** selectors `0x12` and `0x13` compare four routes in
reciprocal order. The same warmed SW PC follows the pre-store
Count stamp by two cached instruction slots. The route exchanges
the preceding jump and following register-only slot, so the SW
is either before the jump or in its delay slot. The jump targets
are the same four instructions in cached memory and halted SP IMEM.
Both lead to one delayed cached observer. A Count replacement at
the SW PC is captured on a separate visit and can include the IMEM
instruction supply delay. The projected write opportunity and
the replacement bracket are both retained.

The original PIF reference, guarded DPC origin and fresh RI BANK
bracket establish the epoch. The additional dependent word-2 read
has a settled or recent opening. The ROM records its observed
return as well as the status, MI.SI or reply opening and close.
One observation executes per visit. The worker leaves polling,
packet readback, ACK and restoration outside the measured path.
No-store visits use the same branches and are checked for quiet
status, clear MI.SI and unchanged data.

The ROM separately grades the SW replacement and the earliest
allowed dependent reply. The qualified late delay-slot route to
IMEM must still have IO_BUSY set and MI.SI clear at +1907 CPU
clocks. Matching phase-2 SW-first routes on the late part of the
sweep must already show MI.SI. The phase-2 recent-read controls
have later reply and register guards. Whole-period deferrals,
unresolved register transitions and the exact latch order remain
in the packet. The measured reply separation does not timestamp
internal SI acceptance. [VR4300 Count, branch delay slots, and uncached accesses, §§6.3.3, 3.2.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

RSC1 uses a cold, command-free PIF seed and runs on demand. A
deliberate second overlapping store can leave the SI error latch
set after ACK and restoration. The existing SWS1 scope documents
that collision separately.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-redirect.z64 4059 12
python3 -B tools/check_si_word_edges.py mailbox.bin --check
```

[Console qualification](qualification/si.md#rsc1-cached-si-store-and-redirect-timing)

#### Cached target supply after a posted SI store

**#4059 SUL1** selectors `0x14` and `0x15` visit the same matrix in
opposite orders. The first target instruction sits at word seven of a
32-byte I-cache line. The next instruction opens the following line.
The ROM warms both, invalidates at most one, and records both tags
before launch and after return. The target address, instruction bytes,
and warmed observer stay fixed. The two target Count reads can both
be delayed by a miss on the second line, so their brackets measure
execution delay in the pipeline.

The fixture reuses the neutral PIF word, settled prior read, BANK
bracket, and original SW PC from RSC1. It sweeps slots 86 through 114
with SW in the cached JR delay slot or immediately before JR. Separate
visits measure the SW replacement, no-store reply and registers,
posted dependent reply, and SI_STATUS and MI.SI at +1907 and +1967 CPU
clocks. Every visit checks its pre-store aperture, target supply, and
drained state. It restores the original PIF word and acknowledges SI.
Whole-period deferrals of the prior reply keep their recorded return
class when the pre-SW aperture stays fixed.

The warm targets have exact Count brackets for each Count half. A
cold target must refill and delay both stamps. The SW replacement
stays two projected CPU clocks after the pre-store Count with SW
before JR, and takes longer in the delay slot when either line is
cold. The reply floor is +3744 without SW and +5472 with SW. At slot
114 in measured phases 0, 2 and 3, a sufficiently late cold target
in the delay-slot route raises the reply floor to +5568 and requires
IO_BUSY set and MI.SI clear at the independent +1907 taps. This guard
uses the nominal and first deferred prior-return classes. Other
interior and +1967 observations remain in the packet. Moving the
reply by one serial period constrains the observed response, and
the brackets leave the internal ordering unresolved.

SUL1 runs on demand with the cold neutral fixture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-target-supply.z64 4059 14
python3 -B tools/check_si_word_edges.py mailbox.bin --check
```

[Console qualification](qualification/si.md#sul1-cached-target-supply-and-si-response)

#### SI reply acceptance with a fixed slot-102 write

**#4059 SCX1** selectors `0x16` and `0x17` traverse the same
cold matrix in opposite orders. They keep the SUL1 store and
observer PCs, with both target lines warm or only the second
line cold. The cold second line also has a SW-before-JR control.
The copied caller adds either zero or eight serial periods to
the initial wait after the rising BANK bracket. A new Count
triplet brackets the launch of the reference PIF read. Its
dependent return anchors the serial residue, and the guarded
DPC origin labels the CPU/RCP phase. The settled prior read,
pre-SW aperture and observer issue remain separately checked.
The packet retains their absolute Count stamps for matching.

The RDS1 history search identifies a guard position near its
offer. SCX1 leaves a settled prior read and separate write and
read gates between the reference launch and the observation,
so the extra BANK-relative delay is a controlled input. The
actual background exchange position at the final observer
remains unresolved.

The dependent word reads cover early and late controls and the
transition near +3500 CPU clocks. The closest issue cuts
around that transition are six clocks apart. Independent
SI_STATUS and MI.SI visits cover the earlier write-completion
interval and the later read-acceptance interval. No-write and
no-read visits distinguish reply deferral from a shifted observer
gate or an earlier status transition. The ROM checks source
data, cache tags and Count brackets, clean completion, quiet
controls, and PIF restoration and ACK. It checks the reply
duration floor and serial residue and admits a whole-period
deferral. Relative register transitions and the internal cause
of a shifted reply remain observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-context.z64 4059 16
python3 -B tools/check_si_word_edges.py mailbox.bin --check
```

[Console qualification](qualification/si.md#scx1-si-reply-and-release-across-reference-delays)

#### Guarded SI store and immediate read recovery

**#4059 GSO1** selectors `0x18` and `0x19` run the cold
neutral word fixture in reciprocal order. The copied caller
uses the DLH1/PXS1 consecutive-read encoding to identify
guard position 75 or 76. The packet retains the complete
32-close history ring with data and Count triplets. The final
matched close is the timing origin and there is no intervening
PIF access before the test store. The hardware DPC origin
labels the CPU/RCP phase. [VR4300 User's Manual §§6.3.3 and 12.5.4](https://hack64.net/docs/VR43XX.pdf)

The store uses the same PC and target instructions as SCX1.
The copied caller sets the pre-store gate from the selected
guard, counts the opening and two target instructions, and
records both I-cache tags before and after the use. Candidate
78 starts at the existing PST1 opening of 1104 CPU clocks
from guard 76. Whole-word translations exercise candidates
77, 79 and 81. Guard 75 reaches the same candidate 78 one
word later from its close. The fine cuts vary the opening
by six CPU clocks on either side at the same DPC residue.

A dependent read issues at +1707 from the local marker, then
four immediate dependent reads retain the response sequence
before restoring the saved word and acknowledging SI. The
separate SI_STATUS and MI.SI visits issue at +1867 and +1937.
A short no-read visit and a replacement at the SW PC preserve
the independent opening and refill controls. Read-only BANK
brackets span launch through completion. A changing BANK bit
over the short control bounds a refresh opportunity within the
whole interval. The brackets leave its exact overlap with the
target refill unresolved.

The ROM checks the known suffix, guard-relative gate, cache
state and timing, serial residue, data, acknowledgement, and
the exact five no-store closes from the PXS1 continuation.
For a posted write it checks the earliest reply allowed by
the prompt PST1 path and bounded, serial-aligned immediate
recoveries. Register samples that close before the earliest
terminal edge must show busy and clear MI.SI on their
respective visits. Which admissible path explains a
particular late reply remains a measurement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 si-guarded-offer.z64 4059 18
python3 -B tools/check_si_guarded_offer.py mailbox.bin --check
```

[Console qualification](qualification/si.md#gso1-si-store-after-a-recognized-pif-guard)
