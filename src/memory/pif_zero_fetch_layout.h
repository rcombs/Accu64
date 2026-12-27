#ifndef ACCU64_PIF_ZERO_FETCH_LAYOUT_H
#define ACCU64_PIF_ZERO_FETCH_LAYOUT_H

#include "pif_rom_read_layout.h"

#define PZF_RAM          0xbfc007c0
#define PZF_TAG          0x53a9

#define PZF_PRE_STATUS   0
#define PZF_PRE_MI       4
#define PZF_QUIET_START  8
#define PZF_BANK         12
#define PZF_ANCHOR_OPEN  20
#define PZF_ANCHOR_CLOSE 32
#define PZF_ANCHOR_VALUE 44
#define PZF_OPEN         48
#define PZF_CLOSE        60
#define PZF_WITNESS      72
#define PZF_POST_STATUS  80
#define PZF_POST_MI      84
#define PZF_POST_COUNT   88
#define PZF_EXTRA_CLOCK  92
#define PZF_LINE         96
#define PZF_LINE_LEAD    104
#define PZF_TRACE_BYTES  108
#define PZF_GAP_OVERHEAD 9
#define PZF_LINE_SEARCH  0x00120000
#define PZF_LINE_BRACKET 64

#endif
