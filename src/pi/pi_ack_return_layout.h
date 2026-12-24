#ifndef ACCU64_PI_ACK_RETURN_LAYOUT_H
#define ACCU64_PI_ACK_RETURN_LAYOUT_H

#include "pi_address_return_layout.h"

#define AKR_RAM 0x801b1d00
#define AKR_STACK 0x801b1ec0
#define AKR_BODY_PC 0x1e0
#define AKR_MAX_GAP 64
#define AKR_CLOSE_WORDS 7
#define AKR_SLOTS (AKR_MAX_GAP + 2 + AKR_CLOSE_WORDS)

#define AKR_ORIGIN 0
#define AKR_PHASE 4
#define AKR_INPUT 8
#define AKR_STAMPS 12
#define AKR_ACK_HI 36
#define AKR_CLEAR_LO 40
#define AKR_VALUE 44
#define AKR_TAGS 48
#define AKR_WORK_BYTES 56

#endif
