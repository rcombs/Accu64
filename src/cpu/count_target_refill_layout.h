#ifndef ACCU64_COUNT_TARGET_REFILL_LAYOUT_H
#define ACCU64_COUNT_TARGET_REFILL_LAYOUT_H

#define CTR_RUNNER        0x801a6000
#define CTR_RUNNER_BYTES  0x480
#define CTR_JUMP_PRE_OFF  0x200
#define CTR_FINISH_OFF    0x280
#define CTR_TARGET        0x801a4400
#define CTR_BODY_PREFIX   64
#define CTR_BODY_BYTES    128
#define CTR_MIDDLE        16
#define CTR_LIVE          0x801b1c00
#define CTR_LIVE_BYTES    112

#define CTR_STORE         0
#define CTR_PRE_TAGS      4
#define CTR_POST_TAGS     24
#define CTR_TAGLO         44
#define CTR_TAGHI         48
#define CTR_SOURCE        52
#define CTR_STAMPS        56
#define CTR_COPY          80
#define CTR_STORE_VALUE   84
#define CTR_DELAYED       88
#define CTR_DONE          92
#define CTR_EDGE_LO       96
#define CTR_EDGE_HI       100
#define CTR_ANCHOR_VALID  104
#define CTR_ANCHOR_AGE    256
#define CTR_ANCHOR_FLAG   2
#define CTR_ANCHOR_OFF    0x380
#define CTR_ENTRY_SENTINEL 0x13579bd3
#define CTR_COPY_SENTINEL  0x2468ace1
#define CTR_STORE_SENTINEL 0x8425c6a3

#endif
