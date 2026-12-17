#ifndef ACCU64_VR4300_MD_LAYOUT_H
#define ACCU64_VR4300_MD_LAYOUT_H

#define MD_CODE        0x801a6800
#define MD_CODE_BYTES  0x280
#define MD_LIVE        0x801b1e00
#define MD_SLOTS       32
#define MD_REPEATS     4
#define MD_LANES       4
#define MD_WARM_FIRST  0x060
#define MD_WARM_END    0x160
#define MD_SINGLE_WARM_END 0x0e0

#define MD_A           0
#define MD_B           8
#define MD_EXPECT_LO   16
#define MD_SEED_LO     24
#define MD_SEED_HI     32
#define MD_STAMPS      40
#define MD_DRAIN       64
#define MD_FCSR        68
#define MD_LO          72
#define MD_HI          80
#define MD_CONSUMED    88
#define MD_FPRS        120
#define MD_WORK        184
#define MD_LIVE_BYTES  192

#endif
