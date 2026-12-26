#ifndef ACCU64_SI_SETTLED_STORE_LAYOUT_H
#define ACCU64_SI_SETTLED_STORE_LAYOUT_H

#include "si_upload_store_layout.h"

#define PST_FORWARD 0x198
#define PST_REVERSE 0x19c
#define PST_SW_ONLY 0
#define PST_WR_ONLY 1
#define PST_CHAIN_0 2
#define PST_CHAIN_24 3
#define PST_CHAIN_TARGET 4
#define PST_TARGET_POS 151
#define PST_UPLOAD_WORDS 64
#define PST_DIRECT_LEAD 9

#define PST_CODE (PUC_CODE - 0x200)
#define PST_CODE_BYTES (PUC_CODE_BYTES + 0x200)

#define PST_REF         0
#define PST_GUARD      12
#define PST_BANK       16
#define PST_START      28
#define PST_STEPS      32
#define PST_HISTORY    36
#define PST_PREVIOUS   40
#define PST_UPLOAD     44
#define PST_UPLOAD_EDGES 56
#define PST_ACK        88
#define PST_STORE     104
#define PST_STORE_END 116
#define PST_STORE_EDGES 128
#define PST_RECOVERY  160
#define PST_RECOVERY_COUNT 4
#define PST_SIGNATURES 224
#define PST_MATCHED   256
#define PST_CANDIDATES 260
#define PST_BANK_NEXT 272
#define PST_OFFER_POSITION 284
#define PST_TRACE_BYTES 288

#define PST_ACQUISITION 2
#define PST_OFF_GRID 3
#define PST_GATE 4
#define PST_TERMINAL 5

/* Parked NTSC scanout uses a shorter line so consecutive history
   candidates cross the joint upload/store aperture. Rate from the
   independent RI clock, scaled by (2335+1)/(3093+1). */
#define PST_H_SYNC 2335
#define PST_BANK_SCALE 16
#define PST_BANK_PERIOD 35989
#define PST_BANK_MIN 176
#define PST_BANK_MIN_UPLOAD 96
#define PST_BANK_MAX_STORE 1096
#define PST_BANK_MAX_UPLOAD 2153
#define PST_CHAIN_ESTIMATE 6576

#endif
