#ifndef ACCU64_RDP_MIXED_TILE_PAIRS_LAYOUT_H
#define ACCU64_RDP_MIXED_TILE_PAIRS_LAYOUT_H

/* CPU sampler inputs and outputs, all word aligned. */
#define PTP2_END 0
#define PTP2_RELEASE_VALUE 4
#define PTP2_AGE 8
#define PTP2_ADDRESS 12
#define PTP2_MASK 16
#define PTP2_VALUE 20
#define PTP2_EDGE 24
#define PTP2_OFFER 40
#define PTP2_RELEASE 48
#define PTP2_LAST 56
#define PTP2_SAMPLE 68
#define PTP2_BEAM 80
#define PTP2_CPU_SEED 84
#define PTP2_CPU_POINTER 88
#define PTP2_CPU_FIRST 92
#define PTP2_CPU_LAST 100
#define PTP2_CPU_OPEN_TAG 108
#define PTP2_CPU_CLOSE_TAG 112
#define PTP2_SAMPLE_BYTES 116

#define PTP2_CPU_LINES 256
#define PTP2_CPU_STRIDE 16
#define PTP2_CPU_START 1024
#define PTP2_CPU_STEP 128

#define PTP2_LINE 6
#define PTP2_OFFER_AGE 384
#define PTP2_POLL_STEP 128
#define PTP2_LIMIT 300000
#define PTP2_EDGE_LIMIT 2000000

/* RSP DMEM layout. Each descriptor is {RDRAM address, signed byte count}.
 * A zero-length terminator separates each round. */
#define PTP2_ROUNDS 4
#define PTP2_ENABLE 0x000
#define PTP2_RD_COUNT 0x004
#define PTP2_WR_COUNT 0x008
#define PTP2_SUM 0x00c
#define PTP2_DESCRIPTORS 0x040
#define PTP2_LOCAL_READ 0x600
#define PTP2_LOCAL_WRITE 0xa00
#define PTP2_PACE 190
#endif
