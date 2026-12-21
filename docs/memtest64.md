# Memtest64

Press **C-up** during the Accu64 boot countdown, then press **A** to start
the soak. Press **B** on the confirmation screen to return to the countdown.
The soak runs until you power cycle the console. It overwrites working RAM,
including the Accu64 executable and its results.

Each pass writes and checks every aligned 64-bit word of the installed
4 MiB or 8 MiB of RDRAM. The patterns use the physical address, solid bits,
alternating checkerboards and a walking bit. Each pattern fills the range,
checks and inverts in increasing address order, checks and inverts in
decreasing order, then verifies the restored pattern. The address seed
changes each pass, and the walking bit advances through all 64 positions.
The CPU uses uncached accesses so that reads reach RDRAM.

The rotating stack has one board per MiB of installed RAM, with the lowest
addresses at the bottom. The active board lights up in the current pattern's
color. The strip below it shows each 256 KiB block from low to high, including
the current position and the blocks completed in the current sweep. During
the workspace sweep, only the block being tested is lit. The stack blends
the highlight between adjacent boards and fades between sweeps. Its rotation
continues from the same pose when the overlay moves.

If a read differs, the soak continues and retains the first mismatch's pass,
pattern, physical address, expected value and actual value. Faults that
corrupt the running image or state can interrupt the soak.

## Workspace handoff

Two copies of a freestanding code overlay live in the ROM. They have
independent link addresses and use the same implementation. The first
runs in the ordinary Accu64 overlay window at physical
`0x00080000–0x000BFFFF` and tests the memory on both sides of that window,
up through the final word of installed RAM. The second runs at
`0x00380000–0x003BFFFF` and tests the entire first window, including the
space used by its code, stack and framebuffer. That completes one pass.

The outgoing image loads the other through PI, invalidates the incoming
code's instruction cache lines and passes along the counters and first
mismatch. The incoming image switches to its own uncached stack, copies the
state, and moves VI scanout to its own framebuffer before testing the old
workspace. Both framebuffers and the RDP command list fit in the active
workspace. Each frame uses CPU-projected triangles rasterized by the RDP.
The CPU waits for RDP completion before writing the labels and resumes the
memory sweep while the frame waits for vertical blank. The SDK's interrupt
handlers and data are abandoned at the first handoff.
