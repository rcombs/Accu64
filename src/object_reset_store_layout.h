#ifndef ACCU64_OBJECT_RESET_STORE_LAYOUT_H
#define ACCU64_OBJECT_RESET_STORE_LAYOUT_H

#define OMS_CODE           0x801a8000
#define OMS_LIVE           0x801b1c00
#define OMS_TARGET         0x801bc120
#define OMS_VICTIM         0x801cc120
#define OMS_CODE_BYTES     0x880
#define OMS_PAD            0x490
#define OMS_BODY           0x500
#define OMS_OPEN           (OMS_BODY - 40)
#define OMS_WORDS          184
#define OMS_RECORD_BYTES   0x260
#define OMS_LINES          8
#define OMS_MAX_RECORDS    16
#define OMS_AGE            640
#define OMS_LINE           192
#define OMS_STORE_VALUE    0x6a5c6a5c
#define OMS_DIRTY_VALUE    0x7a190e2b

#define OMS_STAMP          0
#define OMS_FIRST          24
#define OMS_LAST_OPEN      28
#define OMS_LAST_CLOSE     32
#define OMS_ORDERED        36
#define OMS_EDGE           40
#define OMS_BEAM           48
#define OMS_RI             56
#define OMS_PRIME          64
#define OMS_STACK          68
#define OMS_OLD_VICTIM     72
#define OMS_NEW_VICTIM     80
#define OMS_OLD_TARGET     88
#define OMS_SAMPLE_BYTES   96
#define OMS_LINE_MASK      96
#define OMS_DIRTY          100
#define OMS_PHASE          104
#define OMS_FIRST_OFFSET   108
#define OMS_SAVED_TAG      112
#define OMS_SAVED_REGS     120
#define OMS_PRE            184
#define OMS_POST           (OMS_PRE + OMS_MAX_RECORDS * OMS_LINES * 4)
#define OMS_LAST_LINE      (OMS_POST + OMS_MAX_RECORDS * OMS_LINES * 4)
#define OMS_DRAIN_CLOSE    (OMS_LAST_LINE + 4)
#define OMS_DRAIN_WORD     (OMS_LAST_LINE + 8)
#define OMS_LIVE_BYTES     (OMS_LAST_LINE + 16)

#endif
