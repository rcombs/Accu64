#ifndef ACCU_DIRTY_LD_CONTEXT_LAYOUT_H
#define ACCU_DIRTY_LD_CONTEXT_LAYOUT_H

#include "cached_ld_return_layout.h"

#define DLR_FRAME       0x80406100
#define DLR_NEAR        (DLR_FRAME + 0x02c000)
#define DLR_FAR         (DLR_FRAME + 0x22c000)
#define DLR_TAIL        (DLR_FRAME + 0x200)
#define DLR_SLOTS       13
#define DLR_TAGS        (DLR_SLOTS + 1)
#define DLR_DIRT        0x5c828d31
#define DLR_RI_LIMIT    48000

#define DLR_PHASE       0
#define DLR_AGE         4
#define DLR_LINES       8
#define DLR_VICTIM     12
#define DLR_STATE      16
#define DLR_STAMPS     20
#define DLR_RI         44
#define DLR_BEAM       68
#define DLR_PRE        72
#define DLR_POST      (DLR_PRE + DLR_TAGS * 4)
#define DLR_VALUES    (DLR_POST + DLR_TAGS * 4)
#define DLR_TAG_SAVE  (DLR_VALUES + 24)
#define DLR_ORIGIN    (DLR_TAG_SAVE + 8)
#define DLR_BYTES     (DLR_ORIGIN + 8)

#define DLB_CONTROL   DLR_BYTES
#define DLB_PRIMER    (DLB_CONTROL + 4)
#define DLB_VI_EDGE   (DLB_PRIMER + 4)
#define DLB_VI_LINE   (DLB_VI_EDGE + 8)
#define DLB_PRIMED    (DLB_VI_LINE + 4)
#define DLB_SOURCE    (DLB_PRIMED + 4)
#define DLB_BEAM_RI   (DLB_SOURCE + 16)
#define DLB_FIRST_RI  (DLB_BEAM_RI + 4)
#define DLB_SECOND_RI (DLB_FIRST_RI + 8)
#define DLB_BYTES     (DLB_SECOND_RI + 12)
#define DLB_LINE      192

#endif
