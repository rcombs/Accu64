#ifndef ACCU64_PI_READ_SOURCE_LAYOUT_H
#define ACCU64_PI_READ_SOURCE_LAYOUT_H

#define PRC_ID       2524
#define PRC_CODE     0x801d1000
#define PRC_LIMIT    0x1000
#define PRC_CPU      0x001b6480
#define PRC_SAME     0x001b64c0
#define PRC_OTHER    0x001b6cc0
#define PRC_REMOTE   0x002364c0
#define PRC_LIVE     0x801b1c00
#define PRC_GATE     384
#define PRC_IRQ_CAP  768
#define PRC_MAX_PAD  512

#define PRC_PAD       0
#define PRC_PHASE     4
#define PRC_IRQ_ONLY  8
#define PRC_EDGE      12
#define PRC_OFFER     20
#define PRC_TAP       36
#define PRC_IRQ       60
#define PRC_PENDING   68
#define PRC_WORD      72
#define PRC_PRIME     76
#define PRC_DONE      80
#define PRC_LIVE_BYTES 84
#define PRA_ORIGIN     PRC_LIVE_BYTES

#endif
