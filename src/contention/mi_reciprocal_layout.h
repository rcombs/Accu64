#ifndef ACCU64_MI_RECIPROCAL_LAYOUT_H
#define ACCU64_MI_RECIPROCAL_LAYOUT_H

#define MRP_TARGET        0
#define MRP_OFFER         4
#define MRP_VALUE         8
#define MRP_START_RSP    12
#define MRP_PHASE        16
#define MRP_COUNT        20
#define MRP_PARKED       24
#define MRP_EDGE_LO      28
#define MRP_EDGE_HI      32
#define MRP_RI           36
#define MRP_OFFER_LO     40
#define MRP_OFFER_HI     44
#define MRP_CLEAR        48
#define MRP_SET          52
#define MRP_CAUSE        56
#define MRP_SAMPLE       64

#define MRP_SAMPLE_BYTES 24
#define MRP_PROBES       96
#define MRP_LIVE_BYTES   (MRP_SAMPLE + MRP_PROBES * MRP_SAMPLE_BYTES)
#define MRP_PERIOD       27
#define MRP_FIRST        48
#define MRP_TIMEOUT      0x5000
#define MRP_IP2          0x400

#endif
