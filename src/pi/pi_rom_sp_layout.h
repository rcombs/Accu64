#ifndef ACCU64_PI_ROM_SP_LAYOUT_H
#define ACCU64_PI_ROM_SP_LAYOUT_H

#define PRS_CPU_OPEN      259
#define PRS_CPU_RUNWAY    505
#define PRS_SHAM_SLOTS    213
#define PRS_DMA_BYTES     64
#define PRS_EDGE_READ     128
#define PRS_EDGE_WRITE    256
#define PRS_RSP_ENTRY     0x680
#define PRS_RSP_DATA      0x200
#define PRS_RSP_SAVE      0x100
#define PRS_RSP_RESULT    0x140
#define PRS_RSP_RUNWAY    512
#define PRS_RSP_PREFIX    11
#define PRS_IRQ_TAIL      32
#define PRS_POLL_LIMIT    128
#define PRS_MARKER_LEAD   5

#define PRS_EDGE_LO       0
#define PRS_EDGE_HI       4
#define PRS_RI_LO         8
#define PRS_RI_HI         12
#define PRS_RELEASE_LO    16
#define PRS_RELEASE_HI    20
#define PRS_ACCESS_LO     24
#define PRS_ACCESS_HI     28
#define PRS_VALUE         32
#define PRS_CAUSE_BEFORE  36
#define PRS_CAUSE_AFTER   40
#define PRS_IRQ_LO        44
#define PRS_IRQ_HI        48
#define PRS_PRE_CAUSE_LO  52
#define PRS_POST_CAUSE_HI 56
#define PRS_BUSY_LO       60
#define PRS_BUSY_HI       64
#define PRS_BUSY          68
#define PRS_GATE_ORIGIN   72
#define PRS_GATE_PHASE    76
#define PRS_GATE_RELEASE  80
#define PRS_GATE_LEAD     30

#endif
