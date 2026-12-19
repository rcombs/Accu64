#ifndef ACCU_CROSS_DIRTY_STORE_LAYOUT_H
#define ACCU_CROSS_DIRTY_STORE_LAYOUT_H

#define XDS_CODE          0x801a6000
#define XDS_CODE_MAX      0x800
#define XDS_SW_OFFSET     0x480
#define XDS_LIVE          0x801b1c00
#define XDS_A             0x801baaf0
#define XDS_B_NEAR        0x801bcaf0
#define XDS_B_FAR         0x80206af0
#define XDS_HIT           0x801bab20
#define XDS_WALK0         0x806265c0
#define XDS_WALK1         0x80626dd0
#define XDS_A_SEED        0x24461ba8
#define XDS_B_SEED        0x65713c92
#define XDS_HIT_WORD      0x639a605b
#define XDS_A_MARK        0x523db678
#define XDS_B_MARK        0x37c014e2
#define XDS_SENTINEL      0x115f
#define XDS_ITERATIONS    8
#define XDS_RUNWAY_SLOTS  64
#define XDS_DWELL_SLOTS   32
#define XDS_EDGE_AGE      160
#define XDS_EDGE_LIMIT   2000000

#define XDS_B             0
#define XDS_LINE          4
#define XDS_PHASE         8
#define XDS_ORIGIN       12
#define XDS_DIRTY        16
#define XDS_ITER         20
#define XDS_EDGE         24
#define XDS_BEAM         32
#define XDS_SEED         40
#define XDS_PRETAG       48
#define XDS_WALK_COUNT   56
#define XDS_WALK_VALUE   64
#define XDS_STAMPS       72
#define XDS_READ         96
#define XDS_ERRORS      104
#define XDS_POSTTAG     108
#define XDS_ORDER       116
#define XDS_TAGLO_SAVE  120
#define XDS_TAGHI_SAVE  124
#define XDS_BACKING     128
#define XDS_BYTES       140

#endif
