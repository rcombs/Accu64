#ifndef ACCU64_SI_PARSER_RD64_LAYOUT_H
#define ACCU64_SI_PARSER_RD64_LAYOUT_H

#include "si_upload_store_layout.h"

#define PRD_COMPACT 0xe4
#define PRD_FULL    0xe8
#define PRD_WR_GAP  96
#define PRD_QUIET   8192
#define PRD_LIMIT   32767
#define PRD_LW_MODE 0x10000

#define PRD_REFERENCE  0
#define PRD_GUARD      12
#define PRD_WR_OFFER   16
#define PRD_WR_EDGE    28
#define PRD_WR_ACK     60
#define PRD_READ_OFFER 76
#define PRD_RD_EDGE    88
#define PRD_RD_ACK     120
#define PRD_LW_CLOSE   136
#define PRD_LW_VALUE   148
#define PRD_DRAM       152
#define PRD_TRACE_SIZE 160

#endif
