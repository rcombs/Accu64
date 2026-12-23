#ifndef ACCU64_UNCACHED_TRAIN_PRIMER_IVW_LAYOUT_H
#define ACCU64_UNCACHED_TRAIN_PRIMER_IVW_LAYOUT_H

#define IPR_STORE          0x801bd028
#define IPR_STORE_SAME     0x801ba428
#define IPR_STORE_OTHER    0x80222028
#define IPR_PRIMER         0x801ba040
#define IPR_RESET_LOCAL    0x801bd080
#define IPR_RESET_OTHER    UTP_RESET_TRAIN
#define IPR_DRAIN          256
#define IPR_STORES         4
#define IPR_RUNWAY         (IPR_DRAIN + IPR_STORES)
#define IPR_LEAD           384
#define IPR_WITNESS_DELAY  96
#define IPR_OPEN_SLOTS     9

#define IPR_PORT           0
#define IPR_WITNESS_PORT   4
#define IPR_GATE_PHASE     8
#define IPR_ORIGIN         12
#define IPR_RI             16
#define IPR_EDGE           24
#define IPR_GATE           32
#define IPR_STAMP          36
#define IPR_PRIMER_STAMP   48
#define IPR_CLOSE_STAMP    60
#define IPR_WITNESS_STAMP  72
#define IPR_PRIMER_WORD    96
#define IPR_WITNESS_WORD   100
#define IPR_RESET_WORDS    104
#define IPR_RI_AFTER       112
#define IPR_TRACE_BYTES    124

#endif
