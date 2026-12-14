# USB screenshot timing investigation

The warm-summary issue recorded here is now corrected. See the
[fix and original-console checks](warm-summary.md). This record preserves
the pre-fix reproduction and independent command-timeout controls.

[Extended CPU qualification](cpu-coverage-depth.md) · [Framebuffer capture](../results.md#capture-the-framebuffer-over-usb)

## Result

There are two distinct failures. A screenshot queued during a report can
expire before the ROM reads it. Separately, after warm and shuffled batches,
the summary has already given way to the results pager when the host receives
`END`. Sending the request promptly after `END` does not recover that summary.
The framebuffer transfer and optical data are correct in the captured views.

The investigation uses the unchanged qualified ROM from source
`22550ec63fb44efcb9ad070265312abd9cad81bd`, SHA-256
`8ac062e73f40a0be3534a9248342a32c842d547f6e9abbde88c3b50b535ad23a`.
It is equivalent to the landed CPU-coverage ROM apart from its displayed
revision. The setup is the original NTSC console, Expansion Pak, direct
SummerCart64 boot, isolated 4 Kbit EEPROM, and four neutral responders.
The receiver reports JY:V 1, JF:V 1 and 900 cycles on every port.
No ROM code or build configuration was changed for this investigation.

## Normal deployer reproduction

The host logs monotonic timestamps for commands, report boundaries and image
completion. Each image is decoded and compared with its generation's USB
report; the selected frame is determined from its packet, not its filename.

| Batch | Report transmission | Request after END | Image completed after request | Captured view |
| --- | ---: | ---: | ---: | --- |
| Cold Default | 4.232 s | 2.221 ms | 436.899 ms | Summary, generation 1 |
| Warm ALL | 4.377 s | 0.524 ms | 113.728 ms | Result pages 1–14, generation 2 |
| Shuffled | 4.019 s | 0.872 ms | 106.762 ms | Result pages 1–14, generation 3 |

Another request about a quarter-second later captures a later pager group
in both warm cases. `SHOW 24` followed by a screenshot reliably selects the
correct timing-detail page in all three generations. All eight screenshots
have valid optical packets and match their USB result rows.

This reproduces the wrong-view problem with sub-millisecond host response
following warm and shuffled report completion. It is not explained by an
ordinary late host request after END. The UI's summary interval is four
seconds, and the reports take approximately that long, but these observations
do not establish exactly where the summary transition occurs within the ROM.
At the time of this investigation, the warm-summary presentation behavior
remained uncorrected. The investigation recorded the reproduction and refreshed
the images without changing ROM code.

Cold, warm and shuffled full suites each complete all 1,242 rows with zero
failures and zero unexpected skips. The shuffle uses
`SHUFFLE OVERLAYS 224226228`. The display issue is separate from test scoring.

## Stationary-frame and early-request controls

A direct packet-level control sends a screenshot 0.629 ms after the cold END
event and receives a correct summary in 110.329 ms. After `SHOW 24`, six
consecutive screenshots complete in 81.188–88.532 ms. All six 153,600-byte
RGBA16 payloads are byte-identical, SHA-256
`e5abf7955d7c0bb558a8cf3008f02cf17d6f6450345dcb4071d4506381144925`.
Their decoded page and summary agree with the complete cold USB report.

The deliberate early-request control sends `SCREENSHOT` immediately after
REPORT BEGIN, while the ROM is still publishing. The cart returns
DATA_FLUSHED 989 ms later and no screenshot arrives. The controller source's
`DEBUG_WRITE_TIMEOUT_MS` is 1,000 ms: it discards a host debug command if the
N64 has not accepted it in that interval. The deployer prints
`Debug data write dropped due to timeout` for that notification.

In this control, the outgoing report also stops after an exact 1,149,164-byte
prefix of the expected 1,513,756 bytes. A separate raw-serial control stalls
during a cold report before any screenshot request. Those incomplete streams
are retained as transport diagnostics, not used as test qualification.
The normal-deployer reproduction above completes all three reports. The
precise cause of the experimental raw-stream stalls is not established here.

A report BEGIN marker is therefore not permission to queue the next command.
Requests must be serialized after completed responses. That avoids the early
command timeout, but does not fix the missing warm-summary presentation.

## Refreshed images and evidence

The README summary now uses the verified cold summary from generation 1.
Its results image uses the actual warm pager, generation 2, pages 1–14.
The timing detail uses `SHOW 24` and the full warm batch's measured result;
it does not rerun the test. All three images come from the same boot and
console lease as the complete cold/warm/shuffled reports.

The standard screenshot verifier checks every captured packet against its
matching report, enlarges the native 320×240 images to 640×480 with nearest
neighbor scaling, and verifies that scaling preserves the packets. The
three enlarged images were also inspected visually.

The archive `usb-screenshot-timing-8ac062e73f40` retains the unchanged ROM,
EEPROM seed, complete normal-deployer reports and command timestamps,
original and verified images, raw-serial controls, per-packet timestamps,
received RGBA16 payloads, probe scripts and checksums. The original CPU
qualification archive remains unchanged.
