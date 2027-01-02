#ifndef ACCU64_RESET_DIVIDER_LAYOUT_H
#define ACCU64_RESET_DIVIDER_LAYOUT_H

#define RVD_FIRST 0xdc
#define RVD_LAST 0xdf
#define RVD_PHASES 6
#define RVD_READS 7
#define RVD_QUIET 8192
#define RVD_PIF_DATA 0xbfc007c0
#define RVF_FIRST 0xe0
#define RVF_LAST 0xe5
#define RVF_PERIOD 96
#define RVF_STEP 6
#define RVF_RUNWAY 13
#define RVQ_FIRST 0xe6
#define RVQ_LAST 0xea
#define RVQ_ROM 0xbfc007bc
#define RVQ_MI 0xa4300004
#define RVQ_NEXT 4096
#define RVQ_LATE (RVD_QUIET + 576)

#define RVD_CODE 0x801a3000
#define RVD_CODE_BYTES 0x400
#define RVD_SAVE 0xa01a3600
#define RVD_ORDER (RVD_SAVE + 0x90)
#define RVF_DELAY (RVD_SAVE + 0x94)
#define RVQ_GAP (RVD_SAVE + 0x98)
#define RVQ_TARGET (RVD_SAVE + 0x9c)
#define RVD_PRE (RIT_BANK_TRAIN_ADDRESS + 0x100)
#define RVD_EARLY (RIT_BANK_TRAIN_ADDRESS + 0x200)

#define RVD_PRE_SI 0
#define RVD_PRE_MI 4
#define RVD_POST_SI 8
#define RVD_POST_MI 12
#define RVD_QUIET_START 16
#define RVD_DONE 20
#define RVD_CUTS 24
#define RVD_CUT_BYTES 24
#define RVF_TAPS (RVD_CUTS + RVD_READS * RVD_CUT_BYTES)
#define RVQ_ADDRESS (RVF_TAPS + 12)

#endif
