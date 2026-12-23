#ifndef ACCU64_SP_MI_COMMAND_LAYOUT_H
#define ACCU64_SP_MI_COMMAND_LAYOUT_H

#define MIC_BANK          0
#define MIC_COMMAND_AGE   4
#define MIC_FILL_AGE      8
#define MIC_LAUNCH_ADDR  12
#define MIC_LAUNCH_VALUE 16
#define MIC_COMMAND_ADDR 20
#define MIC_COMMAND      24
#define MIC_MODE_ADDR    28
#define MIC_FILL_ADDR    32
#define MIC_SINK_ADDR    36
#define MIC_EDGE_LO      40
#define MIC_EDGE_HI      44
#define MIC_RI_EDGE      48
#define MIC_RELEASE_LO   52
#define MIC_RELEASE_HI   56
#define MIC_ISSUE_LO     60
#define MIC_ISSUE_HI     64
#define MIC_DRAIN        68
#define MIC_FILL_LO      72
#define MIC_FILL_HI      76
#define MIC_PENDING_LO   80
#define MIC_PENDING_HI   84
#define MIC_ENDPOINT     88
#define MIC_LATCH        92
#define MIC_CAUSE        96
#define MIC_ORDERED     100
#define MIC_FILL_RETURN 104
#define MIC_FILL_WORD   108
#define MIC_BYTES       112

#define MIC_BANK_BIT 0x10000
#define MIC_EDGE_TIMEOUT 16384
#define MIC_SETTLE 128
#define MIC_WINDOW 4096
#define MIC_TRAIN_STORES 7
#define MIC_TRAIN_STRIDE 16
#define MIC_WORD 0xa5

#endif
