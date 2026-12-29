# Read, export, and decode results

## Read the screen

A full run shows a four-second summary, then displays each packed multicolor
grid for about ten video fields. Each grid holds up to 14 report pages,
or 140 test rows. After a Default run, the auto-pager follows the grids
with the calibration traces, then switches to the text list and advances
every three seconds. Press **B Back** during the traces to return to the
results. In the text list, **B** pauses or restarts the multicolor pass.
**D-left/D-right** steps through the current view manually and pauses the
auto-pager. Startup observations retain the original boot snapshot on reruns.

For [CPU/VI clock drift](vi-fetch-timing.md#reading-the-clock-rows), open
#174 (boot), #19 (early) and #65535 (late) for signed ppm and bounds.
Archived reports use #3999 for the late reading.
#175 gives the time from the loader's Count reset to suite start in ms.

The summary and the first packed results screen include a capture
identity. Per-test and cold-scope optical traces start with a capture
identity page before the data. Record from that page through the end
of the export. The decoder exposes the data under `summary.identity`
for suites and `identity` for traces. The video decoder also lists trace
headers under `trace_headers`, even when a recording ends before the data.

Capture identity includes the ROM header's CIC CRC1 and CRC2, build
label, flashcart signature and version fields, USB cart family and
status, RAM bytes, TV type, reset type, and the controller mask and
styles for ports 1–4, and the raw CP0 PRId and COP1 FCR0 words (`cpu_prid`
and `cpu_fcr0` in JSON).
The low bit of the mask represents port 1.
Styles follow RDK's numbering (0 none, 1 N64, 2 GameCube, 3 mouse).
Accu64 samples controller state at startup or immediately before a
menu or USB rerun. The reset type describes the last system reset.
For startup-sensitive comparisons, record the launch method and
the flashcart menu version when known.

The splash and summary header show the ROM build identifier. The summary
counts exact matches, in-range timings, expected faults, and recorded
observations as passes.
Failures include mismatches, out-of-range timings, unexpected faults and
skips, configured batch exclusions, and missing observations from tests
that are no longer pending.
Each test counts at most once toward the pass and fail totals. A mixed
test with passing behavior contributes to both Exact and Timing, so the
section counts can sum to more than the number of tests. It passes overall
only when both checks pass.

- **Exact** compares observed and expected words. A mixed behavior/timing
  test whose functional checks pass counts as an exact match, including
  when timing fails. Functional failures count as exact differences.
- **Timing** compares a measurement with the inclusive range from original
  hardware. The detail view shows the signed offset from the midpoint,
  rounded toward the lower endpoint, and the signed distance outside the
  range. That distance is zero within range.
  Mixed tests retain a numeric bound miss, including for median and majority
  checks. Tests marked `[ppm]` report a normalized signed miss against zero;
  see [timing units and scoring](timing-scoring.md#common-measurement-scale).
- **Observed** records a value without comparing it with a reference. The
  summary excludes `default` and `conf` skips from the missing count.
- **Skipped** shows `default` for expected skips, including Fast omissions,
  runtime exclusions, and missing fixtures. It shows `conf` for build-time
  exclusions and `error` for unexpected skips.
  Nonzero `conf` and `error` counts appear in red.
  [Batch configuration](development.md#batch-configuration)

![Timing detail on an original N64](screenshots/console-timing.png)

## Capture the framebuffer over USB

Connect the SummerCart64 to your computer over USB and open its debug
console from the directory where you want to save screenshots.
[SummerCart64 deployer setup](https://github.com/Polprzewodnikowy/SummerCart64/blob/v2.20.2/docs/00_quick_startup_guide.md#developer-mode-uploading-roms-from-the-pc-and-more)

```sh
sc64deployer debug --no-writeback
```

Once the summary or menu appears, type `SCREENSHOT` and press Enter.
The deployer saves a 320×240 PNG in the current directory and prints its
filename. The PNG contains Accu64's framebuffer pixels before video
filtering and works without OBS or a capture card. The command is
serviced while the menu and results screens are active, between test runs.
If you cannot see the display, keep the debug console open during a run
and wait for the `ACCU64/1 END` line before requesting a screenshot.

Video output can contain pixels from an earlier scanout even when the
framebuffer is intact. See [VI replicate mode and retained pixels](vi-replicate.md)
for an original-console example and a way to predict those pixels.

During automatic paging, send `SCREENSHOT` while the desired page is
visible. Use the D-pad to stop paging and select a results page. To
capture the detail screen for a specific test, send `SHOW <id>` followed
by `SCREENSHOT`, waiting for the PNG before sending further commands.
`SHOW` selects an existing result, and `RUN <id>` measures it again.
The native PNG can be passed directly to `tools/decode.py`.

## Export and decode

The screen, cartridge USB text, and RDRAM export use the same batch
generation and stable test IDs. Install the optical decoder dependencies
to decode screenshots or photographs.

```sh
python3 -m pip install -r tools/requirements-decode.txt
python3 tools/decode.py screenshot.png
python3 tools/decode.py photograph.jpg --datamatrix
python3 tools/decode.py report.bin --ram-block
```

Capture each export screen from the same generation. The decoder detects
packed grid geometry from the screen. For a cropped or scaled legacy grid,
use `--x`, `--y`, `--dx`, and `--dy` to describe the grid. For video, use the
[video decoder](#video-decoding).
For a debugger dump, see the [RDRAM export layout](#rdram-export).

In the main suite, **C-right** cycles from results through the shared-hue grid, binary grid,
and Data Matrix, then back to results. The main suite summary also exports
through all three views. On detail exports, the D-pad left and right step
through the displayed page ranges.

Image decoding returns a JSON array when a grid screenshot contains
multiple pages, and the usual JSON object for a single page. When
specifying scaled or cropped geometry, give the coordinates and cell
pitch of any visible grid on the screen.

Send `LIST` over USB to find the test ID and its `ONDEMAND` marker.
For a probe with a binary capture, send `RUN <id>` followed by
`RAW <id>` and save the reply for the family-specific checker. Retrieve
each packet before starting another run. Startup packets are available
by ID until reset.

### USB raw captures

USB diagnostics use text packets, including `RAW`, cold-scope mailboxes,
failure captures and saved-trace replay. Enable session logging in your
terminal (for example, `screen`), run the commands, and retain the complete
log. No separate binary attachment is needed. The cartridge's debug bridge
must expose text and commands; its underlying USB wire protocol is unchanged.

Raw packets are losslessly hex-encoded in lines of at most 96 payload bytes:

```text
ACCU64/1 RAW_BEGIN 1809 3 352441c2
ACCU64/1 RAW_DATA 0 616263
ACCU64/1 RAW_END 1809 3 352441c2
```

The example encodes `abc`, rather than an actual test packet. BEGIN and END
give decimal capture ID, decimal byte length and eight hexadecimal CRC-32
digits. DATA gives the decimal byte offset and lowercase hexadecimal bytes.
The checksum covers the original bytes. ISViewer uses the same records.
Optical raw capture continues to carry the original packet bytes directly.

Recover a packet for any family-specific checker with:

```sh
python3 tools/raw_text.py session.txt raw.bin --id 1809
python3 tools/check_cop1_multiply.py raw.bin --check --summary
```

The extractor accepts CRLF logs and ignores unrelated lines. It validates
every frame's offsets, length, checksum and matching END before selecting
the latest capture for the requested ID. Truncated or damaged frames are
errors, even if a later frame is valid. Keep the original log with any
extracted packet. The multiplier checker and cold-mailbox extractor also
accept the text log directly. Legacy binary captures remain supported.

IDs 1400–1503 are on-demand. Each uses the same main ROM and can run
in sequence on one boot. Some require NTSC, 8 MiB of RDRAM, or programmed
controller replies. The original standalone layouts of IDs 1460–1463,
1476–1477 and 1499 could fit in 4 MiB. In the main ROM those cases use
Expansion Pak RAM to keep their full DMA spans or reciprocal video
placements clear of live suite state. Base-RAM SP DMA cases remain
available on a Jumper Pak.

## Binary pages and screen grid

All multibyte integers are big-endian. There are at most ten records per page.
The CRC-32 uses the IEEE polynomial as reported by `zlib.crc32`, over the
header and records.

| Bytes | Field |
|---|---|
| 4 | ASCII `AC64` |
| 1 | Version, currently 1 |
| 1 | Number of result records |
| 2 | Zero-based page index |
| 2 | Total page count |
| 4 | Batch generation, with 0 before the first run |
| 15 × count | Result records |
| 4 | CRC-32 |
| Remainder to byte 200 | Padding, outside the checksum |

Each record contains the 16-bit test ID, one-byte kind, then three 32-bit
words. For timing (kinds 3, 8 and 10), interpret all three words as two's-complement signed
integers. The other kinds use unsigned words.
Memory timing delta observations (the final two IDs in each six-row group
900–971, 975–998 and 800–847) encode a signed two's-complement Count difference in their first
word. [Memory measurement units and groups](memory.md)

| Kind | First word | Second word | Third word |
|---|---|---|---|
| 0 Pending | Reserved | Reserved | Reserved |
| 1 Match | Observed | Expected | Expected |
| 2 Different | Observed | Expected | Expected |
| 3 Timing | Observed | Inclusive lower bound | Inclusive upper bound |
| 4 Observed | Observation | Reserved | Reserved |
| 5 Skipped | Test-specific reason | Reserved | Reserved |
| 6 Fault | CP0 Cause | EPC | BadVAddr |
| 7 Expected fault | CP0 Cause | EPC | BadVAddr |
| 8 Timing + exact match | Observed timing | Inclusive lower bound | Inclusive upper bound |
| 9 Match + internally handled expected exception | Observed | Expected | Expected |
| 10 Timing + match + internally handled expected exception | Observed timing | Inclusive lower bound | Inclusive upper bound |

Kinds 9 and 10 retain the original exact or timing values and add Expected
credit for a passing row that validates a synchronous exception internally.
The text labels are `MATCH_EXPECTED` and `TIMING_MATCH_EXPECTED`. Python detail
decoders expose the ordinary `match` or `timing` kind with
`expected_exception: true`; a timing row also retains `exact: "match"`.
Expected counts rows, including matrices with many trapping subcases, rather
than individual exception events. Interrupts do not count. Failed rows retain
their failure verdict and receive no additional Expected credit.

A skipped row with reason `0x00010000` was excluded through the build-time
batch configuration. Older ROMs also used that reason for runtime exclusions.
Current ROMs use `0x08000000` for exclusions set in the menu or through
`CONFIG SKIP`. An explicit single-row run can replace either result.
Reason `0x00020000` marks a test omitted by Fast. Start repeats
the selected suite. Reason `0x00040000` marks a manual
[RDP test](rdp.md#manual-rdp-tests) or [memory-map probe](memory-map.md).
Any of these rows can be run individually.

Reason `0x00100000` marks an on-demand test excluded from automatic batches
in both modes. Select it with A or `RUN <id>`. A subsequent automatic batch
sets it back to this skipped result. `LIST` identifies these tests with a
separate `ACCU64/1 ONDEMAND <id>` line after the ordinary `TEST` line.
The text checker accepts this reason only for the declared on-demand IDs;
a missing fixture or another setup failure is still an issue. Intended
on-demand skips do not warn in the screen summary or count as missing
observations. Configured batch exclusions take precedence and retain their
build-time or runtime reason.

Reason `0x01000000` marks a startup fixture unavailable on the selected
loader, RDRAM calibration path or video region.
Reason `0x20000000` marks an unexpected skip when inherited device state
prevents a startup probe from running. The raw packet records the rejected
state.

The legacy optical region on ordinary main suite screens starts at (10, 178)
in the 320×240 framebuffer. It consists
of 100×16 cells of 3×3 pixels. Read left to right from the top row, most
significant bit first. A light cell encodes 1. Use the checksum to reject
motion, incomplete video fields, or incorrect crop. Later pages have the same
batch generation until an individual test or the full suite is rerun.
BadVAddr has architectural meaning only for the relevant exception types.

The summary uses the same optical grid and CRC. Its header contains ASCII
`AS64`, one-byte version 7, a 32-bit generation, a 16-bit total, and nine
16-bit counts. The order is exact matches, exact differences, timing in range,
timing outside the range, observations, skips, expected faults, unexpected
faults, and pending. A 14-byte ASCII build label follows, zero-padded on the
right. It contains `Git ` and the short revision, or `CRC ` and the eight-digit
ROM header CRC1. A four-byte CRC-32 covers the preceding fields. Older
version 1 summary packets omit the build label. Versions 1 and 2 have
mutually exclusive counts whose sum equals the total. Version 3 allows
Exact and Timing to overlap for kind 8; each such row adds one to exact
matches and one to timing in/out, but counts once toward the total.
Version 7 also permits Exact and Expected to overlap for kind 9, and Exact,
Timing and Expected to overlap for kind 10. Each row still counts once
toward total and passes. Versions 4–6 carry identity data with the older
Exact/Timing overlap rules; version 8 has the version 6 identity layout and
the new overlap rules. The optical packet combines all skip categories in its
skip count. The individual result pages and RDRAM export retain the skip
reason for each row.

## Packed optical grids

The shared-hue grid carries up to 2,400 bytes per screen and the binary grid
carries up to 1,200 bytes. Packets occupy only the bytes through their CRC,
plus a two-byte directory entry each. A screen can carry up to 14 full suite
pages in shared hue or seven in binary. Each packet has its own CRC, so the decoder
can still recover intact packets from a screen with localized damage.

The packed grids use four 300×48 data bands at (10, 24), spaced 52 pixels
apart, with white borders. Read from left to right, top to bottom, band by
band. Binary uses 3×2 cells, with the most significant bit first. Shared hue
uses 6×2 cells. Each cell carries a nibble with the low two bits selecting
the hue, bit 2 the brightness of its left half, and bit 3 the brightness of
its right half. The all-zero nibble is black in the current hue format.
The high nibble of each byte comes first.
The data palette uses lesbian orange, bisexual pink and purple, and trans
blue, with adjusted brightness levels for decoding.

The 16-bit black-and-white header starts at (10, 16) with 6×6 cells, most
significant bit first. Its fields are a four-bit prefix (`0x8` for the
default grouped hue mapping, `0x9` for the original grouped hue
mapping, `0xa` for binary and early hue screens, or `0xb` for earlier
hue screens with black zeroes), a mode bit
(1 for hue), a five-bit packet count, and a six-bit CRC (polynomial
`x⁶ + x + 1`, zero initial remainder). The current hue swatches form trans,
bisexual, and lesbian groups at x=133, 184, and 249, all at y=16. Each
swatch measures 13×6 with a horizontal pitch of 14 pixels within its group.
Counting the eight data colors by their hue and brightness bits, the
groups are `[7, 5, white]`, `[1, 6, 2, 3]`, and `[0, 4, 5, 1]`. The black
header cells calibrate the all-zero hue symbol. The white swatch is outside
the data alphabet. In earlier formats, swatches begin at (133, 16) in
data order. They measure 8×6 at a pitch of 9 for `0xb` and 16×6 at a pitch
of 21 for `0xa`. The payload starts with one big-endian 16-bit offset per
packet, measured from the start of the first band.

The default keeps zero black, retires the dark-purple/dark-purple pair,
and draws symbol 2 with the orange/orange pair. Build with
`make ACCU64_HUE_PURPLE=0` to compare the original grouped mapping.
Both formats use the same calibration swatches and page capacity.

## Photograph mode

Data Matrix displays one packet per screen. Entering the export cycle
pauses main suite page rotation. The summary has its own symbol.
Keep the whole code and its white border in frame, with the display in
focus and free of glare.

![Photo-mode results on an original N64](screenshots/console-photo-results.png)

The symbol is a standard square 48×48 Data Matrix with four 22×22 data
regions, 174 data codewords and 68 Reed-Solomon correction codewords. Base256
encodes the existing packet bytes through the CRC, omitting the padding to
200 bytes. A full detail packet occupies 168 bytes and a summary 33 bytes.
The RDRAM export and ordinary binary grid retain their existing layout.

Each module occupies 4×4 framebuffer pixels. The 192×192 symbol begins at
(64, 32); an eight-pixel white quiet zone surrounds it, making the complete
area (56, 24) through (263, 231). Only the existing header remains outside
this area. A square symbol uses the available height to keep the modules
larger than a narrow rectangular symbol carrying the same page.

`python3 tools/decode.py photograph.jpg --datamatrix` uses Pillow and
ZXing-C++ (see `tools/requirements-decode.txt`). It applies EXIF orientation,
locates the symbol, recovers its binary bytes and validates the original
Accu64 packet and CRC. Summary packets are padded back to 200 bytes before
passing to the existing summary reader. Photograph decoding does not require
manually specified grid position, scale, or perspective correction.

Host optical tests check the C encoder against ZXing-C++, including arbitrary
binary payloads, rotation, synthetic perspective, blur and localized damage.
The [console qualification](qualification/landing.md#data-matrix-photo-mode) also
checks real N64 capture frames against the USB transcript. Camera photographs
of physical displays have not yet been qualified.

## Video decoding

`tools/decode_video.py` requires `ffmpeg` and `ffprobe` on PATH. Packed Hue
and Mono grids need no Python packages for basic decoding. Install
`tools/requirements-decode.txt` for NumPy-based Hue trace calibration
and for Data Matrix video (Pillow and ZXing-C++). The decoder streams
frames without saving images and samples
once per second by default. Record every export screen or a full rotation
of the legacy results view. Use a higher
`--fps` for faster manual navigation or captures with damaged/transitional frames.

```sh
python3 tools/decode_video.py capture.mp4 -o results.json
python3 tools/decode_video.py capture.mp4 --fps 5 -o results.json
```

For a short multicolor auto-pager recording, sample at the capture's frame
rate and combine repeated frames with `--recover`.

```sh
python3 tools/decode_video.py capture.mp4 --fps 50 --recover -o results.json
```

For a single recording of a Default run, start at the summary and record
until the text list appears. Add `--trace-dir` to collect the calibration
traces and the main result pages from the same video.

```sh
python3 tools/decode_video.py capture.mp4 --fps 50 --recover --trace-dir traces -o results.json
```

Recovery votes on symbols across adjacent samples of the same packed screen.
For upscaled multicolor grids it also tries a wider horizontal sample
inside each half-cell to average out fine column artifacts.
If some packets still fail, it samples each half-cell's edges separately
and estimates color bleed using the adjacent half-cells.
If a grid is still incomplete, it can try averaging two frames with
opposing brightness patterns. A strong periodic signal in their difference
can also supply an alternate color estimate, calibrated against the
checksummed portions of that grid and checked against the transmitted CRC.
For multicolor packets, it can also try a bounded set of alternate symbols
from those frames and use repeated fields within the report to repair
ambiguous symbols. Recovered pages must pass the transmitted packet CRC32.

With `--recover --trace-dir` and NumPy installed, incomplete v4 Hue
traces with checksummed chunks get a second pass over the affected
video frames at the source cadence. It learns colors and neighboring-cell
bleed from the verified chunks and only adds recovered chunks when the
complete trace passes its checksum. A lower initial `--fps` can speed up
long recordings as long as it samples the trace screens.
The decoder needs only the video. Pages can still be missing when too little
of a screen is readable. Legacy grids and individual frames are decoded as
usual.

Automatic detection uses the grids' white rectangular borders. Keep the
borders and the packed-grid calibration header visible. For unusual legacy layouts, pass the first
data cell's top-left edge and horizontal and vertical cell pitches in video
pixels. An unscaled 320×240 framebuffer uses the following geometry.

```sh
python3 tools/decode_video.py capture.mp4 --grid 10 178 3 3 -o results.json
```

Stored video orientation is used without applying rotation metadata.

JSON goes to stdout unless `--output`/`-o` is given; brief progress totals go
to stderr. Each batch contains its decoded pages, counts, outliers, missing
zero-based page indices, and consistency issues. Page timestamps describe
the sampling timeline in seconds and can differ from the original frame's
timestamp by the sampling interval. Repeated pages accumulate sample counts;
conflicting content is flagged and the first valid page is retained. Different
generations are kept separate. A summary is optional; when captured, it is
checked against the complete detail pages. The video cannot authenticate a
console or ROM build, and generations can repeat across resets or spliced clips.

Exit status is 0 when every captured batch is complete and consistent, 1 for
missing/conflicting pages or no decoded pages, and 2 for command/input errors.
Out-of-range timings or failed hardware checks appear in the report without
making decoding fail. All accepted pages must pass their embedded checksum.

<a id="manual-calibration-traces"></a>

### Diagnostic traces

Every test has optical diagnostic export. In the results list, highlight a
test and press **A Run** to rerun it and open its trace. **C-up Options**
opens **Text diagnostics**, **Raw capture**, and the available test variants.
Text diagnostics exports the same retained diagnostic lines as USB, with a
result header. Raw capture exports the exact USB `RAW <id>` bytes. A test
without a current raw capture uses its text result instead. Pending and
skipped results never export stale samples. A startup probe that recorded
its rejected device state exports that packet from the current boot.

Ordinary runs send failures and explicitly requested traces as soon as the
test finishes cleanup, before the next test starts. When the fixture provides
a raw packet, USB and ISViewer carry its full bytes as
[framed text](#usb-raw-captures). Tests without a raw packet log the complete
text diagnostic. Each `ACCU64/1 FAILURE` or `ACCU64/1 CAPTURE` header gives
the report generation, test ID, hexadecimal RUN argument, result kind,
capture ID (zero for text), byte length, CRC-32 and a retention flag. The
capture ID can differ from the failing test ID when several rows share a
fixture. Keep the complete transcript; the framed capture is part of it.

Accu64 stores failures and explicitly requested traces in one static
archive. A batch publishes a result row for every test and captures the
details of failed tests, including repeated failures of the same ID.
Individual `RUN` commands and the controller's trace actions request a
trace. If a request needs room, the archive drops recent unrequested
failures first and preserves earlier failures when possible. USB and
ISViewer send traces regardless of available archive space. The controller
Options menu shows each retained trace with its report generation. USB
`FAILURE <id> [occurrence]` retrieves a retained trace even after a passing
rerun. Occurrences are numbered from 1 and default to the earliest retained
failure for the ID. The auto-pager plays the retained traces after the
result grids.

Select a variant in Options and press A to run it. Up/down moves one entry,
left/right moves seven, and L/R jumps 1,000 entries in long parameter lists.
Numeric entries show the hexadecimal selector used by USB `RUN`; named
profiles show their RUN alias. No controller text input is required.
For tests with several packed parameters, **Configure run...** opens a
field form instead of enumerating packed selector values. Up/down selects
a field; left/right changes a named choice or adjusts a number by one.
On a numeric field, A opens the bounded value editor: left/right selects
a decimal place, up/down adjusts that place, and L/R selects the minimum
or maximum. A accepts the edit; B cancels it. Select **Run selected
settings** to measure, or B to return to Options without running.

For #1467, choose the profile, observer read order, first/second data END
reference, and delay in Count. Delay is limited to 1–383 after the first
END or 1–16,383 after the second; changing the reference clamps it to the
new range. Short TMEM, short FullSync, short freeze and resident producer
are named profiles. The freeze profile has a separate STATUS/TMEM/raw IRQ/
restart offer probe choice; cold boot for each capture.
All 67,071 supported combinations remain selectable. Settings persist
when reopening the form; packed hexadecimal values remain part of the USB
protocol and raw report, rather than the controller navigation.
Optional AI setup, CPU traversal and RDP modes are under **C-left Test sets**.

Examples of retained diagnostic data include:

| Test | Measurements in the trace |
| --- | --- |
| #380 | Retrace and graphics completion brackets, queue/receive timings and failure flags |
| #383 | RSP producer release, SIG1, SP and DP interrupt brackets and failure flags |
| #420 | Per-visit AI_LEN, Count brackets and status |
| #1010–1017 | Each cache-reuse pair's counts, addresses and data checks |
| #1035 | VI phase, SP cursors and device activity at each contention checkpoint |
| #1038 | Release, DMA progress and IP2 completion brackets per visit and arm |
| #1157 | Final END write, CURRENT read, terminal CURRENT and DP interrupt brackets for each arm |
| #1505 | Refill-stream and spacing measurements |
| #1505, **R Edge** | Refresh-edge measurements and fixture state |

**R Edge** is available from either the #1505 result or its trace view.
On #383 and #1157, **R Last** opens an available retained trace.
**A Run** runs the selected test again and requests its trace. The
#1010–1017 and #1038 refresh comparisons remain available through **R A/B**.
Traces open in **Hue** by default. **C-right** cycles **Hue → Mono → Data
Matrix → Hue**, including for cold-scope mailboxes. All three modes carry
the same canonical chunks. The header shows the visible chunk range and
total chunk count; switching modes preserves the current position and pauses
playback. Hue holds up to 14 chunks per screen, Mono seven, and Data Matrix
one. The four bands on Hue/Mono are one packed frame, not separate streams.

Press **A Play** and record one full rotation with the complete code area
visible. The identification screen lasts two seconds so video can settle. Data Hue
screens last ten video fields (about 167 ms NTSC or 200 ms PAL); Mono and
Data Matrix screens last 250 ms. **A Pause** holds the current screen,
left/right steps through the current format, and **B Back** returns to the
result. The
trace preserves available samples when the test reports a failure and
provides a result record if the fixture exits before taking samples.

```sh
python3 tools/decode_video.py capture.mp4 --trace-dir traces -o capture.json
```

Trace mode samples at 20 FPS by default. Packed Hue and Mono geometry is
automatic. For Data Matrix video, add `--datamatrix`:

```sh
python3 tools/decode_video.py capture.mp4 --datamatrix --trace-dir traces -o capture.json
```

The decoder verifies every packet, reconstructs the entire encoded stream,
then decompresses it and checks the original byte count and whole-capture
CRC. Missing chunks produce an incomplete result rather than a partial
output file. Legacy four-grid traces remain decodable; their top grid is
`10 22 3 3` at 320×240 when using `--grid`. The JSON lists missing chunks and the path of each trace.
The `.bin` files use the corresponding USB RAW formats and can be read
with the [#420 reader](ai.md#dma-continuity-with-cpu-interrupt-delivery-masked)
and [#1505 readers](cpu.md#four-word-spacing-across-an-ri-refresh-edge).
The `.txt` files reuse the existing diagnostic lines from the text report.
Their `ACCU64/1 TRACE` header contains the format version, test ID, boot
TV type, verdict, three result words in hex, and a refresh-edge flag.
Ordinary text diagnostics are generated in byte windows, so transcript
length does not depend on a capture buffer. USB `TRACE <id>` sends the
identical text trace and opens its optical viewer without rerunning the test.
USB `TRACE <id> edge` runs #1505's edge diagnostic; `TRACE <id> cadence`
runs the refresh A/B comparison for #1010–1017 or #1038. The latter also
sends its complete text capture as a USB raw packet when opened by controller.

Optical `AT64` version 4 compresses the complete export as one lossless
stream, before packetization. Its dictionary is retained across records,
chunks and screens. Binary captures already contain packed binary fields;
formatted Text diagnostics remain text after decoding. Compression does not
change either USB representation, timing precision or sample count.

The encoder uses a 32 KiB LZ history and bounded working memory. Large
compressed outputs are generated sequentially; backward seeks can replay
the encoder. Small outputs can be cached. It does not allocate a complete
text transcript or a second full-sized raw capture. If compression expands
the data, or working memory is unavailable, the full raw stream is exported.
Encoding storage is released before hardware measurements run.

Each version 4 chunk carries up to 136 **encoded** bytes. It is not a
compression block. All multibyte fields below are big-endian:

| Bytes | Field |
| --- | --- |
| 4 | ASCII `AT64` |
| 1 | Version 4 |
| 1 | Encoding: 0 raw, 1 whole-stream LZ |
| 1 | Payload byte count |
| 4 + 4 | Zero-based chunk index and total chunk count |
| 2 | Test ID |
| 4 + 4 | Encoded stream size and original export size |
| 4 | CRC-32 of the original, uncompressed export |
| count | Encoded payload |
| 4 | CRC-32 of this header and payload |

The LZ stream uses literal tokens 0–127 followed by token+1 bytes. Match
tokens 128–255 are followed by a big-endian 16-bit backward distance and
copy `(token & 127) + 3` bytes, allowing overlapping copies. The decoder
limits expansion to the advertised original size. Packet checksums protect
the encoded bytes; the final checksum covers the reconstructed USB data.

For a saved 861,064-byte #1497 capture, whole-stream encoding produced
109,476 bytes. Nominal NTSC pass times below include the two-second first
screen and exclude initial encoding, render overhead, video lock and retries:

| Mode | Screens | Pass time |
| --- | ---: | ---: |
| Hue (default) | 58 | 11.5 s |
| Mono | 115 | 30.5 s |
| Data Matrix | 805 | 203 s |

Other saved examples compress from 1,168 to 300 bytes for #1010 text,
17,439 to 4,409 bytes for a refresh comparison, and 198,636 to 47,235 bytes
for a cold-scope mailbox. Their Hue passes use one, three and 25 screens
respectively. Capture size and compressibility depend on the test and samples.

The decoder also reads version 2's uncompressed 172-byte chunks with 32-bit
page geometry and version 1's 178-byte chunks with 16-bit geometry. Encoded
and original sizes in version 4 are 32-bit; exports above 65,535 bytes are
retained in full.

The compact #1157 optical trace emits `RDPDMAFETCHLAST` for each arm that
reached the final CURRENT sample. Each line contains the test ID, visit
and arm, then physical SP source, VI_H_START, initial and final VI_CURRENT
in hex. The next fields are the decimal END target and write bracket,
the offered END, the END readback and the before/after CURRENT values in
hex, the decimal opening and closing Count of the post-write CURRENT
sample, then hexadecimal DPC_STATUS, MI_INTR and the arm's failure bits.
Count values are relative to the arm's launch. Visits 0 and 1 are blank
and visits 2 and 3 are visible, with the second visit in each pair using
the reverse trial order. Arms 0–3 are draw with active and halted SP,
then NOP with active and halted SP. Arm 4 learned the schedule.
Subtract arm 1's post-write CURRENT from arm 0's within each visit to
check the last-offer draw cursor gap scored by bit `0x400`.

`RDPDMAFETCHCOMPLETE` gives the decimal test ID, visit, arm, number of
recorded END offers, terminal CURRENT Count bracket and raw MI.DP Count
bracket. The final four fields are hexadecimal terminal CURRENT,
DPC_STATUS, MI_INTR and arm failure bits. A zero closing Count means the
event was unobserved. Join by visit and arm to the final END write bracket
in `RDPDMAFETCHLAST`. Subtract the write bracket from each event bracket,
then compare active SP with halted SP within each draw or NOP pair to
reconstruct the timing checks scored by bits `0x800` and `0x1000`.

### Refresh cadence comparison

The Default workloads use H_SYNC and both LEAP periods of 3155 on PAL
and 3093 on NTSC. Each fixture restores the incoming timing afterward.
On #1010–1017 or #1038, **R A/B** runs the selected test four times with
`H_SYNC` and both `LEAP` fields set to 3093, 3155, 3155, then 3093.
3155 targets the 3093 NTSC line period on PAL hardware. The two settings
use the same code, addresses, arm order within each run, and functional
and timing checks. The ordinary test result and trace remain available
after the comparison. **A Play** on a manually opened A/B trace exports
the four diagnostic runs in one rotation. Decode it with the same
`--trace-dir` command above.

Each visit starts with `CADENCE` and the decimal test ID, visit index and
requested horizontal total. Hexadecimal H_SYNC and LEAP readbacks follow,
then witness validity, edge count, and the first and last RI_REFRESH words.
`CADENCEEDGE` gives test ID, visit, edge index, the opening and closing
Count, and the hexadecimal RI_REFRESH word. The #1230 observer samples
the idle bus before the workload. Subtract successive brackets to compare
observed BANK transition gaps. Longer gaps can span multiple scanlines.
`CADENCERESULT` records the visit's verdict and three hexadecimal result
words, followed by its normal cache or SP DMA trace records. The outer trace
reports four observations. The per-visit timing check uses the same
bounds at both totals so the alternate total can show a timing miss
on original hardware. On NTSC, 3093 is the native control. On PAL,
3155 is the control. The alternate setting retains its measured value,
bounds and raw measurements for comparison.

## RDRAM export

A debugger can read the binary pages directly from uncached RDRAM.
Resolve `accu_export` using the matching ELF. Its four big-endian words are
readiness magic `0x41433634`, version 2, generation and result page count.
Check the generation and ready word before and after reading if the guest
continues running. The 200-byte summary starts 16 bytes into the object,
followed by the result pages at a 200-byte stride. `decode.py --ram-block`
also reads legacy version 1 dumps.

## Text

RDK sends the report through supported cartridge USB transports and
detected ISViewer-compatible debug outputs. The splash screen emits
`ACCU64/1 STARTUP Accu64 Git <hash>` or `ACCU64/1 STARTUP Accu64 CRC <crc>`.
`PROGRESS ON` and `PROGRESS OFF` take effect during the five-second
countdown and let the automatic batch proceed. Other USB input cancels
the automatic batch and is handled by the menu. You can send a command
immediately, including `RUN <id>` to begin with one test. The first run
publishes generation 1. A `REPORT` requested before any test runs returns
pending results at generation 0.

Identified optical summaries use `AS64` version 8 and trace identity pages
use `AI64` version 3. Both store the big-endian 32-bit PRId and FCR0 words
in that order before the packet CRC-32. `AS64` version 5 and `AI64` version 2
carry PRId alone. Earlier identity versions omit both words. Version 6 has
the same identity fields as version 8, with the older summary count semantics.

An `ACCU64/1 IDENT` record follows the suite's `BEGIN` and precedes USB
trace, raw, and cold-scope exports. Its fields are generation, trace ID,
payload byte count, payload CRC32, ROM CRC1, ROM CRC2, RAM bytes, cart
signature, cart USB status, hardware revision, firmware version,
firmware revision, USB cart family, TV type, reset type, controller mask,
comma-separated controller styles, build label, and the trailing
`prid=<8-digit hex word>` and `fcr0=<8-digit hex word>` fields. Trace ID and payload
fields are zero for a suite. CRCs, RAM, cart words, and the controller
mask are hexadecimal. The separate text record preserves the binary
payload and its checksum.

On SummerCart64, the ROM gives a timed-out text transfer up to another
1.5 seconds to drain. If it stays busy, the USB report ends without an
`END` record. Send `REPORT` after restoring the connection to retrieve the
same results. A complete report has a matching `BEGIN` and `END` and the
declared number of result rows.

For bidirectional cartridge USB, send these UNFLoader text commands.

| Command | Action |
| --- | --- |
| `LIST` | List test IDs and names. |
| `REPORT` | Send the current report again. |
| `PROGRESS ON` / `PROGRESS OFF` | Enable or disable live USB progress messages. Off at boot. |
| `ALL` / `FAST` | Rerun the automatic batch with the selected [mode label](contention.md#full-and-fast-modes). |
| `FAILURE <id> [occurrence]` | Export a retained failure trace and its original report generation. |
| `SHUFFLE <seed>` | Rerun the full batch in a seeded order derived from the current test table. |
| `SHUFFLE OVERLAYS <seed>` | Shuffle the overlays and the tests within each overlay. Run each overlay as a block. |
| `ORDER` | Export the last completed batch's scheduled IDs, in execution order. |
| `REPLAY BEGIN`, `REPLAY <id> …`, `REPLAY RUN <count>` | Load and run an explicit sequence of test IDs through the ordinary batch dispatcher. |
| `SHOW <id>` | Open the detail view for a test. |
| `RUN <id>` | Rerun a test and publish the updated report. |
| `TRACE <id>` | Send retained text diagnostics and open their optical viewer. |
| `TRACE <id> edge` / `TRACE <id> cadence` | Run and export the refresh-edge or refresh A/B diagnostic. |
| `RUN <id> <hex address>` | Run one address from an [open-bus read probe or RDRAM register sweep](memory-map.md#run-the-manual-probes). |

To diagnose a cold-suite stall, send `PROGRESS ON` after the `STARTUP` line
and before the countdown ends. The ROM acknowledges with
`ACCU64/1 PROGRESS ON`. The setting persists until you change it or reboot.
Progress records use the prefix `ACCU64/1 PROGRESS` and are sent as the
work happens:

| Record after the prefix | Meaning |
| --- | --- |
| `STARTUP PREPARE <generation>` | The cold-suite startup teardown is about to begin. |
| `SUITE BEGIN <generation>` / `SUITE END <generation>` | The test loop starts or returns. |
| `TEST BEGIN <id>` / `TEST END <id>` | A dispatched test starts or returns. Rows skipped by the batch scheduler emit neither record. |
| `EXPORT BEGIN <generation>` / `EXPORT END <generation>` | RDRAM report publication starts or returns. |
| `EXPORT PAGE <page>` | The one-based page about to be serialized. |
| `REPORT BEGIN <generation>` / `REPORT END <generation>` | USB text report output starts or returns. |

Progress is independent of the machine-readable result rows. The USB
transfers between tests can shift timing or affect hardware state, so
leave progress off for timing qualification.

### Replay a batch order

After the original batch, send `ORDER` and save it with the full report.
The response includes the batch generation and scheduler-skipped IDs.
Generate commands with `python3 tools/replay_order.py commands original.txt`.
Send each line separately. Wait for `ACCU64/1 REPLAY READY <count>` after
the begin command and each ID chunk. The final command runs the batch and
publishes a normal result report. The ROM rejects unknown or repeated IDs
and requires the final count to match the number of IDs received.

Replay uses ordinary non-FAST batch policy and marks unlisted rows
`PENDING`. Keep hardware and runtime selection settings matched, and
preserve any setup batches needed before the replay. A legacy plain
`SHUFFLE` can be reconstructed from its full result report using
`--legacy-seed SEED --generation GENERATION`. A legacy overlay shuffle
requires a saved order with overlay membership or a separate observer.

Use `--through ID` to replay only the prefix through the row of interest.
With `--common-with other-list.txt`, the helper keeps IDs present in the
other ROM's `LIST` capture. Run that same reduced sequence on both builds
and verify that it still reproduces the issue on the original build.
Capture `ORDER` after each run and use
`python3 tools/replay_order.py compare first.txt second.txt` to verify
matching scheduled IDs and skip reasons. Inspect the timing and trace
results separately.

A batch begins with `ACCU64/1 BEGIN <generation> <count>` and ends with
`ACCU64/1 END <generation>`. Each record uses the prefix `ACCU64/1`, followed
by decimal ID, kind, result fields and the rest of the line as the name.
The three result words are eight-digit hexadecimal for every kind except
`TIMING`, which reports decimal observed/lower/upper, signed midpoint offset,
and signed distance outside the range.

The results screen, `LIST`, and text and binary reports list tests in
ascending ID order. Cold startup, Start, `ALL`, and `FAST` also execute
tests in ascending ID order. Both shuffle commands change the execution
sequence for the batch and accept decimal seeds from 0 to 4294967295.
A seed reproduces the sequence for a given test catalog.

An overlay load failure adds an `ACCU64/1 ERROR` line naming the test and
overlay group. The affected row reports `SKIPPED` with reason `0x00400000`.
Later eligible rows in that batch report unexpected skips with reason
`0x00800000`; normal skip rules still apply.

The two long SP DMA rows can include auxiliary lines. The declared batch
count covers the result rows. An `SPDMA` line follows the result and
contains these fields in order.

| Fields | Format |
| --- | --- |
| Test ID and sample index starting at zero | Decimal |
| Programmed RDRAM source address | Hexadecimal |
| Elapsed Count before and after the reads | Decimal |
| First SP_STATUS, first SP_DRAM_ADDR, SP_MEM_ADDR, second SP_DRAM_ADDR, second SP_STATUS | Hexadecimal |

An `SPDMARK` line contains the decimal test ID, then the RSP's
first SP_STATUS, DMEM marker word, and second SP_STATUS in hexadecimal.
The samples belong to the last execution of that row. An unrelated USB
rerun republishes the same samples.

ID 2856 parameters 3 and 4 export `SOP2`. The packet retains the
last pre-release BANK read's closing-half witness, the release Count
triplets, and twelve raw Cause samples with their train stamps. Each
visit identifies the requested DPC residue, BANK direction, RSP
runway and tap slot. The packet footer records the shared DPC Count
origin and idle MI word.
[Decoder](../tools/check_sp_word_offer_phase.py)

The CPU-to-RSP cache tests emit `SPCACHE` lines after the result. Each
line has a decimal test ID and a phase. The `before` and `after` phases
give the KSEG0 word, first KSEG1 word, DMA payload word and second
KSEG1 word in hexadecimal, in that order. The guest acquires the CPU
words in KSEG1, KSEG0, KSEG1 order before launching the DMA. The
phases surround the selected writeback. The `refill` phase gives
the KSEG0 word after the test invalidates and reloads the line.
For ID 289, the `tag` phase gives the two hexadecimal TagLo readings in
before/after order. Each reading follows the DMA for its phase.
The `fresh-tag` phase gives TagLo after the initial fill, before the
cached store. For IDs 290 and 291, the `conflict` phase gives the
uncached backing word after the external store, the cached word after
that store, the replacement word, and the backing word after the
same-index replacement, in hexadecimal and in that order.

The active IMEM cursor tests emit an `SPACT` line with the decimal test
ID, discriminator (`matched`, `mismatch`, or `unobserved`), hexadecimal
RDRAM source, decimal length in bytes, and decimal counts of busy,
qualifying and matching brackets. An `SPACTROW` line has the decimal
test ID and sample index, followed by the hexadecimal RSP reads of
SP_DRAM_ADDR, SP_MEM_ADDR, and SP_DRAM_ADDR in order. Both BUSY reads were
set for each printed sample. The sample index follows a fixed
13-instruction bracket loop.

`SPACTDRAM` gives the decimal test ID, then the previous terminal
CPU DRAM cursor and the RSP DRAM cursor read after staging, both in
hexadecimal. Decimal fields count active DRAM operands equal to the
submitted base, strictly inside the transfer, and at the first
interior page boundary. The final field gives elapsed CP0 Count
from RSP release to CPU readback after a fixed 16,000-Count quiet
period and the final status checks.

The SP interrupt tests emit an `SPIRQ` line with the decimal test ID,
Count of the first SIG2 poll hit relative to launch, and the requested
delay from that poll. Each `SPIRQROW` line gives the decimal test ID,
sample index, Count bracket relative to launch, and raw hexadecimal
MI_INTR and SP_STATUS. Indices 0–4 are before ACK 1, after ACK 1,
before ACK 2, after ACK 2, and after DMA drain.

IDs 295–297 also emit `SPIRQSTAGE` with the decimal test ID, decimal
Count bracket, raw hexadecimal MI_INTR and SP_STATUS, and decimal
callback count. The bracket observes the first pending source of the
second dispatch window. Each `SPIRQDELIVERY` line gives the decimal
test ID and callback index, hexadecimal MI source bit, decimal Count
bracket, and raw hexadecimal MI_INTR and SP_STATUS after the SDK's ACK.
For co-pending delivery, the first callback also shows the state
before the second source's ACK.

IDs 545–546 emit `SIVIS` with the decimal ID, detected controller mask,
hexadecimal INFO word, and decimal observed-event mask (1 for a changed
word, 2 for MI.SI). The last two fields are the signed lower Count
endpoints for the backing change and MI.SI assertion.

An `SIVISROW` line gives the decimal ID and phase, signed Count
brackets for the uncached word and MI read, then raw hexadecimal
word, SI_STATUS and MI_INTR. Phases 0–4 are pre-trigger, immediate
post-trigger, first changed word, first MI.SI and post-ACK. The upper
endpoints for the two events are the closing Count of the corresponding
read in phases 2 and 3. Raw status is sampled between the word and MI.

`SIVISCACHE` gives the two hexadecimal KSEG0 words before the sentinel,
after ACK, and after invalidate and reload. `SIVISWRITE` gives the
write DMA's decimal SI_DRAM cursor advance and its raw hexadecimal
SI_STATUS and MI_INTR after ACK.
`SIVISIRQ` gives the decimal ID and the settled hexadecimal SI_STATUS
and MI_INTR read after drain and before ACK.

IDs 552–558 emit `SIBURSTPORTS` with decimal ID, hexadecimal opcode,
commanded mask, connected mask, unsupported mask and four INFO replies
in port order. The no-wire case has a zero commanded mask.

`SIBURST` gives decimal ID, repeat, observer (0 endpoints, 1 full scan),
the intersection of the commanded and connected masks, hexadecimal port-1 INFO
(zero when port 1 is skipped),
receive base, write cursor, failure mask and observed-burst mask.
The line ends with decimal state count, overflow, split observed
and the split's signed Count bracket. Bit 0 of the burst mask is
offset 0 and bit 7 is offset 56.

`SIBURSTDATA` follows decimal ID, repeat and burst with the signed
last-old lower bound and first-changed read bracket, then three
hexadecimal 64-bit words for the sentinel, first changed read and
final backing. A clear observed bit leaves the first-changed record
empty. `SIBURSTBUS` follows decimal ID, repeat and state index with
the signed preceding observation bound and current MMIO bracket,
then hexadecimal SI_DRAM_ADDR, SI_STATUS, MI and the burst mask
observed before the MMIO reads. The last two states are drain and ACK.
Result bits 0–5 describe upload, pre-trigger state, packet, IRQ and ACK,
terminal cursor, and guards. Bit 6 marks a missing ordered split and
bit 7 marks a missing in-flight cursor step across the repeats.
`SIBURSTIRQDATA` gives ID, repeat, signed Count bracket and both
hexadecimal endpoint reads sampled after first observing MI.SI.

ID 559 emits `SIOWNER` with decimal trial and arm, hexadecimal
failure mask, immediate status, first returned word, status
after the direct sequence and both PIF words. Decimal late-IRQ
and wrong-restored-word counts follow. Arms 0–2 select one
store, the adjacent pair and the idle-and-ACK pair.

`SIOWNERISSUE` has decimal trial, operation and Count bracket.
Operations 0–2 give the initial sequence, the separately
issued second store and WR64B. `SIOWNEREDGE` has decimal trial,
operation, edge and Count bounds, then hexadecimal SI_STATUS
and raw MI. Edges 0–5 give the first sample, first IO_BUSY,
first DMA_BUSY, first idle, first raw MI.SI and post-ACK.
An upper bound of zero marks an edge that was unobserved.
`SIOWNERTAIL` records the first duplicate and the final sample
with Count bounds, SI_STATUS and raw MI in that order.
`SIOWNERDELTA` gives reciprocal pass, arm and edge followed
by the signed WR64B interval difference from the single arm.
Each arm uses one result byte. Bits 0–5 identify setup, words,
direct completion, WR64B state or data, late completion and
WR64B timing.

IDs 298–299 emit `CPUSP` with the decimal test ID, arm and signed
twice-median Count difference from the paired idle run. Arms 0–3 are
idle, resident RSP, RDRAM-to-DMEM and DMEM-to-RDRAM DMA. The
`CPUSPROW` lines give the decimal ID, arm, repetition (0–3), elapsed
Count and signed paired Count difference. The remaining hexadecimal
fields are SP_STATUS, SP_MEM_ADDR, SP_DRAM_ADDR and SP_PC before,
after and after drain, in that order for each sample.

IDs 854–857 emit `CPUBEAM` with decimal ID, requested VI halfline and
hexadecimal DMA source. `CPUBEAMROW` gives decimal ID, repeat index,
elapsed Count and completed loads, then hexadecimal XOR checksum,
signed decimal DMA bytes (−1 means unverified), and hexadecimal final
SP_MEM_ADDR, SP_DRAM_ADDR and failed-check bitmap. Two `CPUBEAMEDGE`
lines per repeat give decimal ID, repeat, phase (0 before or 1 after),
Count and raw VI_CURRENT, then hexadecimal SP_STATUS, SP_MEM_ADDR and
SP_DRAM_ADDR.

ID 305 emits `RDPWRAP` with decimal ID and arm (0 masked FullSync,
1 masked NOP), hexadecimal failure bitmap, valid-edge mask, observed
pixel, expected pixel, opcode word, and pending START. The final
decimal fields are the second-DP Count bracket from unfreeze and
the low-RDRAM restoration flag. An upper Count of zero indicates
that the second DP was unobserved.

`RDPWRAPEDGE` gives decimal ID, arm, checkpoint and Count from the
first FullSync submission, then hexadecimal DPC START, END, CURRENT,
STATUS, raw MI_INTR, SP_STATUS, and SP_PC. Checkpoints are 0 first
DP, 1 first ACK, 2 frozen range, 3 pending START, 4 duplicate offer,
5 wrapped terminal, 6 second ACK, 7 cleanup range, and 8 first
observed second DP.

ID 306 emits `RDPCOPY` with decimal ID and arm, hexadecimal
START, pre-primitive END, final END and MI_INTR after ACK, decimal
Count to the first observed post-primitive MI.DP, and a hexadecimal
failure bitmap. An IRQ Count of zero means no IRQ was observed.
Arms 0–3 are the rectangle, one-cycle, zero-span and covered COPY
arms. A differing result sets bit 8 through 11 for the first
failing arm. Bits 0–4 identify the pre-primitive check, ACK or
initial markers, the post-primitive IRQ or control cursor, stalled
cursor or status, and raster witnesses respectively.

`RDPCOPYEDGE` gives decimal ID, arm, checkpoint and Count since
the applicable START submission, then hexadecimal CURRENT,
STATUS, raw MI_INTR, PIPEBUSY counter, the two initial marker
words, a primitive sample and the post-primitive marker word.
Checkpoint 0 follows the pre-primitive FullSync. Checkpoint 1 is
the first IRQ or 100 ms for the controls, and 100 ms for the
covered arm. Checkpoint 2 is the covered arm's one-second sample.

IDs 307 and 308 emit `COPYRECT` with decimal ID and rectangle x,
then hexadecimal source, target, primer START, primer END,
rectangle END, fresh START, fresh END and failure bitmap.

`COPYRECTEDGE` gives decimal ID, phase (0 primer, 1 rectangle,
2 fresh range), the first raw MI.DP Count bracket and snapshot
Count. Hexadecimal START, END, CURRENT, STATUS and raw MI_INTR
follow, then decimal post-ACK Count and hexadecimal post-ACK
STATUS and MI_INTR. Count is relative to that phase's START.
A zero upper Count means no raw MI.DP was observed.

`COPYRECTMARK` follows ID and phase with the four marker/guard
words in hexadecimal. `COPYRECTDATA` follows ID, phase and
decimal sample index with six hexadecimal framebuffer words.
Samples 0–15 are x=0–15 on row 2. Samples 16 and 17 cover the
preceding word and the first word on row 3.

`COPYRECTSTART` gives ID, decimal Count and hexadecimal START,
END, CURRENT, STATUS and raw MI_INTR before the new END write.

ID 309 emits `RDPQUEUE` with decimal ID and arm (0 FullSync
with START+END, 1 NOP with START+END, 2 FullSync with START
only). The next hexadecimal fields are the failure bitmap,
valid-edge mask, low opcode word, low marker, high marker at
the observation cutoff, low guard and final high marker.
The decimal fields give the high START and END write
brackets, the low raw MI.DP bracket from unfreeze, and the
low-page restoration flag. An upper IRQ Count of zero
indicates no assertion was observed.

`RDPQUEUEEDGE` gives decimal ID, arm, checkpoint and Count
since the prior FullSync submission, then hexadecimal START,
END, CURRENT, STATUS, raw MI_INTR, SP_STATUS and SP PC.
Checkpoints are 0 prior DP, 1 prior ACK, 2 SP BREAK, 3 SP ACK,
4 low range frozen, 5 high START, 6 high END, 7 release,
8 low raw DP, 9 low DP ACK, 10 terminal, and 11 high cleanup.

ID 1135 emits `RDPEXT` with decimal ID, trial, arm (0 paced
triangles, 1 bulk triangles, 2 paced NOPs) and offer count.
The next fields are hexadecimal failure bitmap, command base and
terminal END, SP_STATUS and VI_CONTROL, decimal AI_LEN, hexadecimal
AI_STATUS, decimal count of backlogged pre-offer readings, and
hexadecimal post-ACK MI. The last four fields are decimal Count
brackets for terminal CURRENT and first raw MI.DP. The bitmap byte
for each arm uses bits 0–6 for setup, schedule, register state,
fetch backlog, completion, draw and guards.

`RDPEXTOFFER` gives decimal trial, offer index and Count target,
hexadecimal offered END and decimal write bounds. `RDPEXTSAMPLE`
gives decimal trial, offer index, phase (0 before, 1 after, 2 terminal),
Count bounds and hexadecimal END, CURRENT, STATUS and raw MI.
`RDPEXTPIXELS` gives decimal trial and eight hexadecimal words
for the full color and depth hashes, two interior color words,
two interior depth words and two trailing guards.

ID 1136 uses the same record fields with a `RDPTEXUSE` prefix.
Its `RDPTEXUSEMODE` record gives decimal trial and draw mode
(0 TEXEL0 × SHADE with opcode 0F, 1 SHADE with opcode 0F,
2 SHADE with padded opcode 0D). Arm 0 is paced and arm 1
is bulk. The raw fetch and DP brackets remain independent
for every mode and arm.

ID 1137 uses the same trial, offer, sample and pixel layouts with
an `RDPFIRST` prefix. The arms are 0 for sham and 1 for FREEZE.
`RDPFIRSTSTATUS` gives decimal trial and status write index (0 hold,
1 thaw), hexadecimal operand and decimal Count write bounds.
Sample phases 3 and 4 give the readings before and after the
matching status write. Phase 5 gives a held snapshot before thaw.
Phase 6 gives the additional first-extension snapshot when the
immediate read sees the prologue or an aligned early fetch cursor
with the corresponding busy status.
Phases 0–2 retain the ordinary before-offer, after-offer and
terminal meanings. Bit 3 of each arm's failure byte reports the
successor state and bit 7 reports the first-extension pair.

ID 1138 emits `RDPVISBASE` with decimal ID, hexadecimal START,
first END, successor END and final END, then decimal trial count.
`RDPVIS` gives decimal trial, arm, cutoff and row (0 first covered
row, 1 last), followed by hexadecimal failure bits, sampled color,
final first-row, last-row and successor colors, guard and post-ACK
MI. Arm bits 0–2 enable drawing, the trailing PipeSync and the early
successor respectively.

`RDPVISTIME` gives decimal trial and five decimal Count brackets.
They bound the first END, successor END, CPU pixel read, FullSync
END and first pending MI.DP. `RDPVISSTATE` gives decimal trial,
phase and Count bounds, then hexadecimal END, CURRENT, STATUS
and raw MI. Phase 0 follows the pixel read, phase 1 precedes the
FullSync offer and phase 2 follows the raw DP observation.
Bits 7 and 8 of the failure bitmap distinguish early and late
color publication.

ID 1139 emits `RDPSPLIT` with decimal ID, trial and arm, then
hexadecimal check failures, snapshot mask, first END, successor
START and final END. Arms 0–4 select lower START, upper START,
contiguous END-only, bulk draw and empty range. Failure bits
0–6 cover setup, partial-range drain, successor START, final
cursor or IRQ/ACK, final color, guard and the empty range.

`RDPSPLITTIME` gives decimal trial and six Count brackets for
first END write, first CURRENT reaching END, successor START
write, final END write, final CURRENT reaching END, and first
raw MI.DP. Absent brackets are zero. `RDPSPLITSTATE` gives
decimal trial, phase and Count bounds, then hexadecimal START,
END, CURRENT, STATUS, raw MI, first and last covered pixels, and
guard. Phases 0–5 denote before the first offer, first range
drained, after the disjoint START alone, after final END, first
terminal sample, and after ACK.

ID 1140 emits `RDPBLEND` with decimal ID, trial and arm,
hexadecimal failure bits, START, final END, SP_STATUS and
VI_CONTROL, then decimal AI_LEN, hexadecimal AI_STATUS and
post-ACK raw MI. Arms 0–3 select the covered blend mode, the
mode-only bits-clear contrast, zero area and padded NOPs.
Each arm occupies one byte of the result word. Failure bits
0–7 cover setup, schedule, register state, early fetch state,
terminal state, surfaces, guards and timing. The schedule
bit is unused in this bulk-only fixture.

`RDPBLENDTIME` gives decimal trial and three Count brackets
for the END write, first CURRENT at terminal END and first
raw MI.DP. `RDPBLENDPIXELS` gives decimal trial, hexadecimal
color and depth hashes, two color words, two depth words and
two guards. `RDPBLENDSAMPLE` gives decimal trial, sample
index, phase and Count bounds, then hexadecimal END, CURRENT,
STATUS and raw MI. Phase 0 gives the ten fixed-target
snapshots and phase 1 gives the terminal sample.
ID 1147 uses the `RDPSHADE`, `RDPSHADEOFFER`, `RDPSHADESAMPLE`
and `RDPSHADEPIXELS` formats of the paced END tests. Arms 0–3 use
the low bit for image-read and the next bit for force-blend. Arm 4
is the zero-width control with both bits set. The result bitmap uses
one bit per failing arm. The per-trial trace retains the check bitmap.
`RDPSHADEACCEPT` gives trial and final END acceptance Count bracket.
`RDPSHADEDELTA` gives reciprocal pass, minuend arm, subtrahend arm
and the signed lower and upper bounds for terminal CURRENT and raw DP,
relative to each arm's final END write.

ID 1152 uses the same fields with the prefix `RDPSHADE96`
and four covered arms. Offer index 1 and phase 1 give the
first joint sample after the second END. In the result word,
the five nibbles from least significant to most significant
score structure and guards, color and depth, early CURRENT,
raw DP timing and terminal CURRENT timing. Within each nibble
the bit index is the arm. The per-trial failure bitmap records
early CURRENT at bit 8 and terminal CURRENT timing at bit 9.
Bit 7 records the raw DP timing. Signed reciprocal intervals
use the same `DELTA` format as #1147.
`RDPSHADE96SEED` gives the decimal trial index, hexadecimal RGBA16
scratch fill word and hexadecimal scratch readback after the
image-read draw. Trials 0–3 use red and trials 4–7 use blue.

ID 1161 uses the paced END fields with prefix `RDPSHADEMEM`.
`RDPSHADESEED` gives the decimal trial index, hexadecimal RGBA16
fill word and hexadecimal color word after the image-read draw.
Trials 0 and 3 use the red seed. Trials 1 and 2 use the blue seed.
The result word sets one bit per failing trial, indexed by trial.

ID 1153 uses the paced END fields with prefix `RDPISSUE`.
Arms 0–4 select bulk MI polling, cached shadow, paced writes,
register shadow and sparse bulk. Offer indices enumerate the
common landmarks. Their brackets delimit the scheduled slot's
CPU issue segment. The END address for every slot is the
candidate address from the paced schedule. Only paced writes
that address, while the other arms write the full END at slot
zero. The before and after samples retain the actual END.
The result word has three successive five-bit groups for
correctness, terminal CURRENT timing and raw DP timing.
Each group uses the arm index as its bit index. Per-trial
failure bits 8 and 9 give the two timing checks.

`RDPISSUECPU` gives decimal trial, hexadecimal absolute start
Count, cached table address and schedule proof, then decimal
summed lookup Count, summed issue Count, maximum post-issue
lateness, END write count and inter-landmark raw MI poll count.
`RDPISSUEDELTA` gives reciprocal pass, minuend and subtrahend
arm, signed terminal CURRENT and raw DP brackets, then signed
differences of the lookup and issue sums.

ID 1154 uses the paced END fields with prefix `RDPSHORT`.
Trials 0–7 alternate active SP and its idle replay. Pairs 0–3
are read-only, read/write, reverse-order read/write and
reverse-order read-only. `RDPSHORTWRITE` gives decimal trial
and slot, target Count, write bracket and signed pre-write
lateness for every slot. The idle target comes from the
active arm's write bracket lower bound. `RDPSHORTSP` gives
trial and three remaining-round samples, followed by the
three SP_STATUS samples, final SP_PC, raw MI, SP_MEM_ADDR and
SP_DRAM_ADDR in hex. Samples are after the first and last END
and once the SP and DP have both settled.

`RDPSHORTDELTA` gives pair, edge and signed active-minus-idle
Count bounds. `current` and `dp` use the pre-release origin.
`end-current` and `end-dp` first subtract each arm's actual
final write bracket. This removes final-offer skew while
keeping each measurement aperture.
The eight low result bits identify trial correctness and
schedule failures. Bits 8–11 score the paired terminal CURRENT
delays and bits 12–15 score paired raw DP delays. Both timing
groups use the final-END-relative bounds.

ID 1156 emits the paced END fields with prefix `RDPROW`. Its
arm is twice the DMA mode index plus one for the parked-SP
replay. Mode indices 0–3 are in-page read 320, split read 320,
write 176 and write 8. Each pair emits the active arm first.
`RDPROWENV` gives trial, DMA bytes, RDRAM address, VI origin,
H_START, initial and final beam reads, SP release or matched
HALT write bracket, terminal SP PC, raw and post-ACK MI, and
both LEN aliases. `RDPROWSP` gives trial, witness index
(first END, final END, just after DP ACK, or SP drain), Count bracket, remaining
rows, SP_STATUS, MEM_ADDR and both DRAM_ADDR reads.

`RDPROWWRITE` gives trial, offer index, target, actual write
bracket and signed pre-write jitter for every offer.
`RDPROWCURSOR` gives pair, landmark and signed active-minus-idle
CURRENT before and after that landmark, in bytes.
`RDPROWDELTA` gives pair, edge name and signed active-minus-idle
Count interval relative to each arm's final END write.
`RDPROWSCORE` gives pair and a three-bit cursor, terminal
CURRENT and raw DP failure mask, in that order. Result
bits 0–15 score the paired functional checks. Bits 16–19,
20–23 and 24–27 score cursor, terminal CURRENT and raw DP,
respectively, in DMA mode order.

ID 1141 uses `RDPOP`, `RDPOPTIME`, `RDPOPPIXELS` and
`RDPOPSAMPLE` with the bulk fields used by #1140. Result bits
15–17 score the signed reject-minus-pass CURRENT intervals and
bits 18–20 score the signed raw DP intervals, in the three
draw mode orders. Bits 21–27 score absolute END-to-DP timing
per arm. The existing functional result bits remain separate. Arms 0–2 use
0F SHADE, padded 0D SHADE and 0F TEXEL0 × SHADE with passing Z.
Arms 3–5 repeat those commands with rejecting Z. Arm 6 uses
padded NOPs. The aggregate uses the same low failure bits for
setup, completion, draw and guards. Bits 8–14 identify arms
with a failure.

`RDPOPDELTA` gives decimal reciprocal pass, active arm and
control arm, then signed decimal lower and upper bounds for
the END-to-CURRENT and END-to-raw-DP contrasts. Each pair
subtracts control timing from active timing. The individual
brackets also retain the terminal CURRENT-to-DP interval.

IDs 378–379 emit `RDPVI` with decimal ID and launch halfline,
then hexadecimal list start and terminal address. `RDPVIROW` gives
decimal ID, repetition, arm (0 blank or 1 visible), and MI.DP
assertion bounds in Count relative to launch. The remaining fields
are hexadecimal VI_CONTROL, H_START, SP_STATUS, first and last
framebuffer words, MI_INTR after ACK, and the failed-check bitmap.
`RDPVIEND` adds the decimal offer index and Count bounds for each
DPC_END write. `RDPVISNAP` adds the decimal snapshot index
(0 before final END, 1 after, 2 at MI.DP), hexadecimal DPC_END,
DPC_CURRENT, DPC_STATUS and MI_INTR, then decimal VI_CURRENT. The
summary row is a signed quarter-Count timing at cold startup or a
two’s-complement observation after display initialization.

For #380, `RETRACEAI` gives ID, raw SP_STATUS, first AI_STATUS,
AI_LEN, second AI_STATUS and the decimal setup disposition.
Dispositions 0–3 mean already idle, rejected, drain timed out,
and drained. The diagnostic ID 418 emits `AISETUP` with ID,
arm, raw written LEN, STATUS/LEN/STATUS, raw MI, disposition,
elapsed Count for the zero-arm gate and drain, then terminal
STATUS/LEN/MI. Its arms are clean, raw zero, masked zero and
occupied nonzero. [Setup controls](ai.md#disabled-descriptor-setup-for-380)

Diagnostic ID 419 emits `AIBOOT` with decimal ID, arm, phase,
offered length and elapsed Count, followed by hexadecimal
STATUS, LEN, confirming STATUS, MI pending and MI mask. Arms
0–2 give prompt ACK, delayed ACK and occupied ACK. Phases
0–3 sample before the offer, before ACK, after ACK and after
settling. Phase 0 has its own Count origin. The other phases
measure from just before the offer.
Each arm has five result bits in order for entry idle, MI.AI
assertion and ACK, unexpected FULL, incorrect LEN and BUSY
retirement or retention. Bit 15 marks a failed inter-arm
empty drain. [Boot-waveform controls](ai.md#disabled-pif-zero-offer-and-later-ack)

ID 380 emits `RETRACE` with decimal ID, repeat, mode (0 prior
outstanding, 1 prior drained, 2 CPU only), and arm (0 early or 1 late).
The remaining decimal fields give launch and construction VI_CURRENT,
construction start and finish, prior and next END Count brackets
and the second-wait arming bracket. These are followed by hexadecimal
MI_INTR before and after stale-deadline ACK handling, then decimal
selected edge index and a hexadecimal failure bitmap.

`RETRACEREADY` gives decimal ID, repeat, mode and arm, then
hexadecimal DPC_END, DPC_CURRENT, DPC_STATUS and MI_INTR when the
next list is ready, decimal VI_CURRENT and the three final
hexadecimal pixel witnesses. `RETRACEEDGE` adds a decimal edge index
(0 first VI, 1 second-field deadline, 2 next VI if the deadline was
missed, 3 prior DP, 4 next DP), the Count bracket, hexadecimal
DPC_END, DPC_CURRENT, DPC_STATUS and MI_INTR, then decimal VI_CURRENT
and DP ACK Count and hexadecimal MI_INTR after DP ACK. The ACK fields
are zero for VI edges. `RETRACESLACK` reports signed lower and upper
deadline-minus-arming bounds, construction Count and the interval
from construction finish to next END, which is zero in the CPU-only arm.

ID 380's one-entry software queue subcase emits `RETRACEQUEUE`
with decimal ID, repeat, arm (0 outstanding, 1 drained), launch beam,
wait beam and wait entry Count. Hexadecimal DPC_STATUS and MI_INTR
at entry are followed by the decimal receipt bracket, VI and graphics
slot contents at entry, VI slot at receipt, token removed, drop Count
and later accepted token. The final failure bitmap is hexadecimal.
Token 1 identifies the first VI, token 2 the next VI, and zero denotes
an empty slot or an absent event.

`RETRACEQUEUEDP` gives decimal ID, repeat, arm and Count brackets for
prior END and raw DP. It then gives hexadecimal MI_INTR, DPC_STATUS
and DPC_CURRENT at raw DP, decimal ACK Count, hexadecimal post-ACK
MI_INTR and decimal software post Count. `RETRACEQUEUEVI` gives
decimal ID, repeat, arm and the two raw VI Count brackets.

ID 380's receive-boundary controls emit `RETRACERECV` with
decimal ID, repeat and arm (0 early, 1 inside wait, 2 after
receive). The next decimal fields are launch VI, phase Count,
offer VI, entry Count, entry VI and receive VI. Hexadecimal
DPC_STATUS and MI_INTR at entry precede the decimal receive
and consume brackets, VI slot at entry and receive, token
consumed, next accepted token, and a hexadecimal failure bitmap.

`RETRACERECVDP` follows ID, repeat and arm with decimal END and
raw DP brackets, hexadecimal MI_INTR, DPC_STATUS and CURRENT
at raw DP, decimal ACK Count, hexadecimal MI_INTR after ACK
and decimal graphics mailbox post Count.

`RETRACERECVVI` adds decimal edge index (0 first, 1 deadline,
2 following), raw VI and handler brackets, hexadecimal raw
MI_INTR, decimal beam, slot before and after, token posted and
token dropped. Zero identifies an empty slot or absent token.
`RETRACERECVSLACK` gives the signed Count brackets for raw
deadline minus receive, deadline handler minus receive, and
raw deadline minus VI consumption, in that order. All Counts
are relative to launch.

Receive arms 3–6 of ID 380 are the two-by-two title-style
work controls. `RETRACETITLEWORK` gives ID, repeat, arm, pass
counts before and after graphics receive, then the before-work
Count bracket, summed construction Count and data witness.
The next four fields give the same data for the after-work
phase. The last three are the graphics token present at receive
entry and the second VI receive Count bracket. The existing
`RETRACERECV` lines retain both tokens, the independent raw
MI.DP and MI.VI brackets, and the signed VI slack.

ID 381 emits `GFXYIELD` with decimal ID, repeat, requested yield count
and launch VI halfline. Hexadecimal AI_LEN at launch, final SP and DP
is followed by decimal completed graphics segments and a hexadecimal
failure bitmap. The decimal accepted-END bracket is followed by
hexadecimal DPC_END, DPC_CURRENT, DPC_STATUS and raw MI_INTR. The
last decimal bracket gives the first observation of terminal DPC_CURRENT.

`GFXYIELDEDGE` gives decimal ID, repeat, requested yield count and
event index. SP events alternate between graphics and audio until
final graphics at index twice the requested yield count. DP uses
index 5. Decimal Count brackets give SP release and raw MI assertion
relative to launch. The release bracket is zero for DP. Hexadecimal
MI_INTR, SP_STATUS, SP PC, DPC_END, DPC_CURRENT and DPC_STATUS follow,
then the decimal CPU acknowledgement bracket and hexadecimal
post-ACK MI_INTR. `GFXYIELDTAIL` pairs the signed decimal lower and
upper raw DP-minus-final-SP bounds with the same bounds for
CPU acknowledgement.

ID 1146 emits `GFXSTART` with decimal ID, trial, DMA arm and
release bracket, hexadecimal failure bitmap, SP status, PC,
MEM_ADDR, DRAM_ADDR and checksum, decimal mismatched word count,
hexadecimal post-ACK MI and decimal upper edge of the first START
read. The low byte of the result scores no DMA and the next byte
scores the DMA arm. Bit 16 independently scores the no-DMA
release-to-START bracket and bit 17 scores the DMA bracket.

`GFXSTARTSTATE` gives trial, event, the last negative Count edge,
the joint read's Count bracket, and hex START, END, CURRENT, STATUS
and MI. Events 0–2 are the completed old range, first post-release
sample and new START. Events 3–8 alternate END and CURRENT at +8,
+48 and +144 bytes. Events 9 and 10 are raw MI.SP and MI.DP.
`GFXSTARTTIMING` gives the trial index, signed lower and upper
Count since SP release, and the hexadecimal result bit for that
trial's arm, or zero when the bracket overlaps its band.
`GFXSTARTDELTA` gives the reciprocal pair index and signed lower
and upper DMA-minus-no-DMA release-to-START bounds.

ID 1145 emits `GFXWRAP` with decimal ID, trial index and arm
(0 linear, 1 wrapped), hex high and low bases, decimal VI line,
hex AI_LEN at launch and final SP, arm failure bitmap and four
sampled pixel words. `GFXWRAPSP` gives trial, event, release and
raw MI.SP Count brackets, SP PC, SP_STATUS, raw MI and post-ACK MI.
Events 0–4 are the first yield, first audio, second yield, second
audio and final graphics SP.

`GFXWRAPSTATE` gives trial, sample index, Count bracket, START,
END, CURRENT, STATUS and raw MI. Samples 0–4 follow the five SP
acknowledgements, sample 5 is the first observed accepted
successor, and sample 6 is the raw DP observation. `GFXWRAPDP`
gives the trial, terminal-CURRENT, raw MI.DP and ACK Count
brackets, post-ACK MI and the signed raw DP-minus-final-SP
interval. Brackets are decimal. Register and MI values are hex.

ID 1151 emits `GFXWRAPTAIL` with decimal ID, trial and arm
(0 linear, 1 wrapped), hexadecimal ownership bitmap, and four
decimal Count brackets relative to launch. They are final MI.SP,
the first accepted successor sample, terminal CURRENT and raw
MI.DP. Six signed decimal fields give the lower and upper bounds
for successor minus final SP, DP minus terminal CURRENT, and
DP minus final SP. A signed pair of `-2147483648` marks a missing
edge. The low two bytes of the result retain the original fixture's
ownership checks. Bits 16 and 17 flag the two timing intervals in
the linear arm. Bits 18 and 19 flag them in the wrapped arm.

ID 1158 emits `GFXRESUME` with decimal ID, repeat and arm (0 live,
1 no yield, 2 drained), a hexadecimal failure byte, decimal segment
count, then hex VI_CURRENT, H_START, VI origin and both AI_LEN
samples. Decimal brackets give the SIG0 request slot and, in the
drained arm, first observation of CURRENT reaching the prefix END.

`GFXRESUMESP` adds event (0 first graphics, 1 final graphics,
2 following audio), release and raw MI.SP Count brackets, then hex
PC, SP_STATUS, raw MI and MI after ACK. In the no-yield arm both
graphics records refer to the same interrupt.

`GFXRESUMEDPC` gives sample (0 yield, 1 before resume, 2 after
resume, 3 middle END, 4 final SP, 5 just before audio release,
6 raw DP), its Count bracket, hex START, END, CURRENT, STATUS,
MI and nearby VI_CURRENT, and signed decimal unread bytes.
`GFXRESUMEDP` gives the terminal CURRENT and raw MI.DP brackets,
hex post-ACK MI and two signed Count bounds before the four color
and two guard words. The last two fields of each SP and DPC line
also give that sample's signed Count bounds relative to the audio
release. A pair of `-2147483648` marks an unavailable signed
interval. Other Count brackets use the trial launch as zero.

ID 382 emits `PREEMPT` with decimal ID, repeat, arm (0 short, 1
long) and launch VI halfline, hexadecimal failure bitmap, decimal
completed segments and hexadecimal SP_STATUS after SET_SIG0.
Decimal Count brackets for the request check and the SET_SIG0 write
follow, then decimal request VI_CURRENT and hexadecimal SP_STATUS
before the command, DPC START, END, CURRENT, STATUS and MI_INTR.
A zero write bracket denotes the arm with no SET_SIG0 write.

`PREEMPTSP` gives the same ID, repeat and arm, then event index (0
initial graphics, 1 first audio, 2 first graphics resume, 3 second
audio, 4 final graphics resume), decimal Count brackets for release
and raw MI.SP, then hexadecimal SP_STATUS, SP PC, MI_INTR and MI_INTR
after ACK. `PREEMPTDP` gives accepted-END, terminal-CURRENT, raw DP
and DP acknowledgement brackets. `PREEMPTDELTA` gives the signed
decimal second audio release minus raw final graphics SP bracket.
All absolute brackets are relative to launch.

ID 383 emits `GFXWORK` with decimal ID, repeat, loop iterations,
wait flag (0 bypass, 1 wait) and launch VI halfline, then a
hexadecimal failure bitmap. Decimal Count brackets give SP release,
SIG1 and raw MI.SP. Hexadecimal SP_STATUS, SP PC, DPC_STATUS and
MI_INTR are sampled at raw MI.SP.

`GFXWORKDP` gives decimal ID, repeat, loop iterations and wait flag,
then decimal brackets for accepted DPC_END, terminal DPC_CURRENT and
raw MI.DP, followed by the CPU SP and DP acknowledgement Counts.
All Counts are relative to launch.

ID 384 emits `SPCENSUS` with decimal ID, repeat, context (0 idle,
1 concurrent graphics, 2 concurrent graphics with an output wait),
sampling mode (0 MI only, 1 cached loads,
2 MI mask, 3 bracketed SP), and launch VI halfline. A hexadecimal
failure bitmap is followed by decimal slot count, maximum start
lateness, minimum and maximum sample cost, running samples,
PC changes within a sample and SP DMA samples. Bit 6 of the bitmap
flags an individual out-of-band SP sampling pair. The last field
is hexadecimal raw MI at the end of the sample window.

`SPCENSUSEDGE` gives the same ID, repeat, context and mode, then
decimal Count brackets for SP release, raw SP and raw DP, followed
by SP and DP acknowledgement Counts. Counts are relative to the
start of the trial. Zero event fields denote an unobserved event.
`SPCENSUSDELTA` gives ID, repeat, context and baseline mode (0 MI
only, 2 MI mask), then signed Count brackets for SP sampling
minus baseline at raw SP and raw DP.

ID 385 emits `IMEMDPC` with decimal ID, repeat and arm (0 resident,
1 DMA drain, 2 immediate fetch), then hexadecimal failure bitmap,
executed-gate tag and DMA source. Decimal first BUSY Count is
followed by hexadecimal local and DRAM cursors sampled during BUSY,
SP_STATUS and SP PC at raw MI.SP, final local and DRAM cursors, and
MI_INTR after ACK. Zero BUSY Count denotes an unobserved sample.

`IMEMDPCEDGE` gives the same ID, repeat and arm, then decimal edge
index (0 START, 1 NOP-prefix admission, 2 raw MI.SP, 3 raw MI.DP),
the decimal Count bracket, and hexadecimal DPC START, END, CURRENT,
STATUS and raw MI_INTR. Counts are relative to SP launch. Only observed
stages emit an edge row.

ID 386 emits `FILLCOST` with decimal ID, repeat, arm, rectangle
count and rectangle height. Arms 0–3 are 2×60, 8×60, 2×240 and
8×240 repeated at the origin. Arm 4 draws the 8×60 strips.
The remaining decimal fields give the final END-write upper Count,
the terminal-CURRENT bracket and the raw MI.DP bracket. Count zero
is the lower edge of the END write. Hexadecimal fields give
DPC_STATUS, MI_INTR, final END and CURRENT, first and last covered
framebuffer words, the guard word and the failure bitmap. Bitmap
bits 5 and 6 flag the per-arm timing and matched-coverage contrast.

ID 387 emits `IMEMMAX` with decimal ID and repeat, then hexadecimal
failure bitmap, source base and executed markers (immediate,
after drain). The decimal MI.SP Count bracket is followed by
hexadecimal SP_STATUS, SP_PC and local and source cursors sampled
after the MI read. The decimal drain bracket precedes hexadecimal
terminal SP_STATUS, local and source cursors, and residual RD_LEN.
An upper bound of zero denotes an unobserved event. Failure bits
0 through 7 cover setup or timeout, resident marker, cursor
checkpoints, terminal DMA, IMEM payload, drained execution,
DMEM guard, and BREAK while BUSY before drain, respectively.

`IMEMMAXROW` gives decimal ID, repeat, target row and Count bracket,
then hexadecimal SP_STATUS, SP_DRAM_ADDR, SP_MEM_ADDR, SP_DRAM_ADDR
again and SP_STATUS again. Count brackets are relative to HALT release.
Only sampled checkpoints emit rows.

ID 388 emits `IMEMVIS` with decimal ID followed by hexadecimal
failure bitmap, DMA source, terminal local and source cursors,
residual RD_LEN, PC and SP_STATUS. Bits 0 through 7 cover setup or
timeout, active cursor bracket, idle BUSY, resident operands,
active operands, drained operands, terminal state, and final IMEM
payload, respectively.

`IMEMVISROW` gives decimal ID, arm (0 resident, 1 active, 2 drained),
sample and DMA_BUSY before the calls. The hexadecimal fields give
SP_DRAM_ADDR before, the two latched 32-bit operands, and
SP_DRAM_ADDR after. The row ends with decimal DMA_BUSY after.
The four active samples target rows 1, 5, 9 and 13.

ID 389 emits `IMEMBREAK` with decimal ID, repeat and arm (0 idle
DMA, 1 drained prior, 2 outstanding prior), hexadecimal failure
bitmap, controller mask and source start/end, then decimal VI
line. Launch DPC STATUS, CURRENT and raw MI follow in hex. Decimal
SI issue and late-END Counts precede hexadecimal terminal SP_STATUS,
local and source cursors, raw MI and the SI guard. Failure bits
0 through 6 cover timeout, prior graphics, SI, later DP ordering,
BREAK and ACK status, RSP cursor witnesses, and terminal state.

`IMEMBREAKEDGE` gives ID, repeat, arm and event index (0 prior DP,
1 SI, 2 first BREAK, 3 second BREAK, 4 later DP). The decimal event
bracket is followed by hexadecimal raw MI before and after ACK,
DPC STATUS and CURRENT, the decimal SP sampling bracket, and
hexadecimal SP_STATUS before and after ACK, SP_PC, DRAM before,
local cursor and DRAM after. Count brackets are relative to launch.
The masked control's second BREAK bracket comes from HALT/BROKE.

`IMEMBREAKRSP` gives decimal ID, repeat, arm and BREAK index, then
RSP-side BUSY, DRAM, local cursor, DRAM and BUSY. The two BUSY fields
are decimal. The three cursors are hexadecimal.

ID 390 emits `DMAPAIR` with decimal ID, repeat and arm (0 immediate
short spacing, 1 immediate long spacing, 2 drained long spacing).
Hexadecimal failure bitmap and source base precede decimal RSP loop
iterations and the Count at which the CPU releases the second
stage. Hexadecimal fields give first and final local and source
cursors, SP status and PC at raw MI.SP, and post-ACK raw MI.
Bits 0 through 6 cover timeout, first terminal cursors, the gate
selection or second BUSY witness, START offer, NOP-prefix admission,
raw completion witnesses, and final cursors or copied words.

`DMAPAIRWORDS` gives decimal ID, repeat and arm, followed by
hexadecimal first and last DMEM words captured after the first
drain, the gate operand, and the final IMEM gate's two instructions.
`OVERLAPSP` index 0 is the CPU cursor snapshot at the second BUSY
observation. `DMAPAIREDGE` gives decimal ID, repeat, arm, event index
(0 first drain, 1 START offer, 2 prefix accepted, 3 MI.SP, 4 MI.DP)
and Count bracket, then hexadecimal START, END, CURRENT, DPC STATUS
and raw MI. Counts are relative to the original RSP launch.

ID 395 checks all three immediate, zero-spacing START-to-NOP bracket
midpoints in signed CP0 Count. The timing row retains the largest
bound miss, or the first midpoint when all three pass. The
underlying START and NOP brackets are events 1 and 2 of the ID 390
`DMAPAIREDGE` records. Event 0 retains the separate first-DMEM drain
bracket. ID 390 also retains the spaced and drained controls.

ID 1050 emits `DMACHAIN` with decimal ID, repeat and arm
(0 CPU handshake, 1 autonomous). Hexadecimal failure bitmap,
source and both source endpoints precede decimal launch upper
bound and CPU handoff bracket. The first-drain cursor pair,
final SP status and PC, raw MI and post-ACK MI follow in hex.
Bits 0–6 cover timeout, the CPU control's first terminal
cursor, missing or overlapping second-read edges, active
descriptor, drained descriptor, terminal payload or SP state,
and IRQ or DP stability. `DMACHAINWORDS` retains the same
DMEM and IMEM witness words as `DMAPAIRWORDS`. The third word
is the DMEM word at the old gate-operand slot in this arm.

`DMACHAINEDGE` gives decimal ID, repeat, arm, event index and
Count bracket, then hexadecimal SP_STATUS. Events 0–4 are first
drained SIG1, second post-RD_LEN SIG2, second BUSY, second
drain, and fresh raw MI.SP. The two signals are RSP instruction
witnesses. The BUSY and drain intervals come from separate
CPU STATUS reads. The raw IRQ bracket ends at the MI read.

`OVERLAPSP` and `DMACHAINSTATE` have matching decimal sample
indices (0 second accepted, 1 second drained, 2 +250,000 Count
cut). The latter adds hexadecimal second STATUS, RD_LEN,
WR_LEN and raw MI. Counts are relative to the launch call.


ID 391 emits `DMASERIAL` with decimal ID, repeat, arm (0 NOP, 1
serial) and mode (0 polling, 1–4 quiet checkpoints in chronological
order). Hexadecimal failure bitmap and RDRAM source precede the
decimal VI line, hexadecimal expected and actual prelude words,
and decimal Count of the final SIG1 and BREAK observation.
Bits 0, 1, 3, 4, 5, 6 and 7 cover timeout, unobserved giant BUSY
edges, quiet checkpoints, payload or final cursors, the onset
band, the active duration band, and quiet payload progression.

`DMASERIALEDGE` contains decimal ID, repeat and arm, then the CP0
Count brackets for giant BUSY onset and its falling edge, each
followed by hexadecimal SP_STATUS. A zero upper edge means the
transition was unobserved. Onset requires giant LEN and BUSY.

`OVERLAPSP` gives the raw SP snapshot for each quiet mode.
`DMASERIALPOS` adds the target Count, hexadecimal RD_LEN and second
SP_STATUS, and signed payload positions. A position of -1 means
the cursor did not describe an interior beat of the giant read.
All Counts are relative to SP launch.

ID 1020 emits `OVERLAP` with decimal ID and connected-controller
bitmask, then hexadecimal SP first source/end, second source/end,
launch PC and terminal BREAK PC. Each `OVERLAPROW` starts with
decimal ID, repeat, arm (0 drained or 1 outstanding), VI_CURRENT
and the SI trigger Count bracket. Hexadecimal fields give launch
DPC_END, DPC_CURRENT, DPC_STATUS and MI_INTR, completed DPC_CURRENT,
SI_STATUS at MI.SI and the controller guard result. Signed decimal
first-descriptor payload progress follows, then the hexadecimal
failure bitmap.

`OVERLAPMI` adds the decimal event index (0 DP, 1 SI, 2 SP),
Count bounds, and the hexadecimal sampled and post-ACK MI_INTR.
`OVERLAPSP` gives decimal sample index (0 at MI.SI or 1 at MI.SP),
Count bounds, then hexadecimal SP_STATUS, SP_PC, SP_DRAM_ADDR,
SP_MEM_ADDR and SP_DRAM_ADDR again. `OVERLAPREPLY` gives the four
hexadecimal controller reply words. `OVERLAPDELTA` gives signed
outstanding-minus-drained SI latency in half-Count units and
SP progress in bytes. A progress value of `-2147483648` means
a first-descriptor cursor was unavailable in at least one arm.

ID 1024 shares the `OVERLAP` records, with arm 0 for AI idle and
arm 1 for the active FIFO. The terminal PC is the normal HALT PC.
`OVERLAPAI` gives decimal ID, repeat and arm, followed by hexadecimal
launch AI_LEN, launch AI_STATUS, the second SP_STATUS at MI.SI, and
the first and last words of the final DMEM row and short IMEM payload.
`OVERLAPSP` sample indices 2–4 are the extra fixed checkpoints.
`OVERLAPAIMARK` gives decimal ID, repeat, arm, sample index and target
Count, then hexadecimal second SP_STATUS, AI_LEN and AI_STATUS, and
signed decimal first-descriptor bytes transferred. A value of −1
means an active cursor could not be established. For ID 1024 the
`OVERLAPDELTA` differences are FIFO-minus-idle. `OVERLAPAIDELTA` gives
the three signed FIFO-minus-idle differences for the MI.SI time,
MI.SP time and MI.SP minus MI.SI interval. All three use half-Count
units and retain the sign.

The matched onset runs for ID 1024 emit `OVERLAPONSET` with decimal
ID, repeat, arm (0 short, 1 long), loop iterations, early and quiet
VI_CURRENT, and upper Count bounds of the two HALT-release writes.
The lower release bound is zero. The next six fields give the first
HALT-clear and BUSY brackets in lower Count, hexadecimal status,
upper Count order. They are followed by the decimal lower bound from
the last unconfirmed cursor sample, the hexadecimal second SP_STATUS
of the cursor sample and a hexadecimal failure bitmap.
`OVERLAPSP` index 5 carries the early cursor sample. Zero upper bounds
identify missing observations. `OVERLAPONSETDELTA` gives decimal ID,
repeat, signed long-minus-short BUSY bounds and signed long-minus-short
cursor observation bounds, in Count. `OVERLAPQUIET` has decimal ID,
repeat, arm, target Count, lower and upper sample Count and signed
payload bytes. A signed payload value of −1 marks an unavailable
active cursor.

ID 392 emits `SPFC0` with decimal ID, pair and arm (0 stores 2,
1 stores `01600160`). Decimal columns record release upper bound,
last clear/first set raw MI.SP Count bounds and VI_CURRENT.
Hexadecimal columns record raw MI before and after ACK, terminal
SP_STATUS, SP_PC and FC0. The decimal work checksum precedes the two
hexadecimal payload words and terminal SP_MEM_ADDR/SP_DRAM_ADDR.
All Counts use the timestamp before the release write.
`SPFC0DELTA` gives decimal ID and pair, followed by the signed
changed-minus-retained lower and upper Count bounds.

ID 1027 emits `SPPREFIX` with decimal ID, repeat, arm, launch
VI_CURRENT, release upper bound and CP0 IP2 lower and upper Count.
Arms 0–4 are no DMA, read-only, write-only, mixed BUSY and mixed
FULL. Hexadecimal fields then give the MI mask, CPU Cause before
release, Cause at first IP2, raw MI before and after ACK, Cause
after ACK, SP_STATUS, SP_PC and failure bits. Count is relative to
the timestamp immediately before the release write.

`SPPREFIXDATA` gives ID, repeat, arm, then hexadecimal RDRAM
base, terminal MEM_ADDR and DRAM_ADDR, both LENs, two RSP tallies
and terminal descriptor-table pointer, and the DMEM and RDRAM
hashes. The first tally includes the final drain. The second ends
after the last offer. The high byte counts FULL observations after
second offers. The low 24 bits count asserted wait samples.
`SPPREFIXDELTA` gives decimal ID, repeat, arm and signed
lower and upper Count differences from its no-DMA control.
Result bits 0–5 cover setup, BREAK and ACK, drain, DMA cursors and
LENs, payload and guards, and wait or FIFO witnesses.

ID 1028 emits `SPROW`, `SPROWIRQ`, `SPROWDATA`, `SPROWDELTA`
and `SPROWSPLIT`. Each starts with decimal ID, traversal pass,
page pair, iteration count and arm. Arms 0–6 are the matched no-DMA
control, 16 bytes, 64 bytes, two within-page 320-byte controls,
then the 256+64 and 160+160 splits. The alignment-matched controls
for arms 5 and 6 are arms 3 and 4 respectively.

- `SPROW` continues with decimal descriptor bytes, hexadecimal
  source, decimal VI_CURRENT, release upper Count, last clear and
  first set Cause.IP2 Count, and hexadecimal failure bitmap.
- `SPROWIRQ` continues with hexadecimal MI mask, Cause before release
  and at first IP2, raw MI before and after ACK, Cause after ACK,
  terminal SP_STATUS and SP_PC.
- `SPROWDATA` continues with hexadecimal terminal MEM_ADDR, DRAM_ADDR
  and both LENs, decimal completed iterations and asserted BUSY
  samples, hexadecimal DMEM and source hashes and DPC_STATUS, decimal
  AI_LEN and hexadecimal VI horizontal window.
- `SPROWDELTA` and `SPROWSPLIT` continue with signed lower and upper
  Count differences from the same-run no-DMA or alignment-matched
  within-page control respectively. Subtraction uses both bracket
  endpoints.

Result bits 0–7 cover setup, BREAK and ACK, drain, cursors and LENs,
payload and guards, absolute timing, paired page-split timing and
the within-page alignment comparison. The separately reported idle
control leaves the raw source and local cursor readable after its
NOP in the length-write slot.

ID 1031 emits `SPSEAM`, `SPSEAMCURSOR`, `SPSEAMEND` and
`SPSEAMDELTA`. The first fields give the ID, traversal pass, page
pair, observer index and geometry arm (0 NOP, 1 in-page, 2 split).
Observer zero is the quiet 32-read run. The others each use one
read and a single serial MMIO snapshot.

- `SPSEAM` continues with iteration count, requested sample
  offset, hexadecimal source, VI line, BREAK Count bounds and
  hexadecimal failure bitmap.
- `SPSEAMCURSOR` gives the Count before and after the first DRAM
  read, the Count after STATUS and the Count after the second
  DRAM read. Hexadecimal fields give first DRAM_ADDR, MEM_ADDR,
  RD_LEN, WR_LEN, STATUS and last DRAM_ADDR. STATUS is read
  immediately after the first DRAM word.
- `SPSEAMEND` gives raw MI before and after ACK, SP_STATUS, PC,
  MEM_ADDR, DRAM_ADDR and both residuals in hexadecimal, then
  the decimal iteration and BUSY poll counts and the hexadecimal
  DMEM and RDRAM hashes.
- `SPSEAMDELTA` omits the observer index and gives the signed
  quiet Count bracket minus the preceding geometry's bracket.
  The two contrasts are in-page minus NOP and split minus in-page.

The test reuses #1028's failure bits for setup, completion,
cursors, payload, and absolute and paired quiet timing.

ID 1032 emits `PRIORDP`, `PRIORDPSTATE` and `PRIORDPIRQ`.
The first fields give decimal ID, repeat and arm (0 drained,
1 outstanding). All Count brackets use the same per-arm epoch.

- `PRIORDP` continues with the hexadecimal failure bitmap and
  END, decimal VI line and AI_LEN, END-write and SP-release
  brackets, then hexadecimal terminal PC, RSP checksum and
  the framebuffer word.
- `PRIORDPSTATE` gives the decimal stage (0 before release,
  1 after), the sample bracket and hexadecimal CURRENT,
  DPC_STATUS, SP_STATUS and raw MI.
- `PRIORDPIRQ` gives the decimal event (0 DP, 1 SP), raw edge
  and CPU ACK brackets, and hexadecimal MI at the edge and
  after ACK, CURRENT, DPC_STATUS and SP_STATUS. The final two
  decimal fields give signed edge bounds relative to SP release.

Failure bits 0–6 cover setup, launch state, ordering, ACK,
DP state, SP state, and paint or RSP checksum. The aggregate
result gives one byte per arm.

ID 1033 emits `SIRACECAL` with the hexadecimal connected mask,
then decimal bounds for two raw VI observations and the independent
SI read trigger. The measured field period and SI latency follow.

The trial records begin with decimal ID, repeat and arm. Arms 0–3
are near SI with outstanding DP, near SI with drained DP, early
SI with outstanding DP, and early SI with drained DP.

- `SIRACE` gives hexadecimal failures, decimal arm beam, predicted
  second VI, SI and DP due Counts, actual SI write and DPC END
  brackets, then hexadecimal END, CURRENT and DPC_STATUS
  sampled at VI 2, and the framebuffer word.
- `SIRACEIRQ` gives event index (0 SI, 1 DP, 2–4 VI tokens
  1–3), decimal raw and ACK brackets, then hexadecimal raw MI,
  MI after ACK, device status and cursor. Arm 4 holds the
  independent calibration SI event. Status and cursor are
  meaningful for SI and DP.
- `SIRACEVI` gives the VI token, beam, prior mailbox value,
  posted token and dropped token in decimal. Zero denotes
  an empty mailbox or an absent post or drop.
- `SIRACECONSUME` gives the two decimal take brackets and token
  numbers, then the hexadecimal SI guard verdict and replies.
  The first take's upper bound also marks entry to the second
  wait.

Result bits 0–6 cover setup, VI state, SI state, DP state,
mailbox bookkeeping, the qualified DP and VI ordering, and
the SI phase. Each arm occupies a byte in the aggregate.

ID 1029 emits `SPPHASE`, `SPPHASEPOLL`, `SPPHASESTATE` and
`SPPHASEDELTA`. The first four decimal fields are ID, traversal pass,
release-offset index and program (0 adjacent, 1 independent).
The first three record families then give the observer index
(0 Cause, 1 early status, 2 near status, 3 late status).

- `SPPHASE` continues with the requested release offset and first poll
  target in decimal Count (−1 selects Cause). Hexadecimal fields
  give the raw anchor Count and before/after release timestamps,
  followed by decimal VI_CURRENT and a hexadecimal failure bitmap.
- `SPPHASEPOLL` gives hexadecimal before/after Count and value for the
  first poll, before/after Count for the last clear poll, and
  before/after Count and value for the concluding poll. The last
  decimal field marks a witnessed completion. The last-clear pair
  stays zero when the first poll already sees completion.
- `SPPHASESTATE` gives hexadecimal MI mask, SP_STATUS and Cause before
  release, terminal SP_STATUS and PC, checksum, raw MI and Cause
  before ACK, then raw MI and Cause after ACK.
- `SPPHASEDELTA` gives the signed Cause interval minus the
  offset-zero interval for the same pass and program.

Result bits 0–6 cover setup, observer completion, SP state and
work, interrupt and ACK, release and absolute timing, status order,
and the Cause phase spread.

ID 1030 reuses `SPPHASE`, `SPPHASEPOLL` and `SPPHASESTATE`
with observer 0. Program 0 is immediate BREAK. Programs 1 and 2
run the same body for 1,024 and 2,048 iterations. The decimal
`SPPHASELENGTH` record gives ID, pass, release-offset index,
program and iteration count. `SPPHASELENGTHDELTA` gives the same
first four fields followed by signed lower and upper Count bounds
for the program's IP2 edge minus the preceding program's edge at
that same offset. Failure bit 7 covers this length contrast.

ID 393 emits `IMEMQUEUE` with decimal ID, repeat and arm (0 masks
BREAK IRQ, 1 enables it). The hexadecimal bitmap, incoming RDRAM
base, successor destination, launch DPC CURRENT and STATUS, and RSP
DMA_FULL witness precede the decimal BREAK request Count. The
remaining hexadecimal words are any early MI.SP, raw MI after ACK,
final RD_LEN and WR_LEN, and the successor's first and last words.

`IMEMQUEUETIME` gives decimal ID, repeat, arm, first sampled FULL,
last sampled BUSY+FULL and last sampled BUSY Counts, then the
hexadecimal successor sentinel sampled while the primary read runs.
`IMEMQUEUEEDGE` gives decimal ID, repeat, arm and checkpoint
(0 prequeue, 1–3 primary rows, 4 active successor, 5 drained, 6 BREAK),
followed by decimal lower and upper Count. Hexadecimal fields give
SP_STATUS, SP_DRAM_ADDR, SP_MEM_ADDR, SP_DRAM_ADDR again, SP_STATUS
again, DPC CURRENT, raw MI and SP_PC. Counts use the timestamp before
release. The active SP_PC is an informational sample.

ID 233 emits `RSPSTORE` with test ID and zero-based arm,
encoded instruction, effective DMEM address, SP_STATUS, PC,
raw MI, post-ACK MI, tag word, and four DMEM words. The last
four words begin one word before the target's aligned address
and wrap over the DMEM boundary. The observed result sets bit
`arm` when the tag, tagged BREAK PC, HALT/BROKE and MI.SP
agree. Exact failure bits 0–12 identify a failed legal control
or unexpected DMA or ACK. Bit 16 identifies a setup failure.

ID 1044 emits `IMEMSWENV` with the ID, primary source and
end, successor destination and initial local address. The
`IMEMSW` fields are repeat, arm (original values or replacement),
failure flags, RSP STATUS and DRAM_ADDR before WR_LEN, STATUS
after WR_LEN, STATUS after both DMEM stores, CPU first successor
STATUS and DRAM_ADDR, and whether active successor BUSY was seen.

`IMEMSWEDGE` gives repeat, arm, event index and Count bracket.
The indices are release, first BUSY, first BUSY/FULL, successor
cursor, first changed backing word, both words changed,
BUSY-clear terminal cursor, BREAK request, raw MI.SP and first
active successor sample. The last index is zero when unobserved.
`IMEMSWROW` gives repeat, arm, row and Count bracket, STATUS,
DRAM_ADDR, MEM_ADDR, second DRAM_ADDR and STATUS, raw MI and
both destination words in the same aperture.

`IMEMSWWORD` gives the two backing words at first
change, both changed, and terminal readback, then two terminal
DMEM words and the final IMEM row check. `IMEMSWGUARD` gives the
four surrounding guards. `IMEMSWEND` has the drained STATUS,
local and source cursors, LEN aliases, accumulated MI before
BREAK, drain MI, BREAK STATUS and PC, raw MI.SP and post-ACK MI.
`IMEMSWDELTA` retains signed first-change-minus-drain and
raw-MI.SP-minus-drain intervals.

ID 1045 uses the same transfer records with the `IMEMRF`
prefix. The arm index selects the early or late release offset.
`IMEMRFPHASE` gives pair, arm, target BANK bit, Count offset,
initial RI word, RI word at the BANK edge, last prelaunch RI
word, absolute Count brackets for the edge and last RI read,
and the absolute origin for the relative transfer timestamps.
`IMEMRFVI` gives register index and hexadecimal before/after
values in CONTROL, H_TOTAL, LEAP, H_START, V_START order.
Failure bit 6 in an arm reports an unavailable or inconsistent
refresh witness. Result bit 16 reports unexpected VI state.

ID 394 emits `IMEMOFFER` with decimal ID, repeat and arm (0 early
slot, 1 late slot). The remaining fields are hexadecimal. They give
the failed-check bitmap, incoming RDRAM base, IMEM slot PC, expected
DPC START, RSP BUSY and DRAM_ADDR before the call, DRAM_ADDR and
BUSY after it, fetched operand, DPC END readback before the successor
request, and RSP FULL before and after that request.

`IMEMOFFEREND` gives decimal ID, repeat, arm and BREAK request Count,
then hexadecimal settled DPC START, END, STATUS, raw MI before the
request and after SP ACK, and the first and last successor words.
`IMEMOFFEREDGE` uses the same fields as `IMEMQUEUEEDGE` at checkpoints
0 queued, 1 drained and 2 raw MI.SP.

`IMEMOFFERQUEUE` gives decimal ID, repeat and arm, then signed
`DPC_CURRENT - expected START` in bytes and the raw MI.DP and MI.SP
bits as two separate decimal flags. MI.VI and other MI sources are
excluded. If the first queued checkpoint was absent, a single
`UNOBSERVED` field follows the arm. The Count bracket is in
`IMEMOFFEREDGE` checkpoint 0. This record is observational and carries
no batch assertion.

ID 396 emits `IMEMCURSORVI` with decimal ID, hexadecimal VI_CONTROL,
decimal VI_WIDTH and VI_V_SYNC, and hexadecimal VI_H_START.
`IMEMCURSOR` gives decimal ID, repeat, arm (0 NOP-padded control, 1 instrumented
with early polling, 2 instrumented with a Count-only wait), VI_CURRENT
and alignment-to-launch Count. Hexadecimal RDRAM base and saved RSP
cursor precede the signed decimal payload bytes. Decimal fields give
the RSP FULL witness, Count before the first observed FULL read, the
end of the early row bracket and the terminal drain bracket upper bound.
The last hexadecimal values are the common handoff's SP DMA flags
and the failed-check bitmap. The uninstrumented cursor is
`FFFFFFFF` and its payload is −1. The constant-body observer omits
conditional FULL brackets: the lower bound is zero and the upper bound is
the common handoff time. `IMEMCURSORDELTA` gives decimal ID, repeat and signed
wait-minus-poll payload bytes.

`CURSORCFG` gives decimal ID, observer mode, source offset, launch delay,
CPU NOP count, poll period and receipt version. Production uses mode 63,
offset 16, delay/padding zero, period 1, version 4. Diagnostic mode bits
select the assembly observer (1), aligned allocation (2), equal-PC control
(4), 1 MiB rather than 8 KiB alignment (8), constant-body polling (16), and empty-field preparation followed by stopped VI (32).
Period zero means Count-only waiting; one means unthrottled polling;
larger periods set a minimum Count interval between MMIO groups.

`CURSOROBS` gives decimal ID, repeat and arm, then 21 hexadecimal words:
period, delay, CPU padding (bit 8 requests the constant body; bit 9 stops VI), line-edge
Count lower/upper, RI before launch, launch VI_CURRENT, three Count-prefix
stamps, handoff Count, SP_STATUS at handoff, poll count, first BUSY lower/upper,
first FULL lower/upper, accumulated MI_INTR, last polled SP_DRAM_ADDR,
setup-failure bitmap, and RI after drain. Conditional event brackets are
zero in the production observer and Count-only arm. The prefix uses 3/5
CPU-cycle spacing; its Count gaps must sum to four. RI bank parity at the
endpoints is not a refresh-event count.

Replay complete USB batches, excluding republished receipts, with:

```sh
python3 tools/check_cursor_state.py console.txt --production
```

#### IMT1 incoming IMEM loop and halted cursor

`RUN 396 00000004` exports IMT1 through `RAW 396`. The
scope mailbox also accepts ID 396 and parameter 4 for cold
capture. Decode with `python3 tools/check_imem_turn.py raw.bin --check`.

The big-endian header is 72 bytes and each of 24 visits is
168 bytes. It contains the source, successor, terminal DRAM
address, RSP instruction addresses, CPU sampler addresses and
video setup. The visits retain the actual beam Count bracket,
RI before and after, HALT release bracket and the selected
observation. Cause brackets use the previous clear opening
and first asserted closing Count. Halted samples bracket a
single DRAM cursor load. Both use release-relative Count in
the decoder. The packet records the scalar cursor after
drain, raw register state, promotion, terminal words and ACK.
Bits 0–6 of the flags cover setup, aperture, marker, queue,
drain, payload and ACK.

The guest scores the dry 256-minus-128 interval, the active
minus dry 128-iteration interval and the extra active slope.
The inclusive bands are 360–410, 1,150–1,230 and 1,050–1,160
Count. The decoder retains signed interval differences and
absolute brackets separately for each reciprocal visit.
[Fixture](rsp.md#counted-loop-and-halted-incoming-imem-progress)

ID 1230 emits `RIBANK` with decimal ID, arm and H_SYNC,
hexadecimal LEAP and failure bitmap, decimal disable-write Count
bracket, hexadecimal first and last disabled RI words, decimal
disabled edge count, and enable-write Count bracket. Clocks 0 and
1 use H_SYNC 1023 and 2047. `RIBANKPHASE` gives decimal ID, arm,
phase (0 initially enabled, 1 after re-enable), edge count and
elapsed Count, then the first and last raw RI words in hexadecimal.

`RIBANKEDGE` gives decimal ID, arm, phase, edge index, absolute
lower and upper Count relative to that arm's start, the raw RI
word, and signed consecutive-edge interval limits. Lower subtracts
the previous upper bound, and upper subtracts the previous lower
bound. Edge 0 establishes the bracket and emits zero deltas.
Per-arm failure bits 0–3 cover VI setup, first enabled phase,
disabled hold and re-enabled phase. The test row places the two
arm bitmaps at bits 0 and 8. Bits 16 and 17 cover separation of
the two eight-interval spans and register restoration.
[Isolated RI witness](cpu.md#ri-refresh-bank-period-with-scanout-off)

ID 1231 emits `RIROW` with decimal ID, arm and minimum
sample gap, then OPT (0 or 1), hexadecimal RI before and after the
arm, decimal disable and resume Counts, and a completion flag.
`RIROWS` adds a sample with decimal ID, arm, phase (enabled,
disabled, re-enabled), sample index and four Count bounds.
The inner pair surrounds the addressed REF_ROW read. The final
hexadecimal fields give the two RI words, the two VI_CURRENT
values, and REF_ROW. Result bits 0–3 score the edge setup,
4–7 the gate and OPT readbacks, 8 restoration, 9–12 the
disabled samples and 13–16 beam progression.

ID 1232 emits `VISETUP` with decimal ID and phase (0 before harness
park, 1 case entry, 2 visible, 3 empty windows, 4 disabled, 5
restored). Fields follow in order for CONTROL, ORIGIN, decimal
WIDTH, INTR and V_TOTAL, then hexadecimal H_TOTAL, LEAP, H_START,
V_START, X_SCALE and Y_SCALE. `VIBEAM` gives decimal ID, phase,
sample, lower and upper Count and hexadecimal CURRENT. `VIWRAP`
gives ID, phase, Count bracket and the last and first hexadecimal
CURRENT at a sampled field wrap.

ID 1233 uses the same `VISETUP` fields with phases 0 for entry,
1 for the programmed mode and 2 for restoration. `VIRST` gives
decimal ID, repeat, arm, requested hold, hexadecimal failure
bits, and lower Count bounds for the two CONTROL writes. It then
gives two reads in order, after disable and immediately after
enable, each with a decimal Count bracket and hexadecimal CURRENT.
The first Count after each write also bounds the completed write.
`VIRSTEDGE` gives ID, repeat, arm and decimal phase (0 entering
the starting line, 1 and 2 initial line changes, 3 first field
wrap). It gives the same Count and CURRENT fields for the last
read before and first read after each edge. Zeroed samples denote
an edge that was unavailable. Count is relative to each trial start.
Result bits 0–5 describe entry or starting line, mode readback,
initial edges, first wrap, immediate normalized CURRENT, and mode
restoration.

ID 1234 uses `VISETUP` phases 0–3 for saved, empty-window,
visible-window and restored modes. `VIPUB` gives decimal ID,
window mode (0 empty, 1 visible), repeat, arm, requested Count
hold and hexadecimal failure bits, then decimal lower Count bounds
for the CONTROL writes. `VIPUBPOINT` gives ID, mode, repeat, arm,
and phase (0 first disabled read, 1 last disabled read, 2 first
enabled read), followed by decimal lower and upper Count and
hexadecimal CURRENT.

`VIPUBEDGE` gives ID, mode, repeat, arm and phase (0 starting
line, 1 old-to-zero while disabled, 2 old-to-zero around enable,
3 and 4 initial changes after enable, 5 first wrap). Each end of
an edge gives the same Count bounds and raw CURRENT as a point.
Absent edges are omitted. Result bits 0–5 follow #1233. Bit 6
means an immediate read in the certified aperture lost the old
CURRENT value. Bits 7–9 cover opening phase, sample validity and
publication-cutoff mismatches. Bit 10 marks an absent cutoff reference
or a guarded sample too close to it. `VPD1` adds absolute Count triplets
for the fixed CONTROL store and first CURRENT read to the compact
trace. Parameterized `VPS1` scopes add the read order, beam-relative
cut, both window modes, earlier and later samples, and the posted
reenable write. Versions 3 and 4 append the guarded restart's middle
and later CURRENT brackets. In `VPD1` the trailer also holds the two
compact restart visits. In `VPS1` the rapid visits are in the main
row array, with their extra brackets in visit order. Version 4 adds the
reciprocal CONTROL-first scoped visits, whose middle read is CURRENT.
[Decoder](../tools/check_vi_publication.py)

Selectors 5–8 use `VRE1`. The header adds the copied sampler, CURRENT
and CONTROL-first PCs to the VPS1 header fields. Each 100-byte row
contains the original line bracket, disable close, disabled CURRENT,
six Count stamps around the CONTROL enable store, six around the first
CURRENT load and its raw value, the CONTROL read's opening, closing,
raw value and packed opening and closing CPU halves, then the later
CURRENT bracket and raw value and the row flags. Reference rows use the
first CURRENT slot for the independent stopped or running read. Their
offer, CONTROL and later slots are empty. The profile selects forward
or reverse visit order. Bit 11 marks a reenable transition mismatch at a
resolved early or late issue cut. Bit 10 also covers insufficient headroom
relative to the stopped-only reference.
[Decoder](../tools/check_vi_reenable.py)

ID 4006 parameters 0 and 1 use `VFC1`. Its header identifies the fixed sampler,
first store, reload, SYNC and cached addresses. Each visit records
the selected output placement and dirtiness, prefix or complete
path, physical phase, refresh bracket and endpoints, interval
clocks, and logged words. The live record retains the initial and
final cache tags, opening Count triplet, paired Count cuts,
reloaded word, and the final CURRENT return on the complete path.
The timed worker's epilogue reads backing words before the report
copy. The prefix paths retain their available cuts and the tags at
the stopping point.

Parameters 2–5 use `VFS1` with the same measurement fields and
additional PCs for the runway branch and successor. Each row also
records independent spacing and successor type, the effective DPC
issue phase, the successor address and tags, its dependent value and
uncached backing word, and the word read after cache cleanup.
Parameters 6 and 7 use `VFH1` and export the header and demand cuts
with the two-line dirty mask, both spacing values, and the realized
demand issue phase. The header identifies the frame store and the
unpadded second allocation. Independent demand visits also retain
their address, cache tags, and backing word.
[Decoder](../tools/check_vi_reenable_conflict.py)

ID 397 emits `IMEMSLOT` with decimal ID, repeat and arm. It then
reports hexadecimal first-row cursor target offset, source base and
RSP SP_DRAM_ADDR before the call, decimal DMA_BUSY, hexadecimal
SP_DRAM_ADDR after the call, decimal DMA_BUSY, hexadecimal first and
second scalar operands, hexadecimal offered DPC START and RSP END
readback, decimal FIFO FULL after the successor offer and the
hexadecimal failed-check bitmap.

`IMEMSLOTEDGE` gives decimal ID, repeat and arm. It then reports
three CPU observation brackets in order for queued DMA, raw MI.DP,
and raw MI.SP. Each bracket gives decimal lower and upper Count from
release, a hexadecimal cursor, and hexadecimal raw MI. The queued
and DP cursors are DPC CURRENT. The SP cursor is SP_DRAM_ADDR after
the terminal BREAK. A zero upper Count denotes an absent observation.
The last three hexadecimal fields are raw MI after SP ACK and the
first and last successor payload words.

ID 398 uses decimal ID, repeat, workload (0 taken, 1 straight-line,
2 halted), and CPU observer (0 early polling, 1 Count-only wait).
`IMEMRETIRE` then gives RDRAM source in hex, decimal VI_CURRENT and
line-to-launch Count, hexadecimal RSP entry and offer cursors, signed
decimal offer payload bytes, hexadecimal r12 and decimal r10 after
the workload, decimal RSP FULL after WR_LEN and hexadecimal failures.

`IMEMRETIRETIME` follows the same four identifiers with hexadecimal
first CPU SP_STATUS, decimal lower and upper CPU FULL and primary
promotion Counts, and decimal successor drain upper Count. The
remaining fields are hexadecimal idle SP_STATUS and DRAM cursor,
decimal idle release bracket, and hexadecimal raw MI before and after
SP ACK. Zero upper edges mark missing observations.

`IMEMRETIREBW` follows the four identifiers with checkpoint 0 or 1,
decimal Count bracket, and hexadecimal SP_STATUS, SP_DRAM_ADDR,
SP_MEM_ADDR, SP_DRAM_ADDR again and SP_STATUS again.
`IMEMRETIREPAIR` gives ID, repeat, observer and signed
taken-minus-straight offer payload bytes. `IMEMRETIREOBSERVER`
gives ID, repeat, workload and signed wait-minus-poll payload bytes.

ID 399 emits `IMEMBRANCH` with decimal ID, repeat, lane (0 or 1),
DMA (0 idle or 1 active) and arm (0 untaken, 1 same-address taken,
2 true redirect). The remaining fields are hexadecimal source,
decimal VI halfline, hexadecimal BNE PC, opcode and RSP-read
DRAM cursor, signed decimal payload bytes, decimal BUSY before
and after the RSP cursor, decimal iteration count with target
tag, decimal raw MI.SP Count bracket and hexadecimal BREAK PC,
raw MI, post-ACK MI, final status, final local and DRAM cursor,
and failure bits. A lower Count of zero indicates an IRQ already
pending at the first read. The DMA-idle payload field is −1.

`IMEMBRANCHEDGE` follows the identifiers with edge index (0 after
the cached wait, 1 after raw MI.SP) and decimal Count bracket.
Hexadecimal fields are SP_STATUS, SP_DRAM_ADDR, SP_MEM_ADDR,
SP_DRAM_ADDR and SP_STATUS, in read order.

`IMEMBRANCHPAIR` follows the identifiers with a decimal validity
bitmap, signed Count lower and upper bounds, and signed payload
delta. Arm 1 is relative to arm 0. Arm 2 is relative to arm 1.
Bit 0 requires both completion brackets. Bit 1 requires both
RSP cursor reads to be bracketed by BUSY. Raw operands remain
in the single-arm lines. Result bits 24 and 25 flag paired Count
failures in the idle and active groups. Bits 26 and 27 flag the
same-address and redirect payload bands.

ID 1025 emits `SPBRANCH` with decimal ID, case (0 BEQ untaken,
1 BEQ taken, 2 BNE untaken, 3 BNE taken), repeat and arm (0 adjacent,
1 separated, 2 independent). The remaining fields are the upper
Count bound of the CPU HALT release, BREAK completion bracket and
VI_CURRENT in decimal, hexadecimal terminal SP_STATUS and SP_PC,
decimal path checksum and hexadecimal DMA flag summary.
`SPBRANCHDELTA` gives decimal ID, case and repeat, followed by
the signed adjacent-minus-independent and separated-minus-independent
lower and upper Count bounds.

For ID 1025, repeats 0–1 use tight polling and repeats 2–3 use a
96-Count minimum interval between poll starts. `SPBRANCHTAKEN`
gives decimal ID, taken case, repeat and arm, then the signed
lower and upper taken-minus-untaken Count bounds.

ID 1026 emits `AUDIOORDER` with decimal ID, repeat, arm (0 drained,
1 outstanding), connected-controller mask and launch VI_CURRENT.
Hexadecimal launch fields give DPC_END, DPC_CURRENT, DPC_STATUS,
MI_INTR, AI_LEN and AI_STATUS. Decimal SI issue bounds are followed
by hexadecimal MI_INTR at issue and the failure bitmap.
`AUDIOORDERDP` gives decimal ID, repeat, arm and raw DP Count bounds,
followed by hexadecimal MI_INTR, post-ACK MI_INTR, DPC_CURRENT and
DPC_STATUS. `AUDIOORDERSI` gives decimal ID, repeat, arm, raw SI Count
bounds, hexadecimal MI_INTR and post-ACK MI_INTR, decimal service
Count bounds, hexadecimal SI_STATUS and guard value.
`AUDIOORDERREPLY` records the four hexadecimal reply words.

IDs 1021–1023 and 1047 emit `DMEMBWCPU` with the decimal ID and
hexadecimal CPU read address. They emit `DMEMBW` with decimal ID,
hexadecimal source, decimal source span, row width, stride and row count, then hexadecimal
VI_CONTROL, H_START and terminal DPC address. `DMEMBWROW` gives decimal
ID, repetition, arm (0 parked with DMA, 1 reading with DMA, 2 reading
while SP is idle), elapsed Count and completed CPU loads. The remaining
fields are the hexadecimal XOR, signed decimal lower and upper DMA byte
estimates, and hexadecimal failure bitmap. A byte estimate of −1 denotes
an unavailable active cursor.

Each `DMEMBWEDGE` gives decimal ID, repetition, arm, phase (0 before
or 1 after) and Count bracket. The SP_STATUS, SP_MEM_ADDR and two
SP_DRAM_ADDR reads are hexadecimal, VI_CURRENT is decimal, and
DPC_STATUS, DPC_CURRENT and MI_INTR are hexadecimal. `DMEMBWDELTA`
gives signed loaded-minus-idle CPU read completions and twice the
signed read-minus-parked DMA-byte midpoint. A DMA difference of
`-2147483648` denotes an unavailable comparison.

`DMEMBWCURSOR` gives decimal repeat and arm followed by signed
CURRENT-before minus START, CURRENT-after minus START and
CURRENT-after minus CURRENT-before for #1023.

ID 1023 appends `DMEMADMIT` with decimal ID, trial, SP-active
flag and VI_CURRENT, hexadecimal DPC START and END, then
decimal Count brackets for END and SP release, poll count,
hexadecimal post-ACK MI and the probe failure bitmap. The idle
arm records a Count reference at the same point without writing
SP_STATUS. Bits 0–2 of the probe bitmap give phase, SP and DP
failures. The result word separately uses bits 27–29 for
SP-active admission, SP-idle admission and probe failures.

`DMEMADMITEDGE` gives decimal trial, edge and Count bounds.
Indices 0–5 denote SP BUSY rise, SP BUSY drain, first valid
CURRENT advance beyond START, CURRENT at END, raw MI.DP and
first advance beyond the cursor held during SP DMA.
An upper bound of zero indicates an unobserved edge.
`DMEMADMITSAMPLE` gives decimal trial, index and Count bounds,
then hexadecimal SP_STATUS, DPC_STATUS, DPC_CURRENT, DPC_END,
raw MI and second SP_STATUS. Sample indices 0–5 retain the
first positive observation for each edge. Indices 6–8 give the
first poll, the 12,000-Count checkpoint and the last incomplete
cursor with SP BUSY on both sides and DPC DMA_BUSY set.
`DMEMADMITDELTA` gives decimal trial and SP edge followed by
signed bounds for first advance minus SP BUSY rise (0) or
resumed advance minus SP BUSY drain (1).

ID 1035 emits `MAXDMEM` with the decimal ID, hexadecimal physical
source, decimal source span, width, stride and row count, then
hexadecimal terminal SP_PC, VI_CONTROL, DPC_START and DPC_END.
Decimal AI_LEN and hexadecimal AI_STATUS follow. `MAXDMEMROW`
gives decimal repeat and arm, hexadecimal failure bitmap and
VI_H_START, signed decimal END and release Count brackets in the
same epoch, hexadecimal final SP_PC, first and last DMEM words,
decimal word mismatch count, hexadecimal post-ACK MI, then the
signed decimal DP bracket and hexadecimal raw MI for the early
drained-DP control. Arm bits 0, 1 and 2 select uncached CPU loads,
an outstanding RDP list and live VI scanout.

`MAXDMEMEDGE` gives decimal repeat, arm, checkpoint and Count bracket,
hexadecimal SP_STATUS before and after, decimal BUSY and FULL,
hexadecimal SP_MEM_ADDR, both SP_DRAM_ADDR reads, RD_LEN and WR_LEN,
decimal VI_CURRENT, hexadecimal DPC_STATUS, DPC_CURRENT and raw MI,
signed decimal payload-byte bounds, decimal cumulative CPU loads,
and the hexadecimal CPU XOR. A payload-byte bound of −1 marks an
unavailable active cursor. Checkpoint 0 precedes release. Checkpoints
1–9 target +4,096, +12,288, +24,576, +49,152, +81,920, +110,592,
+139,264, +196,608 and +270,336 Count. Checkpoint 10 is after drain.
The launch record supplies the reference Count bracket for calculating
release-relative timings. Bits 0–6 of the aggregate retain setup,
activity, cursor progression, CPU data, DP output and ACK, SP
terminal state, and DMEM payload. Bits 7–9 report the CPU cursor
contrast, VI cursor contrast or a mismatched phase for a scored
pair, respectively. On fixed-placement NTSC rows, bits 10 and 11
are the separate absolute cursor and CPU load-count checks, bit 12
is the interaction check and bit 13 is the RI refresh check.
`MAXDMEMCONFIG` gives the decimal parameter and hexadecimal CPU
physical address and installed train PC. `MAXDMEMRI` gives the
repeat and arm followed by both hexadecimal RI_REFRESH snapshots.

`MAXDMEMDELTA` gives decimal repeat, checkpoint, changed arm bit
(1 CPU, 2 DP, 4 VI), control arm and active arm. The hexadecimal
flags indicate valid active cursors (bit 0) and matched phase
(bit 1). Signed decimal fields give the active-minus-control
lower and upper payload bytes, completed CPU loads and both
release-relative Count brackets (control then active). Two
decimal VI_CURRENT reads follow in the same order. A byte bound
of `-2147483648` indicates a missing active cursor.

Parameter 1 uses the `MDV1` version-1 binary packet through RAW and the
cold mailbox. It retains the first four checkpoints, the pre-release
and terminal samples, release bracket, payload and ACK guards, and both
RI snapshots. The packet has two traversal orders, each with cached,
uncached and paced uncached arms under blank VI and then under visible
VI. The raw arm codes in the decoder are 0, 1, 9, 4, 5 and 13 in that
order. `python3 tools/check_max_dmem_vi.py RAW` reads either format and
emits the matched cursor intervals, load counts and signed contrasts.

Parameter 2 uses the `MDS1` binary packet. It retains the
reciprocal 0–6-clock blank-VI reads and the visible endpoint visits,
each paired with the SP parked. The decoder includes each train's
Count interval, cumulative loads and checksum, both cursor reads,
and the live-minus-parked load contrast at the two scored cuts.
The first and fourth cuts target +4,096 and +49,152 Count.
The decoder's `blank_late` entries compare gap 1 with gap 0 and
gaps 2–6 with gap 1 in each visit. Each reports the load difference,
the signed cursor difference bracket and the matching Count interval.
`between_loads` gives the number of loads between the first and
fourth cuts for the selected gap.
Bits 15 and 16 flag the ROM's blank-VI load and cursor contrast
failures, respectively.

ID 1036 emits `MAXBANK` with decimal ID, both hexadecimal CPU
source addresses and decimal trial count. `MAXBANKROW` gives
decimal repeat and arm, hexadecimal SP source and failure
bitmap, decimal release bracket, hexadecimal terminal PC and
both final DMEM endpoint words, decimal mismatch count and
hexadecimal post-ACK MI. Arm 0–5 is twice the source layout
(below, crossing, above 4 MiB) plus the CPU bank (0 lower, 1
upper). `MAXBANKEDGE` has the `MAXDMEMEDGE` layout. `MAXBANKDELTA`
gives decimal repeat, source layout and checkpoint, then the flags,
signed intervals, load difference and VI reads used by
`MAXDMEMDELTA`. The bank intervals are upper CPU minus lower CPU.
Bit 10 of the result flags an invalid early boundary witness.

ID 1037 emits `MATCHDMEM` with decimal ID, both hexadecimal
CPU addresses, decimal trial count and the two Count targets.
`MATCHDMEMROW` gives decimal repeat and arm, hexadecimal SP base,
decimal row count, hexadecimal terminal DRAM address, failure
bitmap and VI_H_START, decimal release bracket, hexadecimal final
PC and both final DMEM endpoint words, decimal bad-word count,
hexadecimal post-ACK MI, signed prior-DP bracket relative to the
release epoch and hexadecimal raw prior-DP MI. Arm bits 0, 1 and 2
select upper CPU bank, 256 rows and SP source `3C0000`.

`MATCHDMEMEDGE` uses the `MAXDMEMEDGE` layout with checkpoint 0
before release, 1 and 2 targeting +4,096 and +12,288 Count, and
3 after drain. `MATCHDMEMDELTA` gives decimal repeat, checkpoint,
changed arm bit, control and active arm, then the flags, signed
payload and load differences, and both release-relative Count
brackets used by `MAXDMEMDELTA`. The VI reads are in the edges.
The bounds use each pair's earliest and latest coherent progress.
Bit 9 flags a phase mismatch and bit 10 flags a sample outside
the starting device. Bits 11 and 12 score the CPU loads and SP-byte
contrasts. Bit 13 records a changed terminal backing row.

IDs 1010–1017 emit `REUSEADDR` with decimal ID and arm, then the
four hexadecimal KSEG0 ring addresses in traversal order.
`REUSEROW` gives decimal ID, repeat, arm and elapsed Count, then
the four observed pointer registers and both primary-line backing
words before and after writeback and invalidation, all hexadecimal.
Arm 0 is shifted or nearby and arm 1 is conflicting or distant,
depending on the row. `REUSEDELTA` gives decimal ID, repeat and the
signed Count difference arm 1 minus arm 0.
`REUSEEDGE` gives decimal ID, repeat, arm, the lower and upper Count
stamps bracketing the RI BANK rise, and the actual start stamp.

ID 1018 emits `CPUWALKADDR` with decimal ID and layout (0 shifted,
1 same-index), followed by the two hexadecimal bank addresses.
`CPUWALKROW` gives decimal ID, phase (0 parser, 1 weighted walk),
repeat (0–3), arm (0–3) and Count, then hexadecimal checksum
and end pointer. Bit 0 of the arm selects same-index data. Bit 1
selects cold instruction fetch for the parser and bank-grouped
record order for the walk.

`CPUWALKDELTA` gives decimal ID, phase and repeat, then four signed
Count differences in arm order `1−0`, `3−2`, `2−0` and `3−1`.
The first two compare data placements. The last two compare
instruction preparation or record order at each placement.
[CPU timing schedule](memory.md#cpu-parser-and-weighted-pointer-traversal)

IDs 32–35 emit `DCIDX` with the decimal ID, dirty population,
minimum and maximum elapsed Count, twice the median, and the signed
twice-median deviation from the reference midpoint. `DCIDXROW` adds
the decimal repeat index, elapsed Count, and mismatch counts for
cached before, backing before, backing after, and refill after.

`DCIDXPH` gives decimal ID, repeat index, Count half bits, and elapsed CPU
clocks. Bit zero gives the opening half and bit one gives the closing half.
A value of 4 marks an invalid phase observation and carries a zero clock
span. The main result for #32 and the NTSC guarded #33–35 rows is
in CPU clocks. `DCIDXSTEP` records the ID, prefix length, cumulative
CPU clocks and the difference from the preceding prefix, using zero
for an unmeasured predecessor. `DCIDXGATE` records the ID, repeat
index, prefix length, projected line period, rising BANK lower and
upper stamps, CPU/RCP phase origin, and actual opening Count.
On the full NTSC #35 sweep, `DCIDXWINDOW` gives ID, number of
completed witness sweeps, the enclosing projected CPU-clock edge
window, first and last eligible iteration, number of delayed sweeps,
and maximum full-sweep excess in CPU clocks. `DCIDXWAVEBAD` gives
the first failing iteration, lower and upper allowed Count, actual
Count, first witnessed iteration, opening phase, full CPU clocks,
and the thirteen Count marks relative to the opening.

Parameter 1 of #35 exports `ICW1` with the loop limit, terminal
delay-slot and first closing PCs. Each reciprocal visit preserves
the BANK bracket, DPC phase origin, opening Count, both closing
Count values and the thirteen in-loop marks. The distinct-destination
arm also saves the terminal delay-slot Count. The packet includes
the ordinary device snapshots and four payload and invalidation
checks for each visit.

`DCIDX` and `DCIDXROW`
retain Count units.

Each `DCIDXDEV` gives decimal ID, repetition, and phase (0 before
and 1 after), then hexadecimal SP_STATUS, DPC_STATUS, DPC_START,
DPC_END, DPC_CURRENT, DPC_CLOCK, DPC_BUFBUSY, DPC_PIPEBUSY, AI_STATUS,
AI_LEN, MI_INTR, PI_STATUS, SI_STATUS and VI_CONTROL in that order.

Cartridge USB sends these lines in bursts of up to 2,048 bytes. A capture
client can consume the complete batch as soon as it receives the matching
`END` line, independent of the display cycle.

ID 1100 uses the common key ID, pass, bytes, repetitions, tail,
and operation for `RDPLOAD`, `RDPLOADSTATE`, and
`RDPLOADCOUNTERS`. Passes 0 and 1 are timed and pass 2 is a
changed-source publication control. Tail 0 is no draw and
tail 1 is COPY. Operations 0–2 are NOP/NOP, LoadSync/NOP,
and LoadSync/LoadBlock.

`RDPLOAD` follows the key with a hexadecimal failure bitmap
and validity mask and three decimal Count brackets (accepted
END, terminal CURRENT, and raw MI.DP). `RDPLOADSTATE` gives
hexadecimal base, submitted END, START, observed END, CURRENT,
STATUS, MI_INTR, MI_INTR after ACK, SP_STATUS and VI H_VIDEO.
The next two fields are decimal VI positions before submission
and at completion. Four hexadecimal pixel fields give the
first and last COPY pixels and their two neighbors.
`RDPLOADCOUNTERS` gives hexadecimal DPC CLOCK, BUFBUSY,
PIPEBUSY and TMEM, before END and again after the raw IRQ.

`RDPLOADDELTA` uses the same key up to the tail and substitutes
a contrast selector for operation. Selectors 0 and 1 are
LoadSync minus NOP and LoadBlock minus LoadSync. Selectors 2–4
are COPY minus no draw for the three operations respectively.
Each contrast is a signed lower and upper Count bound.

ID 1128 shares `RDPLOAD`, `RDPLOADSTATE` and `RDPLOADCOUNTERS`.
In its key the pass field is `2 * pass + index`, where index
0 is DXT 256 and 1 is DXT 512. Only operations 1 and 2 run.
The four pixel fields in `RDPLOADSTATE` describe the odd row.
`RDPDXTPIXEL` adds the first and last even-row pixels under
the same key. `RDPDXTDELTA` uses the key through the tail,
then edge index 0 for END acceptance, 1 for CURRENT reaching
END and 2 for raw MI.DP. Each edge has a signed lower and
upper Count bound for LoadBlock minus LoadSync.

ID 1129 also shares the three `RDPLOAD` records. Its key uses
pass 0–3, 2,048 bytes, 16 repeats, tail 0 and the image width
(1 or 32) in the operation field. `RDPWIDTH` gives decimal
ID, pass and width, hexadecimal SetTextureImage word,
physical source, width-masked list signature and readback
signature. It then gives decimal counts of incorrect texels
and guard words, followed by the hexadecimal readback failure
mask. `RDPWIDTHDELTA` gives decimal ID, pass, edge and signed
Count bounds for width 1 minus width 32. Edge 0 is END
acceptance, edge 1 is CURRENT reaching END and edge 2 is raw DP.

ID 1131 emits `RDPTRI` with decimal ID, trial, footprint
height and order (0 grouped, 1 interleaved). A hexadecimal
failure mask precedes two decimal Count brackets for
CURRENT reaching END and first raw DP, measured from the END
write. `RDPTRISTATE` gives ID, trial, then hexadecimal START,
submitted END, END readback, final END, sampled CURRENT and
final CURRENT, MI before submission, MI at observation, MI
after ACK, DPC STATUS and SP STATUS. `RDPTRIHASH` gives the
full color and depth hashes, the two color and two depth
footprint hashes, and the two color and two depth interior
pixel pairs.

`RDPTRIDELTA` gives ID, pair, height and signed
interleaved-minus-grouped brackets for CURRENT and raw DP.
The result bitmap uses bits 0–3 for completion and ACK,
surface data, CURRENT timing and DP timing for four rows.
Bits 4–7 cover the same checks for 16 rows.

ID 1132 shares the `RDPTRI`, `RDPTRISTATE` and
`RDPTRIHASH` records. Its selector is a decimal mask of cleared
mode bits. `RDPMODEGUARD` gives decimal ID and trial, then the
hexadecimal SetOtherModes low word and the outside color and
depth words above and below the footprints.

`RDPMODEDELTA` gives decimal ID, visit, height and contrast
selector, then the signed CURRENT and raw DP bounds. Selectors
0 and 1 enable image reads with and without Z. Selectors 2 and 3
enable Z with and without image reads. Result bits 0, 1 and 4
identify completion, surface and guard failures, respectively.
Bits 8–15 are the timing failures in height, Z on/off, and
CURRENT/DP order.

ID 796 emits `COP1PACK` with decimal ID, trial, cache state,
schedule and elapsed Count, followed by hexadecimal output
fingerprint, FCSR and check flags. States 1, 2 and 3 represent
hot, clean alias and dirty alias. Schedules 0 and 1 are tight
and spaced. `COP1PACKIDLE` gives ID and the before/after
pairs of hexadecimal device-busy mask and AI status.

`COP1PACKSCHEDULE` gives ID, visit, cache state and signed
tight-minus-spaced Count. `COP1PACKCACHE` gives ID, visit,
schedule, signed clean-minus-hot and signed dirty-minus-clean
Count. Exact result bits 0–4 identify packed data, inputs/guards,
donor writeback, FCSR and idle-state failures. When behavior passes,
the row is `TIMING_MATCH` (kind 8, exact match plus timing): it retains the sample with the largest absolute
bound miss in Count units, across schedule, refill, writeback and hot
anchor checks over all visits. Ties retain the first check, including
when every check is in range. The detail view and USB row show that
sample, its bounds and signed distance outside them.

ID 797 emits `COP1EDGE` with decimal ID, trial, case, cache
state, gap and elapsed Count, then hexadecimal packed hash,
FCSR, multiply result and check flags. States 1–4 are hot,
clean alias, dirty alias and input-only miss. Gap is the
number of intervening NOPs. `COP1EDGEIDLE` uses the same
fields as `COP1PACKIDLE`.

`COP1EDGEDELTA` gives ID, visit, case, state and signed
zero-minus-six and one-minus-six Count. `COP1EDGECACHE`
gives ID, visit, case, gap, clean-minus-hot and dirty-minus-clean.
`COP1EDGEINPUT` gives ID, visit, gap and input-only-miss
minus hot for case 0. `COP1EDGEOPERAND` gives ID, visit,
state, gap, finite-minus-power-of-two multiplier and
finite-minus-zero conversion Count.

Exact result bits 0–4 identify data, inputs or guards, donor state,
COP1 output or flags, and idle-state failures. Otherwise the row reports
the worst timing bound miss in Count units across the hot gap,
multiplier and conversion contrasts, using the same rule as #796.



ID 699 emits `COP1FRSTATUS` with the ID, hex entry, FR=0,
FR=1 and restored CP0 Status, then the before/after device
busy and AI status pairs. `COP1FRSAVE` gives ID, both hex
FCSR snapshots and a flag for bitwise equality of the ten
64-bit FPR snapshots.

`COP1FR` gives decimal ID, visit, FR mode, #797 case, gap
and Count, then the packed hash, FCSR, product and failure
flags in hex. The final signed Count is measured against the
paired FR=0 point. `COP1FRDEP` gives ID, visit, FR mode,
case and signed adjacent-minus-one-NOP Count. `COP1FROPER`
gives ID, visit, FR mode, gap, signed finite-minus-power-of-two
MUL.S Count and finite-minus-zero TRUNC.W.S Count.

Exact result bits 0–4 use the #797 functional checks. Bit 5 scores
state restoration. When these pass, the row reports the worst timing
bound miss in Count units across both FR modes' dependency, multiplier
and conversion contrasts and their paired mode differences.

ID 1038 emits `SP512ENV` with initial DPC status, VI control,
AI length and AI status. `SP512` gives ID, visit, arm, both
RDRAM addresses, the single-descriptor release and BUSY/clear
brackets, the long-launch IP2 bracket and failure flags.
Arm 0 is no DMA. Arms 1–6 are read/read and read/write at
each of the two in-page placements and the page split.

`SP512PROGRESS` gives visit and arm, long release bracket,
checkpoint bracket, completed rounds, SP_STATUS, MEM_ADDR
and DRAM_ADDR. `SP512END` gives visit and arm, total rounds,
terminal status, raw MI, post-ACK MI, PC, the two cursors
and both LEN aliases. `SP512DELTA` gives visit, arm and
control arm and signed Count bounds. The controls are
no DMA, read/read for each read/write arm and in-page for
the page-split arms. Result bits 0–6 score functional
and progress checks and bits 7–13 score the long IP2
brackets in the same seven-arm order.

IDs 1517–1523 export the observed release-to-IP2 Count intervals
in the same arm order even when #1038 flags timing. Each row takes
the lowest lower endpoint and highest upper endpoint across the
observed visits. The row's value is the integer midpoint of that
interval. The other two observation words carry the measured
endpoints, exposed as `observed_lower` and `observed_upper` in
optical and RDRAM JSON. The per-visit release and IRQ brackets
remain available in the USB trace. An arm that never reaches an
observed completion has no interval.

ID 1039 emits `SP512VIS` with ID, reciprocal visit, delay
index, arm, actual delay in loop iterations, RDRAM address,
release upper bound, BREAK/IP2 bracket, Cause and failure
flags. Arms 0–4 are NOP, read, write, seam read and seam
write. `SP512VISRSP` gives visit, delay index and arm,
the two fixed BUSY readbacks, the count of asserted wait
reads and the terminal RSP MEM_ADDR and DRAM_ADDR.
`SP512VISEND` gives the same indices, terminal SP_STATUS,
raw MI, post-ACK MI, PC, CPU MEM_ADDR, DRAM_ADDR and LEN
aliases, and hashes of the RDRAM and DMEM payloads.

`SP512VISDELTA` gives visit, delay index, arm and control
arm, then signed release-to-BREAK interval differences
and the signed difference in asserted wait reads. The
controls are NOP for in-page arms, the matching in-page
direction for seam arms, and read for write arms at the
same placement. Result bits 0–4 score functional checks,
bits 5–9 score RSP BUSY timing and bits 10–14 score CPU
BREAK timing, all in arm order.

ID 1040 emits `SPDMEMREAD` with test ID, visit, phase, arm,
target Count, SP release and load brackets, remaining
successor offers, post-load IP2 and failure flags. Arms are
no DMA, single DMA and queued chain. Phases are +128 and
+2,048. `SPDMEMSTATE` gives visit, phase and arm, the
bracket and raw STATUS for each side of the load, the
separate BREAK/IP2 bracket, terminal STATUS and raw MI
before and after ACK. `SPDMEMEND` gives the same indices,
both source addresses, terminal PC, MEM_ADDR, DRAM_ADDR
and LEN aliases.

`SPDMEMDELTA` gives visit, phase, arm, control arm and
the signed difference of the two load-aperture widths.
The result uses one byte per arm. Bits 0–4 within each
byte report data and cursors, IRQ/ACK, return and progress,
load timing, and BUSY/FULL state respectively.

ID 1040 parameter `00000001` exports binary `DLG1` through
`RAW 1040` or the cold scope mailbox. Each visit includes the
mode and observer, absolute Count for the release and load,
both STATUS brackets, the observed word and Cause, RI samples,
and separate BREAK, final cursor, LEN, guard and ACK results.
The [decoder](../tools/check_rsp_dmem_grant.py) retains opening
differences alongside the signed duration contrasts.

ID 1043 emits `DMAROLLENV` with ID, primary and successor
source addresses, local starting address and both byte lengths.
`DMAROLLPROMOTE` gives the visit, release bracket, independent
promotion bracket, two raw source cursors and STATUS samples,
and reference failure flags. `DMAROLLPHASE`
gives the visit, phase index and signed offset from the
promotion bracket midpoint.

`DMAROLL` gives visit, mode (idle, primary only, queued), phase,
probe (0 cursor only, 1 CPU load), release and load brackets,
returned word, pre-launch and post-probe Cause.IP2, and flags.
`DMAROLLSTATE` adds the pre/post SP_STATUS brackets, BREAK
bracket, terminal SP_STATUS and raw MI before and after ACK.
`DMAROLLEND` gives terminal PC, local/source cursors, both LEN
aliases and the untouched DMEM sentinel. `DMAROLLCURSOR` uses
the same indices and adds the Count aperture, initial STATUS,
MEM_ADDR, two DRAM_ADDR reads around MEM_ADDR and LEN, final
STATUS and source-window classification. Probe type 3 is the full cursor sample just after the
calibration's transition. Cursor reads in probe 1 follow the load.

`DMAROLLDELTA` gives visit, mode and phase, the load-aperture
width and signed earliest/latest differences for load start
and return relative to reference promotion. Result bytes
cover reference, queued runs, and idle/single controls.
Bits 0–4 cover terminal payload and cursors, BREAK/ACK,
promotion reference, returned data or aperture, and the
queued endpoint and waited-primary checks.

ID 585 emits `EEPENV` with test ID, flashcart kind, EEPROM
block count, scratch start block, pacing in microseconds, and
the pending, verified and failed restoration bitmaps.
`EEPRESP` reports trial, phase, raw PIF receive flags and
reply bytes. Phase codes are initial status (0), single write
(1), first status (2), last busy status (3), first ready status
(4), series write (5) and final series status (6).
`EEPDMA` adds DMA direction (0 WR64B, 1 RD64B), Count brackets
for MMIO issue and raw MI.SI, SI_STATUS at ACK, raw MI at the
edge and raw MI after ACK.

`EEPSINGLE` gives the trial, counts of status and busy replies,
expected and actual 64-bit payloads, packet shape, and requested
idle gap in Count from the observed WR64B IRQ. Shape 0 places
`FE` after the reply. Shape 1 places `FE` in the initial reply
byte and uses zero padding. Earlier transcripts end this line
after the actual payload field. `EEPREADY` gives
the busy-observed flag and signed bounds from the write IRQ
to the EEPROM status transition observation. Lower bound zero
with busy unobserved records the first-ready-only case.
`EEPBLOCK` gives block, Count after the paced wait, expected
and actual payload. `EEPSERIES` gives Count after the final
wait, the first WR64B issue bracket and the last write
RD64B IRQ bracket. `EEPRESTORE` and `EEPGUARD` retain the
original and verified words. Result bits 0–3 report SI/status,
write acceptance, payload and restoration.

ID 1041 emits `SIPUBENV` with the detected controller mask,
SI-only latency for each bank, the selected row, stride and
row count. `SIPUB` gives bank, visit, arm, desired SI-to-SP
phase, DMA source, raced word address, SI destination and
failure flags. Banks are DMEM/IMEM. Arms are disjoint,
early publication and late publication. The `SIPUBEDGE`
indices in order are SP release, SI trigger, first new
backing word, raw MI.SI, SP source crossing, raw MI.SP
and PIF upload through write acknowledgement.

`SIPUBSAMPLE` gives bank, visit, arm, sample kind, Count
bracket, two SP DRAM_ADDR reads, MEM_ADDR, SP and SI status,
raw MI and the uncached word. Kinds are first publication,
raw SI and SP crossing. `SIPUBRSP` retains the resident
witness, RSP cursor before the later read or call, selected
word or operand, cursor afterward, DMA_BUSY and the DMEM
P1 word. `SIPUBEND` retains terminal SP status, MEM_ADDR,
DRAM_ADDR, RD_LEN and PC, the final P1 and marker words
in RDRAM, and post-ACK MI. `SIPUBDELTA` has signed
publication-minus-crossing and MI.SI-minus-crossing intervals.

Each failure byte uses bits 0–5 for SI, SP, cursor, order,
payload and instruction/data selection. Bytes 0 and 1
cover the disjoint DMEM and IMEM controls. Bytes 2 and 3
cover the early and late comparisons for each bank.

ID 1042 emits `SIPHALTENV` with the ID, detected controller
mask, SI-only latency, SP source and watched SI packet addresses,
row count and stride. `SIPHALT` gives the visit, mode (running
or halted), schedule (disjoint, early or after drain), desired
SI-to-SP phase, SI destination, failure flags, terminal PC,
SP_STATUS and MI before ACK.

`SIPHALTEDGE` adds the edge index and Count bracket to the three
trial indices. The order is SP release, PIF upload through its
acknowledgement, SI_RD64B, raw MI.SP, first SP BUSY, first SP drain,
first new backing marker and raw MI.SI. `SIPHALTSTATE` retains the
full sample aperture, SP_STATUS, SI_STATUS, raw MI and readback word
at raw SP, drain, first new marker and raw SI. `SIPHALTWORDS` retains
the P1 and marker words before launch, in final IMEM and in RDRAM
after both devices drain. `SIPHALTDELTA` gives signed DMA-drain-minus-
BREAK and SI-publication-minus-drain brackets.

The result uses one byte per mode for disjoint controls followed
by one byte per mode for the two same-address schedules. Bits 0–4
in each byte report SI, SP, DMA edge observation, event order
and payload respectively.

ID 1155 emits `RDPRING` with ID, reciprocal trial, list
(0 prior, 1 next), hex START, END and readable START latch,
then decimal END write, terminal CURRENT and first raw DP
brackets. The final hex values are raw MI post-ACK and the
per-list failure bitmap. The joint samples with prefix
`RDPRINGSAMPLE` are after START, just after END, and after
settling. `RDPRINGPIX` gives trial, list, the two marker
words and the guard. `RDPRINGDELTA` gives ID, reciprocal
trial and list, then signed decimal END-to-raw-DP and
terminal-CURRENT-to-raw-DP brackets. These differences use
both endpoints of each origin bracket.

In the result word, bits 0–3 cover the original ownership,
cursor, pixel, guard and ACK checks in trial order. Bits
4–7 cover the successor's signed END-to-raw-DP interval in
the same order. A timing failure also sets bit 3 in the
successor's per-list failure bitmap.

ID 1034 emits `SPIO` with decimal ID, access arm, fence
(0 direct, 1 NOP, 2 SYNC), extra NOPs before the first
read, and repeat. Four hexadecimal words give pre-issue
SP_STATUS, settled SP_STATUS, the last stimulus read
operand and the trial failure bitmap. Four pairs follow,
each with decimal Count since the pre-issue Count sample
and hexadecimal SP_STATUS. Each Count follows its status
read. Raw timestamps include the access and sampling
cost. [Arm mapping](rsp.md#cpu-io-and-sp_statusio_full)

Result bits 0–2 cover the idle boundaries, HALT/SP DMA
state and payload/readback controls. Bit 3 marks a missing
early IO_FULL assertion across all four repeats of an
unpadded write schedule. Bits 4 and 5 mark a high later
read or unexpected first-read IO_FULL on a clear control.
Bit 3 is scored across repeats and appears only in the
case result.


IDs 16–18 emit one `COP1CONVERT` line per completed conversion arm.
After the decimal ID and arm index, the hexadecimal fields are the
input bits, programmed FCSR, source bits after the instruction, integer
destination word and FCSR after return. A decimal trap count follows.
The remaining hexadecimal fields are CP0 Cause, captured EPC, expected
EPC, FCSR at trap entry and the failure nibble. Bits 0–3 of the nibble
indicate incorrect trap delivery, FCSR, destination or source. The result
word packs the nibbles in arm order, with arm 0 in the least significant
bits. [Cases](cpu.md#cop1-conversion-exceptions)

IDs 140 and 170 observe the low word of BadVAddr at ELF
entry and at main. ID 15 emits `BADVADDR` with the decimal
ID and seven hexadecimal fields. They give BadVAddr before
the seed, armed WatchLo and WatchHi, expected WatchLo,
the final watched word, its guard and the failure bitmap.

`BADVADDRTRAP` gives decimal ID, stage and hit count,
then hexadecimal Cause, EPC, expected EPC, BadVAddr at
the trap and BadVAddr after the stage. Stages 0–2 are the
misaligned load, BREAK and Watch. If a trap is missing,
the hit count and trap fields stay zero. The post-stage
sample is still present.
[Fixture](cpu.md#badvaddr-startup-and-retention)

| Bit | Failed check |
| --- | --- |
| 0 | AdEL delivery or its BadVAddr seed |
| 1 | BREAK delivery |
| 2 | Delivered BREAK retention |
| 3 | Watch delivery |
| 4 | Delivered Watch retention |
| 5 | Watch register readback, store or guard |

IDs 3–9 and 14 emit `WATCH` with decimal ID, hexadecimal
requested WatchLo and programmed and recovered Lo/Hi pairs,
decimal exception count, then hexadecimal raw Cause, EPC,
expected EPC, BadVAddr and failure mask. BadVAddr is retained
as a raw register. `WATCHACCESS` gives decimal progress
phase, then hexadecimal initial word or SP_STATUS, final
word or status, backing word, the preceding load result, and
Cause, CPU Status and SP_STATUS sampled under EXL. Phase 1 is
the pre-access or pre-release checkpoint. Phase 2 records
completion of the immediate access, the protected store or
RSP self-HALT, depending on the arm. Phase 3 means the
instruction after clearing EXL executed. `WATCHSP` gives
terminal SP_PC, SP_STATUS, DMEM marker and raw MI pending.

| Watch result bit | Failed check |
| --- | --- |
| 0 | WatchLo or WatchHi readback |
| 1 | Exception count |
| 2 | Cause ExcCode, BD or bit 22 |
| 3 | EPC |
| 4 | Instruction or RSP progress checkpoint |
| 5 | Earlier load with the write-only mask |
| 6 | RDRAM data, guard, or SP store side effect |
| 7 | EXL, protected Cause or protected SP_STATUS |
| 8 | RSP halted state, program counter or marker |
| 9 | Unexpected raw MI.SP |

IDs 798 and 799 emit `REFILLPAGESETUP` with the ID, stage,
timeout reason, completed sample count and two hexadecimal
device busy masks. ID 798 leaves refresh enabled and ID 799
uses the bounded quiet window. A setup failure can leave zero
samples. Polling timeouts are named `RI_EDGE_TIMEOUT`,
`RI_SWEEP_TIMEOUT`, `VI_FIELD_TIMEOUT` and `VI_LINE_TIMEOUT`.

`REFILLPAGEAI` gives decimal ID and phase, then hexadecimal
AI_STATUS, AI_LEN, confirming AI_STATUS, raw MI pending and
MI mask. Phase 0 precedes the outer device guard. Phase 1
follows the setup attempt, or records the same point in the
normal-refresh arm. If the outer guard rejects setup, phase
1 has no sample.

`REFILLPAGEEDGE` gives decimal ID, trial, the lower and upper Count
stamps bracketing the RI BANK rise (798) or VI line edge (799), and
the actual start stamp. `REFILLPAGE` gives decimal ID, trial, opcode (0 LW or 1 LWC1),
layout and state (0 hot or 1 cold), hexadecimal physical base,
decimal elapsed Count, hexadecimal hash, last word and prime word.
Layouts 0 and 1 stay in one page. Layouts 2 and 3 visit the
same addresses in sequential and interleaved order respectively.

`REFILLPAGEDELTA` gives ID, visit, opcode and seven signed
Count values. The first four are cold minus hot by layout.
The last three subtract within-page 0 from the crossed layout,
within-page 1 from the crossed layout, and crossed from
interleaved, all after subtracting the matching hot intervals.
`REFILLPAGERANGE` gives ID, opcode, delta index in that
same order, and signed minimum and maximum across visits.
Exact result bits 0–2 identify load/data, source guard and idle failures.
Bit 3 identifies an invalid edge bracket or opening.
Bit 4 identifies invalid BANK capture or live register setup. Bit 5
identifies failed VI restoration. The timing row
retains the individual contrast with the largest bound miss across all
visits and both opcodes, in twice-Count units.
The two single-crossing contrasts contribute observations.

For a single `RUN` or cold scope, IDs 798 and 799 also export
`RPG1`. Decode the raw bytes or the cold mailbox with
`python3 tools/check_refill_page.py CAPTURE`. The header records
entry, live and restored H_SYNC, VI_CONTROL and RI_REFRESH, both
AI snapshots and up to ten BANK change brackets. Each row records
the original load and edge fields, then, for 798, a Count bracket
around a read of RI_REFRESH after the timed interval. Cold-minus-hot
contrasts retain reciprocal visits and use Count units.

IDs 1133 and 1160 share the ID 1132 trial, state, hash and guard
records. `RDPPLACE` gives decimal ID, trial and moved-region
mask, then the hexadecimal physical addresses for the command
list, texture, color and depth. Mask bits 0–3 select the upper
address for those regions in the same order.

`RDPPLACEDELTA` gives decimal ID, visit, height, moved-region
mask and cleared-mode mask. Three signed Count brackets follow
for CURRENT reaching END, raw DP and the interval from CURRENT
reaching END to raw DP. Each subtracts the all-lower result in
the same visit, height and mode. Result bits 0, 1 and 4 keep the
ID 1132 meanings. Bits 8–27 cover the default-mode comparisons
in height, placement (list, texture, color, depth, all-upper),
and CURRENT/DP order.

ID 1134 reuses the ID 1133 records. The moved-region selector
is 0 for all-lower, 12 for color and depth moved together, 15
for all-upper and 16 for the all-lower addresses plus
`0x200000`. The same-height and same-mode all-lower arm is the
baseline for each delta. Only completion, render and guard
flags contribute to the result bitmap.

For ID 1101, `GFXBREAK` gives ID, repetition, arm (outstanding,
drained, outstanding with INTR_BREAK disabled), failure bitmap,
list base and END, VI position, then END-acceptance and terminal
CURRENT brackets. `GFXBREAKPRIOR` and `GFXBREAKBEFORE` give raw MI,
SP_STATUS, SP PC and DPC START/END/CURRENT/STATUS before the
first and final audio releases respectively.

`GFXBREAKSTART` gives the three release brackets. `GFXBREAKIRQ`
gives the event index (prior DP, audio SP, graphics SP, audio
BREAK, later DP), its Count bracket, raw MI, SP_STATUS, SP PC,
DPC START/END/CURRENT/STATUS, ACK bracket, then raw MI and
SP_STATUS after ACK. In the interrupt-disabled arm the last
audio event brackets HALT/BROKE and its ACK is omitted.
`GFXBREAKTAIL` gives the signed raw later-DP minus graphics-SP
bracket in Count.

IDs 1102, 1103, 1105, 1110 and 1111 emit `COPY0D` with ID, arm,
hexadecimal failure bitmap, list start, prefix END and final END,
then decimal Count brackets for terminal CURRENT and first raw MI.DP.
A zero upper IRQ bound indicates the assertion was unobserved.
Arms 0–5 are empty, straight, wide straight, straight with
Z_COMPARE, steep, and steep with Z_COMPARE. Bitmap bits 0–5
score the primer, fetch, IRQ, markers, pixels/guard, and STATUS
independently. For IDs 1102, 1103 and 1105, the result word uses
bits 24 and 25 for failure to initialize or verify the full TMEM
seed before the arms run.

`COPY0DEDGE` gives ID, arm, checkpoint, decimal Count, then
hexadecimal CURRENT, STATUS, MI_INTR, DPC CLOCK and PIPEBUSY,
first and trailing markers, and the leading framebuffer guard.
`COPY0DROWS` reports the first four words of each of the two
framebuffer rows at that checkpoint. Checkpoint 0 is the
before-triangle control, 1 is early, and 2 is the one-second
holdout.

IDs 1110–1111 also emit `COPYTMEM` with decimal ID, seed,
readback mismatch count and guard mismatch count, then
hexadecimal CURRENT, STATUS and raw MI. Bits 8 and 9 mark
tag-load setup and readback failure. `COPY0D` bit 6 marks a
first-row tag mismatch at either post-triangle checkpoint.
`COPYTMEMDIFF` gives the decimal ID and first mismatching
readback index, then the observed hexadecimal halfword.

ID 1126 uses the seed A `COPYTMEM` and `COPY0D*` records
from #1110. Both IDs also emit `COPYLINE` with decimal ID and
render LINE followed by the hexadecimal first SetTile word.
#1126 scores the seed readback, pixels, guards and stall. Its
decoded TMEM halfword addresses and four group deltas are
retained with the qualification trace.

ID 1125 observes the 32-bit FNV-1a hash of the startup readback,
with each RGBA16 halfword hashed high byte first. `BOOTTMEM` gives
the decimal ID, hexadecimal terminal CURRENT, STATUS and raw MI,
then the decimal guard mismatch count. Each `BOOTTMEMDATA` line
gives the decimal ID and starting halfword index followed by eight
packed hexadecimal RGBA16 halfwords. Indices use linear tile order.
An incomplete readback reports `0x100`. A guard or acknowledgment
failure reports `0x200`.

IDs 1115–1118 use the same `COPYTMEM`, `COPY0D`, `COPY0DEDGE` and
`COPY0DROWS` records as #1110. `COPYLATCH` gives decimal ID, profile
(0 load only, 1 STW A, 2 STW B, 3 alternate Z) and whether the tagged
readback rectangle ran. In profile 0 the `COPYTMEM` mismatch count
compares the untouched readback against prefill. `COPYLATCHSTW`
gives decimal ID, phase (0 before-triangle primer, 1 full replay),
guard mismatches and the eight hexadecimal words from the 8 × 2
earlier draw. Failure bit 10 marks a missing, inconsistent or
out-of-bounds earlier draw.

IDs 1113–1114 emit `COPY32TRI` with decimal ID and arm (0 one-cycle,
1 clipped COPY, 2 covered COPY), followed by hexadecimal failures,
primer START, timed START, submitted END, scissor top in quarter-pixels,
high SetOtherModes word, and raw MI after primer ACK. Four decimal Count
fields bracket terminal CURRENT and raw MI.DP, respectively. A zero
upper bound marks an unobserved event. Failure bits 0–6 track the primer,
fetch, IRQ, status, marker, color and guards, and ACK. ID 1113 uses
bits 0–7 for the one-cycle control and 8–15 for the clipped COPY arm.

IDs 1119–1120 emit `RDPCLUT` with decimal ID and stage, hexadecimal
failure bitmap, expected START and END, readable START and END, raw MI
before the range and after ACK, decimal END-fetch and first raw MI.DP
Count brackets, decimal TMEM mismatch and guard counts, and a
hexadecimal readback hash. The stages are prior NOP, one-row LoadTLUT,
tagged TMEM seed and readback, multi-row LoadTLUT, and final readback.
Stage indices run from 0 to 4. A zero DP upper bound denotes a missing
interrupt. Its lower bound is the last clear sample.

`RDPCLUTEDGE` gives decimal ID, stage, phase, and the Count bracket
for the snapshot. Phase 0 is the early 1 ms sample and phase 1 is the
settled sample. Hexadecimal fields record CURRENT, STATUS, raw MI,
SP_STATUS, and the DPC CLOCK, BUFBUSY, PIPEBUSY and TMEM counters.
Result bits 0–6 cover fetch and cursors, IRQ, status, SP state, ACK,
data, and a pending DP at range admission.

`COPY32EDGE` follows decimal ID, arm, phase (0 primer, 1 completion or
100 ms, 2 one second) and Count with hexadecimal START, END, CURRENT,
STATUS, raw MI and the two marker words. The final four decimal fields
count changed pixels on each of the two candidate rows, changed pixels
on later rows, and changed guard words. `COPY32ROW` follows ID, arm,
phase and row number with the eight candidate RGBA32 words.

ID 1124 emits `RDPDEFER` with decimal ID and arm (0 empty, 1
unread tail, 2 unread tail with fill, 3 direct fill). The
hexadecimal failure mask, source START, old END and queued
START are followed by the Count brackets for the release write
and raw MI.DP. A zero IRQ upper bound means the edge was absent
through the lower bound. The first and last surface words and
guard verdict follow.

`RDPDEFEREDGE` gives decimal ID, arm, phase and Count bracket,
followed by hexadecimal START, END, CURRENT, STATUS, raw MI,
SP_STATUS, and CLOCK, BUFBUSY and PIPEBUSY counters. The phases
are prior IRQ, prior ACK, frozen, queued START, equal END,
unfrozen, raw DP, settled, DP ACK and recovery. Failure bits
0–6 cover the prior state, unread tail, queued offers, raw IRQ
and ACK, pixels and guards, settled retirement, and recovery.
The result allocates one byte to each arm in arm order.

ID 1127 emits `RDPPARTIAL` with decimal ID, trial index, RSP NOP
slots and arm (0 sham, 1 freeze). Hexadecimal fields give the
failure mask, triangle start, RSP CURRENT before and after the
status write, and RSP STATUS afterward. Four decimal Count values
bracket the two raw DP assertions relative to RSP release. A zero
upper bound means the poll did not observe an assertion at that
stage. The last two hexadecimal fields give the original and
successor surface guards.

`RDPPARTIALEDGE` gives decimal ID, trial, stage and Count bracket,
then hexadecimal DPC START, END, CURRENT, STATUS, raw MI and the
two sampled pixels. The stages are RSP done, successor START,
successor END, held, thaw, first wait, first ACK, END restrobe,
second wait and settled. Failure bits 0–7 denote setup, held
fetch, early draw, early IRQ, first DP or ACK, fresh successor
DP, settled state or guards, and missing partial-fetch witness.
The result ORs the trial failures and the cross-trial partial
fetch check.

ID 1109 emits `RDPFREEZE` with decimal ID and arm (0 open, 1
healthy frozen, 2 stalled frozen), hexadecimal failure bitmap,
primary START/END and successor START/END, and two decimal
Count bounds for the first observed raw MI.DP relative to the
clear-FREEZE write. A zero upper bound records a timeout. In
the open arm the first observed DP can predate that write.

`RDPFREEZEEDGE` gives decimal ID, arm, edge and Count from
setup, then hexadecimal DPC START, END, CURRENT and STATUS,
raw MI, SP_STATUS, SP_PC and the three marker words. Edges
0–11 cover the primer DP, primer ACK, primary armed, FREEZE
sample, successor START and END offers, raw SP, SP ACK, held
observation, clear-FREEZE sample, release result and final DP
ACK sample. In the open arm SP precedes the END offer and
there is no held observation. Bitmap bits 0–5 cover primer
or primary setup, offer, SP, hold, release and markers.
[Fixture](rdp.md#frozen-and-blocked-copy16-ranges-with-pending-start-and-end)

IDs 1106–1107 emit `IMEMHALTINIT` with ID, detected-controller
mask, setup failure flag, hexadecimal DPC START, END, CURRENT
and STATUS, raw MI after prior DP ACK, raw MI before that ACK,
and prior FullSync END.

`IMEMHALT` gives ID, arm (CPU HALT, RSP HALT, BREAK, normal
completion), failure bitmap, primary start and terminal DRAM,
successor start and terminal DRAM, decimal Count bracket for the
stop command, raw MI after SP ACK, resident and copied IMEM words,
RSP FULL read, DMEM store before replay, first and last successor
words, copied instruction's execution result, and the register
left by the original adjacent instruction. Bits 0–6 score setup,
active DMA, HALT and SP IRQ, successor and drain, DPC, SI, and
instruction and payload respectively. The aggregate's top bit
also scores DPC setup.

`IMEMHALTEDGE` gives ID, arm, checkpoint, decimal Count bracket,
then hexadecimal MI, SP_STATUS, SP_DRAM_ADDR, SP_MEM_ADDR,
SP_DRAM_ADDR again, SP PC, SI_STATUS and DPC START, END,
CURRENT and STATUS. Checkpoints in order are running, halted,
active SI reply, successor active, drained, post-drain SI reply
and copied instruction replay. `IMEMHALTSI` gives ID, arm,
transaction index (active or drained), decimal Count bracket for
the inbound SI trigger, and hexadecimal guard/validation result,
MI after SI ACK and four controller words.

#### IWA1 queued IMEM write aperture

`RUN 1106 00000004` exports IWA1 through `RAW 1106`. For a
direct cold capture, select the same test and parameter with
`tools/scope_mailbox.py`. Extract the mailbox payload and decode it with
`python3 tools/check_rsp_imem_write_aperture.py raw.bin --check`.

The big-endian packet has a 96-byte header and up to 368 records of
168 bytes. The header retains the magic, record size and count, flags,
CPU sampler and poll PCs, RSP offer PC, source and destination geometry,
and the initial VI and device state. Each record retains the reciprocal
visit, transfer mode, requested cut, selected address, RI pair, SP
release/stop state, Count origin, anchor and previous cursor, one-shot
Count/value/Count sample, and drain, copy and replay guards. Flags
identify setup, stop, anchor, drain, payload and replay failures in
bits 0–5.

The decoder reports Count relative to release and, for queued visits,
also relative to the closing final-row anchor. `edges` reports each
reciprocal sweep independently, with the latest feasible old/BUSY
opening and earliest changed/clear closing stamp. `null` denotes a
missing bound. The explicit cursor reads are retained separately.
[Fixture](rsp.md#backing-visibility-and-busy-of-the-2-kib-write)

ID 1108 emits `IMEMMIXEDGEOM` with ID, first source and terminal
DRAM, raw successor source and terminal DRAM, primary local address
and both written LEN operands. `IMEMMIXED` gives ID, repeat, arm
(DMEM early, DMEM after drain, IMEM early, IMEM after drain), failure
bitmap, raw successor local address, payload failure bits, raw MI
after ACK, decimal Count of the last observation of primary BUSY,
VI_CURRENT at release and drain, and initial SP_STATUS and raw MI.
The main bitmap scores setup, offer, primary ownership, successor
and terminal cursors, BREAK/IRQ ordering, and payload in bits 0–5.
Payload bits 0–2 score IMEM, the DMEM range, and DMEM guards.

`IMEMMIXEDRSP` gives ID, repeat, arm, continuation marker, then RSP
STATUS, RD_LEN and WR_LEN before and after the offer. `IMEMMIXEDDATA`
gives the same key, primary IMEM tags at offsets `3F0` and `7C0`,
first and last successor words, then the inner DMEM guard words.

`IMEMMIXEDEDGE` gives ID, repeat, arm, checkpoint, decimal Count
bracket, then hexadecimal STATUS, DRAM, MEM, second DRAM read,
RD_LEN, WR_LEN, second STATUS read, raw MI at both ends and SP PC.
Checkpoints 0–6 are primary active, FULL while the primary owns
the engine, primary idle, HALT/BROKE, MI.SP, successor active, and
final drain. An unobserved checkpoint is omitted. Events witnessed
in the same poll retain their common bracket.


For `RUN 1108 00000001`, the MBB1 RAW packet keeps the two late
destination choices, the selected observer, programmed Count delay
and requested phase on every visit. The header gives the geometry,
actual tail threshold, inherited refresh word and the retained long
observer’s result. Each row includes the pre-release RI BANK bracket,
the release store bracket, the last below-threshold and first
in-window SP_DRAM_ADDR samples, the CPU’s opening phase triplet and
eight raw reads with their closing Count stamps. The opening stamp
for each read after the first is the preceding closing stamp.
Separate fields capture the RSP’s offer witnesses, payload and
guard tags, terminal SP and MI registers, and ACK.

MBB1 version 3 adds the test ID, primary elapsed bounds and
successor progress scale and bounds to the header. It retains
the original four long-observer arms for each of the three
original repeats in #1108, as in version 2. The #2542 packet
contains the compact visits without a long trailer. Row flags
`0x200` and `0x400` identify primary elapsed and successor
progress misses, separately from the functional flags. The
decoder reports signed Count errors and projects each transition
relative to the tail bracket. A missing endpoint marks an event
outside its burst or an indistinguishable observation. A bare
BUSY reading before any witnessed primary idle can still belong
to the primary. [Fixture and decoder](rsp.md#split-break-and-late-successor-observations)

IDs 1121–1123 and 1148–1150 emit `RDPBLOCK` with decimal ID, arm and LoadBlock
shape, hexadecimal flags and RDRAM source, decimal main-list bytes,
hexadecimal failure bits, and decimal low-memory restoration flag.
Shapes 0–4 are NOP, the other large descending-S block, the tested
block, an increasing-S block of the same span, and swapped S.
Shapes 5 and 6 select the 2,049 and 2,689 signed spans. The 3,329
control reuses shape 2. Flag bits 0–2 select the before marker,
bounded RDRAM wrap, and alternate texture source.

The three span holdouts also emit `RDPBLOCKSPAN` with decimal ID,
arm, SL, TL, SH, DXT, and texel count.

`RDPBLOCKEDGE` gives decimal ID, arm and phase (0 prior list,
1 main list), hexadecimal failure bits and requested START/END,
decimal Count brackets for END fetch, raw MI.DP and the settled
sample, then hexadecimal readable START, END, CURRENT, STATUS,
raw MI before the range, raw MI at the sample and after ACK,
SP_STATUS, DPC_CLOCK and TMEM counter. A zero DP upper bound
marks a missing IRQ. Result bits 0–6 cover fetch and cursors,
IRQ, status, SP state, ACK, source words, and memory restoration.

ID 1112 uses the `IMEMMIXED` record family for one arm at IMEM
`13F0`. `IMEMMIRRORINIT` reports decimal ID and repeat, then
hexadecimal prelaunch SP_STATUS, raw MI, SP_PC, SP_MEM_ADDR,
SP_DRAM_ADDR, RD_LEN, WR_LEN and the resident adjacent
instruction. The last word is the separate post-offer
continuation marker. `IMEMMIRRORSENT` records the eight
prelaunch DMEM sentinel words.

### COP1 issue prefixes

`RAW` after #769–772 exports ISP2 as big-endian 32-bit words. The first
two words hold magic `0x49535032` and the number of completed rows.
Seven rows follow for 2, 31, 32, 64, 95, 96 and 128 iterations. Each
holds the iteration count and four visits in execution order. Each visit
contains elapsed CPU clocks followed by the three opening and three
closing CP0 Count stamps. On a functional failure, the completed-row
count excludes an interrupted row.

### Branch successor and alias timing

`RAW 2459` exports version 3 of BFT1 with 140-byte rows. `RAW 2684`
exports version 2 of BLA1 with 136-byte rows. Each row appends three
32-bit Count readings to the previous layout. The first two were taken
one clock before the alias opening and one clock after the alias close.
The third is the Count reading one clock after the BLA1 successor stamp
and is used only in the BLA1 Count arm. The decoders still read the
earlier layouts and report exact CPU clocks when the new witnesses are
available.

### ERET return targets

IDs 36–38 return a zero bitmap on a match. Bits 0–8 mark
the initial CP0 setup, selected target, Status transition,
EPC and ErrorEPC retention, following-store guard, successful
cached LL/SC control, reservation clearing, backing word and
address guards, and restored Status, respectively.

`ERETCP0` gives the decimal ID followed by six hexadecimal
words for Status, EPC and ErrorEPC before and after ERET.
The next field is the decimal target (1 EPC, 2 ErrorEPC,
3 sequential). The hexadecimal fields that follow give the
following-store guard, restored Status with interrupts still
masked, and the failure bitmap.

`ERETLL` gives the decimal ID, then the LL value, decimal
SC result and word readback for the control and for the
across-ERET pair. It ends with the written-back word and
the low and high address guards. Words are hexadecimal.
[Fixture](cpu.md#eret-return-targets-and-cached-reservations)

### Matched-END command fetch under SP DMA

ID 1157 uses the paced END record family with prefix
`RDPDMAFETCH`. Index divided by five selects the visit,
and the remainder selects draw with active or idle SP (0, 1),
NOP with active or idle SP (2, 3), or the learning draw (4).
Visits 0–1 use blank and visits 2–3 use visible scanout.
`ENV` and `SP` retain the launch and progress fields used by
ID 1156. The `ENV` record also includes the command hash
before the terminal SP PC. The five SP samples are pre-first,
pre-middle, pre-final, post-DP and drained. `AP` gives
the Count bracket for the first CURRENT read after each END
write. `CURSOR` gives signed active-minus-idle bytes before
and after each offer for a visit and workload (0 draw, 1 NOP).
`DELTA` gives signed lower and upper Count bounds for
final END to terminal CURRENT, final END to raw MI.DP and
terminal CURRENT to raw MI.DP, in that order.
The #1157 result adds bits 8–13 for paired setup, opening samples,
final draw cursor, terminal CURRENT, raw MI.DP and the post-fetch tail.
The optional #1162 build also uses bit 14 for release eligibility and
bit 15 for the Z-update interaction. #1157 scores the original
`RDPDMAFETCH` pair in each order. Older reports can also contain
`RDPFETCHRETRY` records for a replacement pair.

`FETCHVI` records the horizontal total and the visible final-END
lead in Count. Default matches the nominal NTSC line period on
PAL with a horizontal total of 3155. Parameter 1 uses the original
3093 total. Parameter 2 uses 3032 to approximate the original PAL
line period on NTSC. Parameters 3 and 4 keep the region-matched
total and move the visible final END 128 Count earlier or later,
respectively. Each profile retains the original result checks.

[Decoder](../tools/check_rdp_sp_fetch.py)

### DPC ownership before the old FullSync IRQ

Optional ID 1163 emits `RDPOWNER` with a decimal arm index
and failure bits, then hexadecimal Count origin, old and
successor ranges, old command hash, VI state, accepted START
and END, raw MI at both offers and readback after both ACKs.
`RDPOWNEREND` retains the nine original END write brackets.
`RDPOWNEREDGE` records the relative Count pairs for old
terminal CURRENT, successor START/END, old raw DP, second
FullSync exposure and new raw DP. `RDPOWNERSTATE` emits the
offer, first successor advance, first successor END, old DP,
post-ACK and new DP snapshots with MI on both sides of each
cursor observation. Zero timestamps mark a missing snapshot.
`RDPOWNERPIXEL` reports the marker before the second FullSync,
old render hashes, final marker endpoints, error count and
both guards. The decoder reconstructs absolute Count and
signed intervals from these records.

### LBC1 single LoadBlock clock

`RUN 1510 0000000E` exports LBC1 through `RAW 1510`. The
cold mailbox uses ID 1510 and parameter `0E`. Decode with
`python3 tools/check_rdp_loadblock_clock.py raw.bin --check`.

A big-endian 68-byte header records the version, packet status,
list size, sampler and scan addresses and scheduled Count ages.
Each of the 96 records is 308 bytes. It embeds the MTC1
composition sample, including the launch bracket, early
samples or one endpoint, settled DPC_TMEM and raw interrupt
state. Five trailing words give the source address, byte count,
DXT, source hash and source guard difference. A zero guard
difference indicates both surrounding qwords remained intact.

The decoder subtracts the 24-bit DPC_TMEM readings and pairs
each upload with its mask at the same source, scanout state,
observer and visit. Endpoint intervals use CP0 Count and
remain separate from DPC_TMEM ticks. The early CURRENT values
record mapped fetch progress independently of TMEM_BUSY and
the terminal FullSync interrupt. The ROM scores the signed
counter difference in DPC_TMEM ticks. The 3,200-byte bands are
1,260–1,330 closed and 1,430–1,540 visible. The 2,048-byte
bands are 800–845 closed and 890–985 visible.
[Fixture](rdp.md#single-mapped-loadblock-clock)

### LBH1 LoadBlock horizontal phase

Test #2477 exports LBH1 through USB RAW and the optical trace viewer.
The version 2 big-endian 140-byte header records the visit dimensions,
offered ages, compare lines and fixed fixture addresses. The body uses the
336-byte LBL1 record, with observers 0, 1 and 2 for settled TMEM,
terminal CURRENT and raw MI.DP. The indices order visits, closed
then open H_START, phase, upload length, mask then upload, and
observer. The second sweep executes the reverse order and retains
the same indices within its visit.

The four-visit Default packet uses the primary compare lines for the
mask and the secondary compare lines for the upload. The full sweep
uses the primary lines for both. The packet also retains Count stamps
at test entry and before capture.

For each four-arm cohort, the decoder emits the common actual END
aperture relative to the half-line compare. TMEM differences use
DPC_TMEM ticks. CURRENT and raw MI.DP use Count intervals formed by
subtracting the END bracket from the endpoint bracket. Each signed
contrast subtracts the two intervals with their uncertainty retained.
The interaction subtracts the closed upload-minus-mask interval
from the corresponding visible interval. RI snapshots remain raw
endpoint observations.

### LBL1 LoadBlock with one early VI_CURRENT read

`RUN 1510 0000000F` exports LBL1 through `RAW 1510` or through
the **Raw capture** option after running **LoadBlock live beam**.
The cold mailbox uses ID 1510 and parameter `0F`. Decode with
`python3 tools/check_rdp_loadblock_live_beam.py raw.bin --check`.

The big-endian 72-byte header extends LBC1 with the early VI
compare line. Each of the 64 records extends the 308-byte LBC1
record with seven words. These give the early raw MI.VI
opening, close and MI word, the VI_CURRENT read opening,
close and value, and the raw MI word at the later compare.
The LBC1 edge fields hold the later MI.VI aperture. Its
previous-line, line and offer-beam readback fields are zero
because there is only one VI_CURRENT load in the sampler.

The decoder reports visible-minus-closed and upload-minus-mask
timing separately. It reports signed terminal CURRENT and raw
MI.DP intervals from independent visits and preserves intersection
of the actual END openings.
[Fixture](rdp.md#loadblock-with-stale-vi_current)

### LBI1 absolute LoadBlock intake

`RUN 1510 00000010` followed by `RAW 1510` exports LBI1. Its
128-byte big-endian header gives the list and sampler addresses,
VI/Count settings, 240-byte prefix threshold and fourteen one-shot
tap ages. Each of the 720 reciprocal records retains the 336-byte
LBL1 layout. The record also retains the primer CURRENT captured before the offer.
The observer identifies a CURRENT progression poll,
terminal CURRENT, raw MI.DP, or a one-shot CURRENT, STATUS or
DPC_TMEM visit. In progress records the two cut slots retain the
last negative opening, first positive close/value, first positive
opening, and last negative CURRENT. Each one-shot record uses
only the first cut slot.

The decoder keeps the two CURRENT edges, sparse STATUS transitions,
and the independently sampled DPC_TMEM increments separate. Its
transition intervals bound changes across matched visits. A
transition after the last sample remains one-sided. The progress and absolute
endpoint grades are in CP0 Count. Signed upload-minus-mask
intervals and the settled 24-bit DPC_TMEM counter remain available
in the export.
[Fixture](rdp.md#absolute-loadblock-intake-and-refill)

### CVR1 RGBA16 coverage restore

Version 1 of #1510 parameter `00000011` stores two reciprocal visits
of both seed geometries and all eight restore treatments. Each arm
has four aligned RGBA16 words before restoration, after restoration,
and after consumption, along with the primer and consumer DPC
registers, raw MI and ACK values, the consumer command hash, and the
SP DMA cursor and status when used. Unreached arms remain zero in a
partial export. Use `python3 tools/check_rdp_cpu_coverage_restore.py RAW.bin --check`
to decode the packet and require a complete, passing guest run.
[Fixture](rdp.md#rgba16-coverage-after-a-cpu-framebuffer-restore)

### LIA1 IA16 DXT-512 intake

Version 1 of #1510 parameter `00000012` uses LBI1's 128-byte header and
336-byte row layout with magic `LIA1`, two IA16 source shapes and a
different one-shot age schedule. `tools/check_rdp_loadblock_intake.py`
decodes either packet. The LIA1 decoder reports raw taps, the +240-byte
frontier bracket, and signed size, beam and upload-minus-mask intervals.
Paired intervals are emitted when the measured launch brackets intersect.
[Fixture](rdp.md#ia16-dxt-512-loadblock-intake)

### NZC1 no-Z CPU read contention

#1510 parameter `00000013` exports NZC1 v1 with a 60-byte header and
160 fixed 224-byte rows. The raw packet includes the physical command,
surface and sampler addresses, then both run orders. Each row contains
the observer address, VI readbacks, before/after halfword guards, final
DP/MI/ACK and surface and command hashes, and the raw Count brackets.
The sampler records the preceding and opening beam values, the
subsequent END offer, first and last CPU sample apertures, last negative
and first positive endpoint bounds, and the beam after the timed loop.

`tools/check_rdp_no_z_contention.py` decodes USB or extracted mailbox
payloads, including partial captures. It reports realized launch
intersections and signed intervals from the original endpoint brackets.
Terminal CURRENT and raw MI.DP use separate rows. Signed placement
comparisons pair against the register sham and the same-page LHU within
one phase and visit. Open-minus-closed scanout remains identifiable as
a separate comparison.

### NZC2 no-Z CPU reads on other guard pages

#1510 parameter `00000014` exports NZC2 v1 with the same 60-byte
header as NZC1 and 56 fixed 240-byte rows. Each row starts with
the existing 224-byte NZC1 row, then appends the two 32-bit
same-region guard words before the timed visit and the two words
afterward, in preceding-page and farther-page order. The decoder
accepts both packet formats and retains the same launch, address,
sampler and endpoint fields. NZC2 adds signed comparisons of each
other-page arm with the original color-page arm and both remote
guards at the matched launch.

### TEQ1 equal-END thaw

#1124 parameter `00000001` exports TEQ1 v1 with a 48-byte header
and 312 rows of 228 bytes. The reciprocal rows keep the leading END,
START and END slot, frozen checks, CLR_FREEZE and independent read
stamps. Each read has its own raw value. The payload also retains
settled state, the separately acknowledged old-tail restart when
needed, final fill words and guards, a command hash, and the recovery
FullSync cursor and ACK.

`tools/check_rdp_deferred_thaw.py` checks the raw layout and reports
read intervals relative to the thaw write. It retains matched
CURRENT differences in bytes and signed raw MI.DP bounds in Count.
If the sham stays clear, the raw IRQ contrast has only an upper
bound. The decoder represents the open lower endpoint as null.

### TEQ2 PipeSync after equal-END thaw

#1124 parameter `00000002` exports TEQ2 v1 with the same 48-byte
header and 228-byte row as TEQ1. It has 108 reciprocal visits.
The existing arm field is 1 for the original NOP-tail workload
and 4 for its one-qword PipeSync-to-NOP variant. The existing
treatment field identifies the no-offer sham (0) and queued
START/equal-END (2).

`tools/check_rdp_deferred_thaw.py` labels the held and queued
controls and pairs the queued NOP against the queued PipeSync.
It retains signed CURRENT deltas, raw STATUS and MI values, and
signed IRQ timing from the independent polling visits. A sham
that remains clear contributes only a one-sided IRQ comparison.

### NZC3 no-Z uncached read width

#1510 parameter `00000015` exports NZC3 v1 with the 60-byte NZC
header and 84 rows of 236 bytes. Each row retains the NZC1 base
row followed by the load width in bytes (zero for the register
sham) and before/after words for the preceding-page guard.
Endpoint 2 denotes the empty mapped range with 64 load slots
and a register counter instead of a timed DPC or MI read.

The decoder pairs LW and LHU at the same physical address, launch,
and endpoint, and retains both widths' signed contrasts against
the corresponding register sham. The first and last load brackets
and actual sample counts are available alongside the signed
terminal CURRENT and raw MI.DP intervals.


### YTK1 CPU yield and RSP task kind

#1507 parameter `000000BC` exports an 92-byte YTK1 v1 header
and up to 600 rows of 216 bytes. Each row identifies the
reciprocal order, DPC background, SIG0 deadline, independent
observer and DMEM task kind. Age zero records a no-write slot
at the same age as the +64 offer. The packet retains the
Count target and adjacent anchor reads, DPC offer, HALT release, pre-write result and CPU
write brackets, read sample and last negative IRQ stamp,
as well as a fixed-age publication check and settled work, device, task-header and ACK guards.

The decoder pairs graphics and audio with task kind zero
within the same background, age, observation type and
reciprocal visit. It retains actual common apertures,
opening Count residues, signed work deltas and signed IRQ
bounds. A first positive IRQ sample without a negative
sample leaves the early side of the interval open.


### MRW1 mixed SP DMA and mapped fetch

#1156 parameter `00000008` exports MRW1 v1 with a 92-byte header
and up to 1,472 rows of 176 bytes. Each row records visit order,
mapped state, descriptor order, programmed gap, enabled offer
slots and observer. Slot enable bits 0 and 1 select the first
and second descriptor. The trace retains HALT-release, DPC-END,
read and Cause marker Count apertures, local slot and value,
settled cursors, both interrupt witnesses, ACK and four
independent RAM/DMEM guard hashes.

`tools/check_sp_mixed_dma.py` reports matched DPC CURRENT
quartets using the actual offer and read brackets, together with
signed tight-minus-drained comparisons. Local probes use RSP
slot timing. Their separate CPU brackets time the marker
after the sample and its observation through Cause.IP2.


### SSP1 one SP descriptor at matched END

#1437 parameter `00000015` exports SSP1 v1. The header has 208
bytes and includes VI readback, command and source addresses, the six programmed
SP offsets, the beam-relative first END age, and the tag and paint
addresses. The 144-byte rows retain three store brackets and the
first, last-negative, and first-positive read triples. The key
encodes reciprocal visit, scanout, workload, source, SP or sham,
phase, and observer. Settlement records retain the final SP and
DPC cursors, raw MI and ACK, RI endpoint words and payload and
surface hashes. An interrupted setup exports the prefix of attempted
rows, even when the last row lacks a clock or publication witness.


### NBI1 nested branch-delay IP2 transition

`RAW 1532` returns a big-endian 120-byte header and 188 bytes per
retained visit. In each reciprocal pass, 65 RSP starting positions
and two held-level treatments are repeated for each of three visitors.
A complete packet holds 402 visits. An interrupted trial retains the
available rows, guest flags, and original planned count.

Each row identifies the observer, RSP starting PC and NOP distance.
It records raw MI and the mask before release, the seed exception,
the two nested-branch fault frames, and guarded return, halt and ACK.
Each fault contains the vector-entry Count, opening/value/closing of
the selected Cause or raw MI read, the subsequent Cause, EPC,
BadVAddr, Status and the register marker. The decoder preserves absolute
Count, signed release-relative brackets and phase overlaps.

A cold startup selector publishes the same packet in the ASMB mailbox.

[CPU fixture and commands](cpu.md#misp-transition-between-nested-branch-delay-faults)


### JSI1 JR/SC rising IP2

`RAW 1533` returns a big-endian 208-byte header followed by 196-byte
rows. The integrated sweep has 892 reciprocal visits. Each row names
the address and EXL arm, the RSP start PC, and the CPU observer. It
records the seed BREAK frame, release, pre-JR sample, issue Count,
and vector-entry sample with the full JR/SC exception and guarded
store result. The decoder names the initial SC result `seed_sc`
(previously `cleared`). A value of 1 means that store succeeded.
The packet layout is unchanged. The remaining fields include settled
SP and ACK, and the restored caller translation, vector and interrupt
state. The decoder preserves
signed release-relative apertures and their intersections.

[CPU fixture and commands](cpu.md#misp-transition-around-jr-with-sc-in-its-delay-slot)

### JSI2 paired JR/SC retained BD and rising IP2

`RAW 1590` exports a 208-byte JSI2 version-2 header, followed by
224-byte big-endian rows. Each row begins with the JSI1 fields
and adds the requested seed BD, the opening Count for the late
pre-JR state, its Cause, Status and EPC, its closing Count, and
the final Count of the vector snapshot. The packet keeps the
original independent raw MI visits and the actual seed EPC.
Cold startup can export this same packet through ASMB.

[Paired CPU fixture and commands](cpu.md#retained-bd-with-a-rising-interrupt)

### NLL1 nested likely branch and LLD frame

`RAW 1591` exports a 160-byte NLL1 version-1 header and 160-byte
big-endian rows. The header retains the installed seed, bypass,
BGTZ, BEQL and LLD PCs, vector and CP0 restoration witnesses, and
guest setup-through-loop Count. Each row records its arm and flags,
the fault PC derived from a newly written EPC when available, and
three frames for the BREAK seed, entry to the branch sequence, and
the fault or ordinary landing. Frame fields include 64-bit EPC and
BadVAddr, Cause, Status, raw MI and vector ID. The final fields retain
the destination register, backing and guard doublewords, the path
marker, and the return witness. Cold startup exports the same packet
through ASMB.

[CPU fixture and commands](cpu.md#nested-likely-branch-and-lld-exception-frame)

### RWO1 resident load/store address overlap

`RAW 1592` exports a 120-byte RWO1 version-1 header and 148-byte
big-endian rows. The header gives the installed image and opening
body PCs, closing Count PC, scratch location, quiet VI setup,
device-busy observations and seven physical address pairs. Each row
keeps its visit, address-pair index, base form, load and consumer
form, gap, number of pairs and requested Count phase. The row also
stores status flags, measured clocks, six raw Count readings, the
post-SYNC reading, pre/post I- and D-cache tags, both register-file
witnesses, the effective store target, and backing observations
before and after the explicit writeback. The cold ASMB export
carries the same packet and the guest result.

[CPU fixture and commands](cpu.md#resident-loadstore-address-overlap)

### RHT1 horizontal video state and return to a resident hit

`RAW 1593` exports the Default matrix with 444 visits. After `RUN 1594`
with parameter zero, `RAW 1594` exports the same matrix in both orders,
for 888 visits. The 236-byte
header gives the ROM layout, scanout settings for each mode, Count
gate, elapsed Count, and expected and observed visit counts. Each
208-byte row retains the mode and visit, beam target, physical inputs,
Count phase, timing flags, before/after RI and cache observations, and the data
witnesses. The Count readings include the
opening and closing triplets, a SYNC stamp, the uncached prime
bracket and value, and the independent first-demand triplet on its
own visits. The beam samples bracket the half-line edge and confirm
the line after the closing stamp. Cold startup uses the same RHT1
payload inside the ASMB mailbox.

When the reciprocal scope needs another visible timing quartet,
RHT1 packet version 2 appends the supplementary samples after the
original 888 rows. The header's planned count still identifies the
original matrix and the complete count includes appended rows.
Each appended row carries its actual line and original logical
treatment, phase, and order. The decoder exposes the appended rows
as `supplementary`.

[CPU fixture and commands](cpu.md#horizontal-video-state-and-return-to-a-resident-hit)

### RPB1 VI primer and framebuffer placement

`RUN 1594 00000001` selects the 576-visit RPB1 packet for `RAW 1594`.
The 576-byte header records the three placements and VI modes through
their register snapshots, the fixed worker and demand apertures, and the
guest's setup and completion flags. Each 232-byte row carries the RHT1
isolated-demand witnesses, placement, precursor type, programmed primer
shift, and Count issue/return stamps and data for the pre-edge read.
The same packet is available in the ASMB mailbox on cold startup.

The decoder retains raw visits and signed contrasts at intersecting
cached-demand openings. Primer contrasts additionally require
intersecting primer openings. [CPU fixture and commands](cpu.md#vi-primer-response-across-framebuffer-placements)

### CRS1 clean return spacing under scanout

`RAW 2424` exports the same `CRS1` packet as the cold ASMB mailbox.
Its 184-byte header records the fixed instruction and operand addresses,
both VI configurations, peripheral busy witnesses, and elapsed Count.
The 224 rows carry the programmed treatment, reciprocal visit, final
Count phase, physical half-line, clean tags, register values, and RI
endpoints. Each row includes the edge brackets, the first and middle
LW brackets, the gap access, and the final LW Count triples.

The decoder reports actual spacing and the signed excess over the
resident shadow. Cross-treatment differences require a common final
opening in all four contributing visits.
[CPU fixture and commands](cpu.md#clean-return-spacing-under-scanout)

### VRC1 VI and MI register cadence

`RAW 1584` exports VRC1 after parameter one or two. `RAW 2421` and
`RAW 2422` export the compact cases. The same bytes are available in
the cold ASMB mailbox. The 64-byte header identifies the fixture,
loaded observer, programmed video, MI mask and elapsed Count. Each
156-byte row contains the programmed gate, issue shift and compare,
field continuity, raw MI and VI guard values, and Count/value/Count
triples at the anchor and measured transition. Counted polling adds
the initial read triple and actual number of reads.

The decoder reports adjacent poll cadence and total elapsed Count
minus the number of intervals times the steady poll period. VI uses
18 Count per interval and MI uses 12¾. The initial entry is shorter
than a steady iteration. Compare signed residuals at intersecting
initial apertures to cancel that fixed offset. Full raw stamps remain
available through `--json`.
[CPU fixture and commands](cpu.md#vi_current-and-mi_intr-read-cadence)

### DMT1 D-cache maintenance timing

`RAW 2423` exports the 648 visits, also available in an ASMB cold
mailbox. The 220-byte header records the fixed PCs and operand
addresses, saved CP0 tag registers, and VI and RI snapshots at each
group boundary. Each 192-byte row retains the reciprocal visit,
video mode, tag preparation, Count phase, code shape and CACHE
selection, plus the six Count stamps, resolved CPU clocks,
consumed TagLo and both untimed tag arrays. Single-operation rows use
the first entry of each tag array. The decoder compares consecutive
CACHE and NOP rows at the same Count phase and preserves the signed
CPU-clock contrast. [CPU fixture and commands](cpu.md#d-cache-maintenance-timing)

### Redirect collision and posted-word refill

`RAW 1513` exports ICR1 version 3. Each 64-byte row appends the
extra opening and closing Count reads, the checkpoint pair, and the
physical phase origin and requested phase to the preceding layout.
The decoder recovers CPU clocks to the checkpoint, to the return,
and between those two observations.

`RAW 2466` exports PWI1 version 3. Each 196-byte row contains the
requested six-way opening phase, the six endpoint Count stamps and
the delay-slot Count stamp. It appends the phase origin and the Count
read immediately after the delay slot. The decoder reports the
absolute CPU-clock intervals and the matched refill and posted-word
contrasts. Both tools still read their earlier packet layouts.

### PPH1 posted redirect and precursor spacing

#2530 emits a `PPH1` packet. Version 2 records the number of
warm ALU slots and the actual post count in each row. Its
184-byte row appends the precursor branch delay-slot Count
stamp. For spacing visits that stamp and the preceding near
stamp resolve the launch half. The original redirect delay-slot
stamp and final triplet retain their locations within the
row. Profiles 1 and 2 retain the legacy controls. Profiles 3
and 4 change the initial order of the full spacing sweep.
The Default packet contains the original controls followed by
the sweep at the first BANK age. The decoder accepts old
version 1 packets with 180-byte rows.
[Fixture and decoder](cpu.md#precursor-stores-before-a-posted-cold-refill)

Version 3 appends the test ID and relocated finish address to
the header. Its 196-byte rows append the admission Count,
programmed post gap and successor treatment. The admission
Count is meaningful in the separately timed resident arm.
#2530 parameters 5 and 6 sweep the same 792 visits in opposite
orders. #2543 emits the 504-visit Default subset. The decoder
retains matched four-arm posting contrasts and eight-arm
cold/resident crossovers, with signed CPU clocks and separate
Count intervals. [Successor fixture](cpu.md#cold-and-resident-successors-after-a-posted-word)

#2852 uses the same version 3 row layout. Its hot-store residual
arms report successor kind 6 and rename the post-gap field to
`hot_stores` in decoded rows. The field counts the trailing
resident stores that executed after the allocating SW. The
24-visit cohorts cross six requested phases, two precursor
states and two post counts for each store count. Profile 2
exports 864 visits and profile 3 exports 720. Default appends
288 residual visits after the 672 original first-fetch visits.
Profile 1 and archived Default packets retain the original
matrix. [Residual fixture](cpu.md#resident-stores-and-the-dirty-victim-tail)

### DLC1 guarded dirty walk across a line

#2449 profiles 2 and 3 and Default emit `DLC1` version 3.
The header retains the guarded DPC reference Count. Each row
stores the physical phase label separately from the phase and
origin passed to the assembly gate. The shifted profile moves
that origin by 97 Count with a compensating label change.
The row size and three VI observations retain the previous
layout. The decoder reports target-line opening and closing
brackets, Count half, and RCP residue. It also accepts the
legacy version 1 and 2 packets.
[Fixture and decoder](cpu.md#dirty-pointer-walk-across-a-vi-line-edge)

## PI register read phases

IDs 2438 and 2442 export PAR1 and PRP1 version 3. The row keeps
its requested phase. The work record replaces the duplicate phase
with the shared CP0 Count origin for the sweep. Subtract that origin
in unsigned 32-bit arithmetic before reducing the opening Count
modulo three. This keeps the phase continuous across a Count wrap.
Each of the four passes must satisfy its own absolute and paired
bounds. ID 2442 requires one bus alignment that explains every
isolated STATUS read. `tools/check_pi_address_return.py` also decodes
older packets with raw Count phases.

### DSR1 single dirty write

Cold #2467 selectors `0x19` and `0x1a` export DSR1 version
12. The 212-byte header records the installed store PC,
data addresses, DPC origin, VI snapshots, and RI state. Each
264-byte big-endian row contains the selector arm and realized
launch Count, primer completion and value, opening and closing
triplets, pre and post chains of three BANK transition brackets,
the first post-close RI read, cache tags, cached and backing
words, setup flags, and elapsed CPU clocks. A transition contains
the two bounding reads with their raw RI words and Count stamps.
The reciprocal scope reverses the full schedule. The decoder
reports separate raw and projected phase observations.
[Fixture and decoder](refresh.md#first-dirty-write-and-clean-successor)

### RUT1 uncached-register turn

Cold #4002 exports RUT1 with a 160-byte header and 148-byte rows.
The header records the selector, fixed register-load PC, ring and
resident addresses, DPC origin, and the saved, active and restored
VI state. Each row holds two pre-transition brackets and one
post-transition bracket, the immediate post-close RI read, opening
and closing Count triplets, data and tag witnesses, flags, and
elapsed CPU clocks. The decoder recovers the reciprocal schedule
and reports signed prefix, port and pad-placement contrasts.
[Fixture and decoder](refresh.md#quiet-uncached-ram-to-ri-register-turns)

### VRS1 restart strobe phases

Selectors `09`–`0c` export `VRS1` with explicit disable and
reenable timings, the first dependent read, separate early and late
RI BANK witnesses and the pre-stop VI compare brackets. The header
identifies the fixed issue PCs, selected H_TOTAL and saved and restored
MI masks. Each row preserves the realized phases and separate fixture
and port checks. Flag `0x8000` marks a valid timed visit whose latency
and sampled value cannot be explained by the same strobe slot. The
decoder reports the relative issue slot and all compatible strobe
slots per visit. The onboard grade uses the existing packet layout.
[Strobe decoder](../tools/check_vi_restart_strobe.py)
