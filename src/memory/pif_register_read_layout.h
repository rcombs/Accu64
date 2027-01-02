#ifndef ACCU64_PIF_REGISTER_READ_LAYOUT_H
#define ACCU64_PIF_REGISTER_READ_LAYOUT_H

#include "pif_sp_store_layout.h"

#define PRX_GAPS         6
#define PRX_GAP_COUNT    (PWS_BASE_GAP / 2)
#define PRX_FIRST_AGE    PWS_LINE_AGE
#define PRX_LAST_AGE     PWS_LATE_LINE_AGE

#define PRX_LINE         PRR_TRACE_BYTES
#define PRX_RI_BEFORE    (PRX_LINE + 8)
#define PRX_RI_START     (PRX_RI_BEFORE + 4)
#define PRX_RI_AFTER     (PRX_RI_START + 4)
#define PRX_RI_END       (PRX_RI_AFTER + 4)
#define PRX_REG          (PRX_RI_END + 4)
#define PRX_REG_USE      (PRX_REG + 4)
#define PRX_ADDRESS      (PRX_REG_USE + 4)
#define PRX_AGE          (PRX_ADDRESS + 4)
#define PRX_DONE         (PRX_AGE + 4)
#define PRX_TRACE_BYTES  (PRX_DONE + 4)

#endif
