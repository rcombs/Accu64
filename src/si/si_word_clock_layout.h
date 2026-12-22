#ifndef ACCU64_SI_WORD_CLOCK_LAYOUT_H
#define ACCU64_SI_WORD_CLOCK_LAYOUT_H

#include "rdram_fixtures.h"

#define SIC_CODE         (ACCU_SCRATCH_BASE + ACCU_SI_STREAM_CODE_OFFSET)
#define SIC_CODE_BYTES   0x480
#define SIC_PIF_WORD     0xbfc007fc
#define SIC_MAX_GAP      64
#define SIC_RI_WAIT      48000

#define SIC_PRE_STATUS   0
#define SIC_PRE_MI       4
#define SIC_QUIET_START  8
#define SIC_RI_LO        12
#define SIC_RI_HI        16
#define SIC_RI_BEFORE    20
#define SIC_RI_AFTER     24
#define SIC_OPEN         28
#define SIC_CLOSE        40
#define SIC_PIF_ISSUE    52
#define SIC_PIF_CLOSE    64
#define SIC_VALUE        76
#define SIC_USE          80
#define SIC_INDEPENDENT  84
#define SIC_PIF_VALUE    88
#define SIC_PIF_USE      92
#define SIC_POST_STATUS  96
#define SIC_POST_MI      100
#define SIC_PHASE_ORIGIN 104
#define SIC_WORK_BYTES   108

#endif
