#ifndef ACCU_INTERLEAVED_DIRTY_WALK_LAYOUT_H
#define ACCU_INTERLEAVED_DIRTY_WALK_LAYOUT_H

#include "cross_dirty_store_layout.h"

#define IPD_CODE        XDS_CODE
#define IPD_LIVE        XDS_LIVE
#define IPD_MAX_CODE    0x1000
#define IPD_BODY        0x600
#define IPD_PERIOD      61
#define IPD_LINES       8
#define IPD_A           XDS_B_FAR
#define IPD_B           XDS_A
#define IPD_B_HIT       0x801baaa0
#define IPD_HIT         XDS_HIT
#define IPD_SPILL       0x801bab60
#define IPD_WALK0       0x800ab000
#define IPD_WALK1       0x800a5100
#define IPD_PRIME       0x800a5800
#define IPD_PRIME_WORD  0x2e1b739a
#define IPD_EDGE_AGE    192

#define IPD_B_ADDR      0
#define IPD_COLD        4
#define IPD_ITER        8
#define IPD_PHASE       12
#define IPD_ORIGIN      16
#define IPD_EDGE        20
#define IPD_BEAM        28
#define IPD_SEED        36
#define IPD_PRETAG      44
#define IPD_POSTTAG     60
#define IPD_WALK_PRE    76
#define IPD_WALK_POST   140
#define IPD_STAMPS      204
#define IPD_VALUES      228
#define IPD_ERRORS      256
#define IPD_ORDER       260
#define IPD_BACKING     264
#define IPD_TAG_SAVE    272
#define IPD_PRIMER      280
#define IPD_BYTES       284

#endif
