#ifndef ACCU64_RI_DIRTY_FULL_LAYOUT_H
#define ACCU64_RI_DIRTY_FULL_LAYOUT_H

#include "ri_dirty_restart_layout.h"
#include "ri_collision_layout.h"

#define DFS_FORWARD 31
#define DFS_REVERSE 32
#define DFS_TARGET 0x80220580
#define DFS_LINES 8192
#define DFS_ENTRY_OFF 0x400
#define DFS_STORE_OFF 0x440
#define DFS_LOCAL_PERIODS 768
#define DFS_LOCAL_WINDOW 64
#define DFS_COLD_ENTRY 1
#define DFS_PAIR_SECOND 2
#define DFS_PAIR_GRID 4
#define DFS_REPEAT 8
#define DFS_LEAD 0
#define DFS_END 4
#define DFS_EPOCH 8
#define DFS_OPTIONS 12
#define DFS_ANCHOR 16
#define DFS_GRID 28
#define DFS_OPEN 32
#define DFS_ENTRY 44
#define DFS_TERMINAL 56
#define DFS_DRAIN 68
#define DFS_POST 80
#define DFS_PRIME 92
#define DFS_MASK 104
#define DFS_EVICTED 108
#define DFS_RETAINED 112
#define DFS_TAGS 116
#define DFS_I_BEFORE 120
#define DFS_I_AFTER 124
#define DFS_DONE 128
#define DFS_SAVED 136
#define DFS_WORK_BYTES 224

#endif
