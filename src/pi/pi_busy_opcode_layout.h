#ifndef ACCU64_PI_BUSY_OPCODE_LAYOUT_H
#define ACCU64_PI_BUSY_OPCODE_LAYOUT_H

#define PBA_CODE      0x801a6000
#define PBA_BRANCH    0x801aaff8
#define PBA_HOT       0x801ab000
#define PBA_SINK      0xa01ac010
#define PBA_HOLE      0xbfd00020
#define PBA_VPN       0x04002000
#define PBA_ENTRY     (PBA_VPN + 0xff8)
#define PBA_AGE       512
#define PBA_ROM_TAG   0x6934
#define PBA_LATCH_TAG 0x572c
#define PBA_ROM_WORD  (0x34020000 | PBA_ROM_TAG)
#define PBA_LATCH_WORD (0x34020000 | PBA_LATCH_TAG)
#define PBA_DMA_WORD  0x74ced85a
#define PBA_SEED_WORD 0x80371240
#define PBA_SENTINEL  0x25a9

#define PBA_TARGET   0
#define PBA_OFFER    4
#define PBA_PHASE    8
#define PBA_DELAY   12
#define PBA_ORIGIN  16
#define PBA_SOURCE  20
#define PBA_BANK    24
#define PBA_OPEN    36
#define PBA_JUMP    48
#define PBA_CLOSE   52
#define PBA_VALUE   64
#define PBA_STATUS  68
#define PBA_CURSOR  72
#define PBA_IRQ     76
#define PBA_SAMPLE  80
#define PBA_DONE    88
#define PBA_BYTES   92

#endif
