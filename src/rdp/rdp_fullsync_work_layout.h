#ifndef ACCU_FULLSYNC_WORK_LAYOUT_H
#define ACCU_FULLSYNC_WORK_LAYOUT_H

#include "vi/vi_handler_cache_layout.h"

#define FSW_DATA          0x801b0c00
#define FSW_LINES         8
#define FSW_ROUNDS        512
#define FSW_GROUPS        4
#define FSW_ANCHOR        128
#define FSW_WORK_AGE      32000
#define FSW_WAIT_LIMIT    60000
#define FSW_DP            0x20

#define FSW_DRAINED       0
#define FSW_DELIVERED     1
#define FSW_HELD          2
#define FSW_RAW           3
#define FSW_ARMS          4

#define FSW_ARM           0
#define FSW_AGE           4
#define FSW_END           8
#define FSW_ABORT_PC     12
#define FSW_BEAM_PRE     16
#define FSW_BEAM         20
#define FSW_ANCHOR_LO    24
#define FSW_ANCHOR_HI    28
#define FSW_OFFER_LO     32
#define FSW_OFFER_HI     36
#define FSW_RAW_LAST_LO  40
#define FSW_RAW_LAST_HI  44
#define FSW_RAW_FIRST_LO 48
#define FSW_RAW_FIRST_HI 52
#define FSW_RAW_MI       56
#define FSW_RAW_AFTER    60
#define FSW_OPEN_MI      64
#define FSW_OPEN         68
#define FSW_CLOSE        72
#define FSW_SUM          76
#define FSW_PROGRESS     80
#define FSW_IRQ_ENTRY    96
#define FSW_IRQ_CAUSE   100
#define FSW_IRQ_STATUS  104
#define FSW_IRQ_EPC     108
#define FSW_IRQ_STEP    112
#define FSW_IRQ_MI_LO   116
#define FSW_IRQ_MI      120
#define FSW_IRQ_MI_HI   124
#define FSW_ACK_LO      128
#define FSW_ACK_HI      132
#define FSW_ACK_MI      136
#define FSW_ERET        140
#define FSW_RESUME      144
#define FSW_RESUME_STEP 148
#define FSW_ENTRIES     152
#define FSW_ERROR       156
#define FSW_OPEN_MI_LO  160
#define FSW_OPEN_MI_HI  164
#define FSW_CLOSE_MI_LO 168
#define FSW_CLOSE_MI    172
#define FSW_CLOSE_MI_HI 176
#define FSW_CLOSE_CAUSE 180
#define FSW_LIVE_BYTES  192

#endif
