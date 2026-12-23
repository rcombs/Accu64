#ifndef ACCU64_DCACHE_INDEX_PAGE_LAYOUT_H
#define ACCU64_DCACHE_INDEX_PAGE_LAYOUT_H

#define IWP_CODE        0x801a6000
#define IWP_LINES       16
#define IWL_LINES      512
#define IWL_PATCHES      6
#define IWB_LINES       20
#define IWB_PREP_CODE   (IWP_CODE + 0x400)
#define IWB_PATCHES      4
#define IVW_LINES       10
#define IVW_CODE        (IWP_CODE + 0x400)
#define IWP_WARM_BYTES  0x600
#define IVW_PATCHES     9
#define IVW_WORK        0xa01bd000
#define IVW_FIRST       190
#define IVW_TARGET      192
#define IVW_FOLLOW      194
#define IVW_AGE          0
#define IVW_FAULT        4
#define IVW_EDGE         8
#define IVW_NEXT        16
#define IVW_VI_FIRST    24
#define IVW_VI_AFTER    28
#define IVW_VI_NEXT     32
#define IVW_RI_FIRST    36
#define IVW_RI_AFTER    48
#define IWP_ORIGIN      0
#define IWP_PHASE       4
#define IWP_READ        8
#define IWP_RI          12
#define IWP_BUSY        16
#define IWP_PRE         20
#define IWP_POST        24
#define IWP_PRIME_WORD  28
#define IWP_READ_WORD   32
#define IWP_STAMP       36
#define IWP_TAGS        72
#define IWP_SAVE        80
#define IWB_LAUNCH_FLOOR 128

#endif
