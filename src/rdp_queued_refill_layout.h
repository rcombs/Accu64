#ifndef ACCU64_RDP_QUEUED_REFILL_LAYOUT_H
#define ACCU64_RDP_QUEUED_REFILL_LAYOUT_H

#define QDR_LINE          192
#define QDR_END_AGE       576
#ifndef QDR_STOP_AGE
#define QDR_STOP_AGE      48000
#endif
#define QDR_STEP          96
#define QDR_POLL_STEP     64
#define QDR_SLOTS         4
#define QDR_EDGE_LIMIT    2500000
#define QDR_DATA          0x4b5a369c

#define QDR_START         0
#define QDR_END           4
#define QDR_DEMAND        8
#define QDR_SEED          12
#define QDR_AGE           16
#define QDR_COUNT         20
#define QDR_PORT          24
#define QDR_MODE          28
#define QDR_MATCH         32
#define QDR_EDGE          36
#define QDR_OFFER         52
#define QDR_SLOT          60
#define QDR_SLOT_BYTES    24
#define QDR_LAST          156
#define QDR_FIRST         168
#define QDR_DONE          180
#define QDR_CLOCK_BYTES   184

#define QDR_QUIET         0
#define QDR_MARKER        1
#define QDR_FETCH         2
#define QDR_TERMINAL      3
#define QDR_IRQ           4
#define QDR_STORE         5
#define QDR_DRY           6
#define QDR_STORE_READ    7

#endif
