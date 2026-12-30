#ifndef ACCU64_RDP_DENSE_FILL_LAYOUT_H
#define ACCU64_RDP_DENSE_FILL_LAYOUT_H

#define DF_CODE_BYTES 0x600
#define DF_LIVE_OFFSET 0x4c000
#define DF_SLOTS 64
#define DF_LIVE_BYTES (224 + DF_SLOTS * 8)

#define DF_FROM 0
#define DF_END 4
#define DF_I0 8
#define DF_I1 12
#define DF_D0 16
#define DF_D1 20
#define DF_SINK 24
#define DF_STEP 28
#define DF_DIRTY 32
#define DF_TAG_SAVE 36
#define DF_TAG_PRE 44
#define DF_TAG_POST 52
#define DF_BACKING_BEFORE 60
#define DF_BACKING_AFTER 68
#define DF_EDGE 76
#define DF_OFFER 92
#define DF_FIRST_GATE 100
#define DF_FIRST_OPEN 104
#define DF_FIRST_CLOSE 108
#define DF_LAST_OPEN 112
#define DF_LAST_CLOSE 116
#define DF_WORK 120
#define DF_DATA_OR 124
#define DF_SUM 128
#define DF_PEAK 132
#define DF_GATE_PEAK 136
#define DF_GATE_MISSES 140
#define DF_CUT 144
#define DF_LAST_I 188
#define DF_LAST_D 192
#define DF_START_GATE 196
#define DF_GATE_FIRST 200
#define DF_GATE_LAST 204
#define DF_RESERVED 208
#define DF_TRACE 224

/* Fixed-train captures reuse the trace area after the last CPU access. */
#define DF_CRP_MID DF_TRACE
#define DF_CRP_TERMINAL (DF_CRP_MID + 32)
#define DF_CRP_IRQ (DF_CRP_TERMINAL + 12)
#define DF_CRP_MID_AGE 65536
#define DF_CRP_PAIR_MID_AGE 114688
#define DF_CRP_TAIL_STEP 128

#endif
