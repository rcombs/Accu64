#ifndef ACCU_FIRST_DIRTY_PAIR_HISTORY_LAYOUT_H
#define ACCU_FIRST_DIRTY_PAIR_HISTORY_LAYOUT_H

#include "interleaved_dirty_walk_layout.h"

#define FDH_PRIMER_ADDR  IPD_BYTES
#define FDH_FRESH       (IPD_BYTES + 4)
#define FDH_PREP        (IPD_BYTES + 8)
#define FDH_READ        (IPD_BYTES + 16)
#define FDH_BYTES       (IPD_BYTES + 24)
#define FDH_IN_PHASE    FDH_BYTES
#define FDH_IN_STAMPS   (FDH_BYTES + 4)
#define FDH_BANK        (FDH_BYTES + 16)
#define FDH_RI_CLOSE    (FDH_BYTES + 24)
#define FDH_ANCHOR      (FDH_BYTES + 28)
#define FDH_LIVE_BYTES  (FDH_BYTES + 32)
#define FDH_OPEN_AGE    260

#endif
