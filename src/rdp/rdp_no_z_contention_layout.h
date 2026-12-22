#ifndef ACCU64_RDP_NO_Z_CONTENTION_LAYOUT_H
#define ACCU64_RDP_NO_Z_CONTENTION_LAYOUT_H

#include "rdp_raster_service.h"

#define NZ_CODE_BYTES 0x400
#define NZ_OFFER_AGE 224
#define NZ_FIRST_AGE 384
#define NZ_LIMIT 900000
#define NZ_FROM 0
#define NZ_END 4
#define NZ_PHASE 8
#define NZ_PERIOD 12
#define NZ_ARGUMENT 16
#define NZ_ENDPOINT 20
#define NZ_MATCH 24
#define NZ_MASK 28
#define NZ_PREVIOUS 32
#define NZ_BEAM 36
#define NZ_EDGE_LO 40
#define NZ_EDGE_HI 44
#define NZ_OFFER_LO 48
#define NZ_OFFER_HI 52
#define NZ_POLLS 56
#define NZ_FIRST_LO 60
#define NZ_FIRST_HI 64
#define NZ_LAST_LO 68
#define NZ_LAST_HI 72
#define NZ_DATA_OR 76
#define NZ_DATA_AND 80
#define NZ_EVENT_LO 84
#define NZ_EVENT_HI 88
#define NZ_EVENT_RAW 92
#define NZ_PREVIOUS_RAW 96
#define NZ_END_BEAM 100
#define NZ_LATE 104
#define NZ_LAST_VALUE 108
#define NZ_WORK_BYTES 112

#endif
