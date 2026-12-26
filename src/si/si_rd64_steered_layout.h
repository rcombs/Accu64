#ifndef ACCU64_SI_RD64_STEERED_LAYOUT_H
#define ACCU64_SI_RD64_STEERED_LAYOUT_H

#include "si_rd64_first_data_layout.h"
#include "si_pif_write_crossover_layout.h"

#define RDS_SCOPE 0x104
#define RDS_APERTURE_SCOPE 0x108
#define RDS_CODE PUC_CODE
#define RDS_CODE_BYTES 0x800
#define RDS_PHASE 72
#define RDS_FIRST_LOAD 9400
#define RDS_LAST_LOAD 12000
#define RDS_TERMINAL 12800
#define RDS_LIMIT 12000
#define RDS_PAUSE_LIMIT 24000
#define RDS_HISTORY_TAPS 32
#define RDS_RECOVERY_TAPS 5

#define RDS_TARGET 0
#define RDS_OTHER 4
#define RDS_ADDRESS 8
#define RDS_SENTINEL 12
#define RDS_PAYLOAD 16
#define RDS_GUARD 20
#define RDS_OPEN 24
#define RDS_REFERENCE 36
#define RDS_OFFER 48
#define RDS_STEPS 60
#define RDS_MASK 64
#define RDS_RI_BEFORE 68
#define RDS_RI_PAUSED 72
#define RDS_RI_AFTER 76
#define RDS_PAUSE_START 80
#define RDS_PAUSE_END 84
#define RDS_EDGES 88
#define RDS_ACK 120
#define RDS_FIRST_POLL 136
#define RDS_DRAM 140
#define RDS_NEG 144
#define RDS_POS 152
#define RDS_LOAD_VALUE 160
#define RDS_LOAD_FLAGS 164
#define RDS_LAST_LOAD_CLOSE 168
#define RDS_HISTORY 172
#define RDS_RECOVERY 300
#define RDS_TRACE_SIZE 368

#endif
