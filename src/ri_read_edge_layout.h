#ifndef ACCU_RI_READ_EDGE_LAYOUT_H
#define ACCU_RI_READ_EDGE_LAYOUT_H

#define RRE_CODE 0x801ea000
#define RRE_LIVE 0x801ec000
#define RRE_DATA 0x801eb400
#define RRE_BODY 0x1a0
#define RRE_I_FIRST (RRE_BODY - 64)
#define RRE_I_LINES 4
#define RRE_SLOTS 6

#define RRE_ADDR0 0
#define RRE_ADDR1 4
#define RRE_HALF 8
#define RRE_AGE 12
#define RRE_STAMP 16
#define RRE_VALUES 40
#define RRE_USED 48
#define RRE_ANCHOR 56
#define RRE_IPRE 68
#define RRE_IPOST 84
#define RRE_DPRE 100
#define RRE_DPOST 104
#define RRE_SAVED 108

#define RRE_EDGE_READ_BYTES 12
#define RRE_EDGE_CAT 36
#define RRE_EDGE_TAG 40

#define RRE_SHOT_PORT 0
#define RRE_SHOT_GATE 4
#define RRE_SHOT_TEST 8
#define RRE_SHOT_CONFIRM 20
#define RRE_SHOT_CONTROL 32
#define RRE_SHOT_DELAY 192
#define RRE_ENABLE 0x20000
#define RRE_BANK 0x10000

#endif
