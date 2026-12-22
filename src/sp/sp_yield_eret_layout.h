#ifndef ACCU64_SP_YIELD_ERET_LAYOUT_H
#define ACCU64_SP_YIELD_ERET_LAYOUT_H

#include "vi/vi_handler_cache_layout.h"

#define SYE_ANCHOR          510
#define SYE_COMPARE         514
#define SYE_RELEASE_AGE     5802
#define SYE_LIMIT           16000
#define SYE_TAIL_SLOTS      192
#define SYE_RSP_ENTRY       0x100
#define SYE_SOURCE          0x001b4000
#define SYE_LOCAL           0x500
#define SYE_DMA_BYTES       320

#define SYE_LIVE            0
#define SYE_RAW_MI          1
#define SYE_RAW_HALT        2
#define SYE_VI_CONTROL      3
#define SYE_IE_PENDING      4
#define SYE_IE_EARLY        5
#define SYE_IE_DRY          6
#define SYE_MI_SP           1
#define SYE_MI_VI           8

#define SYE_MODE            0
#define SYE_SLOTS           4
#define SYE_DMA             8
#define SYE_PRIOR_BEAM      12
#define SYE_BEAM            16
#define SYE_BEAM_LO         20
#define SYE_BEAM_HI         24
#define SYE_RELEASE_LO      28
#define SYE_RELEASE_HI      32
#define SYE_VI_ENTRY        36
#define SYE_VI_EPC          40
#define SYE_VI_MI           44
#define SYE_VI_ACK          48
#define SYE_DMA_LO          52
#define SYE_DMA_HI          56
#define SYE_SP_AT_SIG       60
#define SYE_SIG_LO          64
#define SYE_SIG_HI          68
#define SYE_EXIT_COUNT      72
#define SYE_SP_ENTRY        76
#define SYE_SP_EPC          80
#define SYE_SP_CAUSE        84
#define SYE_SP_SR           88
#define SYE_SP_MI           92
#define SYE_SP_MARKERS      96
#define SYE_SP_ACK_LO       100
#define SYE_SP_ACK_HI       104
#define SYE_SP_ACK_MI       108
#define SYE_SP_ERET         112
#define SYE_FIRST_RETURN    116
#define SYE_MARKER_CLOSE    120
#define SYE_MARKERS         124
#define SYE_RAW_CLEAR       128
#define SYE_RAW_LO          132
#define SYE_RAW_HI          136
#define SYE_RAW_WORD        140
#define SYE_IE_SR           144
#define SYE_IE_MI           148
#define SYE_IE_OPEN         152
#define SYE_STOP            156
#define SYE_DONE            160
#define SYE_LIVE_BYTES      164

#endif
