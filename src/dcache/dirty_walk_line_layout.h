#ifndef ACCU_DIRTY_WALK_LINE_LAYOUT_H
#define ACCU_DIRTY_WALK_LINE_LAYOUT_H

#include "interleaved_dirty_walk_layout.h"

#define DLC_AGE      IPD_BYTES
#define DLC_ANCHOR   (IPD_BYTES + 4)
#define DLC_AFTER    (IPD_BYTES + 8)
#define DLC_COMPARE  (IPD_BYTES + 20)
#define DLC_BYTES    (IPD_BYTES + 24)

#endif
