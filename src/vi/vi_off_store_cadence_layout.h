#ifndef ACCU64_VI_OFF_STORE_CADENCE_LAYOUT_H
#define ACCU64_VI_OFF_STORE_CADENCE_LAYOUT_H

#define VSC_RUNNER     0x801a6000
#define VSC_CODE_BYTES 0x600
#define VSC_ISSUE_OFF  0x300
#define VSC_ALIAS      0x801b6000
#define VSC_DATA       0x801b8000
#define VSC_DCACHE     0x2000
#define VSC_INDICES    (VSC_DCACHE / 16)
#define VSC_LINES      2048
#define VSC_PAIR_EVEN  0x13579bdf
#define VSC_PAIR_ODD   0xd6a12385
#define VSC_PAIR_STEP  3
#define VSC_VICTIM     0x6aa55cc3

#define VSC_FALL          0
#define VSC_RISE         12
#define VSC_PREV_RI      24
#define VSC_GATE         28
#define VSC_OPEN         32
#define VSC_ISSUED       36
#define VSC_SYNC         40
#define VSC_POST_RI      44
#define VSC_POST_HI      48
#define VSC_WITNESS      52
#define VSC_FIRST_VICTIM 56
#define VSC_NEXT_VICTIM  60
#define VSC_FIRST_TAG    64
#define VSC_LAST_TAG     68
#define VSC_PRE_ERRORS   72
#define VSC_ANCHORED     76
#define VSC_TRACE_BYTES  80

#endif
