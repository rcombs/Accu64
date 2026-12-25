#ifndef ACCU64_SI_PARSER_RD64_LAYOUT_H
#define ACCU64_SI_PARSER_RD64_LAYOUT_H

#include "si_upload_store_layout.h"

#define PRD_COMPACT 0xe4
#define PRD_FULL    0xe8
#define PRF_COMPACT 0xec
#define PRF_FULL    0xf0
#define PRB_SCOPE   0xf4
#define PRD_WR_GAP  96
#define PRD_QUIET   8192
#define PRD_LIMIT   32767
#define PRD_LW_MODE 0x10000
#define PRD_SETTLED 27648

#define PRF_PERIOD 96
#define PRF_SAMPLE_SHIFT 8
/* From the first triplet tap to the first MFC0 in the shared poll. */
#define PRF_POLL_SKEW 13

#define PRD_REFERENCE  0
#define PRD_GUARD      12
#define PRD_WR_OFFER   16
#define PRD_WR_EDGE    28
#define PRD_WR_ACK     60
#define PRD_READ_OFFER 76
#define PRD_RD_EDGE    88
#define PRD_RD_ACK     120
#define PRD_LW_CLOSE   136
#define PRF_FIRST     PRD_LW_CLOSE
#define PRD_LW_VALUE   148
#define PRD_DRAM       152
#define PRD_TRACE_SIZE 160

/* The independent witness and the exchange have disjoint code bays. */
#define PRB_CODE (PUC_CODE + 0x400)
#define PRB_CODE_BYTES (PUC_CODE_BYTES - 0x400)
#define PRB_OPEN   0
#define PRB_CLOSE  12
#define PRB_STATUS 24
#define PRB_TAP_TO_LW 9

#endif
