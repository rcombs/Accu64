#ifndef ACCU64_RI_PENDING_BOUNDARY_LAYOUT_H
#define ACCU64_RI_PENDING_BOUNDARY_LAYOUT_H

#include "rdram_fixtures.h"
#include "rdp/rdp_cache_pressure_layout.h"

#define RPN_CODE (ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET)
#define RPN_OWNER_BYTES 1536
#define RPN_TARGET 0
#define RPN_PRIME 4
#define RPN_ORIGIN 8
#define RPN_PHASE 12
#define RPN_AGE 16
#define RPN_PATH 20
#define RPN_EDGES 24
#define RPN_EPOCH 60
#define RPN_PRIMED 64
#define RPN_OWNER 76
#define RPN_RELEASE 92
#define RPN_OPEN 108
#define RPN_CLOSE 120
#define RPN_VALUE 132
#define RPN_IRQ 136
#define RPN_WITNESS 144
#define RPN_CAUSE 156
#define RPN_REJECTS 160
#define RPN_HAVE_IRQ_LO 164
#define RPN_SAVE 176

#define RPN_PATH_PARKED 0
#define RPN_PATH_LIVE 1
#define RPN_PATH_EDGE 2
#define RPN_PATH_SP_ONLY 3

#define RPN_RSP_START 0
#define RPN_RSP_SAVE 0x40
#define RPN_RSP_SOURCE 0x80
#define RPN_RSP_ENTER 0x84
#define RPN_RSP_OBSERVE 0x88
#define RPN_RSP_WORD 0x8c
#define RPN_RSP_OWNER 0x400
#define RPN_RSP_FOLLOW 0xb00
#define RPN_OFFER_SLOTS 352
#define RPN_TAP_SLOTS 352

#endif
