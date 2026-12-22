#ifndef ACCU_DP_VI_DISPATCH_LAYOUT_H
#define ACCU_DP_VI_DISPATCH_LAYOUT_H

#include "vi/vi_handler_cache_layout.h"
#define DVO_ANCHOR        500
#define DVO_LINE          514
#define DVO_LIMIT         46000
#define DVO_START         0x001b4000
#define DVO_PIXELS        0x001b5000
#define DVO_POST_DATA     0x801b0c00
#define DVO_POST_LINES    8
#define DVO_POST_ROUNDS   104
#define DVO_MI_VI         8
#define DVO_MI_DP         32
#define DVO_MI_BOTH       40

#define DVO_AGE           0
#define DVO_END           4
#define DVO_ALLOWED       8
#define DVO_EXPECTED      12
#define DVO_RAW           16
#define DVO_HOLD          20
#define DVO_OLD_BEAM      24
#define DVO_BEAM          28
#define DVO_ANCHOR_LO     32
#define DVO_ANCHOR_HI     36
#define DVO_OFFER_LO      40
#define DVO_OFFER_HI      44
#define DVO_ENABLE        48
#define DVO_HELD_LO       52
#define DVO_HELD_HI       56
#define DVO_HELD_MI       60
#define DVO_SERVICED      64
#define DVO_ENTRIES       68
#define DVO_POST_OPEN     72
#define DVO_POST_CLOSE    76
#define DVO_POST_SUM      80
#define DVO_STOP          84
#define DVO_RAW_SEEN      88
#define DVO_I_TAG         92
#define DVO_D_TAG         96
#define DVO_POST_PC       100
#define DVO_RAW_DP        104
#define DVO_RAW_VI        120
#define DVO_ENTRIES_BASE  136
#define DVO_RECORD_BYTES  64
#define DVO_EXIT_PC       (DVO_ENTRIES_BASE + 2 * DVO_RECORD_BYTES)
#define DVO_LIVE_BYTES    (DVO_EXIT_PC + 4)

#define DVO_R_ENTRY       0
#define DVO_R_SAVED       4
#define DVO_R_DISPATCH    8
#define DVO_R_EPC         12
#define DVO_R_CAUSE       16
#define DVO_R_STATUS      20
#define DVO_R_MI          24
#define DVO_R_MI_LO       28
#define DVO_R_MI_HI       32
#define DVO_R_SOURCE      36
#define DVO_R_ACK_LO      40
#define DVO_R_ACK_HI      44
#define DVO_R_ACK_MI      48
#define DVO_R_ERET        52
#define DVO_R_RETURN      56
#define DVO_R_BEAM        60

#endif
