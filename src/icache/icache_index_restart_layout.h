#ifndef ACCU64_ICACHE_INDEX_RESTART_LAYOUT_H
#define ACCU64_ICACHE_INDEX_RESTART_LAYOUT_H

#include "icache_victim_prime_layout.h"

#define IRP_CODE           (IVP_CODE + 0x1000)
#define IRP_PHASE_BYTES    0x600
#define IRP_TARGET         IVP_TARGET
#define IRP_DISJOINT       (IRP_TARGET + 64)
#define IRP_BRIDGE_LINE    (IVP_OTHER_PRIME - 128)
#define IRP_BRIDGE         (IRP_BRIDGE_LINE + 28)
#define IRP_EDGE_AGE       512
#define IRP_EDGE_LIMIT     24000
#define IRP_SEED           0x4a51

#define IRP_PRIME_ADDR     0
#define IRP_OPERAND        4
#define IRP_BRIDGE_ADDR    8
#define IRP_ORIGIN         12
#define IRP_EDGE           16
#define IRP_RI             24
#define IRP_BEAM           32
#define IRP_PRIME_STAMP    40
#define IRP_PRIME_RETURN   52
#define IRP_PRIME_DATA     56
#define IRP_STAMP          60
#define IRP_REDIRECT       84
#define IRP_TAG_BEFORE     92
#define IRP_TAG_AFTER      104
#define IRP_MARKER         116
#define IRP_PRIME_NEXT     120
#define IRP_REDIRECT_PREV  124
#define IRP_REDIRECT_NEXT  128
#define IRP_SAMPLE_BYTES   132
#define IRP_SAVED_TAG      132
#define IRP_SAVED_EPC      144
#define IRP_SAVED_REGS     152
#define IRP_SAVED_RETURN   216
#define IRP_SAVED_FP       224
#define IRP_WORK_BYTES     232

#endif
