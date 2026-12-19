#ifndef ACCU64_DCACHE_PAIRED_STORE_LAYOUT_H
#define ACCU64_DCACHE_PAIRED_STORE_LAYOUT_H

#define WPS_ID          2434
#define WPS_PROFILE     2
#define WPS_IMAGE_BYTES 0x600
#define WPS_STACK_TOP   0x1000
#define WPS_CACHE_BYTES 0x2000

#define WPS_LINES       0
#define WPS_AGE         4
#define WPS_ANCHOR      8
#define WPS_PRE_STATE   12
#define WPS_WITNESS     16
#define WPS_PRE_ERRORS  20
#define WPS_PRE_FIRST   24
#define WPS_PRE_LAST    28
#define WPS_PRIME       32
#define WPS_PREVIOUS    36
#define WPS_BEAM        40
#define WPS_EDGE_LO     44
#define WPS_EDGE_HI     48
#define WPS_OPEN        52
#define WPS_CLOSE       56
#define WPS_SYNC        60
#define WPS_ORDERED     64
#define WPS_WORD        68
#define WPS_END_LO      72
#define WPS_END_BEAM    76
#define WPS_END_HI      80
#define WPS_POST_ERRORS 84
#define WPS_POST_FIRST  88
#define WPS_POST_LAST   92
#define WPS_RETAIN_LO   96
#define WPS_RETAIN_HI   100
#define WPS_SAMPLE_BYTES 104

#define WPS_WRITE_WORD  0x13579bdf
#define WPS_VICTIM_WORD 0x6f51a2d3
#define WPS_CLEAN_TAG   0x80
#define WPS_DIRTY_TAG   0xc0

#endif
