# Rectangle color changes without PipeSync

Rows 2907–2910 vary the stage that uses color. See the SGI RDP Command
Summary (FillRectangle, SetEnvColor, SetFillColor, SyncPipe) and
[Snapper64's no-sync probes](https://github.com/HailToDodongo/snapper64/tree/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests).
An emulator that captures the color when decoding a rectangle draws
all white. Hardware can consume later colors while the rectangle drains.

Each arm draws one white rectangle into a guarded RGBA32 surface, then
writes red, green and blue. Even arms allow those writes immediately.
Odd arms insert PipeSync and require solid white. The leading PipeSyncs
drain setup, and the rectangle starts on a 64-byte command boundary with
the following color changes in the same block. Sizes run from 1×1 to
14×4. The FILL lower-right corner is inclusive.

| Row | Color source | Example for 14×1 without the fence |
| --- | --- | --- |
| 2907 | One-cycle ENV | 14 blue |
| 2908 | First-cycle ENV, then COMBINED | 3 white, 1 red, 10 blue |
| 2909 | Second-cycle ENV | 3 white, 1 green, 10 blue |
| 2910 | FILL | 14 blue |

The short run lengths in [the test](../src/rdp/rdp_unsynced.c) are
original-console references for this command layout. They count pixels
in raster order across rows. FILL preserves all eight low bits and the
other modes store full coverage. [WCK1](sp-ibist.md) fields 32–127
compare every pixel, 256–287 compare guards, and 32768 onward retain the
raw command list. DPC completion and interrupt acknowledgement are checked
on every draw. This measures the visible transition for these command
lists. It does not assign a fixed latency to register writes.
