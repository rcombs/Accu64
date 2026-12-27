#ifndef ACCU64_RI_DIRTY_HISTORY_LAYOUT_H
#define ACCU64_RI_DIRTY_HISTORY_LAYOUT_H

#include "ri_dirty_restart_layout.h"
#include "ri_collision_layout.h"

#define DSH_FORWARD 29
#define DSH_REVERSE 30
#define DSH_TARGET 0x801b8580
#define DSH_LINES 144
#define DSH_CODE DSR_CODE
#define DSH_CODE_BYTES DSR_CODE_BYTES
#define DSH_QUIET 554

#define DSH_LEAD 0
#define DSH_END 4
#define DSH_EPOCH 8
#define DSH_CONTROL 12
#define DSH_ANCHOR 16
#define DSH_GRID 28
#define DSH_OPEN 32
#define DSH_CLOSE 44
#define DSH_POST 56
#define DSH_MASK 68
#define DSH_CACHE_ERRORS 80
#define DSH_DONE 84
#define DSH_SAVED 88
#define DSH_WORK_BYTES 168

#endif
