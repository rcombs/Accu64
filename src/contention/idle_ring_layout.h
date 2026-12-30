#ifndef ACCU64_IDLE_RING_LAYOUT_H
#define ACCU64_IDLE_RING_LAYOUT_H

#define IRR_IMAGE_BYTES 0x2a0
#define IRR_TRIP_WORD   0x190
#define IRR_EDGE_LO     0
#define IRR_EDGE_HI     4
#define IRR_START       8
#define IRR_END         12
#define IRR_FINAL       16
#define IRR_LEFT        20
#define IRR_CLOSE_LO    24
#define IRR_CLOSE_HI    28
#define IRR_CLOSE_RI    32
#define IRR_RAN         36
#define IRR_CADENCE_BYTES 0x100
#define IRR_EDGE_BYTES 12
#define IRR_EDGES      8
#define IRR_CADENCE_TIMEOUT 90000

#endif
