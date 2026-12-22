#ifndef ACCU64_VI_CONTROL_PAIR_LAYOUT_H
#define ACCU64_VI_CONTROL_PAIR_LAYOUT_H

#define VCP_RUN_BYTES    0x400
#define VCP_BODY_SLOT    0x400
#define VCP_BODY_BYTES   0xa0
#define VCP_BODY_OPEN    0x40
#define VCP_STORE_SLOT   0x0c
#define VCP_LW_SLOT      0x48
#define VCP_STACK_TOP    0x300
#define VCP_AGE          768
#define VCP_FIRST_LINE   80
#define VCP_LAST_LINE    448

#define VCP_CLOCK_TAG    0
#define VCP_COLD         4
#define VCP_SINK         8
#define VCP_REQUESTED    12
#define VCP_PRE_BURST    16
#define VCP_OPEN         20
#define VCP_CLOSE        32
#define VCP_VALUES       44
#define VCP_EDGE         52
#define VCP_BEAM         60
#define VCP_TAGS         68
#define VCP_SAVED_TAGS   76
#define VCP_LIVE_BYTES   84
#define VCP_MARKER       0x6a651043
#define VCP_STORE_DATA   0x37ac59e1

#endif
