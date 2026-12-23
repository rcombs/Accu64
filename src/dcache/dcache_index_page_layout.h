#ifndef ACCU64_DCACHE_INDEX_PAGE_LAYOUT_H
#define ACCU64_DCACHE_INDEX_PAGE_LAYOUT_H

#define IWP_CODE        0x801a6000
#define IWP_LINES       16
#define IWL_LINES      512
#define IWL_PATCHES      6
#define IWB_LINES       20
#define IWB_PREP_CODE   (IWP_CODE + 0x400)
#define IWB_PATCHES      4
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

#endif
