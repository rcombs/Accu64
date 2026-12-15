#ifndef ACCU64_RDP_ISOLATED_FILL_LAYOUT_H
#define ACCU64_RDP_ISOLATED_FILL_LAYOUT_H

#define IF_CODE_BYTES 0x900
#define IF_LIVE_OFFSET 0x4c000
#define IF_LIVE_BYTES 1888
#define IF_VISITS 2
#define IF_SLOTS 32
#define IF_CUTS 5
#define IF_FIRST_AGE 49152
#define IF_SECOND_AGE 49176
#define IF_THIRD_AGE 98304
#define IF_SHORT_GAP 12
#define IF_SPARSE_STEP 8192
#define IF_BEAM_LEAD 256
#define IF_POLL_AGE 499712
#define IF_POLL_STEP 128
#define IF_LIMIT 2000000
#define IF_D_ALIAS 0x2000
#define IF_MARK 0xa55aa55a
#define IF_DEP 0x3456

#define IF_START 0
#define IF_END 4
#define IF_DRAW 8
#define IF_AGE 12
#define IF_COUNT 16
#define IF_STEP 20
#define IF_I 24
#define IF_D 28
#define IF_SEED_I 32
#define IF_SEED_D 36
#define IF_DIRTY 40
#define IF_EDGE 48
#define IF_OFFER 64
#define IF_DONE 72
#define IF_CUT 80
#define IF_CUT_BYTES 40
#define IF_CURRENT 280
#define IF_IRQ 312
#define IF_SAVE_LO 344
#define IF_SAVE_HI 348
#define IF_SLOT 352
#define IF_SLOT_BYTES 48

#define IFS_GATE 0
#define IFS_OPEN 4
#define IFS_CLOSE 8
#define IFS_DATA 12
#define IFS_PRE_I 16
#define IFS_PRE_D 20
#define IFS_POST_I 24
#define IFS_POST_D 28
#define IFS_BACKING 32
#define IFS_BEAM_LO 36
#define IFS_BEAM 40
#define IFS_BEAM_HI 44

#define IFC_GATE 0
#define IFC_CURRENT_LO 4
#define IFC_CURRENT 8
#define IFC_CURRENT_HI 12
#define IFC_MI_LO 16
#define IFC_MI 20
#define IFC_MI_HI 24
#define IFC_BEAM 28
#define IFC_STATUS 32
#define IFC_CLOSE 36

#define IFE_PRE_LO 0
#define IFE_PRE_VALUE 4
#define IFE_PRE_HI 8
#define IFE_FIRST_LO 12
#define IFE_FIRST_VALUE 16
#define IFE_FIRST_HI 20
#define IFE_BEAM 24
#define IFE_CLOSE 28

#endif
