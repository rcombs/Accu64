#ifndef ACCU64_SI_WRITE_WINDOW_LAYOUT_H
#define ACCU64_SI_WRITE_WINDOW_LAYOUT_H

#define SWW_ADDRESS      0
#define SWW_VALUE        4
#define SWW_OFFSET       8
#define SWW_LAUNCH_LO   12
#define SWW_LAUNCH_HI   16
#define SWW_MARK_LO     20
#define SWW_MARK_HI     24
#define SWW_MARK_SYNC  28
#define SWW_IRQ_LO      32
#define SWW_IRQ_HI      36
#define SWW_TIMING_BYTES 40

#define SWW_AFTER       0x4000
#define SWW_IRQ_BUDGET  0x4000
#define SWW_LEAD        512
#define SWW_POST_IRQ    128
#define SWW_CODE_BYTES  0x240

#endif
