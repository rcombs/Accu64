#ifndef ACCU64_RI_BANK_STATUS_LAYOUT_H
#define ACCU64_RI_BANK_STATUS_LAYOUT_H

#define RBS_CODE       0x801a6000
#define RBS_EDGE       0x340
#define RBS_CODE_BYTES 0x600
#define RBS_ANCHOR     0x800d7000
#define RBS_OTHER      (RBS_ANCHOR + 0x100000)
#define RBS_ROW        0x800
#define RBS_SCRUB      0x1000
#define RBS_PORT       0xa470001c
#define RBS_SENTINEL   0x63fa248e
#define RBS_EDGE_LIMIT 16000

#define RBS_PRIME      0
#define RBS_BEFORE     12
#define RBS_OPERATION  24
#define RBS_DRAIN      36
#define RBS_AFTER      40
#define RBS_RETURN     52
#define RBS_RETURN_STA 64
#define RBS_IPRE       76
#define RBS_IPOST      92
#define RBS_SAVE_TAG   108
#define RBS_SAVED      120
#define RBS_READS      4
#define RBS_WORK_BYTES 192
#define RBS_EDGE_BYTES 84

#endif
