#ifndef ACCU64_CBUS_ACCEPTANCE_LAYOUT_H
#define ACCU64_CBUS_ACCEPTANCE_LAYOUT_H

#define CBA_CODE          0x801a6000
#define CBA_CPU_PAD       144
#define CBA_REPLY_PAD     48
#define CBA_EDGE          0
#define CBA_RI            8
#define CBA_RELEASE       12
#define CBA_RELEASED      24
#define CBA_OFFER         28
#define CBA_REPLY         40
#define CBA_VALUE         64
#define CBA_IRQ           68
#define CBA_ORIGIN        76
#define CBA_PHASE         80
#define CBA_DELAY         84
#define CBA_LAG           88
#define CBA_DEST          92
#define CBA_WORD          96
#define CBA_SOURCE        100
#define CBA_SAVE          112

#define CBA_IMEM          0x180
#define CBA_RSP_OFFER     64
#define CBA_RSP_TAIL      140
#define CBA_INPUT         0xb00
#define CBA_OBSERVED      0xb04
#define CBA_RETURNED      0xb08
#define CBA_DONOR         0xb0c
#define CBA_MARKER        0xb10
#define CBA_RSP_SAVE      0xb20
#define CBA_TAG           0x6f24
#define CBA_EMPTY         0x5371

#endif
