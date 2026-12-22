#ifndef ACCU64_DIRTY_PAGE_LAYOUT_H
#define ACCU64_DIRTY_PAGE_LAYOUT_H

#define DPH_CODE          0x801a6000
#define DPH_LIVE          0x801b1c00
#define DPH_FIRST         0x801bc140
#define DPH_VICTIM        (DPH_FIRST + 0x2000)
#define DPH_SECOND_STEP   0x40
#define DPH_THIRD_STEP    0x80
#define DPH_PRIME_STEP    0x100
#define DPH_SECOND_VICTIM 0x801ba180
#define DPH_DIRTY_FIRST   0x19b37f24
#define DPH_DIRTY_SECOND  0x2a95c7e1
#define DPH_UNUSED        0x495b6e81

#define DPH_CODE_BYTES    0x600
#define DPH_PAD_OFF       0x2b0
#define DPH_BODY_OFF      0x300
#define DPH_OPEN_OFF      (DPH_BODY_OFF - 40)
#define DPH_SAVE_OFF      0x440
#define DPH_FIRST_I_LINE  0x2c0
#define DPH_I_LINES       ((DPH_SAVE_OFF - DPH_FIRST_I_LINE) / 32)
#define DPH_MAX_GAP       48
#define DPH_TRACE_WORDS   16
#define DPH_THIRD_SLOT    9
#define DPH_EDGE_AGE      240

#define DPH_STAMP         0
#define DPH_TAIL          24
#define DPH_ORDERED       32
#define DPH_RI            36
#define DPH_BEAM          44
#define DPH_EDGE          52
#define DPH_ANCHORED      60
#define DPH_VALUE         64
#define DPH_PRIME         76
#define DPH_DPRE          80
#define DPH_DPOST         92
#define DPH_IPRE          104
#define DPH_IPOST         152
#define DPH_SAVED_TAG     200
#define DPH_BACKING       DPH_SAVED_TAG /* Reused after restoring TagLo and TagHi. */
#define DPH_DIRTY         208
#define DPH_ORIGIN        212
#define DPH_SAVED_REGS    216
#define DPH_LIVE_BYTES    248

#endif
