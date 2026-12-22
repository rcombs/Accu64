#ifndef ACCU64_RI_REFRESH_GATE_LAYOUT_H
#define ACCU64_RI_REFRESH_GATE_LAYOUT_H

#define RFG_CODE_BYTES     0x300
#define RFG_SAMPLE_BYTES   12
#define RFG_SAMPLE_STEP    123
#define RFG_SAMPLES        56
#define RFG_BANK           0x10000
#define RFG_ENABLE         0x20000
#define RFG_IDLE           0
#define RFG_SHAM           1
#define RFG_GATE           2
#define RFG_SETTLED        100
#define RFG_MAX_HOLD       576

#define RFG_MODE           0
#define RFG_EXPECT_BANK    4
#define RFG_ORIGIN         8
#define RFG_FIRST          12
#define RFG_OPEN           16
#define RFG_CLOSE          20
#define RFG_OPEN_STAMP     24
#define RFG_CLOSE_STAMP    40
#define RFG_USED           56
#define RFG_STAGE          60
#define RFG_TRACE          64

#endif
