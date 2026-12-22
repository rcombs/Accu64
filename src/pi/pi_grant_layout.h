#ifndef ACCU64_PI_GRANT_LAYOUT_H
#define ACCU64_PI_GRANT_LAYOUT_H

#define PIG_LAUNCH_BYTES 0x300
#define PIG_CAUSE_BYTES  0x200
#define PIG_CODE_BYTES   (PIG_LAUNCH_BYTES + PIG_CAUSE_BYTES)
#define PIG_STACK_BYTES  0x100
#define PIG_LINE          208
#define PIG_ISSUE_DELAY   512

#define PIG_LENGTH        0
#define PIG_TAP_AGE       4
#define PIG_WORD          8
#define PIG_BEAM_LIMIT   12
#define PIG_EDGE_LO      16
#define PIG_EDGE_HI      20
#define PIG_ISSUE_LO     24
#define PIG_ISSUE_HI     28
#define PIG_BEAM_BEFORE  32
#define PIG_BEAM_AFTER   36
#define PIG_WITNESS      40
#define PIG_LIVE_BYTES   84
#define PIG_PHASE_BYTES   0x80
#define PIG_AUDIO_PHASE_BYTES 0x200
#define PIG_PHASE_ADDRESS 0x801cbf00
#define PIG_AUDIO_EDGE    24
#define PIG_AUDIO_FIFO    32
#define PIG_AUDIO_BUSY    64

#endif
