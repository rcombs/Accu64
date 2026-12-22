#ifndef ACCU64_VI_OFF_VICTIM_BANKS_LAYOUT_H
#define ACCU64_VI_OFF_VICTIM_BANKS_LAYOUT_H

#define VSB_CODE        0x801d0000
#define VSB_TARGET      0x80406000
#define VSB_NEAR        0x80408000
#define VSB_BANK        0x80506000
#define VSB_DEVICE      0x80606000
#define VSB_LEAD        128
#define VSB_PAD         128
#define VSB_LINES       5
#define VSB_WORD        0x37ac59e1
#define VSB_DIRTY_WORD  0x52e7fa18

#define VSB_FALL          0
#define VSB_RISE         12
#define VSB_PREV_RI      24
#define VSB_GATE         28
#define VSB_OPEN         32
#define VSB_FIRST        36
#define VSB_LAST_OPEN    40
#define VSB_LAST         44
#define VSB_ISSUE        48
#define VSB_ORDERED      52
#define VSB_WITNESS      56
#define VSB_AFTER_RI     60
#define VSB_AFTER_COUNT  64
#define VSB_ANCHORED     68
#define VSB_PRE_TAGS     72
#define VSB_POST_TAGS    92
#define VSB_VICTIM0     112
#define VSB_VICTIM4     116
#define VSB_TRACE_BYTES 120

#endif
