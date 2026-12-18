#ifndef ACCU64_CLEAN_RETURN_SPACING_LAYOUT_H
#define ACCU64_CLEAN_RETURN_SPACING_LAYOUT_H

#include "horizontal_return_to_hit_layout.h"

#define CRS_A           0x804bc200
#define CRS_B           (CRS_A + 0x2000)
#define CRS_WARM        (CRS_A + 32)
#define CRS_SEED        (CRS_A + 0x4000)
#define CRS_OTHER       (CRS_A + 0x100000)
#define CRS_GAP         0x804a8200
#define CRS_FB          0x804ced80
#define CRS_GAP_SHAM    0x718a24c3

#define CRS_CODE_BYTES  0x720
#define CRS_FIRST_PC    LRS_BODY_OFF
#define CRS_SECOND_PC   0x340
#define CRS_GAP_PC      0x378
#define CRS_OPEN        0x498
#define CRS_FINAL_PC    0x4c0
#define CRS_FINAL_GATE  RHT_EDGE_AGE
#define CRS_GAP_GATE    (CRS_FINAL_GATE - 44)

#define CRS_LINE        0
#define CRS_FIRST_AGE   4
#define CRS_SECOND_AGE  8
#define CRS_TARGET      12
#define CRS_EDGE        16
#define CRS_BEAM        24
#define CRS_PREFIX      36
#define CRS_GAP_STAMPS  52
#define CRS_STAMPS      60
#define CRS_VALUES      84
#define CRS_DPRE        100
#define CRS_DPOST       112
#define CRS_IPRE        124
#define CRS_IPOST       128
#define CRS_SAVE_TAG    132
#define CRS_SAVE_REGS   144
#define CRS_LIVE_BYTES  216

#endif
