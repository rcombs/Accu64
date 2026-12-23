#ifndef ACCU64_MMIO_PIF_SP_LAYOUT_H
#define ACCU64_MMIO_PIF_SP_LAYOUT_H

#define PSP_CPU_AGE       256
#define PSP_EDGE_LIMIT    160000
#define PSP_DONE_AGE      16384
#define PSP_TARGET        0
#define PSP_PHASE         4
#define PSP_EDGE_LO       8
#define PSP_EDGE_HI       12
#define PSP_RI_LO         16
#define PSP_RI_HI         20
#define PSP_RELEASE_LO    24
#define PSP_RELEASE_HI    28
#define PSP_OPEN          32
#define PSP_CLOSE         36
#define PSP_VALUE         40
#define PSP_CAUSE_BEFORE  44
#define PSP_CAUSE_AFTER   48
#define PSP_IRQ_LO        52
#define PSP_IRQ_HI        56
#define PSP_CAUSE_OPEN    60
#define PSP_CAUSE_CLOSE   64
#define PSP_SI_TARGET     68
#define PSP_SI_LO         72
#define PSP_SI_HI         76

#define PSR_SOURCE        80
#define PSR_PRIME_LO      84
#define PSR_PRIME_HI      88
#define PSR_PRIME_WORD    92
#define PSR_CPU_GATE      96
#define PSR_RUNWAY        88
#define PSR_GATE          99
#define PSR_SETTLE        512
#define PSR_RSP_RUNWAY    126
#define PSR_MARKER_SLOT   19
#define PSC_CPU_PAD       23
#define PSV_REF_LINE      152

#define PSP_DMA_BYTES     64
#define PSP_LOCAL         0x200
#define PSP_RESULT        0x100
#define PSP_REG_SAVE      0x140

#endif
