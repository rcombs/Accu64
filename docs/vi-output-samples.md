# VI output samples for emulator developers

These are illustrative original-console video captures, paired with the
unfiltered framebuffers exported over USB by the same runs. Use them for
manual rendering comparisons. They are not exact pixel goldens, automated
verdicts, or required merge artifacts. Updating them is optional.

[The fixture](vi-output.md) describes the source pattern, coverage values,
filter flags, register setup and RAW packet. Its scored rows check source
integrity and machine behavior; screenshots show the downstream output.

## Reproduce a comparison

1. Run the normal ROM on an NTSC console or emulator. Select the test ID
   and eight-digit parameter from a table below, for example
   `RUN 2707 00000101` for RGBA32, AA mode3 and gamma enabled.
   With a controller, highlight the row in the results list, press
   **C-up** for Options, select the parameter and press **A**. On an
   emulator you can pause while the chart is visible.
2. Wait for `ACCU64/1 VOSREADY` with that ID and parameter. The source has
   settled for two fields and remains displayed for180 further fields.
   Capture the actual video output during that hold. For these samples,
   two requests began approximately1.7 and2.2seconds after READY; earlier
   requests could catch the preceding menu or a video-lock transition.
   Confirm the chart and visible profile code instead of assuming a fixed
   delay works for every capture path.
3. After the run completes, require the matching USB generation and inspect
   the result. Use `RAW 2707` to export the packet for this example.
4. Export the source image with
   `python3 tools/check_vi_output.py raw.bin --check --source-image source.png > raw.json`.
   Use `--source-phase after` for the second checkpoint. Pillow is needed
   only for PNG export. These are the actual chart buffers captured in the
   packet; a results-menu screenshot is not a replacement for them.
5. Compare source and output separately in the emulator. A screenshot of
   an emulator's raw color buffer cannot establish its VI filter behavior.
   Inspect edges, gray ramps, coverage columns and fine stripes in the
   frontend's final VI output, with its unrelated display filters disabled.

The [sample manifest](screenshots/vi/samples.json) lists IDs, parameters,
VI controls, source hashes and actual coverage-witness readbacks. RGB
hashes cover the unfiltered160×60 RGB bytes using the expansion below;
word hashes cover all visible32-bit words, including guards, in big-endian
order. They do not include RGBA16 hidden bits. These are reproducibility
fingerprints for the source, not pixel tolerances for the video output.

All14 sample runs passed568 ROM checks and completed180 held fields. Their
complete9,632-word snapshots before and after scanout matched exactly,
including unused storage and guards. One source preview therefore represents
both checkpoints. The eight coverage witnesses also passed; RGBA16 hidden
coverage is observed at those witness pixels, not read out for every pixel.

An [OBS source filter](vi-output-blanking.md#where-the-capture-clips)
cropped the 720×240 input to 693×224 before these screenshots. Each
entire saved frame was resized to 640×480 with nearest-neighbor sampling
for 4:3 display. There was no further cropping, sharpening, color correction
or denoising. Source previews were
resized from160×60 to640×480 with the same sampling. RGBA32 previews discard
the coverage byte; RGBA16 previews expand each five-bit RGB component to
eight bits by bit replication. Neither preview applies VI filters.
Capture framing, analog transfer and temporal noise remain visible, so
align the chart before making visual comparisons and avoid exact RGB diffs
against the video captures.

To make the same side-by-side previews from your native capture
`video.png` and the exported `source.png`, run this with Pillow.
Keep the full-resolution originals for measurements. To match the framing
here, use columns 13…705 and rows 8…231 of a matching 720×240 capture
before resizing the video preview. The new color conversion can also
change RGB values.

```python
from PIL import Image

for name in ("video", "source"):
    with Image.open(name + ".png") as picture:
        preview = picture.convert("RGB").resize((640, 480), Image.Resampling.NEAREST)
        preview.save(name + "-preview.png")
```

## AA and resampling

Use parameter `00000100` for every cell in this table: gamma, gamma dither,
divot and dither filter are off. Mode0 always fetches extra lines for AA;
mode1 fetches them when needed; mode2 resamples without AA; mode3 replicates.
Every linked source is the USB readback for that same cell.

| Test / format / mode | Captured output | USB source |
|---|---|---|
| 2700 / RGBA16 / mode0 | ![2700 output](screenshots/vi/2700-00.png) | ![2700 source](screenshots/vi/2700-00-source.png) |
| 2701 / RGBA16 / mode1 | ![2701 output](screenshots/vi/2701-00.png) | ![2701 source](screenshots/vi/2701-00-source.png) |
| 2702 / RGBA16 / mode2 | ![2702 output](screenshots/vi/2702-00.png) | ![2702 source](screenshots/vi/2702-00-source.png) |
| 2703 / RGBA16 / mode3 | ![2703 output](screenshots/vi/2703-00.png) | ![2703 source](screenshots/vi/2703-00-source.png) |
| 2704 / RGBA32 / mode0 | ![2704 output](screenshots/vi/2704-00.png) | ![2704 source](screenshots/vi/2704-00-source.png) |
| 2705 / RGBA32 / mode1 | ![2705 output](screenshots/vi/2705-00.png) | ![2705 source](screenshots/vi/2705-00-source.png) |
| 2706 / RGBA32 / mode2 | ![2706 output](screenshots/vi/2706-00.png) | ![2706 source](screenshots/vi/2706-00-source.png) |
| 2707 / RGBA32 / mode3 | ![2707 output](screenshots/vi/2707-00.png) | ![2707 source](screenshots/vi/2707-00-source.png) |

### RGBA16 mode3 fetch behavior

The mode3 RGBA16 capture contains a corrupted center band while its exported
source is intact. This setup uses horizontal start 108 and X increment 256.
Those values meet the replicate-mode fetch-glitch condition modeled in the
[pinned Angrylion VI implementation](https://github.com/ata4/angrylion-rdp-plus/blob/9c8b9ed3e7d7f00dff8bc872ccdd3fba1a3673fc/src/core/n64video/vi.c#L651):
RGBA16, mode3, horizontal start below 128 and X increment at most 512.
The RGBA32 threshold is 64. At 108 the RGBA32 mode 3 image is clean.

The [line-buffer experiment](vi-replicate.md) traced this band to two
earlier scanouts. The left half matches the results menu background and
the right half matches the first 16 guard words after the 2702 chart.
The gamma example followed 2707, which left different data behind. See
tests 2708–2710 for on-console checks of the retained bytes. Keep the
2703 framebuffer expectations unchanged.

To recreate the two photographed histories independently of test order,
select **2703 → C-up Options → Original guards** (`RUN 2703 00000110`)
for the unfiltered example or **Gamma zero pad** (`RUN 2703 0000011a`)
for the gamma example below. Both use the same final source and profile
as their respective table entries. These variants display for **300**
fields after READY. Save `RAW 2703` and use the same source export command
as above. The [retained-band controls](vi-replicate.md) let you change
only the earlier image or write the band directly.

## Gamma and gamma dither

These examples use mode3. The top identity code intentionally changes with
the profile. The gray ramp and other source regions retain the same colors.

| Test/parameter | Captured output | USB source |
|---|---|---|
| 2703 / `00000101`: RGBA16 gamma | ![RGBA16 mode3 gamma](screenshots/vi/2703-01.png) | ![Unfiltered source](screenshots/vi/2703-01-source.png) |
| 2707 / `00000101`: RGBA32 gamma | ![RGBA32 mode3 gamma](screenshots/vi/2707-01.png) | ![Unfiltered source](screenshots/vi/2707-01-source.png) |
| 2707 / `00000103`: RGBA32 gamma and gamma dither | ![RGBA32 mode3 gamma and dither](screenshots/vi/2707-03.png) | ![Unfiltered source](screenshots/vi/2707-03-source.png) |

Compare against the no-flags images above. Gamma changes the displayed
ramp while the USB source ramp stays unchanged. A still image cannot
characterize gamma dither's temporal behavior, and the RGBA16 mode3 fetch
artifact remains separate from the gamma comparison.

## Divot and dither filter

These use AA mode0. Compare with the matching no-flags cell above; inspect
fine edges and coverage columns as well as flat regions. The chart has no
RDP RGB dithering, so the dither-filter image is not a complete test of
reconstructing an RDP-dithered gradient.

| Test/parameter | Captured output | USB source |
|---|---|---|
| 2700 / `00000104`: RGBA16 divot | ![RGBA16 divot](screenshots/vi/2700-04.png) | ![Unfiltered source](screenshots/vi/2700-04-source.png) |
| 2704 / `00000104`: RGBA32 divot | ![RGBA32 divot](screenshots/vi/2704-04.png) | ![Unfiltered source](screenshots/vi/2704-04-source.png) |
| 2700 / `00000108`: RGBA16 dither filter | ![RGBA16 dither filter](screenshots/vi/2700-08.png) | ![Unfiltered source](screenshots/vi/2700-08-source.png) |

## Separating faults

If the before/after source words differ, investigate framebuffer writes or
memory corruption first. If they match and the coverage witnesses pass,
investigate VI fetch/filter behavior and the remaining video/capture path.
That separation narrows the cause; it does not prove every hidden coverage
bit or every stage of the output path is correct. Preserve the RAW packet,
exact registers, ID/parameter, generation and both captures when reporting
an emulator discrepancy. Automated source verdicts and manual output
observations should remain distinct.
