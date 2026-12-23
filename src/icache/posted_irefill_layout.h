#ifndef ACCU64_POSTED_IREFILL_LAYOUT_H
#define ACCU64_POSTED_IREFILL_LAYOUT_H

#include "cpu/count_target_successor_layout.h"

#define PWI_DATA         0x801b2a00
#define PWI_VICTIM       0x801b4a00
#define PWI_SINK         0xa01b3600
#define PWI_STACK        CTS_STACK
#define PWI_VALUE        0x79ec3825
#define PWI_DIRTY_WORD   0xb701905d
#define PWI_BODY_BYTES   96
#define PWI_JAL_OFF      0x238
#define PWI_ANCHOR_OFF   0x3e0
#define PWI_RUNNER_BYTES 0x600
#define PWI_DIRTY_FLAG   8
#define PWI_TAGS          7
#define PWI_STAMPS        0
#define PWI_SLOT         24
#define PWI_LINK         28
#define PWI_STACK_WORDS  32
#define PWI_PRE_TAGS     40
#define PWI_POST_TAGS    68
#define PWI_TAGLO        96
#define PWI_TAGHI       100
#define PWI_EDGE_LO     104
#define PWI_EDGE_HI     108
#define PWI_ANCHORED    112
#define PWI_DONE        116
#define PWI_OLD_DATA    120
#define PWI_OLD_VICTIM  124
#define PWI_ORIGIN      128
#define PWI_SLOT_NEXT   132
#define PWI_TRACE_BYTES 136

#endif
