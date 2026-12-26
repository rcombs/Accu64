#ifndef ACCU_POINTER_HALFWORD_LAYOUT_H
#define ACCU_POINTER_HALFWORD_LAYOUT_H

#define PHA_CODE          0x801a6000
#define PHA_CODE_BYTES    0x800
#define PHA_IMAGE_STAGE   0x801a6800
#define PHA_OPEN_OFFSET   0x320
#define PHA_NODES         0x801c1400
#define PHA_DEMAND        0x801c3a00
#define PHA_VICTIM_NEAR   0x801c5a00
#define PHA_VICTIM_FAR    0x80203a00
#define PHA_LINES         8
#define PHA_DEMAND_PRIME  (PHA_DEMAND + 0x240)
#define PHA_VICTIM_PRIME  0x200
#define PHA_DIRTY_WORD    0xa97c3ed5
#define PHA_STORE_WORD    0x11227e91
#define PHA_STORE_PLUS2   0x3456
#define PHA_STORE_PLUS4   0x789a
#define PHA_EDGE_AGE      192

#define PHA_VICTIM         0
#define PHA_LENGTH         4
#define PHA_PHASE          8
#define PHA_ORIGIN        12
#define PHA_DIRTY         16
#define PHA_BANK          20
#define PHA_HOT           24
#define PHA_EDGE          28
#define PHA_RI            36
#define PHA_PRIME         40
#define PHA_OPEN          48
#define PHA_CLOSE         60
#define PHA_DRAIN         72
#define PHA_VALUE         84
#define PHA_TARGET        88
#define PHA_NODE_PRE      92
#define PHA_INDEX_PRE    124
#define PHA_TAG_SAVE     156
#define PHA_NODE_POST    164
#define PHA_INDEX_POST   196
#define PHA_TRACE_BYTES  228

#endif
