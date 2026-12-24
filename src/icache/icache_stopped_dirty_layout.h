#ifndef ACCU64_ICACHE_STOPPED_DIRTY_LAYOUT_H
#define ACCU64_ICACHE_STOPPED_DIRTY_LAYOUT_H

#include "icache_victim_prime_layout.h"

#define SDO_CODE          0x801a6000
#define SDO_CODE_BYTES    0x600
#define SDO_BODY          (IVP_TARGET - 0x100)
#define SDO_NEAR_OFF      0x100
#define SDO_COLD_OFF      0x120
#define SDO_BODY_BYTES    0x180
#define SDO_VICTIM        0x801a2980
#define SDO_REMOTE        0x80222980
#define SDO_INCOMING      0x803ba980
#define SDO_SIBLING       0x800de980
#define SDO_SEPARATE      (SDO_SIBLING + 0x400000)
#define SDO_VICTIM_PRIME  (SDO_VICTIM - 0x80)
#define SDO_REMOTE_PRIME  (SDO_REMOTE - 0x80)
#define SDO_DATA_PRIME    (SDO_INCOMING - 0x80)
#define SDO_MARK          0x4d32
#define SDO_STORE         0x76a5c14b
#define SDO_DIRTY         0xd16e9b32

#define SDO_PLAN_VICTIM   0
#define SDO_PLAN_STATE    4
#define SDO_PLAN_FOLLOWER 8
#define SDO_PLAN_PRIME    12
#define SDO_PLAN_WITNESS  16
#define SDO_PLAN_LEAD     20
#define SDO_PLAN_PHASE    24
#define SDO_PLAN_INCOMING 28
#define SDO_PLAN_ORIGIN   32

#define SDO_EDGE          0
#define SDO_RI            8
#define SDO_GATE          16
#define SDO_PRIME         20
#define SDO_DATA_PRE      32
#define SDO_CODE_PRE      36
#define SDO_STAMPS        40
#define SDO_HEAD          64
#define SDO_NEAR          68
#define SDO_USE_CLOSE     72
#define SDO_ROW_CLOSE     76
#define SDO_ALLOC_CLOSE   80
#define SDO_VALUE         84
#define SDO_ROW_VALUE     88
#define SDO_ALLOC_VALUE   92
#define SDO_MARKER        96
#define SDO_CODE_POST     100
#define SDO_DATA_POST     104
#define SDO_TRACE_BYTES   108

#endif
